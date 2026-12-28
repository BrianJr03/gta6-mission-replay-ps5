/* Where things are in GTA VI 01.003.001, as offsets from the eboot's load address (g_base, another one at every start). */
#ifndef ADDRESSES_H
#define ADDRESSES_H
#include <stdint.h>

extern uint64_t g_base;
#define BASE g_base
#define RT(offset) (g_base + (offset))

#define CODE_START 0x1000u
#define CODE_END 0x8EC92D0u
/* Padding after the code, zero in the game's file. Leonida Enhanced's cave map and the CheatRunner cheats it lists leave
 * these bytes free. */
#define STUB_AT 0x8ECB880u
#define STUB_ROOM 0x5C0u
#define DOOR_AT (STUB_AT + 0x100u)          /* stub/door.c in it */
#define CAR_AT (STUB_AT + 0x400u)           /* stub/car.c in it */
/* Padding after the data, free in the same map. */
#define MAILBOX_AT 0xE6E2B00u

#define SCRIPT_SLOT 0xA30CB90u              /* the script threads' vtable: runs one script for this frame */
#define SCRIPT_STEP 0x6D0F2D0u              /* what it holds in the unchanged game */
#define PLAYER_PED 0xDBF8000u
#define ENTITY_FORWARD 0x50
#define ENTITY_POSITION 0x70u               /* x, y, z: inside its square of the world */
#define ENTITY_SQUARE 0x7Cu                 /* s16 x, y: which square, each 32 m wide */
#define SQUARE_M 32.0f
#define BLIP_POOL 0xE685B98u                /* -> {ptr, u32 stride, u32 count}: the icons on the map */

#define WAYPOINT_BLIP 0xAEEC338u           /* -> the icon of the waypoint the player has set, 0 without one */

/* Pointers read from the game must be user-space heap addresses */
#define USER_MIN 0x10000ull
#define USER_MAX (1ull << 47)
#endif
