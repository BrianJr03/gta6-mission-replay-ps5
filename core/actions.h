/* What the player can ask for, on the page and in the game's menu. Only while the world is there. */
#ifndef ACTIONS_H
#define ACTIONS_H
#include <stdint.h>

#include "menu_link.h"

/* what: MENU_REPLAY (with a mission's key) and so on. 0, or -1; *said is one line for the player either way. */
int action_do(uint32_t what, uint32_t key, const char **said);
#endif
