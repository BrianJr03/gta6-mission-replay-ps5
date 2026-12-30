#include "menu_link.h"

#include <stddef.h>
#include <string.h>

#include "actions.h"
#include "addresses.h"
#include "engine.h"
#include "favorites.h"
#include "missions.h"
#include "platform.h"
#include "session.h"
#include "text.h"

#define FIND_MS 1000
#define LIST_MS 5000                        /* going through all missions takes many reads */
#define AT(field) (g_menu + offsetof(struct menu_link, field))

_Static_assert(sizeof(struct menu_mission) == 56 && offsetof(struct menu_link, answered) == 0x18 &&
               offsetof(struct menu_link, state) == 0x40 && offsetof(struct menu_link, missions) % 8 == 0, "the menu has the same");
_Static_assert((int)LISTED_REPLAY == MENU_CAN_REPLAY && (int)LISTED_UNFINISHED == MENU_NOT_FINISHED && (int)LISTED_CLOSED == MENU_NO_DATA, "the same numbers");

static uint64_t g_menu;                     /* the struct in the game, 0 while there is none */
static uint64_t g_find_at, g_list_at;
static uint32_t g_beat, g_list, g_answered;
static struct menu_link g_told;             /* what the menu has from us */

void
menu_link_forget(void) {
  g_menu = 0;
  g_find_at = 0;
}

static int
put(uint64_t at, const void *data, size_t len) {
  if (target_write(at, data, len) != 0) {
    log_text("the menu in the game can't be reached any more");
    menu_link_forget();
    g_find_at = clock_ms() + FIND_MS;
    return -1;
  }
  return 0;
}

static void
find(void) {
  uint64_t at, magic;
  uint32_t asked;
  if (clock_ms() < g_find_at) {
    return;
  }
  g_find_at = clock_ms() + FIND_MS;
  if (engine_u64(RT(MENU_LINK_AT), &at) != 0 || at < USER_MIN || at >= USER_MAX || (at & 7) ||
      engine_u64(at, &magic) != 0 || magic != MENU_LINK_MAGIC || target_check(at) != 0 ||
      engine_u32(at + offsetof(struct menu_link, asked), &asked) != 0) {
    return;
  }
  g_menu = at;
  log_text("the menu is in the game, at %#llx", (unsigned long long)at);
  /* A request from before we were here is not done now: the player may be somewhere else. */
  memset(&g_told, 0, sizeof(g_told));
  g_list = (uint32_t)clock_ms();              /* not the numbers of an earlier run */
  g_list_at = 0;
  g_answered = asked;
  uint64_t none = asked;
  uint32_t list = 0;
  if (put(AT(list), &list, sizeof(list)) == 0) {
    put(AT(answered), &none, sizeof(none));
  }
}

static int
tell_text(size_t field, char *told, size_t cap, const char *text) {
  char now[MENU_TEXT] = "";
  text_set(now, cap, "%s", text);
  if (memcmp(now, told, cap) == 0) {
    return 0;
  }
  memcpy(told, now, cap);
  return put(g_menu + field, now, cap);
}

static int
tell_state(int world, const char *text) {
  const MissionInfo *mission = world ? session_mission() : NULL;
  uint32_t choices[2] = {session_auto_switch() != 0, session_unfinished() != 0};
  uint32_t numbers[3] = {++g_beat, world != 0, world ? (uint32_t)session_phase() : PHASE_IDLE};
  if (tell_text(offsetof(struct menu_link, state), g_told.state, sizeof(g_told.state), world ? session_text() : text) != 0 ||
      tell_text(offsetof(struct menu_link, mission), g_told.mission, sizeof(g_told.mission), mission ? mission->title : "") != 0 ||
      put(AT(auto_switch), choices, sizeof(choices)) != 0) {
    return -1;
  }
  return put(AT(beat), numbers, sizeof(numbers));
}

static void
tell_missions(void) {
  static struct menu_mission now[MENU_MISSIONS];
  static Listed list[MENU_MISSIONS];
  uint32_t count = 0, none = 0;
  if (clock_ms() < g_list_at) {
    return;
  }
  g_list_at = clock_ms() + LIST_MS;
  memset(now, 0, sizeof(now));
  count = (uint32_t)session_list(list, MENU_MISSIONS);
  for (uint32_t i = 0; i < count; i++) {
    const MissionInfo *m = list[i].info;
    now[i].key = m->key;
    now[i].who = m->character[0] == 'J' ? MENU_WHO_JASON : m->character[0] == 'L' ? MENU_WHO_LUCIA : MENU_WHO_EITHER;
    now[i].chapter = (uint8_t)m->chapter;
    now[i].state = (uint8_t)list[i].state;
    now[i].marks = (uint8_t)((list[i].state == LISTED_REPLAY && session_needs_area(m) != 0 ? MENU_MARK_AREA : 0) |
                             (favorites_has(m->key) ? MENU_MARK_FAVORITE : 0));
    text_set(now[i].title, sizeof(now[i].title), "%s", m->title);
  }
  if (g_told.list && count == g_told.count && memcmp(now, g_told.missions, sizeof(now)) == 0) {
    return;
  }
  uint32_t done[2] = {g_list + 1 ? g_list + 1 : 1, count};
  if (put(AT(list), &none, sizeof(none)) != 0 || put(AT(missions), now, count * sizeof(now[0])) != 0 ||
      put(AT(count), &done[1], sizeof(done[1])) != 0 || put(AT(list), &done[0], sizeof(done[0])) != 0) {
    return;
  }
  g_list = g_told.list = done[0];
  g_told.count = count;
  memcpy(g_told.missions, now, sizeof(now));
}

static void
serve(int world, const char *text) {
  uint32_t asked, request[2];
  const char *said = text;
  if (engine_u32(AT(asked), &asked) != 0) {
    menu_link_forget();
    return;
  }
  if (asked == g_answered || engine_read(AT(what), request, sizeof(request)) != 0) {
    return;
  }
  log_text("the menu asks: %u %08x", request[0], request[1]);
  g_answered = asked;
  uint64_t answer = asked | (uint64_t)(world && action_do(request[0], request[1], &said) == 0) << 32;
  log_text("  %s", said);
  if (tell_text(offsetof(struct menu_link, answer), g_told.answer, sizeof(g_told.answer), said) == 0 &&
      tell_state(world, text) == 0) {
    put(AT(answered), &answer, sizeof(answer));
  }
  g_list_at = 0;
}

void
menu_link_tick(int world, const char *text) {
  if (!g_menu) {
    find();
  }
  if (g_menu) {
    serve(world, text);
  }
  if (g_menu && tell_state(world, text) == 0 && world) {
    tell_missions();
  }
}
