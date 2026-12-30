#include "events.h"

#include <math.h>
#include <string.h>

#include "doors.h"
#include "engine.h"
#include "platform.h"
#include "session.h"
#include "stub_link.h"
#include "text.h"

#define DEF_CLASS 0x1C
#define DEF_PLACE 0x30
#define WORLD_EVENT 0x042879F4u             /* the class of the definitions that are random events */
#define CLOSE_M 150.0f                      /* nearer than that it would be on already, or not come now */
#define SHOWN_MAX 64

static float g_shown[SHOWN_MAX][2];
static int g_shown_count;
static char g_text[200];

typedef struct {
  float me[3], at[3], far;
  int found, all, bad;
} Search;

static float
between(const float a[2], const float b[2]) {
  float x = a[0] - b[0], y = a[1] - b[1];
  return sqrtf(x * x + y * y);
}

static int
look(void *to, uint64_t content_hash, const uint8_t *raw) {
  Search *search = to;
  uint32_t class;
  float at[3];
  memcpy(&class, raw + DEF_CLASS, sizeof(class));
  memcpy(at, raw + DEF_PLACE, sizeof(at));
  if (class != WORLD_EVENT || (at[0] == 0.0f && at[1] == 0.0f)) {
    return 0;
  }
  search->all++;
  float far = between(at, search->me);
  if (!(far >= CLOSE_M) || (search->found && far >= search->far)) {
    return 0;
  }
  for (int i = 0; i < g_shown_count && i < SHOWN_MAX; i++) {
    if (between(at, g_shown[i]) < CLOSE_M) {
      return 0;
    }
  }
  int enabled = engine_enabled(content_hash);
  if (enabled < 0) {
    search->bad = 1;
    return 1;
  }
  if (enabled) {
    memcpy(search->at, at, sizeof(at));
    search->far = far;
    search->found = 1;
  }
  return 0;
}

void
events_begin(void) {
  g_shown_count = 0;
}

const char *
events_text(void) {
  return g_text;
}

int
events_waypoint(void) {
  Search search = {0};
  if (session_phase() != PHASE_IDLE) {
    set_error("A replay is on. Finish or cancel it first.");
    return -1;
  }
  if (engine_player(search.me) != 0 || engine_definitions(look, &search) != 0 || search.bad) {
    return -1;
  }
  if (!search.found && g_shown_count) {     /* all of them were shown: from the start */
    events_begin();
    if (engine_definitions(look, &search) != 0 || search.bad) {
      return -1;
    }
  }
  log_text("random events: %d places, %s", search.all, search.found ? "one found" : "none is allowed now");
  if (!search.found) {
    set_error("The game allows no random event at any place right now. Try again later.");
    return -1;
  }
  int asked = game_set_waypoint(search.at);
  log_text("  the waypoint is set to %.1f %.1f %.1f: %d", (double)search.at[0], (double)search.at[1], (double)search.at[2], asked);
  if (asked) {
    return asked;
  }
  memcpy(g_shown[g_shown_count++ % SHOWN_MAX], search.at, sizeof(g_shown[0]));
  text_set(g_text, sizeof(g_text), "Waypoint set, %.1f km away. A random event can happen there, but the game decides if it does. Ask again "
           "for another place.", (double)(search.far / 1000.0f));
  return 0;
}
