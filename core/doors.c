#include "doors.h"

#include <math.h>
#include <string.h>

#include "addresses.h"
#include "door_link.h"
#include "engine.h"
#include "platform.h"
#include "stub_link.h"
#include "text.h"

#define DOOR_TABLE 0xAFAED98u               /* like the story's tables: {u64 id, ptr door} */
#define OBJECT_POOL 0xDC08000u              /* -> {ptr, u32 stride, u32 count, .., 0x20 ptr states, 0x28 u32 mask} */
#define GROUP 16
#define GROUP_BYTES 0x110
#define MAX_GROUPS 0x1000u
#define NO_OBJECT 0x1FFFFu
#define OBJECT_MODEL 0x20
#define MODEL_MIN 0x30
#define MODEL_MAX 0x40
#define REACH_M 40.0f
#define AWAY_M 80.0f
#define BIG_M 3.0f                          /* wider than this: a gate or hangar door */
#define MAX_NEAR 32
#define MAX_KEPT 64
#define TICK_MS 2000
#define HAND_M 6.0f                         /* by the button, doors this near are swung open too */
#define STEP_M 2.0f
#define BESIDE_M 0.6f                       /* the partner lands this far to the side of the player */
#define WITH_M 6.0f                         /* a partner this near comes along on a step */
#define LEVEL_M 2.0f                        /* and is on the same floor */
#define PARTNER_AHEAD_M 1.0f
#define PARTNER_M 60.0f                     /* farther away they are not in this scene */
#define ROOM_M 2.5f                         /* a locked door this near when a mission starts is the room's own */
#define WATCH_MS 12000
#define DOOR_FAR 0xE8                       /* how far open is about here: for the log */

typedef struct {
  uint64_t id, partner;
  uint32_t state;
  float distance;
  int big;
} Door;

static struct door_request g_kept[MAX_KEPT];
static float g_kept_at[MAX_KEPT][3];
static int g_n_kept;
static uint64_t g_next;
static struct { uint64_t id, door; } g_seen[MAX_NEAR];   /* of the last look around */
static uint64_t g_watched[MAX_NEAR], g_watch_end, g_watch_next;
static int g_n_watched;

static int
pointer(uint64_t p) {
  return p >= USER_MIN && p < USER_MAX && (p & 7) == 0;
}

/* Where the door's object is, and how wide. 1, or 0 when it has none now. */
static int
door_object(uint32_t handle, float at[3], int *big) {
  uint64_t pool, model;
  uint32_t now, index = handle & NO_OBJECT;
  struct {
    uint64_t first;
    uint32_t stride, count;
    uint64_t unused[2], states;
    uint32_t mask, unused2;
  } head;
  int16_t square[2];
  float low[2], high[2];
  _Static_assert(offsetof(__typeof__(head), states) == 0x20 && offsetof(__typeof__(head), mask) == 0x28, "pool");
  if (index == NO_OBJECT || engine_u64(RT(OBJECT_POOL), &pool) != 0 || !pointer(pool) ||
      engine_read(pool, &head, sizeof(head)) != 0 || index >= head.count || !pointer(head.first) || !pointer(head.states) ||
      engine_u32(head.states + 4ull * index, &now) != 0 || (~now & head.mask) ||
      (now & 0x7FE0000u) != (handle & 0xFFFE0000u)) {
    return 0;
  }
  uint64_t object = head.first + (uint64_t)head.stride * index;
  if (engine_read(object + ENTITY_POSITION, at, 12) != 0 || engine_read(object + ENTITY_SQUARE, square, sizeof(square)) != 0) {
    return 0;
  }
  at[0] += (float)square[0] * SQUARE_M;
  at[1] += (float)square[1] * SQUARE_M;
  *big = 0;
  if (engine_u64(object + OBJECT_MODEL, &model) == 0 && pointer(model) && engine_read(model + MODEL_MIN, low, 8) == 0 &&
      engine_read(model + MODEL_MAX, high, 8) == 0) {
    *big = high[0] - low[0] > BIG_M || high[1] - low[1] > BIG_M;
  }
  return 1;
}

static float
apart(const float a[3], const float b[3]) {
  float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
  return sqrtf(x * x + y * y + z * z);
}

/* The doors within reach of a place: how many, or -1. */
static int
doors_near(const float me[3], Door out[MAX_NEAR]) {
  uint32_t groups;
  uint64_t first;
  uint8_t raw[GROUP_BYTES];
  int n = 0;
  memset(g_seen, 0, sizeof(g_seen));
  if (engine_u32(RT(DOOR_TABLE), &groups) != 0 || engine_u64(RT(DOOR_TABLE) + 8, &first) != 0) {
    return -1;
  }
  if (!groups || groups > MAX_GROUPS || (groups & (groups - 1)) || !pointer(first)) {
    set_error("the game's list of doors is not where it was expected");
    return -1;
  }
  for (uint32_t g = 0; g < groups; g++) {
    if (engine_read(first + (uint64_t)g * GROUP_BYTES, raw, sizeof(raw)) != 0) {
      return -1;
    }
    for (int i = 0; i < GROUP && n < MAX_NEAR; i++) {
      uint64_t id, door, own, partner;
      uint32_t object, state;
      float at[3];
      int big;
      memcpy(&id, raw + GROUP + 16 * i, 8);
      memcpy(&door, raw + GROUP + 16 * i + 8, 8);
      if (raw[i] >= 0x80 || !pointer(door)) {
        continue;
      }
      if (raw[i] != (id & 0x7F)) {
        set_error("the game's list of doors does not look as expected");
        return -1;
      }
      if (engine_u32(door + DOOR_OBJECT, &object) != 0 || !door_object(object, at, &big) || apart(at, me) > REACH_M ||
          engine_u64(door + DOOR_ID, &own) != 0 || own != id || engine_u64(door + DOOR_PARTNER, &partner) != 0 ||
          engine_u32(door + DOOR_STATE, &state) != 0) {
        continue;
      }
      g_seen[n].id = id;
      g_seen[n].door = door;
      out[n++] = (Door){id, partner, state, apart(at, me), big};
    }
  }
  return n;
}

/* One line for a door, and only when something about it is new: this runs every few seconds. */
static void
note(const struct door_request *r) {
  static const char *const RESULTS[] = {"?", "unlocked", "not locked", "locked by the map or a script", "still locked", "gone"};
  static struct { uint64_t id, sum; } seen[64];
  static unsigned next;
  uint64_t sum = r->result * 31 + r->state_after;
  char text[400] = "";
  for (int i = 0; i < DOOR_LAYERS; i++) {
    sum = sum * 1000003 + r->layers[i];
    if (r->layers[i]) {
      text_add(text, sizeof(text), " %d:%llx", i, (unsigned long long)r->layers[i]);
    }
  }
  for (int i = 0; i < 64; i++) {
    if (seen[i].id == r->id) {
      if (seen[i].sum != sum) {
        seen[i].sum = sum;
        goto say;
      }
      return;
    }
  }
  seen[next].id = r->id;
  seen[next].sum = sum;
  next = (next + 1) % 64;
say:
  log_text("  door %016llx: %s, state %x to %x, causes %llx, layers%s", (unsigned long long)r->id, RESULTS[r->result % 6],
           r->state, r->state_after, (unsigned long long)r->causes, text[0] ? text : " none");
}

static int
unlock_one(uint64_t id, int force, int open, const float me[3], DoorCount *count) {
  struct door_request r = {.id = id, .what = force ? DOOR_FORCE : DOOR_UNLOCK, .open = (uint32_t)open};
  int asked = game_door(&r);
  if (asked) {
    return asked;
  }
  note(&r);
  int held = r.result == DOOR_HELD || r.result == DOOR_STUCK;
  count->held += held;
  if (r.result != DOOR_DONE && r.result != DOOR_STUCK) {
    return 0;                               /* nothing was changed */
  }
  count->unlocked += r.result == DOOR_DONE;
  for (int i = 0; i < g_n_kept; i++) {
    if (g_kept[i].id == id) {
      return 0;                             /* it was locked again since: what it had first counts */
    }
  }
  if (g_n_kept < MAX_KEPT) {
    r.what = DOOR_RELOCK;
    memcpy(g_kept_at[g_n_kept], me, sizeof(g_kept_at[0]));
    g_kept[g_n_kept++] = r;
  }
  return 0;
}

void
doors_begin(void) {
  g_n_kept = g_n_watched = 0;
  g_next = 0;
}

int
doors_unlock_near(DoorsHow how, DoorCount *count) {
  int force = how == DOORS_FORCE;
  float me[3];
  Door found[MAX_NEAR];
  memset(count, 0, sizeof(*count));
  if (engine_player(me) != 0) {
    return -1;
  }
  int n = doors_near(me, found);
  if (n < 0) {
    return -1;
  }
  count->near = n;
  if (force) {
    g_n_watched = 0;
    g_watch_next = 0;
    g_watch_end = clock_ms() + WATCH_MS;
    log_text("  you are at %.1f %.1f %.1f", (double)me[0], (double)me[1], (double)me[2]);
  }
  for (int i = 0; i < n; i++) {
    int at_hand = force && found[i].distance < HAND_M, open = found[i].big || at_hand || (how == DOORS_ROOM && found[i].distance < ROOM_M);
    if (!(found[i].state & DOOR_LOCKED) && !at_hand) {
      continue;
    }
    if (force) {
      if (at_hand) {
        g_watched[g_n_watched++] = found[i].id;
      }
      log_text("  %016llx is %.0f m away%s", (unsigned long long)found[i].id, (double)found[i].distance,
               found[i].big ? ", a big one" : "");
    }
    int bad = unlock_one(found[i].id, force, open, me, count);
    /* the other half, should it be out of reach; it says itself when it is open already */
    if (!bad && found[i].partner) {
      bad = unlock_one(found[i].partner, force, open, me, count);
    }
    if (bad) {
      return bad;
    }
  }
  return 0;
}

static const char *
went(int asked) {
  return asked == 0 ? "asked" : asked > 0 ? "paused" : last_error();
}

static const char *g_step_text = "";

const char *
doors_step_text(void) {
  return g_step_text;
}

int
doors_step(void) {
  uint64_t body[2] = {0, 0};
  float me[3], to[3], at[3] = {0, 0, 0}, beside[3];
  int found = 0;
  if (engine_ahead(STEP_M, me, to) != 0) {
    return -1;
  }
  /* First, while both are where they were: is the partner near? Without an answer the player goes alone. */
  int asked = game_partner(body, at, &found);
  if (asked > 0) {
    return asked;
  }
  int along = asked == 0 && found && apart(at, me) < WITH_M && fabsf(at[2] - me[2]) < LEVEL_M;
  log_text("partner for a step: %s, %.1f m away", asked ? last_error() : found ? "in the world" : "not in the world",
           found ? (double)apart(at, me) : 0.0);
  asked = game_move_player(to);
  log_text("a step from %.1f %.1f %.1f to %.1f %.1f: %s", (double)me[0], (double)me[1], (double)me[2], (double)to[0],
           (double)to[1], went(asked));
  if (asked) {
    return asked;
  }
  g_step_text = "Moved you 2 m ahead.";
  if (along) {
    beside[0] = to[0] + (to[1] - me[1]) / STEP_M * BESIDE_M;      /* on the right */
    beside[1] = to[1] - (to[0] - me[0]) / STEP_M * BESIDE_M;
    beside[2] = to[2];
    asked = game_move_body(body, beside);
    log_text("  your partner to %.1f %.1f: %s", (double)beside[0], (double)beside[1], went(asked));
    g_step_text = asked ? "Moved you 2 m ahead, but not your partner. Press Bring my partner to me."
                        : "Moved you and your partner 2 m ahead.";
  }
  return 0;
}

int
doors_bring_partner(void) {
  uint64_t body[2] = {0, 0};
  float me[3], to[3], at[3] = {0, 0, 0};
  int found;
  if (engine_ahead(PARTNER_AHEAD_M, me, to) != 0) {
    return -1;
  }
  int asked = game_partner(body, at, &found);
  if (asked) {
    log_text("partner: %s", went(asked));
    return asked;
  }
  float far = apart(at, me);
  log_text("partner: %s, at %.1f %.1f %.1f, you at %.1f %.1f %.1f", found ? "in the world" : "not in the world",
           (double)at[0], (double)at[1], (double)at[2], (double)me[0], (double)me[1], (double)me[2]);
  if (!found || !(far < PARTNER_M)) {       /* also one the game has put away somewhere */
    set_error("Your partner is not near you");
    return -1;
  }
  asked = game_move_body(body, to);
  log_text("  to %.1f %.1f: %s", (double)to[0], (double)to[1], went(asked));
  return asked;
}

/* Where a door seen just now is, if it is still there. */
static int
door_of(uint64_t id, uint64_t *door) {
  uint64_t own;
  for (int i = 0; i < MAX_NEAR; i++) {
    if (g_seen[i].id == id && g_seen[i].door) {
      *door = g_seen[i].door;
      return engine_u64(*door + DOOR_ID, &own) == 0 && own == id ? 0 : -1;
    }
  }
  return -1;
}

/* What became of the doors the button opened: for the log. */
static void
watch(void) {
  static uint8_t last[MAX_NEAR][12];
  if (!g_n_watched || clock_ms() < g_watch_next) {
    return;
  }
  int first = g_watch_next == 0;
  g_watch_next = clock_ms() + TICK_MS;
  for (int i = 0; i < g_n_watched; i++) {
    uint64_t door;
    uint8_t now[12];
    if (door_of(g_watched[i], &door) != 0 || engine_read(door + DOOR_STATE, now, 4) != 0 ||
        engine_read(door + DOOR_FAR, now + 4, 8) != 0) {
      continue;
    }
    if (first || memcmp(now, last[i], sizeof(now)) != 0) {
      uint32_t state;
      uint64_t far;
      memcpy(&state, now, 4);
      memcpy(&far, now + 4, 8);
      memcpy(last[i], now, sizeof(now));
      log_text("  door %016llx now: state %x, open %016llx", (unsigned long long)g_watched[i], state, (unsigned long long)far);
    }
  }
  if (clock_ms() >= g_watch_end) {
    g_n_watched = 0;
  }
}

void
doors_tick(void) {
  float me[3];
  watch();
  if (!g_n_kept || clock_ms() < g_next) {
    return;
  }
  g_next = clock_ms() + TICK_MS;
  if (engine_player(me) != 0) {
    return;
  }
  for (int i = g_n_kept - 1; i >= 0; i--) {
    if (apart(me, g_kept_at[i]) < AWAY_M) {
      continue;                             /* never lock someone in */
    }
    if (game_door(&g_kept[i]) != 0) {
      return;
    }
    log_text("  door %016llx %s", (unsigned long long)g_kept[i].id,
             g_kept[i].result == DOOR_GONE ? "is out of the world" : "is as it was");
    g_n_kept--;
    memmove(&g_kept[i], &g_kept[i + 1], (size_t)(g_n_kept - i) * sizeof(g_kept[0]));
    memmove(&g_kept_at[i], &g_kept_at[i + 1], (size_t)(g_n_kept - i) * sizeof(g_kept_at[0]));
  }
}
