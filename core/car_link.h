/* What the payload and stub/car.c agree on. */
#ifndef CAR_LINK_H
#define CAR_LINK_H
#include <stdint.h>

struct car_request {
  uint64_t model;
  float at[3], heading;                     /* heading: radians, 0 along +y, growing anticlockwise */
  int32_t number;                           /* the answer: -1 for none */
  uint32_t status;
};
enum { CAR_BUSY = 1, CAR_QUEUED = 5 };      /* busy: its model is still being loaded, ask again */
#endif
