/* Where this program and the menu in the game (the replay-menu payload) meet. Both are built with this file: the menu
 * has the struct, and puts its address in the game at MENU_LINK_AT, right after our mailbox. The program finds it
 * there, whichever of the two was started first. Either works without the other. */
#ifndef MENU_LINK_H
#define MENU_LINK_H
#include <stdint.h>

#define MENU_LINK_AT 0xE6E2CB8u             /* an offset in the eboot, zero until the menu is there */
#define MENU_LINK_MAGIC 0x344B4E4C554E454Dull /* "MENULNK4": another number when the struct changes */
#define MENU_MISSIONS 224
#define MENU_TITLE 48
#define MENU_TEXT 256

enum { MENU_REPLAY = 1, MENU_CANCEL, MENU_DOORS, MENU_STEP, MENU_PARTNER, MENU_CAR,
       MENU_AUTO_SWITCH, MENU_UNFINISHED,   /* key 1 for on, 0 for off */
       MENU_EVENT,
       MENU_FAVORITE, MENU_NO_FAVORITE };   /* key: the mission */
enum { MENU_MARK_AREA = 1, MENU_MARK_FAVORITE = 2 };   /* area: the game offers it only to someone already there */
enum { MENU_CAN_REPLAY, MENU_NOT_FINISHED, MENU_NO_DATA };
enum { MENU_WHO_EITHER, MENU_WHO_JASON, MENU_WHO_LUCIA };

struct menu_mission {
  uint32_t key;
  uint8_t who, marks;                       /* marks: MENU_MARK_... together */
  uint8_t chapter, state;                   /* state: MENU_CAN_REPLAY and so on; chapter: 1 to 5, 6: strangers and side jobs, 0: in none */
  char title[MENU_TITLE];
};

struct menu_link {
  /* The menu's side. asked is written last, and only once the request before has its answer. */
  uint64_t magic;
  uint32_t what, key;
  uint32_t asked, unused;                   /* counts the requests */
  /* The program's side. answered and ok in one store, last. Texts always end within their room. */
  uint32_t answered, ok;
  uint32_t beat;                            /* goes on while the program runs */
  uint32_t world, phase;                    /* world: missions can be replayed; phase: as in session.h */
  uint32_t list, count;                     /* list: another number for every new list, 0 while it is being written */
  uint32_t auto_switch;                     /* a replay switches to Jason or Lucia by itself */
  uint32_t unfinished, unused2;             /* the list has those that are not finished, too */
  char state[MENU_TEXT];                    /* what goes on, for the player */
  char answer[MENU_TEXT];
  char mission[MENU_TITLE];                 /* the one that is replayed, or "" */
  struct menu_mission missions[MENU_MISSIONS];
};

#ifndef __cplusplus
/* Call it in every round of the program. world: the hook is in; text: what to say when it is not. */
void menu_link_tick(int world, const char *text);
/* Another game, or none: forget the menu. */
void menu_link_forget(void);
#endif
#endif
