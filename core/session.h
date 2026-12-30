/* One replay from start to end: open the mission again, wait for it to be played, put the story back. */
#ifndef SESSION_H
#define SESSION_H
#include <stddef.h>
#include <stdint.h>

#include "missions.h"

typedef enum {
  PHASE_IDLE,
  PHASE_OPENING,            /* the changes are being made */
  PHASE_WAITING,            /* made; the game has not put the marker on the map yet */
  PHASE_READY,              /* the marker is there */
  PHASE_PLAYING,
  PHASE_RESTORING,
  PHASE_WATCHING,           /* put back; the game may still bring an older state in */
  PHASE_SWITCHING,          /* before any change: from Jason to Lucia, or the other way */
} Phase;

/* When the world is there, before anything else: takes up a replay that an earlier run left. */
void session_begin(void);
/* Starts a replay. 0, or -1 with last_error(), which is meant for the player. */
int session_start(uint32_t key);
/* Ends it early. 0, or -1 with last_error(). */
int session_cancel(void);
/* Call about ten times a second while the world is there. */
void session_tick(void);

/* Whether a replay switches to Jason or Lucia by itself when the mission needs that one. */
int session_auto_switch(void);
/* 0, or -1 with last_error(). */
int session_set_auto_switch(int on);

Phase session_phase(void);
const MissionInfo *session_mission(void);   /* NULL when idle */
const char *session_text(void);             /* one line for the player */
/* Whether the lists show missions that are not finished, too. Off until the player says so. */
int session_unfinished(void);
/* 0, or -1 with last_error(). */
int session_set_unfinished(int on);

/* Finished in this story, and it can be opened again. -1 on a read error. */
int session_offered(const MissionInfo *info);
/* What the lists have, in the order of g_missions. */
enum { LISTED_REPLAY, LISTED_UNFINISHED, LISTED_CLOSED };   /* the second: only when asked for twice; the last: the game has nothing to open it with */
typedef struct {
  const MissionInfo *info;
  int state;
} Listed;
int session_list(Listed *out, int cap);
/* The game offers it only to someone already there. */
int session_needs_area(const MissionInfo *info);
#endif
