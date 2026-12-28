#include "car.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#include "addresses.h"
#include "engine.h"
#include "platform.h"
#include "stub_link.h"
#include "text.h"

#define CAR_POOL 0xD742FC0u                 /* like the pool of objects (doors.c) */
#define MAX_CARS 4096u
#define ENTITY_MODEL 0x20                   /* -> its model, with the model's own number at 0x60 */
#define MODEL_NUMBER 0x60
#define IN_USE 0x1FFFFu
#define AHEAD_M 6.0f
#define HERE_M 4.0f                         /* they sit in it, or stand at it */
#define CLEAR_M 8.0f
#define ARRIVED_M 15.0f
#define LOOK_MS 5000
#define LOAD_MS 6000
#define SHOW_MS 4000
#define POLL_MS 150
#define SETTLE_MS 300
#define DOWN_M 0.9f                         /* from the player's middle to the ground */

static uint64_t g_model;
static uint64_t g_next;
static char g_done[160];

static float
apart(const float a[3], const float b[3]) {
  float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
  return sqrtf(x * x + y * y + z * z);
}

const char *
car_text(void) {
  return g_done;
}

void
car_tick(void) {
  Car car;
  if (clock_ms() < g_next) {
    return;
  }
  g_next = clock_ms() + LOOK_MS;
  if (game_last_car(&car) == 0 && car.found && car.model && car.model != g_model) {
    g_model = car.model;
    log_text("your car: kind %016llx", (unsigned long long)g_model);
  }
}

/* How far the nearest car of this kind is from a place: 1 and *far, 0 without one, -1. */
static int
nearest(uint64_t model, const float at[3], float *far) {
  static uint32_t states[MAX_CARS];
  uint64_t pool;
  struct {
    uint64_t first;
    uint32_t stride, count;
    uint64_t unused[2], states;
  } head;
  int found = 0;
  _Static_assert(offsetof(__typeof__(head), states) == 0x20, "pool");
  if (engine_u64(RT(CAR_POOL), &pool) != 0 || engine_check_pointer(pool, "the list of cars", 8) != 0 ||
      engine_read(pool, &head, sizeof(head)) != 0 || engine_check_pointer(head.first, "the first car", 8) != 0 ||
      engine_check_pointer(head.states, "the state of the cars", 4) != 0) {
    return -1;
  }
  if (!head.count || head.count > MAX_CARS || head.stride < 0x80) {
    set_error("the game's list of cars does not look as expected");
    return -1;
  }
  if (engine_read(head.states, states, 4ull * head.count) != 0) {
    return -1;
  }
  for (uint32_t i = 0; i < head.count; i++) {
    uint64_t car = head.first + (uint64_t)head.stride * i, info, number;
    float is[3];
    int16_t square[2];
    if ((states[i] & IN_USE) != IN_USE || engine_u64(car + ENTITY_MODEL, &info) != 0 || info < USER_MIN || info >= USER_MAX ||
        engine_u64(info + MODEL_NUMBER, &number) != 0 || number != model ||
        engine_read(car + ENTITY_POSITION, is, sizeof(is)) != 0 || engine_read(car + ENTITY_SQUARE, square, sizeof(square)) != 0) {
      continue;
    }
    is[0] += (float)square[0] * SQUARE_M;
    is[1] += (float)square[1] * SQUARE_M;
    if (!found || apart(is, at) < *far) {
      *far = apart(is, at);
      found = 1;
    }
  }
  return found;
}

/* The car itself: 1 when it is there now, 0 when it can't be had, -1 or 2 (paused) otherwise. */
static int
move_it(const float me[3], const float to[3]) {
  Car car;
  int asked = game_last_car(&car);
  if (asked) {
    return asked > 0 ? 2 : -1;
  }
  if (!car.found) {
    log_text("  your last car is not in the world");
    return 0;
  }
  if (car.model) {
    g_model = car.model;
  }
  log_text("  your last car: kind %016llx, at %.1f %.1f %.1f%s", (unsigned long long)car.model, (double)car.at[0],
           (double)car.at[1], (double)car.at[2], car.wrecked ? ", wrecked" : "");
  if (car.wrecked) {
    return 0;
  }
  if (apart(car.at, me) < HERE_M) {
    set_error("Your car is right here already.");
    return -1;
  }
  if ((asked = game_move_body(car.body, to)) != 0 || (asked = game_car_to_ground(car.body)) != 0) {
    return asked > 0 ? 2 : -1;
  }
  sleep_ms(SETTLE_MS);
  if ((asked = game_last_car(&car)) != 0) {
    return asked > 0 ? 2 : -1;
  }
  log_text("  now at %.1f %.1f %.1f", (double)car.at[0], (double)car.at[1], (double)car.at[2]);
  return car.found && apart(car.at, to) < ARRIVED_M;
}

static int
make_one(const float me[3], const float to[3]) {
  float far = 0;
  struct car_request r = {.model = g_model, .at = {to[0], to[1], to[2] - DOWN_M}, .heading = atan2f(me[0] - to[0], to[1] - me[1])};
  if (!g_model) {
    set_error("Your car is not known yet. Drive it for a few seconds first, or use Give me a car in the game's menu.");
    return -1;
  }
  int near = nearest(g_model, to, &far);
  if (near < 0) {
    return -1;
  }
  if (near && far < CLEAR_M) {
    set_error("A car like yours is right here already. Move away from it to get another.");
    return -1;
  }
  int asked = game_car_model(g_model, 1);
  uint64_t end = clock_ms() + LOAD_MS;
  while (asked == 0) {
    asked = game_car_make(&r);
    if (asked || r.status != CAR_BUSY || clock_ms() >= end) {
      break;
    }
    sleep_ms(POLL_MS);
  }
  log_text("  a new one: status %u, number %d", asked ? 0 : r.status, asked ? 0 : r.number);
  if (asked == 0 && (r.status != CAR_QUEUED || r.number == -1)) {
    set_error("The game did not make the car now. Try again from an open spot.");
    asked = -1;
  }
  near = 0;
  end = clock_ms() + SHOW_MS;
  while (asked == 0 && !((near = nearest(g_model, to, &far)) == 1 && far < CLEAR_M)) {
    if (near < 0 || clock_ms() >= end) {
      set_error("The car did not appear. Try again from an open spot.");
      asked = -1;
      break;
    }
    sleep_ms(POLL_MS);
  }
  if (asked == 0) {
    log_text("  it is there, %.1f m from its place", (double)far);
  }
  char why[200];
  text_set(why, sizeof(why), "%s", last_error());
  if (game_car_model(g_model, 0) != 0) {    /* the model may go again; keeps what is told */
    log_text("  its model stays loaded");
  }
  if (asked < 0) {
    set_error("%s", why);
  }
  return asked;
}

int
car_bring(void) {
  float me[3], to[3];
  if (engine_ahead(AHEAD_M, me, to) != 0) {
    return -1;
  }
  log_text("your car, by the button, to %.1f %.1f %.1f", (double)to[0], (double)to[1], (double)to[2]);
  int moved = move_it(me, to);
  if (moved == 1) {
    text_set(g_done, sizeof(g_done), "Your car is in front of you.");
    return 0;
  }
  if (moved) {
    return moved == 2 ? 1 : -1;
  }
  int made = make_one(me, to);
  if (made < 0) {
    log_text("  %s", last_error());
  }
  text_set(g_done, sizeof(g_done), "Your car was too far away, so a new one of the same model is in front of you.");
  return made;
}
