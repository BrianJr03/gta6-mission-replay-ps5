/* The stub in the game and the one way to have the game run something for us. */
#ifndef STUB_LINK_H
#define STUB_LINK_H
#include <stddef.h>
#include <stdint.h>

#include "car_link.h"
#include "door_link.h"

#define NAME_JASON 0x072B3FF4u              /* what the game calls the one who is played: player_jason, player_lucia */
#define NAME_LUCIA 0xD058819Fu
#define MAILBOX_MAGIC 0x3159414C5045524Dull /* "MREPLAY1" */
enum { CALL_IDLE, CALL_WAITING, CALL_RUNNING, CALL_DONE };

/* Offsets as in stub/stub.S. */
struct mailbox {
  uint64_t magic;
  uint64_t original;                        /* what the script slot held */
  uint32_t state, kind;                     /* written together, last */
  uint64_t function;
  uint32_t beat, unused;                    /* counts every script run: stands still while the game is paused */
  uint64_t args[3];
  struct {                                  /* what a script native gets */
    uint64_t slots, result;
    int32_t count;
    uint32_t data_count;
    uint8_t data[0x30];
  } context;
  uint64_t unused2;
  uint64_t slots[4];
  uint64_t result[4];
  uint64_t cell[2];                         /* for a native that takes the address of a number and writes there */
  union {                                   /* for our own code in the stub */
    struct door_request door;
    struct car_request car;
  };
  uint64_t wide[8];                         /* in place of slots, for a native with more arguments */
};

extern const uint8_t g_stub[];
extern const size_t g_stub_len;

/* 1 while VIModLoader may still take the script slot: it does so 20 seconds or more after the game was opened, later with
 * more mods, and only from the game itself, so it has to be first. `vimod_runs`: it is running, so it may still begin.
 * After BEGIN_WAIT_MS without a sign of it, or BEGUN_WAIT_MS when it did begin, it is not waited for any more. */
#define BEGIN_WAIT_MS 60000u
#define BEGUN_WAIT_MS 180000u
int stub_wait(int vimod_runs, uint64_t waited_ms);
/* Puts the stub in, or finds it there. 0, or -1 with last_error(). Nothing is written when anything is unexpected. */
int stub_install(void);
/* Takes it out: 0; 1 when another mod hooked in after us, so it stays, doing nothing. -1 on failure. */
int stub_remove(void);
/* The game runs scripts now. */
int stub_alive(void);

typedef enum { FN_CONTENT, FN_NODE, FN_MARK, FN_UNMARK, FN_WHO, FN_RELEASE, FN_ICON_ADD, FN_ICON_REMOVE, FN_WAYPOINT, FN_WAYPOINT_OFF, FN_ME, FN_MOVE, FN_CHARACTER, FN_IN_WORLD, FN_BODY, FN_WHERE, FN_LAST_CAR, FN_EXISTS, FN_WRECKED, FN_MODEL, FN_GROUND, FN_LOAD, FN_UNLOAD, FN_CAR, FN_DOOR, FN_PLAY_AS, FN_SWITCHING } GameFunction;
/* Has the game run it. 0; 1 when it hasn't yet, for example in a pause: the request stays and is run when the game goes
 * on; -1 with last_error(). */
int game_call(GameFunction fn, const uint64_t *args, uint64_t *result);
/* A mark of ours on the map. 0 and its number in *handle; 1 or -1 as above, also when this game can't. */
int game_add_icon(const float at[3], uint32_t *handle);
int game_remove_icon(uint32_t handle);
/* The player's own waypoint, with the route to it. It takes the place of one that is set. */
int game_set_waypoint(const float at[3]);
int game_waypoint_off(void);
/* Puts the player at a place, as they are. 0; 1 and -1 as above. */
int game_move_player(const float at[3]);
/* The one of Jason and Lucia who is not played: where they are, and putting them at a place. *found is 0 when they are
 * not in the world. */
int game_partner(uint64_t body[2], float at[3], int *found);
int game_move_body(const uint64_t body[2], const float at[3]);
/* Has the player go on as the one with this body, game_partner's. *took is 0 when the game says no. */
int game_play_as(const uint64_t body[2], int *took);
/* The game is in the middle of a switch of its own. 0 also when that is not known. */
int game_switching(void);
/* The game's code around the switch into the log, to look for its switch to someone who is not in the world. */
void game_log_switch(void);
/* The car the player drove last. found: it is in the world. */
typedef struct {
  uint64_t body[2], model;
  float at[3];
  int found, wrecked;
} Car;
int game_last_car(Car *car);
int game_car_to_ground(const uint64_t body[2]);
/* Has the game load what this kind of car looks like, or says that it may go again. */
int game_car_model(uint64_t model, int load);
/* Has stub/car.c ask for a new car; the answer is in the request. */
int game_car_make(struct car_request *request);
/* Has stub/door.c do the request; the answer is in it. 0; 1 and -1 as above. */
int game_door(struct door_request *request);
#endif
