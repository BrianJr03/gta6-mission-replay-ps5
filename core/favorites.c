#include "favorites.h"

#include <string.h>

#include "missions.h"
#include "platform.h"
#include "text.h"

#define FAVORITES_MAX 256

static uint32_t g_keys[FAVORITES_MAX];
static int g_count = -1;                    /* -1: not read yet, or it could not be */

static int
ready(void) {
  if (g_count < 0) {
    g_count = favorites_load(g_keys, FAVORITES_MAX);
  }
  return g_count >= 0;
}

static int
place_of(uint32_t key) {
  for (int i = 0; i < g_count; i++) {
    if (g_keys[i] == key) {
      return i;
    }
  }
  return -1;
}

int
favorites_has(uint32_t key) {
  return ready() && place_of(key) >= 0;
}

int
favorites_set(uint32_t key, int on) {
  uint32_t before[FAVORITES_MAX];
  int known = 0;
  if (!ready()) {                           /* a save now would lose the ones that are there */
    set_error("Your favorites could not be read, so nothing was changed.");
    return -1;
  }
  for (int i = 0; i < g_mission_count; i++) {
    known |= g_missions[i].key == key;
  }
  int at = place_of(key), count = g_count;
  if (on && !known) {
    set_error("That mission is not in the list.");
    return -1;
  }
  if ((at >= 0) == (on != 0)) {
    return 0;
  }
  if (on && count >= FAVORITES_MAX) {
    set_error("There is no room for more favorites.");
    return -1;
  }
  memcpy(before, g_keys, sizeof(before));
  if (on) {
    g_keys[g_count++] = key;
  } else {
    memmove(&g_keys[at], &g_keys[at + 1], (size_t)(count - at - 1) * sizeof(g_keys[0]));
    g_count--;
  }
  if (favorites_save(g_keys, g_count) != 0) {
    memcpy(g_keys, before, sizeof(before));
    g_count = count;
    set_error("The favorite could not be saved.");
    return -1;
  }
  return 0;
}
