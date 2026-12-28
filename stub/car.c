/* Runs in the game, called by stub.S like a script native: has the game make a car. Linked at CAR_AT (core/addresses.h).
 * What the game's function takes was learned from Malice Menu's and OpenLeonidaMenu's use of it. */
#include <stdint.h>

#include "../core/car_link.h"

struct context {
  const uint64_t *slots;
};

struct options {
  uint64_t model;
  uint32_t unused1[5];
  int32_t none;                             /* 0x1C: -1 */
  float at[3];                              /* 0x20 */
  uint32_t unused2;
  float heading;                            /* 0x30 */
  uint8_t unused3[6], yes1, unused4[10], yes2, unused5[14];  /* 0x3A, 0x45 */
  float probe;                              /* 0x54 */
  uint8_t unused6[0x68];
};
_Static_assert(__builtin_offsetof(struct options, none) == 0x1C && __builtin_offsetof(struct options, heading) == 0x30 &&
               __builtin_offsetof(struct options, yes1) == 0x3A && __builtin_offsetof(struct options, yes2) == 0x45 &&
               __builtin_offsetof(struct options, probe) == 0x54 && sizeof(struct options) == 0xC0, "options");

#pragma GCC visibility push(hidden)
extern int32_t game_car_make(struct options *options, void *extras, uint32_t *status);
#pragma GCC visibility pop

__attribute__((section(".text.car"), used)) void
car_request(const struct context *context) {
  struct car_request *r = (struct car_request *)context->slots[0];
  _Alignas(32) struct options options;
  _Alignas(32) uint64_t extras[12];
  uint32_t status = 0;
  volatile uint64_t *clear = (volatile uint64_t *)&options;   /* volatile: no memset to call here */
  for (uint32_t i = 0; i < sizeof(options) / 8; i++) {
    clear[i] = 0;
  }
  clear = extras;
  for (uint32_t i = 0; i < sizeof(extras) / 8; i++) {
    clear[i] = 0;
  }
  options.model = r->model;
  options.none = -1;
  options.at[0] = r->at[0];
  options.at[1] = r->at[1];
  options.at[2] = r->at[2];
  options.heading = r->heading;
  options.yes1 = 1;
  options.yes2 = 1;
  options.probe = (float)(options.yes1 + 2 * options.yes2);   /* 3; a constant would need a place of its own */
  r->number = game_car_make(&options, extras, &status);
  r->status = status;
}
