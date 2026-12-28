/* Where the stub runs, as offsets in the eboot. core/addresses.h has the first two and the mailbox too. */
SECTIONS
{
  .text 0x8ECB880 : {
    *(.text)
    . = ALIGN(0x80);
    *(.text.door)
    . = 0x8ECBC80;                          /* ld.lld counts from 0 here; does not link when door.c is too long */
    *(.text.car)
    *(.rodata*)
  }
  ASSERT(SIZEOF(.text) <= 0x5C0, "too long for its place")
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
mailbox = 0xE6E2B00;
script_lock = 0xE5D3610;
lock_enter = 0x1040;
lock_leave = 0xFF0;
game_door_find = 0x254BA0;
game_door_wake = 0x33BD5A0;
game_door_layer_off = 0x23C1F80;
game_door_layers = 0x23C20A0;
game_door_causes = 0x23C0920;
game_door_open = 0x23C0530;
game_car_make = 0x6CF8D50;
ASSERT(car_request == 0x8ECBC80, "CAR_AT in core/addresses.h is another place")
ASSERT(door_request == 0x8ECB980, "DOOR_AT in core/addresses.h is another place")
