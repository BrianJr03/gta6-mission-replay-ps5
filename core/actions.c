#include "actions.h"

#include "car.h"
#include "doors.h"
#include "platform.h"
#include "session.h"
#include "stub_link.h"
#include "text.h"

static const char PAUSED[] = "The game is paused. Go back into the game, then try again.";

static int
unlock(const char **said) {
  static char text[200];
  DoorCount count = {0, 0, 0};
  log_text("doors, by the button");
  int asked = doors_unlock_near(DOORS_FORCE, &count);
  log_text("  doors near you: %d, unlocked %d, still locked %d", count.near, count.unlocked, count.held);
  int doors = count.unlocked ? count.unlocked : count.held;
  text_set(text, sizeof(text), count.unlocked ? "%d locked door%s near you unlocked."
                               : count.held ? "%d locked door%s near you could not be unlocked."
                                            : "No locked door found near you.",
           doors, doors == 1 ? "" : "s");
  *said = text;
  return asked;
}

int
action_do(uint32_t what, uint32_t key, const char **said) {
  int asked;
  if (what == MENU_REPLAY || what == MENU_CANCEL) {
    asked = what == MENU_REPLAY ? session_start(key) : session_cancel();
    *said = asked ? last_error() : session_text();
    return asked ? -1 : 0;
  }
  if (what == MENU_AUTO_SWITCH) {
    asked = session_set_auto_switch(key != 0);
    *said = asked ? last_error() : key ? "A replay now switches to Jason or Lucia for you." : "You switch between Jason and Lucia yourself now.";
    return asked;
  }
  if (!stub_alive()) {
    *said = PAUSED;
    return -1;
  }
  switch (what) {
  case MENU_DOORS:
    asked = unlock(said);
    break;
  case MENU_STEP:
    asked = doors_step();
    *said = doors_step_text();
    break;
  case MENU_PARTNER:
    asked = doors_bring_partner();
    *said = "Your partner is in front of you.";
    break;
  case MENU_CAR:
    asked = car_bring();
    *said = car_text();
    break;
  default:
    set_error("This Mission Replay does not know that request. Use the menu and the program of the same version.");
    asked = -1;
  }
  if (asked) {
    *said = asked > 0 ? PAUSED : last_error();
  }
  return asked ? -1 : 0;
}
