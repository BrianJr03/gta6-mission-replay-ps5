/* The random events of the game's world. The game alone decides when one comes; this shows the player where one can. */
#ifndef EVENTS_H
#define EVENTS_H
/* Sets the waypoint to the nearest place that was not shown yet in this run and where the game allows one now. 0, 1 the game
 * is paused, or -1 with last_error(). */
int events_waypoint(void);
const char *events_text(void);
/* Another run of the game: the places can be shown again. */
void events_begin(void);
#endif
