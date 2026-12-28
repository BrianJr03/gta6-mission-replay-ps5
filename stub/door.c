/* Runs in the game, called by stub.S under the script lock: takes the locks off one door, or puts them back. All in one
 * go, so the door can't go away in the middle. Linked at DOOR_AT (core/addresses.h). */
#include <stdint.h>

#include "../core/door_link.h"

#pragma GCC visibility push(hidden)
extern uint64_t game_door_find(uint64_t id);
extern void game_door_wake(uint64_t id);
extern void game_door_layer_off(uint64_t door, uint32_t layer);
extern void game_door_layers(uint64_t door);         /* works out from its layers whether it is locked */
extern void game_door_causes(uint64_t door);
extern void game_door_open(float far, uint64_t door, uint32_t even_locked, uint32_t how);
#pragma GCC visibility pop

#define AT(offset, type) (*(volatile type *)(door + (offset)))

__attribute__((section(".text.door"), used)) void
door_request(struct door_request *r) {
  uint64_t door = game_door_find(r->id);
  if (!door || AT(DOOR_ID, uint64_t) != r->id) {
    r->result = DOOR_GONE;
    return;
  }
  if (r->what == DOOR_RELOCK) {
    if (r->open) {
      game_door_open(0.0f, door, 1, 2);
    }
    /* Only those of the map: a script's lock may be out of date by now. */
    for (uint32_t i = 0; i < DOOR_LAYERS; i++) {
      if (DOOR_MAPS(i) && DOOR_LOCKS(r->layers[i])) {
        AT(DOOR_LAYER + 8 * i, uint64_t) = r->layers[i];
      }
    }
    AT(DOOR_CAUSES, uint64_t) = r->causes;
    game_door_layers(door);
    game_door_causes(door);
    r->result = DOOR_DONE;
    return;
  }
  uint32_t others = 0;
  r->state = r->state_after = AT(DOOR_STATE, uint32_t);
  r->causes = AT(DOOR_CAUSES, uint64_t);
  for (uint32_t i = 0; i < DOOR_LAYERS; i++) {
    r->layers[i] = AT(DOOR_LAYER + 8 * i, uint64_t);
    others |= !DOOR_OURS(i) && DOOR_LOCKS(r->layers[i]);
  }
  if (!(r->state & DOOR_LOCKED)) {
    if (r->open && r->what == DOOR_FORCE) {
      game_door_open((float)r->open, door, 0, 2);
    }
    r->result = DOOR_WAS_OPEN;
    return;
  }
  if (others && r->what != DOOR_FORCE) {
    r->result = DOOR_HELD;                  /* taking off the others would not open it */
    return;
  }
  if (!(AT(DOOR_FLAGS, uint8_t) & DOOR_READY)) {
    game_door_wake(r->id);
  }
  for (uint32_t i = 0; i < DOOR_LAYERS; i++) {
    if (!DOOR_LOCKS(r->layers[i])) {
      continue;
    }
    if (DOOR_OURS(i)) {
      game_door_layer_off(door, i);
    } else {                                /* it says more than that: how the door swings, for one */
      AT(DOOR_LAYER + 8 * i, uint64_t) = r->layers[i] & ~(i ? DOOR_LOCK_ON | 1 : DOOR_LOCK_ON);
    }
  }
  AT(DOOR_CAUSES, uint64_t) = 0;
  game_door_causes(door);
  game_door_layers(door);
  r->state_after = AT(DOOR_STATE, uint32_t);
  if (r->state_after & DOOR_LOCKED) {
    r->result = DOOR_STUCK;
    return;
  }
  if (r->open) {
    game_door_open((float)r->open, door, 0, 2);   /* 1; a constant would need a place of its own */
  }
  r->result = DOOR_DONE;
}
