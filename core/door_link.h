/* What the payload and stub/door.c agree on, and what a door looks like in the game. */
#ifndef DOOR_LINK_H
#define DOOR_LINK_H
#include <stdint.h>

#define DOOR_ID 0x10
#define DOOR_PARTNER 0x18                   /* the other half of a pair, 0 without one */
#define DOOR_FLAGS 0x22
#define DOOR_READY 2
#define DOOR_OBJECT 0x2C
#define DOOR_STATE 0x34
#define DOOR_LOCKED 1u
/* 8 bytes each: the low half says which bits of the state it decides, the high half what they are then. Layer 13 decides
 * all of them and layer 0, the door as the map has it, nearly all; the ones from 1 up go over it. As read from the state and
 * the layers of 15 doors on 01.003.001. */
#define DOOR_LAYER 0x40
#define DOOR_LOCK_ON (1ull << 32)
#define DOOR_LOCKS(layer) (((layer) & 1) && ((layer) & DOOR_LOCK_ON))
#define DOOR_LAYERS 14
#define DOOR_OURS(layer) ((layer) >= 2 && (layer) <= 6)  /* what the story puts over the map; above are the scripts */
#define DOOR_MAPS(layer) ((layer) == 0 || DOOR_OURS(layer))
#define DOOR_CAUSES 0xB0

enum { DOOR_UNLOCK, DOOR_FORCE, DOOR_RELOCK };  /* force: also those the map has locked for good, and scripts */
enum { DOOR_NOTHING, DOOR_DONE, DOOR_WAS_OPEN, DOOR_HELD, DOOR_STUCK, DOOR_GONE };

struct door_request {
  uint64_t id;
  uint32_t what, open;                      /* open: also moves it, for doors no hand opens */
  uint64_t layers[DOOR_LAYERS], causes;     /* what it had: from an unlock, for the relock */
  uint32_t state, state_after;
  uint64_t result;
};
#endif
