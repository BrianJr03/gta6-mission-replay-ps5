/* Doors the story has locked since a mission was played: takes the locks off near the player, and puts them back once
 * the player is away. */
#ifndef DOORS_H
#define DOORS_H

/* Counts of doors within reach. */
typedef struct {
  int near, unlocked, held;                 /* held: something else keeps it locked */
} DoorCount;

/* When the world is there anew: nothing of ours is in it. */
void doors_begin(void);
/* Puts the player a step ahead, through what is there, and their partner along with them when that one is near. 0; 1 when the game stands still; -1 with last_error(). */
int doors_step(void);
/* What doors_step did, for the player. */
const char *doors_step_text(void);
/* Puts Jason or Lucia, whoever is with you, just ahead of you. Answers as above. */
int doors_bring_partner(void);
/* Unlocks what the story has locked. room: and swings open the door right at the player. force: also those that the map or a mission keeps locked, and swings open the nearest. 0; 1 when the game stands still; -1 with last_error(). */
typedef enum { DOORS_STORY, DOORS_ROOM, DOORS_FORCE } DoorsHow;
int doors_unlock_near(DoorsHow how, DoorCount *count);
/* Now and then: locks what was unlocked and is far away now. */
void doors_tick(void);
#endif
