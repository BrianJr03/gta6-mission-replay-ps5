#ifndef MISSIONS_H
#define MISSIONS_H
#include <stdint.h>

typedef struct {
  const char *title;
  uint32_t key;                   /* the story's key: its record in the mission table */
  const char *character;          /* "Jason" / "Lucia" when only that one may start it, else "" */
  uint8_t content_id[16];
  uint64_t id_hash;               /* the game's hash of content_id; 0: it has none */
  int in_engine;                  /* 0: the game has no record for it */
  uint32_t location_node;         /* the node that holds its location, 0 when that is its own */
  float position[3];              /* where its marker is */
  int chapter;                    /* 1 to 5; SIDE: strangers and side jobs; 0: in none */
} MissionInfo;

#define SIDE 6

extern MissionInfo g_missions[];  /* from g_known_count on: only title, key and chapter, until missions_find */
extern const int g_known_count, g_mission_count;

/* Looks up the rest of them in the game's own tables. Those that are not there can't be replayed: in_engine and id_hash
 * stay 0. -1 when the tables can't be read. */
int missions_find(void);
/* Everything in the game's tables, one line each, for finding out what else there is. put returns 0 to go on. */
int missions_tell(int (*put)(void *to, const char *line), void *to);
#endif
