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
  int chapter;                    /* 1 to 5; 0: in none */
} MissionInfo;

extern const MissionInfo g_missions[];
extern const int g_mission_count;
#endif
