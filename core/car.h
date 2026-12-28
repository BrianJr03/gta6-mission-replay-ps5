/* The player's car: the one they drove last. */
#ifndef CAR_H
#define CAR_H

/* Puts it in front of the player, or a new one of its kind when it is gone. Takes some seconds then. 0; 1 when the game
 * stands still; -1 with last_error(). */
int car_bring(void);
/* What car_bring did, for the page. */
const char *car_text(void);
/* Now and then: remembers which kind the player drives. */
void car_tick(void);
#endif
