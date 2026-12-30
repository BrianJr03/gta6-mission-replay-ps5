#include "stub_link.h"

#include <string.h>

#include "addresses.h"
#include "engine.h"
#include "platform.h"
#include "text.h"

#define CALL_WAIT_MS 1000
#define CALL_POLL_MS 10
#define LEAVE_MS 500                        /* for a thread on its way through the stub */
#define SCRIPT_LOCK 0xE5D3610u
#define LOCK_ENTER 0x1040u
#define SIGNATURE_MAX 40
#define CAR_MAKE 0x6CF8D50u                 /* what stub/car.c calls */
#define ICON_STYLE 0x1857A152u             /* the game's hash of "blip_style_objective" */

#define MAILBOX_ROOM 0x1B8u                 /* MENU_LINK_AT is behind it */
_Static_assert(sizeof(struct mailbox) <= MAILBOX_ROOM && offsetof(struct mailbox, door) == 0xE0, "mailbox");
_Static_assert(offsetof(struct mailbox, state) == 0x10 && offsetof(struct mailbox, function) == 0x18 &&
               offsetof(struct mailbox, beat) == 0x20 && offsetof(struct mailbox, args) == 0x28 &&
               offsetof(struct mailbox, context) == 0x40, "stub.S has these offsets");

/* The functions the game is ever asked to run, with how they start (".." where a distance to something else stands), as
 * read on PPSA38500 01.003.001. lock, enter: where the distances to the script lock and the lock function are. */
static const struct {
  uint32_t at;
  int plain, args;
  const char *start;
  int lock, enter;
} FUNCTIONS[] = {
  [FN_CONTENT] = {0x6CE9260, 0, 3, "554889e5415653837f10004889fb783c4c8d35........4c89f7e8........48", 19, 27},
  [FN_NODE] = {0x6A55D70, 0, 2, "554889e55350837f10004889fb0f88f1000000488d3d........e8........8b", 22, 27},
  [FN_MARK] = {0x6A56150, 0, 2, "554889e55350837f10004889fb0f8816020000488d3d........e8........48", 22, 27},
  [FN_UNMARK] = {0x6A56BA0, 0, 2, "554889e541574156415541545350837f10004889fb0f88f1020000488d3d........", 30, 0},
  [FN_WHO] = {0x6B995B0, 0, 1, "554889e55350837f10004889fb0f889a000000488d3d........e8........48", 22, 27},
  [FN_ICON_ADD] = {0x6C2D6A0, 0, 3, NULL, 0, 0},      /* no bytes to compare with yet: see check_icons */
  [FN_ICON_REMOVE] = {0x6C2E620, 0, 1, NULL, 0, 0},
  [FN_WAYPOINT] = {0x6C30D80, 0, 4, NULL, 0, 0},
  [FN_WAYPOINT_OFF] = {0x6C2F360, 0, 0, NULL, 0, 0},
  [FN_ME] = {0x6B98EB0, 0, 0, NULL, 0, 0},
  [FN_MOVE] = {0x6A8B640, 0, 8, NULL, 0, 0},
  [FN_CHARACTER] = {0x6B8D6E0, 0, 1, NULL, 0, 0},     /* a name -> the character, in two */
  [FN_IN_WORLD] = {0x6B8E320, 0, 2, NULL, 0, 0},
  [FN_BODY] = {0x6B8D780, 0, 2, NULL, 0, 0},          /* the character -> who, in two, as FN_MOVE takes it */
  [FN_WHERE] = {0x6A7EB20, 0, 3, NULL, 0, 0},
  [FN_LAST_CAR] = {0x6CBAB40, 0, 0, NULL, 0, 0},
  [FN_EXISTS] = {0x6A7EA70, 0, 2, NULL, 0, 0},
  [FN_WRECKED] = {0x6A7CD80, 0, 2, NULL, 0, 0},
  [FN_MODEL] = {0x6A7D970, 0, 2, NULL, 0, 0},
  [FN_GROUND] = {0x6CCE300, 0, 5, NULL, 0, 0},
  [FN_LOAD] = {0x6BECBA0, 0, 2, NULL, 0, 0},
  [FN_UNLOAD] = {0x6BF1680, 0, 2, NULL, 0, 0},
  [FN_CAR] = {CAR_AT, 0, 1, NULL, 0, 0},
  [FN_DOOR] = {DOOR_AT, 1, 1, NULL, 0, 0},
  [FN_PLAY_AS] = {0x6B99480, 0, 6, NULL, 0, 0},      /* the player's number, who in two, three switches */
  [FN_SWITCHING] = {0x6BF0810, 0, 0, NULL, 0, 0},
  [FN_RELEASE] = {0x53E7EC0, 1, 2, "554889e54157415641554154534881ecb80000004c8b25........498b0424", 0, 0},
};

#define SWITCH_CODE 0x6B99230u              /* the player's natives around FN_PLAY_AS */
#define SWITCH_CODE_END 0x6B995B0u

static int g_icons, g_waypoints, g_doors, g_moves, g_partners, g_cars, g_new_cars, g_switches, g_switch_state;   /* marks on the map can be made, waypoints set, doors unlocked */
static uint32_t g_beat;
static uint64_t g_beat_at;

static int
digit(char c) {
  return c >= 'a' ? c - 'a' + 10 : c - '0';
}

static int
matches(const uint8_t *code, const char *pattern) {
  for (size_t i = 0; pattern[2 * i]; i++) {
    if (pattern[2 * i] != '.' && code[i] != digit(pattern[2 * i]) * 16 + digit(pattern[2 * i + 1])) {
      return 0;
    }
  }
  return 1;
}

static uint32_t
leads_to(uint32_t at, const uint8_t *code, int where) {
  uint32_t distance;
  memcpy(&distance, code + where, 4);
  return at + (uint32_t)where + 4 + distance;
}

static int
check_functions(void) {
  uint8_t code[SIGNATURE_MAX];
  for (size_t i = 0; i < sizeof(FUNCTIONS) / sizeof(FUNCTIONS[0]); i++) {
    uint32_t at = FUNCTIONS[i].at;
    if (!FUNCTIONS[i].start) {
      continue;
    }
    if (engine_read(RT(at), code, sizeof(code)) != 0) {
      return -1;
    }
    if (!matches(code, FUNCTIONS[i].start) ||
        (FUNCTIONS[i].lock && leads_to(at, code, FUNCTIONS[i].lock) != SCRIPT_LOCK) ||
        (FUNCTIONS[i].enter && leads_to(at, code, FUNCTIONS[i].enter) != LOCK_ENTER)) {
      set_error("this is not the GTA VI 01.003.001 this build is for (code at %#x differs)", at);
      return -1;
    }
  }
  return 0;
}

/* The functions for the map were not read on this copy before. They are used only when they look like the script natives
 * that are known: a function's start and soon a look at how many arguments came, or that look first. Without them all the
 * rest works. */
static int
looks_like_native(GameFunction fn) {
  static const uint8_t START[] = {0x55, 0x48, 0x89, 0xE5}, COUNT[] = {0x83, 0x7F, 0x10};
  uint8_t code[SIGNATURE_MAX];
  char text[2 * SIGNATURE_MAX + 1] = "";
  int counts = FUNCTIONS[fn].args == 0;
  if (engine_read(RT(FUNCTIONS[fn].at), code, sizeof(code)) != 0) {
    memset(code, 0, sizeof(code));
  }
  for (size_t at = 0; at < sizeof(code); at++) {
    text_add(text, sizeof(text), "%02x", code[at]);
    counts |= at + sizeof(COUNT) <= sizeof(code) && memcmp(code + at, COUNT, sizeof(COUNT)) == 0;
  }
  int good = (counts && memcmp(code, START, sizeof(START)) == 0) || memcmp(code, COUNT, sizeof(COUNT)) == 0;
  log_text("function %#x %s: %s", FUNCTIONS[fn].at, good ? "is usable" : "is not as expected", text);
  return good;
}

static void
check_icons(void) {
  int add = looks_like_native(FN_ICON_ADD), remove = looks_like_native(FN_ICON_REMOVE);
  int set = looks_like_native(FN_WAYPOINT), off = looks_like_native(FN_WAYPOINT_OFF);
  g_icons = add && remove;
  g_waypoints = set && off;
  int me = looks_like_native(FN_ME), move = looks_like_native(FN_MOVE);
  g_moves = me && move;
  int character = looks_like_native(FN_CHARACTER), in_world = looks_like_native(FN_IN_WORLD);
  int body = looks_like_native(FN_BODY), where = looks_like_native(FN_WHERE);
  g_partners = character && in_world && body && where;
  int play_as = looks_like_native(FN_PLAY_AS);
  g_switches = g_partners && play_as;
  g_switch_state = looks_like_native(FN_SWITCHING);
  static const GameFunction CARS[] = {FN_LAST_CAR, FN_EXISTS, FN_WRECKED, FN_MODEL, FN_GROUND};
  g_cars = move && where;
  for (size_t i = 0; i < sizeof(CARS) / sizeof(CARS[0]); i++) {
    g_cars &= looks_like_native(CARS[i]);
  }
  int load = looks_like_native(FN_LOAD), unload = looks_like_native(FN_UNLOAD);
  uint8_t code[24] = {0};
  char text[2 * sizeof(code) + 1] = "";
  g_new_cars = engine_read(RT(CAR_MAKE), code, sizeof(code)) == 0 && memcmp(code, "\x55\x48\x89\xE5", 4) == 0 && load && unload;
  for (size_t at = 0; at < sizeof(code); at++) {
    text_add(text, sizeof(text), "%02x", code[at]);
  }
  log_text("car function %#x: %s", CAR_MAKE, text);
}

/* What stub/door.c calls: see the Makefile. Their code was not read on this copy before, so it goes into the log. */
static void
check_doors(void) {
  static const uint32_t CALLED[] = {0x254BA0, 0x33BD5A0, 0x23C1F80, 0x23C20A0, 0x23C0920, 0x23C0530};
  g_doors = 1;
  for (size_t i = 0; i < sizeof(CALLED) / sizeof(CALLED[0]); i++) {
    uint8_t code[24] = {0};
    char text[2 * sizeof(code) + 1] = "";
    int got = engine_read(RT(CALLED[i]), code, sizeof(code)) == 0 && code[0] != 0;
    for (size_t at = 0; at < sizeof(code); at++) {
      text_add(text, sizeof(text), "%02x", code[at]);
    }
    log_text("door function %#x: %s", CALLED[i], text);
    g_doors &= got;
  }
}

static int
all_zero(const uint8_t *p, size_t n) {
  while (n--) {
    if (*p++) {
      return 0;
    }
  }
  return 1;
}

static int
write_checked(uint64_t at, const void *data, size_t len, const char *what) {
  uint8_t back[STUB_ROOM];
  if (len > sizeof(back) || target_write(at, data, len) != 0 || engine_read(at, back, len) != 0 ||
      memcmp(back, data, len) != 0) {
    set_error("the game's memory did not take %s", what);
    return -1;
  }
  return 0;
}

static int
store_checked(uint64_t at, uint64_t value, const char *what) {
  uint64_t back;
  if (target_store_qword(at, value) != 0 || engine_u64(at, &back) != 0 || back != value) {
    set_error("the game's memory did not take %s", what);
    return -1;
  }
  return 0;
}

static int
beating(unsigned ms) {
  uint32_t first, now;
  if (engine_u32(RT(MAILBOX_AT) + offsetof(struct mailbox, beat), &first) != 0) {
    return 0;
  }
  sleep_ms(ms);
  return engine_u32(RT(MAILBOX_AT) + offsetof(struct mailbox, beat), &now) == 0 && now != first;
}

/* VIModLoader, when it came in through the script slot ("datos"): which of its functions that is, is in the head of its
 * own block, as in its payload/head.h. It calls on to what is in turn_real, so ours can go in front of it. */
#define VIMOD_MAGIC 0x54534856u
#define VIMOD_TURN 424                      /* turn_stub (from the block's start, or an address), then turn_real */
#define VIMOD_PAGE 0x4000u
#define VIMOD_CODE_MAX 0x400000u

static int
is_vimod(uint64_t slot) {
  uint64_t turn[2];
  uint32_t magic;
  if (slot < 0x10000 || slot >> 47 || (slot >= g_base && slot < g_base + 0x10000000u)) {
    return 0;
  }
  for (uint64_t page = slot & ~(uint64_t)(VIMOD_PAGE - 1), back = 0; back < VIMOD_CODE_MAX && page > VIMOD_PAGE;
       page -= VIMOD_PAGE, back += VIMOD_PAGE) {
    if (engine_u32(page, &magic) != 0) {
      return 0;
    }
    if (magic == VIMOD_MAGIC) {
      return engine_read(page + VIMOD_TURN, turn, sizeof(turn)) == 0 && (turn[0] == slot - page || turn[0] == slot) &&
             turn[1] == RT(SCRIPT_STEP);
    }
  }
  return 0;
}

/* VIModLoader asks the game for memory with a small piece of code (its payload/borrow.h) and leaves it behind. The build
 * for beside Leonida has it where our mailbox goes. LEFT when that is all there is, and nothing leads to it any more;
 * BUSY while the game may still run it. With many mods that is 13 to 16 seconds after the game was opened, or later: the
 * save can be loaded by then. */
enum { NOT_VIMOD, LEFT, BUSY };
#define LEFT_ERRAND 0x80u
#define LEFT_CODE 0x100u
#define LEFT_END 0x18Cu
#define SLEEP_SLOT 0xA346718u
#define PAD_SLOT 0xA346878u

static int
errand_of_vimod(const uint8_t *place, size_t len) {
  static const uint8_t start[20] = {0x55, 0x48, 0x89, 0xe5, 0x50, 0x57, 0x56, 0x52, 0x51, 0x41,
                                    0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53, 0x53, 0x48, 0xbb};
  uint64_t state, errand, sleeps, pad;
  if (len < LEFT_END || !all_zero(place, LEFT_ERRAND) || !all_zero(place + LEFT_END, len - LEFT_END) ||
      memcmp(place + LEFT_CODE, start, sizeof(start)) != 0) {
    return NOT_VIMOD;
  }
  memcpy(&state, place + LEFT_ERRAND, sizeof(state));
  memcpy(&errand, place + LEFT_CODE + sizeof(start), sizeof(errand));
  if (state > 3 || errand != RT(MAILBOX_AT) + LEFT_ERRAND) {
    return NOT_VIMOD;
  }
  /* 1: asked for, 2: the game is at it. One that was asked for and never fetched is harmless once nothing leads to it. */
  return state != 2 && engine_u64(RT(SLEEP_SLOT), &sleeps) == 0 && engine_u64(RT(PAD_SLOT), &pad) == 0 &&
         sleeps != RT(MAILBOX_AT) + LEFT_CODE && pad != RT(MAILBOX_AT) + LEFT_CODE ? LEFT : BUSY;
}

int
stub_wait(int vimod_runs, uint64_t waited_ms) {
  uint8_t place[MAILBOX_ROOM];
  uint64_t slot;
  if (engine_read(RT(MAILBOX_AT), place, sizeof(place)) != 0 || engine_u64(RT(SCRIPT_SLOT), &slot) != 0 ||
      slot != RT(SCRIPT_STEP)) {
    return 0;
  }
  if (errand_of_vimod(place, sizeof(place)) != NOT_VIMOD) {
    return waited_ms < BEGUN_WAIT_MS;
  }
  return vimod_runs && all_zero(place, sizeof(place)) && waited_ms < BEGIN_WAIT_MS;
}

int
stub_install(void) {
  uint8_t code[STUB_ROOM], want[STUB_ROOM] = {0};
  uint8_t place[MAILBOX_ROOM];
  struct mailbox mb;
  uint64_t slot;
  if (g_stub_len > sizeof(want) || check_functions() != 0 || engine_read(RT(STUB_AT), code, sizeof(code)) != 0 ||
      engine_read(RT(MAILBOX_AT), place, sizeof(place)) != 0 || engine_u64(RT(SCRIPT_SLOT), &slot) != 0) {
    return -1;
  }
  memcpy(&mb, place, sizeof(mb));
  int vimod = slot != RT(SCRIPT_STEP) && slot != RT(STUB_AT) && is_vimod(slot);
  int left = errand_of_vimod(place, sizeof(place)) == LEFT;
  check_icons();
  check_doors();
  memcpy(want, g_stub, g_stub_len);
  g_beat_at = 0;
  if (memcmp(code, want, sizeof(code)) == 0 && mb.magic == MAILBOX_MAGIC) {
    if (slot == RT(STUB_AT) || beating(LEAVE_MS)) {
      log_text("the hook is in the game already");
      return 0;
    }
  } else if (!all_zero(code, sizeof(code)) || (!left && !all_zero((const uint8_t *)&mb, sizeof(mb)))) {
    set_error("another mod, or an older GTA Replay, uses the same place in the game. Restart GTA VI");
    return -1;
  }
  if (slot != RT(SCRIPT_STEP) && !vimod) {
    set_error("another mod already runs scripts in the game (script slot %#llx). Start GTA VI without it",
              (unsigned long long)slot);
    return -1;
  }
  memset(&mb, 0, sizeof(mb));
  mb.magic = MAILBOX_MAGIC;
  mb.original = slot;
  if (write_checked(RT(MAILBOX_AT), &mb, sizeof(mb), "the mailbox") != 0 ||
      write_checked(RT(STUB_AT), want, sizeof(want), "the hook's code") != 0 ||
      store_checked(RT(SCRIPT_SLOT), RT(STUB_AT), "the hook") != 0) {
    return -1;
  }
  log_text(vimod ? "the hook is in, in front of VIModLoader's" : "the hook is in");
  return 0;
}

int
stub_remove(void) {
  static const uint8_t zero[STUB_ROOM];
  struct mailbox mb;
  uint64_t slot;
  if (engine_read(RT(MAILBOX_AT), &mb, sizeof(mb)) != 0 || engine_u64(RT(SCRIPT_SLOT), &slot) != 0) {
    return -1;
  }
  if (mb.magic != MAILBOX_MAGIC) {
    return 0;
  }
  if (slot != RT(STUB_AT)) {
    return 1;
  }
  if (store_checked(RT(SCRIPT_SLOT), mb.original, "the game's own function back") != 0) {
    return -1;
  }
  sleep_ms(LEAVE_MS);
  return write_checked(RT(STUB_AT), zero, sizeof(zero), "the hook's removal") != 0 ||
         write_checked(RT(MAILBOX_AT), zero, sizeof(struct mailbox), "the mailbox's removal") != 0 ? -1 : 0;
}

int
stub_alive(void) {
  uint32_t now;
  if (engine_u32(RT(MAILBOX_AT) + offsetof(struct mailbox, beat), &now) != 0) {
    return 0;
  }
  if (now != g_beat) {
    g_beat = now;
    g_beat_at = clock_ms();
  }
  return g_beat_at && clock_ms() - g_beat_at < 300;
}

static int
read_state(uint32_t *state) {
  return engine_u32(RT(MAILBOX_AT) + offsetof(struct mailbox, state), state);
}

/* 0 once no request is waiting or running, 1 when one still is after CALL_WAIT_MS, -1. */
static int
wait_free(void) {
  uint64_t end = clock_ms() + CALL_WAIT_MS;
  for (;;) {
    uint32_t state;
    if (read_state(&state) != 0) {
      return -1;
    }
    if (state == CALL_IDLE || state == CALL_DONE) {
      return 0;
    }
    if (clock_ms() >= end) {
      return 1;
    }
    sleep_ms(CALL_POLL_MS);
  }
}

int
game_call(GameFunction fn, const uint64_t *args, uint64_t *result) {
  struct mailbox mb;
  int busy = wait_free();
  if (busy) {
    return busy;
  }
  if (engine_read(RT(MAILBOX_AT), &mb, sizeof(mb)) != 0) {
    return -1;
  }
  if (mb.magic != MAILBOX_MAGIC) {
    set_error("the hook is gone from the game");
    return -1;
  }
  memset(&mb.context, 0, sizeof(mb.context));
  memset(mb.args, 0, sizeof(mb.args));
  memset(mb.slots, 0, sizeof(mb.slots));
  memset(mb.result, 0, sizeof(mb.result));
  memset(mb.cell, 0, sizeof(mb.cell));
  int wide = FUNCTIONS[fn].args > (int)(sizeof(mb.slots) / sizeof(mb.slots[0]));
  memcpy(FUNCTIONS[fn].plain ? mb.args : wide ? mb.wide : mb.slots, args, 8 * (size_t)FUNCTIONS[fn].args);
  if (fn == FN_ICON_REMOVE) {
    mb.cell[0] = args[0];
    mb.slots[0] = RT(MAILBOX_AT) + offsetof(struct mailbox, cell);
  }
  mb.context.slots = RT(MAILBOX_AT) + (wide ? offsetof(struct mailbox, wide) : offsetof(struct mailbox, slots));
  mb.context.result = RT(MAILBOX_AT) + offsetof(struct mailbox, result);
  mb.context.count = FUNCTIONS[fn].args;
  mb.function = RT(FUNCTIONS[fn].at);
  /* The request first; the state in one store, last. The beat and the original are the game's side: left alone. */
  uint64_t go = CALL_WAITING | (uint64_t)FUNCTIONS[fn].plain << 32;
  if ((wide && target_write(RT(MAILBOX_AT) + offsetof(struct mailbox, wide), mb.wide, sizeof(mb.wide)) != 0) ||
      target_write(RT(MAILBOX_AT) + offsetof(struct mailbox, args), mb.args,
                   offsetof(struct mailbox, door) - offsetof(struct mailbox, args)) != 0 ||
      target_store_qword(RT(MAILBOX_AT) + offsetof(struct mailbox, function), mb.function) != 0 ||
      target_store_qword(RT(MAILBOX_AT) + offsetof(struct mailbox, state), go) != 0) {
    set_error("the game's memory did not take the request");
    return -1;
  }
  busy = wait_free();
  if (busy == 0 && result) {
    return engine_u64(RT(MAILBOX_AT) + offsetof(struct mailbox, result), result);
  }
  return busy;
}

int
game_add_icon(const float at[3], uint32_t *handle) {
  uint64_t args[3] = {ICON_STYLE, 0, 0}, made = 0;
  if (!g_icons) {
    set_error("marks on the map are not possible here");
    return -1;
  }
  memcpy(&args[1], at, 8);
  memcpy(&args[2], at + 2, 4);
  int asked = game_call(FN_ICON_ADD, args, &made);
  *handle = asked == 0 && (uint32_t)made != UINT32_MAX ? (uint32_t)made : 0;
  return asked;
}

int
game_remove_icon(uint32_t handle) {
  uint64_t args[1] = {handle};
  return g_icons ? game_call(FN_ICON_REMOVE, args, NULL) : -1;
}

int
game_set_waypoint(const float at[3]) {
  uint64_t args[4] = {0, 0, 0, 0};          /* each number in a place of its own, unlike other positions; then flags */
  for (int i = 0; i < 3; i++) {
    memcpy(&args[i], &at[i], 4);
  }
  if (!g_waypoints) {
    set_error("waypoints are not possible here");
    return -1;
  }
  return game_call(FN_WAYPOINT, args, NULL);
}

int
game_waypoint_off(void) {
  uint64_t none = 0;
  return g_waypoints ? game_call(FN_WAYPOINT_OFF, &none, NULL) : -1;
}

/* What a native answers with when it is more than one number. */
static int
ask_long(GameFunction fn, const uint64_t *args, void *out, size_t len) {
  int asked = game_call(fn, args, NULL);
  return asked ? asked : engine_read(RT(MAILBOX_AT) + offsetof(struct mailbox, result), out, len);
}

int
game_move_body(const uint64_t body[2], const float at[3]) {
  uint64_t args[8] = {body[0], body[1]};    /* who, in two; x and y in one; z; three switches; a number, -1 for none */
  const float no = -1.0f;
  memcpy(&args[2], at, 8);
  memcpy(&args[3], at + 2, 4);
  args[4] = args[5] = 1;
  memcpy(&args[7], &no, 4);
  return game_call(FN_MOVE, args, NULL);
}

int
game_move_player(const float at[3]) {
  uint64_t none = 0, me[2] = {0, 0};
  if (!g_moves) {
    set_error("moving you is not possible in this copy of the game");
    return -1;
  }
  int asked = ask_long(FN_ME, &none, me, sizeof(me));
  if (asked) {
    return asked;
  }
  if (!me[0] && !me[1]) {
    set_error("the game did not say who you are");
    return -1;
  }
  return game_move_body(me, at);
}

int
game_partner(uint64_t body[2], float at[3], int *found) {
  uint64_t args[3] = {0, 0, 0}, name = 0, who[2] = {0, 0}, there = 0;
  *found = 0;
  if (!g_moves || !g_partners) {
    set_error("moving your partner is not possible in this copy of the game");
    return -1;
  }
  int asked = game_call(FN_WHO, args, &name);
  if (asked) {
    return asked;
  }
  if ((uint32_t)name != NAME_JASON && (uint32_t)name != NAME_LUCIA) {
    set_error("you are neither Jason nor Lucia now");
    return -1;
  }
  args[0] = (uint32_t)name == NAME_JASON ? NAME_LUCIA : NAME_JASON;
  if ((asked = ask_long(FN_CHARACTER, args, who, sizeof(who))) != 0) {
    return asked;
  }
  if (!who[0] && !who[1]) {
    return 0;
  }
  if ((asked = game_call(FN_IN_WORLD, who, &there)) != 0 || !(there & 1)) {
    return asked;
  }
  if ((asked = ask_long(FN_BODY, who, body, 16)) != 0 || (!body[0] && !body[1])) {
    return asked;
  }
  args[0] = body[0];
  args[1] = body[1];
  args[2] = 1;
  if ((asked = ask_long(FN_WHERE, args, at, 12)) != 0) {
    return asked;
  }
  *found = 1;
  return 0;
}

int
game_play_as(const uint64_t body[2], int *took) {
  uint64_t args[6] = {0, body[0], body[1], 0, 0, 0}, yes = 0;
  *took = 0;
  if (!g_switches) {
    set_error("switching between Jason and Lucia is not possible in this copy of the game");
    return -1;
  }
  int asked = game_call(FN_PLAY_AS, args, &yes);
  *took = asked == 0 && (yes & 1);
  return asked;
}

int
game_switching(void) {
  uint64_t none = 0, yes = 0;
  return g_switch_state && game_call(FN_SWITCHING, &none, &yes) == 0 && (yes & 1);
}

void
game_log_switch(void) {
  static int logged;
  if (logged) {
    return;
  }
  logged = 1;
  for (uint32_t at = SWITCH_CODE; at < SWITCH_CODE_END; at += 32) {
    uint8_t code[32];
    char text[2 * sizeof(code) + 1] = "";
    if (engine_read(RT(at), code, sizeof(code)) != 0) {
      return;
    }
    for (size_t i = 0; i < sizeof(code); i++) {
      text_add(text, sizeof(text), "%02x", code[i]);
    }
    log_text("switch code %#x: %s", at, text);
  }
}

int
game_last_car(Car *car) {
  uint64_t args[3] = {0, 0, 1}, is = 0;
  memset(car, 0, sizeof(*car));
  if (!g_cars) {
    set_error("finding your car is not possible in this copy of the game");
    return -1;
  }
  int asked = ask_long(FN_LAST_CAR, args, car->body, sizeof(car->body));
  if (asked || (!car->body[0] && !car->body[1])) {
    return asked;
  }
  if ((asked = game_call(FN_EXISTS, car->body, &is)) != 0 || !(is & 1)) {
    return asked;
  }
  memcpy(args, car->body, sizeof(car->body));
  if ((asked = game_call(FN_MODEL, car->body, &car->model)) != 0 || (asked = game_call(FN_WRECKED, car->body, &is)) != 0 ||
      (asked = ask_long(FN_WHERE, args, car->at, sizeof(car->at))) != 0) {
    return asked;
  }
  car->wrecked = is & 1;
  car->found = 1;
  return 0;
}

int
game_car_to_ground(const uint64_t body[2]) {
  uint64_t args[5] = {body[0], body[1], 1, 0, 0};
  return game_call(FN_GROUND, args, NULL);
}

int
game_car_model(uint64_t model, int load) {
  uint64_t args[2] = {model, 0};
  if (!g_new_cars) {
    set_error("making a new car is not possible in this copy of the game");
    return -1;
  }
  return game_call(load ? FN_LOAD : FN_UNLOAD, args, NULL);
}

/* Runs our own code in the stub: with the request in the mailbox. */
static int
game_own(GameFunction fn, void *request, size_t len) {
  uint64_t at = RT(MAILBOX_AT) + offsetof(struct mailbox, door);
  int busy = wait_free();
  if (busy) {
    return busy;
  }
  if (target_write(at, request, len) != 0) {
    set_error("the game's memory did not take the request");
    return -1;
  }
  busy = game_call(fn, &at, NULL);
  return busy ? busy : engine_read(at, request, len);
}

int
game_car_make(struct car_request *request) {
  request->number = -1;
  request->status = 0;
  return game_own(FN_CAR, request, sizeof(*request));
}

int
game_door(struct door_request *request) {
  if (!g_doors) {
    set_error("doors can't be unlocked in this copy of the game");
    return -1;
  }
  request->result = DOOR_NOTHING;
  return game_own(FN_DOOR, request, sizeof(*request));
}
