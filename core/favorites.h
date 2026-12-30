/* The missions the player has marked. Kept on disk by their keys, so a new version or list still knows them. */
#ifndef FAVORITES_H
#define FAVORITES_H
#include <stdint.h>

int favorites_has(uint32_t key);
/* 0, or -1 with last_error(): then nothing has changed. */
int favorites_set(uint32_t key, int on);
#endif
