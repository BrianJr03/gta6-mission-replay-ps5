#include "session.h"

#include <math.h>
#include <string.h>

#include "addresses.h"
#include "car.h"
#include "conditions.h"
#include "contacts.h"
#include "doors.h"
#include "engine.h"
#include "platform.h"
#include "stub_link.h"
#include "text.h"

/* A story record's flags */
#define BIT_ON 0                            /* the story may offer it */
#define BIT_HELD 2                          /* the story script holds it while it is played */
#define BIT_DONE 7
#define BIT_HIDDEN 10
#define BIT_STARTED 13

#define MAX_STEPS 12
#define TRIES 4
#define SETTLE_MS 500                       /* before a step counts as not taken */
#define CHECK_MS 250
#define FINISHED_MS 1500                    /* after a passed mission, before the story is put back */
#define FAILED_MS 25000                     /* after a failed one: the game's own retry comes first */
#define WATCH_MS 10000
#define MARKER_MS 45000                     /* without a marker for so long, a replay has not worked */
#define JOURNAL_MAGIC 0x314A524Du
#define SCAN_MS 1000
#define SETTLE_MARKER_MS 4000               /* the game takes a moment to put its marker on the map */
#define NOTE_MS 10000                       /* a line in the log about a mission that is waited for */
#define NEAR_M 40.0f
#define DOORS_M 60.0f
#define DOORS_MS 3000
#define DOORS_PLAYING_MS 60000
#define SAME_PLACE_M 20.0f
#define MISSIONS_MAX 152
#define BESIDE_M 10.0f                      /* the other one is brought from further away before a switch */
#define BESIDE_AHEAD_M 1.0f
#define LOADED_MS 15000                     /* after a load, a mission the save was made in shows by then */
#define LOADED_CHECK_MS 1000
#define SWITCH_MS 15000                     /* for the game to go on as the other one */
#define SWITCHED_MS 1500                    /* and to settle after that */

typedef enum { STEP_CONTENT, STEP_NODE, STEP_CONTACT, STEP_CLEAR } StepKind;
typedef struct {
  uint32_t kind, key, bit;
} Step;

/* On disk from before the first change until the story is put back. */
typedef struct {
  uint32_t magic, key, before;              /* before: the mission's flags */
  int32_t n_steps;
  Step steps[MAX_STEPS];
  int32_t done_records;                     /* in the whole story, without this mission */
  uint8_t done[MISSIONS_MAX];
  uint32_t icon, unused;                    /* our mark on the map */
} Journal;

static Journal g_j;
static const MissionInfo *g_info;
static Phase g_phase;
static char g_text[256] = "Pick a mission.";
static char g_result[256];                  /* what to say once it is over */
static int g_at, g_tries, g_stuck, g_again, g_area;
static uint64_t g_wait;                     /* game time in this phase, without pauses */
static uint64_t g_quiet;                    /* game time since the mission was last seen running */
static uint64_t g_tick, g_next, g_noted;
static float g_place[3];                    /* where the mission starts, as far as it is known now */
static int g_icon_tried;
static uint64_t g_doors_next;               /* in time of this phase */
static float g_waypoint[3];                 /* the one we set, 0 0 without one */
static uint64_t g_loaded_until, g_loaded_next; /* looking for a mission that came with the save */
static uint64_t g_replay_base;               /* the run of the game that the replay was started in */
static int g_auto = -1;                     /* the player's choice, -1: not read yet */
static uint64_t g_switched;                 /* when, in time of this phase, the right one was first seen */

static const MissionInfo *
find_mission(uint32_t key) {
  for (int i = 0; i < g_mission_count; i++) {
    if (g_missions[i].key == key) {
      return &g_missions[i];
    }
  }
  return NULL;
}

/* 1 and *flags, 0 without a record, -1. */
static int
flags_of(uint32_t key, uint32_t *flags) {
  Record record;
  int found = engine_record(key, &record);
  *flags = found == 1 ? record.flags : 0;
  return found;
}

/* 1 while the mission is being played, 0, -1. */
static int
is_running(const MissionInfo *info) {
  uint32_t status = 0;
  int found = info->id_hash ? engine_status(info->id_hash, &status) : 0;
  return found == 1 ? (int32_t)status > 0 : found;
}

static void
enter(Phase phase, const char *text) {
  g_phase = phase;
  g_wait = g_quiet = 0;
  g_tries = 0;
  g_next = 0;
  g_doors_next = 0;
  text_set(g_text, sizeof(g_text), "%s", text);
  log_text("phase %d: %s", (int)phase, text);
}

int
session_auto_switch(void) {
  if (g_auto < 0) {
    g_auto = auto_switch_load() != 0;
  }
  return g_auto;
}

int
session_set_auto_switch(int on) {
  g_auto = on != 0;
  if (auto_switch_save(g_auto) != 0) {
    set_error("The choice could not be saved. It counts until Mission Replay is started again.");
    return -1;
  }
  return 0;
}

Phase
session_phase(void) {
  return g_phase;
}

const MissionInfo *
session_mission(void) {
  return g_phase == PHASE_IDLE ? NULL : g_info;
}

const char *
session_text(void) {
  return g_text;
}

int
session_offered(const MissionInfo *info) {
  uint32_t flags;
  if (!info->in_engine || !info->id_hash) {
    return 0;
  }
  int found = flags_of(info->key, &flags);
  return found == 1 ? (int)(flags >> BIT_DONE & 1) : found;
}

int
session_needs_area(const MissionInfo *info) {
  Blocker found[MAX_BLOCKERS];
  int n = conditions_blockers(info->id_hash, 0, found, MAX_BLOCKERS);
  for (int i = 0; i < n; i++) {
    if (strcmp(found[i].kind, "area") == 0) {
      return 1;
    }
  }
  return 0;
}

/* --- steps: each can be looked at, made and taken back --- */

static int
step_made(const Step *s) {
  uint32_t flags;
  uint8_t busy, cooldown;
  int found;
  switch (s->kind) {
  case STEP_CONTENT:
    return engine_enabled(g_info->id_hash);
  case STEP_CONTACT:
    found = engine_contact_state(s->key, &busy, &cooldown);
    return found == 1 ? !busy : found;
  default:
    found = flags_of(s->key, &flags);
    if (found != 1) {
      return found;
    }
    return (int)(flags >> s->bit & 1) == (s->kind == STEP_NODE);
  }
}

static int
call(GameFunction fn, uint64_t a, uint64_t b) {
  uint64_t args[3] = {a, b, 0};
  return game_call(fn, args, NULL);
}

/* 0 asked for, 1 the game stands still, -1. */
static int
step_do(const Step *s, int on) {
  uint64_t args[3];
  log_text("  %s step %u %08x bit %u", on ? "make" : "undo", s->kind, s->key, s->bit);
  switch (s->kind) {
  case STEP_CONTENT:
    memcpy(args, g_info->content_id, 16);
    args[2] = on;
    return game_call(FN_CONTENT, args, NULL);
  case STEP_NODE:
    return call(FN_NODE, s->key, on);
  case STEP_CONTACT:
    return contact_set_unavailable(s->key, !on);
  default:
    return call(on ? FN_UNMARK : FN_MARK, s->key, s->bit);
  }
}

/* One look and at most one try. 1 it is as wanted, 0 not yet, -1 given up. */
static int
step_run(const Step *s, int on) {
  int made = step_made(s);
  if (made >= 0 && made == on) {
    g_tries = 0;
    return 1;
  }
  if (g_tries >= TRIES) {
    g_tries = 0;
    return -1;
  }
  int asked = step_do(s, on);
  g_tries += asked <= 0;                    /* a pause is not the game's refusal */
  if (asked < 0) {
    log_text("  %s", last_error());
  }
  g_next = clock_ms() + (step_made(s) == on ? 0 : SETTLE_MS);
  return 0;
}

static int
step_add(StepKind kind, uint32_t key, uint32_t bit) {
  Step s = {kind, key, bit};
  int made = step_made(&s);
  if (made < 0) {
    return -1;
  }
  if (!made) {
    if (g_j.n_steps >= MAX_STEPS) {
      set_error("this mission needs more changes than this build can keep track of");
      return -1;
    }
    g_j.steps[g_j.n_steps++] = s;
  }
  return 0;
}

/* A mission the game has offered is marked as started, and together with "done" that makes the story script hold it.
 * So that mark goes before the done one is back. */
static void
clear_started(void) {
  uint32_t flags;
  if (flags_of(g_info->key, &flags) == 1 && (flags >> BIT_STARTED & 1) && !(g_j.before >> BIT_STARTED & 1)) {
    call(FN_UNMARK, g_info->key, BIT_STARTED);
  }
}

/* A replay that was cut short can leave the story script holding the mission. */
static void
release(void) {
  uint32_t flags;
  if (flags_of(g_info->key, &flags) == 1 && (flags >> BIT_HELD & 1) && !(g_j.before >> BIT_HELD & 1) &&
      is_running(g_info) == 0) {
    log_text("  the story script still holds the mission: let go");
    call(FN_RELEASE, g_info->key, 0);
  }
}

/* --- the journal --- */

static int
look_at_story(int32_t *records, uint8_t done[MISSIONS_MAX]) {
  int count;
  memset(done, 0, MISSIONS_MAX);
  for (int i = 0; i < g_mission_count && i < MISSIONS_MAX; i++) {
    uint32_t flags;
    if (flags_of(g_missions[i].key, &flags) < 0) {
      return -1;
    }
    done[i] = flags >> BIT_DONE & 1;
  }
  if (engine_done_records(BIT_DONE, g_info->key, &count) != 0) {
    return -1;
  }
  *records = count;
  return 0;
}

/* Is this the story the journal is about, or a later state of it? An older or another save has less done. */
static int
same_story(void) {
  int32_t records;
  uint8_t done[MISSIONS_MAX];
  if (look_at_story(&records, done) != 0) {
    return -1;
  }
  if (records < g_j.done_records) {
    return 0;
  }
  for (int i = 0; i < g_mission_count && i < MISSIONS_MAX; i++) {
    if (g_j.done[i] && !done[i] && g_missions[i].key != g_j.key) {
      return 0;
    }
  }
  return 1;
}

static void
forget(void) {
  if (journal_save(NULL, 0) != 0) {
    log_text("the journal could not be removed");
  }
}

/* --- phases --- */

/* Where it starts by the game's own data, else by the list. */
static void
find_place(void) {
  if (engine_content_place(g_info->id_hash, g_place) != 1) {
    memcpy(g_place, g_info->position, sizeof(g_place));
  }
}

static int
near(const float a[3], const float b[3], float m) {
  return fabsf(a[0] - b[0]) < m && fabsf(a[1] - b[1]) < m;
}

/* To where the mission starts: once, and again when the game's marker turns out to be somewhere else. */
static void
set_waypoint(void) {
  if ((g_place[0] == 0.0f && g_place[1] == 0.0f) || near(g_waypoint, g_place, SAME_PLACE_M)) {
    return;
  }
  memcpy(g_waypoint, g_place, sizeof(g_waypoint));
  int asked = game_set_waypoint(g_waypoint);
  log_text("  the waypoint is set to %.1f %.1f %.1f: %d", (double)g_place[0], (double)g_place[1], (double)g_place[2], asked);
}

/* Only when it is still ours: the player can have set another one since. */
static void
remove_waypoint(void) {
  float at[3];
  if ((g_waypoint[0] != 0.0f || g_waypoint[1] != 0.0f) && engine_waypoint(at) == 1 && near(at, g_waypoint, 5.0f)) {
    log_text("  the waypoint is taken off: %d", game_waypoint_off());
  }
  memset(g_waypoint, 0, sizeof(g_waypoint));
}

/* Our mark goes only when it is really ours: after a restart of the game the number can be another one's. */
static void
remove_icon(void) {
  float at[3];
  if (!g_j.icon) {
    return;
  }
  if (engine_blip(g_j.icon, at) == 1 && near(at, g_place, 1.0f)) {
    int asked = game_remove_icon(g_j.icon);
    log_text("  our mark %#x is taken off the map: %d", g_j.icon, asked);
  }
  g_j.icon = 0;
}

static void
add_icon(void) {
  if (g_icon_tried || (g_place[0] == 0.0f && g_place[1] == 0.0f)) {
    return;
  }
  g_icon_tried = 1;
  int asked = game_add_icon(g_place, &g_j.icon);
  log_text("  our mark on the map at %.1f %.1f %.1f: %d, number %#x", (double)g_place[0], (double)g_place[1],
           (double)g_place[2], asked, g_j.icon);
  if (g_j.icon && journal_save(&g_j, sizeof(g_j)) != 0) {
    log_text("  the journal could not be written again");
  }
}

static void
restore(const char *result) {
  remove_waypoint();
  remove_icon();
  text_set(g_result, sizeof(g_result), "%s", result);
  g_at = g_j.n_steps - 1;
  g_stuck = 0;
  enter(PHASE_RESTORING, "Putting your story progress back.");
}

static void
end(void) {
  forget();
  if (g_stuck) {
    text_add(g_result, sizeof(g_result), " %d of the changes could not be put back: load the save you made before the replay.",
             g_stuck);
  }
  enter(PHASE_IDLE, g_result);
  notify("Mission Replay: %s", g_result);
}

void
session_begin(void) {
  doors_begin();
  g_phase = PHASE_IDLE;
  g_again = 0;
  g_tick = 0;
  g_loaded_until = clock_ms() + LOADED_MS;
  g_loaded_next = 0;
  if (journal_load(&g_j, sizeof(g_j)) != 0) {
    return;
  }
  g_info = g_j.magic == JOURNAL_MAGIC && g_j.n_steps >= 0 && g_j.n_steps <= MAX_STEPS ? find_mission(g_j.key) : NULL;
  if (!g_info) {
    forget();
    return;
  }
  int same = same_story();
  if (same < 0) {
    log_text("journal: %s", last_error());
    return;
  }
  if (!same) {
    log_text("journal: %s was replayed in another save, nothing of it is in this one", g_info->title);
    forget();
    return;
  }
  log_text("journal: %s was not put back", g_info->title);
  g_area = session_needs_area(g_info);
  find_place();
  g_icon_tried = 0;
  if (is_running(g_info) == 1) {
    char text[sizeof(g_text)];
    g_loaded_until = 0;
    text_set(text, sizeof(text), "%s is still running in this save, from a replay. Finish or quit it, or load your manual save.",
             g_info->title);
    enter(PHASE_PLAYING, text);
    if (g_replay_base != g_base) {          /* not when the game only goes back to a checkpoint */
      notify("Mission Replay: %s", text);
    }
  } else {
    restore("An earlier replay was put back.");
  }
}

/* A save can be made in the middle of a mission, also of another menu's replay. The game says that it is still played then,
 * and nothing can be replayed. That looks like a fault of this program, so the player is told. */
static void
look_at_loaded(void) {
  uint64_t now = clock_ms();
  char text[sizeof(g_text)];
  if (now < g_loaded_next) {
    return;
  }
  g_loaded_next = now + LOADED_CHECK_MS;
  for (int i = 0; i < g_mission_count; i++) {
    if (is_running(&g_missions[i]) == 1) {
      g_loaded_until = 0;
      text_set(text, sizeof(text), "%s is still running in this save. If you didn't just start it, load your manual save.",
               g_missions[i].title);
      text_set(g_text, sizeof(g_text), "%s", text);
      notify("Mission Replay: %s", text);
      return;
    }
  }
  if (now >= g_loaded_until) {
    g_loaded_until = 0;
  }
}

static int
who_is_played(uint32_t *id) {
  uint64_t args[3] = {0, 0, 0}, name = 0;
  int asked = game_call(FN_WHO, args, &name);
  if (asked) {
    if (asked > 0) {
      set_error("The game is paused. Go back into the game, then try again.");
    }
    return -1;
  }
  log_text("  played now: %08x", (uint32_t)name);
  *id = (uint32_t)name == NAME_JASON ? JASON : (uint32_t)name == NAME_LUCIA ? LUCIA : 0;
  return 0;
}

/* Everything that can say no, before anything is changed; leaves the steps in the journal. *other: it was looked at as if
 * the other one of the two were played, who has to be first. */
static int
prepare(int *other) {
  Blocker found[MAX_BLOCKERS];
  uint32_t player, flags;
  *other = 0;
  for (int i = 0; i < g_mission_count; i++) {
    int running = is_running(&g_missions[i]);
    if (running < 0) {
      return -1;
    }
    if (running) {
      log_text("  %s is being played", g_missions[i].title);
      set_error("Finish or quit the mission you are in first (%s). Not in it? Then load your manual save.", g_missions[i].title);
      return -1;
    }
  }
  int offered = session_offered(g_info);
  if (offered <= 0) {
    if (offered == 0) {
      set_error("You have not finished this mission in this story.");
    }
    return -1;
  }
  if (who_is_played(&player) != 0) {
    return -1;
  }
  if (g_info->character[0] && player && strcmp(character_name(player), g_info->character) != 0) {
    if (!session_auto_switch()) {
      set_error("This mission is played as %s. Switch to %s, then try again.", g_info->character, g_info->character);
      return -1;
    }
    *other = 1;
    player = player == JASON ? LUCIA : JASON;
  }
  int n = conditions_blockers(g_info->id_hash, player, found, MAX_BLOCKERS);
  if (n < 0 || flags_of(g_info->key, &flags) != 1) {
    return -1;
  }
  if (flags >> BIT_HELD & 1) {
    set_error("The story is holding this mission back right now.");
    return -1;
  }
  memset(&g_j, 0, sizeof(g_j));
  g_j.magic = JOURNAL_MAGIC;
  g_j.key = g_info->key;
  g_j.before = flags;
  g_area = 0;
  int bad = step_add(STEP_CONTENT, 0, 0) || step_add(STEP_NODE, g_info->key, BIT_ON) ||
            (g_info->location_node && step_add(STEP_NODE, g_info->location_node, BIT_ON));
  for (int i = 0; i < n && !bad; i++) {
    log_text("  condition %s: %s", found[i].kind, found[i].text);
    if ((strcmp(found[i].kind, "character") == 0 && player) || strcmp(found[i].kind, "time") == 0) {
      set_error("Not right now: %s.", found[i].text);
      return -1;
    }
    g_area |= strcmp(found[i].kind, "area") == 0;
    bad = strcmp(found[i].kind, "contact") == 0 && step_add(STEP_CONTACT, found[i].key, 0);
  }
  /* The done mark last: the game looks at the mission again then, and everything else has to be in place. */
  bad = bad || step_add(STEP_CLEAR, g_info->key, BIT_HIDDEN) || step_add(STEP_CLEAR, g_info->key, BIT_DONE);
  return bad || look_at_story(&g_j.done_records, g_j.done) != 0 ? -1 : 0;
}

/* Everything has been looked at: from here on the story is changed. */
static int
open_mission(void) {
  if (journal_save(&g_j, sizeof(g_j)) != 0) {
    set_error("The file that keeps track of the changes could not be written, so nothing was changed.");
    return -1;
  }
  g_replay_base = g_base;
  g_at = g_again = g_icon_tried = 0;
  memset(g_waypoint, 0, sizeof(g_waypoint));
  g_noted = 0;
  find_place();
  enter(PHASE_OPENING, "Opening the mission.");
  return 0;
}

/* Asks the game to go on as the other one, brought here first when they are far: around them the world is not there. */
static int
switch_over(void) {
  uint64_t body[2] = {0, 0};
  float at[3] = {0, 0, 0}, me[3], beside[3];
  char text[120];
  int found, took = 0;
  int asked = game_partner(body, at, &found);
  if (asked == 0 && !found) {
    game_log_switch();
    set_error("%s is not around right now, so I can't switch for you. Switch to %s in the game, then try again.",
              g_info->character, g_info->character);
    return -1;
  }
  if (asked == 0 && engine_player(me) != 0) {
    return -1;
  }
  if (asked == 0) {
    float x = at[0] - me[0], y = at[1] - me[1], z = at[2] - me[2], far = sqrtf(x * x + y * y + z * z);
    log_text("  %s is %.0f m away, at %.1f %.1f %.1f", g_info->character, (double)far, (double)at[0], (double)at[1], (double)at[2]);
    if (!(far < BESIDE_M)) {
      if (engine_ahead(BESIDE_AHEAD_M, me, beside) != 0) {
        return -1;
      }
      asked = game_move_body(body, beside);
    }
  }
  if (asked == 0) {
    asked = game_play_as(body, &took);
    log_text("  switch to %s: %d, %s", g_info->character, asked, took ? "taken" : "not taken");
  }
  if (asked > 0) {
    set_error("The game is paused. Go back into the game, then try again.");
    return -1;
  }
  if (asked == 0 && !took) {
    set_error("The game does not switch to %s right now. Try again in a moment, on foot and away from trouble.", g_info->character);
    return -1;
  }
  if (asked) {
    return -1;
  }
  text_set(text, sizeof(text), "Switching to %s, then the mission opens.", g_info->character);
  g_switched = 0;
  enter(PHASE_SWITCHING, text);
  return 0;
}

/* The menu has had its answer already, so this goes on the screen as well. */
static void
not_started(void) {
  char text[sizeof(g_text)];
  text_set(text, sizeof(text), "%s", last_error());
  log_text("not started: %s", text);
  enter(PHASE_IDLE, text);
  notify("Mission Replay: %s", text);
}

static void
tick_switching(void) {
  uint32_t player = 0;
  int other;
  g_next = clock_ms() + CHECK_MS;
  if (who_is_played(&player) != 0) {
    player = 0;
  }
  const char *name = player ? character_name(player) : NULL;
  int right = name && strcmp(name, g_info->character) == 0;
  /* The game's word on its own switches was not seen on a console yet: it can't hold this up for good. */
  if (!right || (g_wait <= SWITCH_MS && game_switching())) {
    g_switched = 0;
    if (g_wait > SWITCH_MS) {
      set_error("The switch to %s did not work, and nothing was changed. Switch in the game, then try again.", g_info->character);
      not_started();
    }
    return;
  }
  if (!g_switched) {
    g_switched = g_wait ? g_wait : 1;
  }
  if (g_wait - g_switched < SWITCHED_MS) {
    return;
  }
  if (prepare(&other) != 0 || open_mission() != 0) {
    not_started();
  }
}

int
session_start(uint32_t key) {
  int other;
  if (g_phase != PHASE_IDLE) {
    set_error("A replay is on already. Finish or cancel it first.");
    return -1;
  }
  if (!stub_alive()) {
    set_error("The game is paused. Go back into the game, then try again.");
    return -1;
  }
  g_info = find_mission(key);
  if (!g_info) {
    set_error("That mission is not in the list.");
    return -1;
  }
  log_text("replay %08x %s", key, g_info->title);
  if (prepare(&other) != 0 || (other ? switch_over() : open_mission()) != 0) {
    log_text("not started: %s", last_error());
    return -1;
  }
  return 0;
}

int
session_cancel(void) {
  if (g_phase == PHASE_PLAYING) {
    set_error("Quit the mission in the game first. The story is put back by itself then.");
    return -1;
  }
  if (g_phase == PHASE_SWITCHING) {
    enter(PHASE_IDLE, "Replay canceled. Nothing in your story was changed.");
  }
  if (g_phase == PHASE_OPENING || g_phase == PHASE_WAITING || g_phase == PHASE_READY) {
    restore("Replay canceled. Your story progress is back as it was.");
  }
  return 0;
}

/* " It is 850 m north-east of you.", or nothing when it is close. How far it is, or -1 when that is not known. */
static float
add_direction(char *text, size_t cap) {
  static const char *const WAYS[] = {"east", "north-east", "north", "north-west", "west", "south-west", "south", "south-east"};
  float at[3];
  if (engine_player(at) != 0) {
    return -1.0f;
  }
  float x = g_place[0] - at[0], y = g_place[1] - at[1], far = sqrtf(x * x + y * y);
  if (!(fabsf(at[0]) < 20000.0f && fabsf(at[1]) < 20000.0f)) {
    return -1.0f;
  }
  int way = (int)lroundf(atan2f(y, x) / 0.7853982f) & 7;
  if (far >= 1000.0f) {
    text_add(text, cap, " It is %.1f km %s of you.", (double)(far / 1000.0f), WAYS[way]);
  } else if (far >= NEAR_M) {
    text_add(text, cap, " It is %.0f m %s of you.", (double)far, WAYS[way]);
  }
  return far;
}

/* A place that the story has closed since is still closed for a replay. Again and again, as doors come in with the world. */
static void
unlock_doors(DoorsHow how) {
  DoorCount count;
  if (g_wait < g_doors_next) {
    return;
  }
  g_doors_next = g_wait + DOORS_MS;
  if (doors_unlock_near(how, &count) < 0) {
    log_text("  doors: %s", last_error());
  } else if (count.unlocked) {
    log_text("  doors near you: %d, unlocked %d, still locked %d", count.near, count.unlocked, count.held);
  }
}

/* What the game makes of the mission, for the log. */
static void
note(int marker) {
  float at[3] = {0, 0, 0};
  uint32_t flags = 0, status = 0;
  Location own = {0, 0, 0}, other = {0, 0, 0};
  if (g_noted && clock_ms() - g_noted < NOTE_MS) {
    return;
  }
  g_noted = clock_ms();
  flags_of(g_info->key, &flags);
  int known = engine_status(g_info->id_hash, &status);
  engine_location(g_info->key, &own);
  if (g_info->location_node) {
    engine_location(g_info->location_node, &other);
  }
  engine_player(at);
  log_text("  flags %x, status %d (%d), own marker %d, own icon %#x of %08x, icon of %08x: %#x of %08x, player %.1f %.1f %.1f",
           flags, known, (int)status, marker, own.handle, own.key, g_info->location_node, other.handle, other.key,
           (double)at[0], (double)at[1], (double)at[2]);
}

static void
tick_opening(void) {
  if (g_at < g_j.n_steps) {
    int went = step_run(&g_j.steps[g_at], 1);
    if (went < 0) {
      restore("The game did not take the changes, so everything was put back.");
    }
    g_at += went > 0;
    return;
  }
  enter(PHASE_WAITING, "Waiting for the game to offer the mission.");
}

static void
tick_offered(void) {
  uint32_t flags, status;
  float at[3];
  char text[sizeof(g_text)];
  g_next = clock_ms() + CHECK_MS;
  int running = is_running(g_info);
  if (running == 1) {
    remove_waypoint();
    remove_icon();
    enter(PHASE_PLAYING, "Being played. Your story progress is put back when it is over.");
    return;
  }
  if (flags_of(g_info->key, &flags) == 1 && (flags >> BIT_DONE & 1)) {
    restore("The replay is over. Your story progress is back as it was.");
    return;
  }
  int there = engine_marker(g_info->key, at);
  note(there);
  if (there == 1) {
    if (g_phase == PHASE_WAITING) {
      remove_icon();
      enter(PHASE_READY, "");
      notify("Mission Replay: %s is open. Go to its marker on the map.", g_info->title);
      log_text("  its marker is at %.1f %.1f %.1f", (double)at[0], (double)at[1], (double)at[2]);
    }
    memcpy(g_place, at, sizeof(g_place));
    set_waypoint();
  } else if (g_phase == PHASE_WAITING && g_wait > SETTLE_MARKER_MS && !g_icon_tried) {
    add_icon();
    set_waypoint();
    notify(g_j.icon ? "Mission Replay: %s has no marker yet. Go to the new mark on the map, where it starts."
                    : "Mission Replay: %s has no marker yet. The page says where it starts.", g_info->title);
  }
  if (g_phase == PHASE_READY) {
    text_set(text, sizeof(text), "Go to the mission's marker on the map to start it.");
    float far = add_direction(text, sizeof(text));
    if (far >= 0.0f && far < DOORS_M) {
      unlock_doors(DOORS_STORY);
    }
  } else {
    int admitted = engine_status(g_info->id_hash, &status);
    if (admitted == 0 && !g_area && !g_info->location_node && g_wait > MARKER_MS) {
      restore("The game does not offer this mission right now, so everything was put back. Try again later or as the other "
              "character.");
      return;
    }
    text_set(text, sizeof(text), g_j.icon ? "It has no marker of its own yet. Go to our mark on the map: the game may offer it only there."
                                          : "It has no marker yet. Go to where it starts: the game may offer it only there.");
    float far = add_direction(text, sizeof(text));
    if (far >= 0.0f && far < DOORS_M) {
      unlock_doors(DOORS_STORY);
    }
    if (far >= 0.0f && far < NEAR_M) {
      text_add(text, sizeof(text), " You are there. If nothing starts within a minute, cancel.");
    }
  }
  g_next = clock_ms() + SCAN_MS;
  memcpy(g_text, text, sizeof(g_text));
}

static void
tick_playing(uint64_t passed) {
  uint32_t flags;
  int running = is_running(g_info);
  /* The mission can start inside. Later the locks can be the mission's own: then only by the button on the page. */
  if (g_wait < DOORS_PLAYING_MS) {
    unlock_doors(DOORS_ROOM);
  }
  if (running != 0) {
    g_quiet = running == 1 ? 0 : g_quiet;
    return;
  }
  g_quiet += passed;
  int done = flags_of(g_info->key, &flags) == 1 && (flags >> BIT_DONE & 1);
  if (done && g_quiet > FINISHED_MS) {
    restore("Mission passed. Your story progress is back as it was.");
  } else if (!done && g_quiet > FAILED_MS) {
    restore("The mission ended without being passed. Your story progress is back as it was.");
  }
}

static void
tick_restoring(void) {
  if (is_running(g_info) == 1) {            /* it was started in the last moment */
    enter(PHASE_PLAYING, "Being played. Your story progress is put back when it is over.");
    return;
  }
  if (g_at < 0) {
    release();
    clear_started();
    enter(PHASE_WATCHING, "Your story progress is back. Checking that it stays.");
    return;
  }
  const Step *s = &g_j.steps[g_at];
  if (s->kind == STEP_CLEAR && s->bit == BIT_DONE) {
    clear_started();
  }
  int went = step_run(s, 0);
  if (went) {
    g_stuck += went < 0;                    /* one that is stuck must not keep the others */
    g_at--;
  }
}

static void
tick_watching(void) {
  g_next = clock_ms() + CHECK_MS;
  release();
  if (!g_again && !g_stuck) {
    for (int i = 0; i < g_j.n_steps; i++) {
      if (step_made(&g_j.steps[i]) == 1) {
        g_again = 1;                        /* once */
        log_text("the game brought a change back");
        g_at = g_j.n_steps - 1;
        enter(PHASE_RESTORING, "Putting your story progress back.");
        return;
      }
    }
  }
  if (g_wait > WATCH_MS) {
    end();
  }
}

void
session_tick(void) {
  uint64_t now = clock_ms();
  uint64_t passed = g_tick && now - g_tick < 1000 ? now - g_tick : 0;
  g_tick = now;
  if (!stub_alive()) {
    return;
  }
  doors_tick();
  car_tick();
  if (g_phase == PHASE_IDLE) {
    if (g_loaded_until) {
      look_at_loaded();
    }
    return;
  }
  g_loaded_until = 0;
  g_wait += passed;
  if (g_phase == PHASE_PLAYING) {
    tick_playing(passed);
    return;
  }
  if (now < g_next) {
    return;
  }
  switch (g_phase) {
  case PHASE_OPENING: tick_opening(); break;
  case PHASE_WAITING:
  case PHASE_READY: tick_offered(); break;
  case PHASE_RESTORING: tick_restoring(); break;
  case PHASE_WATCHING: tick_watching(); break;
  case PHASE_SWITCHING: tick_switching(); break;
  default: break;
  }
}
