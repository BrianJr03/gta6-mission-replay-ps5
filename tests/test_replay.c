/* The whole replay against a made-up game. The game's memory is real memory of this process at a game-like address, the
 * hook's machine code really runs there, and the game's functions are stand-ins that change the story like the real ones.
 *   test_replay                 all checks
 *   test_replay serve [port]    the web page with the made-up game behind it, in real time */
#define _GNU_SOURCE
#include <assert.h>
#include <stdarg.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

#include "actions.h"
#include "addresses.h"
#include "car.h"
#include "doors.h"
#include "engine.h"
#include "favorites.h"
#include "menu_link.h"
#include "missions.h"
#include "platform.h"
#include "session.h"
#include "stub_link.h"
#include "text.h"
#include "web.h"

#define LOAD 0x2DCA0000ull
#define IMAGE 0x10400000ull
#define HEAP 0x50000000ull
#define HEAP_SIZE 0x8000000ull
#define GROUPS 64
#define RECORDS 0xC2BCCB8u
#define DEFS 0xC2B8220u
#define STATUS 0xC2B8668u
#define ENABLED 0xAF7F230u
#define CONTACTS 0xB09E280u
#define HOUR 0xDC08A30u

uint64_t g_base = LOAD;
static uint64_t g_now = 1000, g_heap, g_frames;
static int g_paused, g_verbose, g_real_time, g_deny_writes, g_refuse_calls, g_never_offer, g_no_marker, g_writes, g_lock;
static uint32_t g_played_name = 0x072B3FF4u;    /* Jason */
static uint8_t g_disk[4096];
static size_t g_disk_len;
static int g_disk_broken;
static char g_last_note[512];
static uint32_t g_at_place;                     /* the mission whose place the player is at */

#define MEM8(a) (*(uint8_t *)(a))
#define MEM32(a) (*(uint32_t *)(a))
#define MEM64(a) (*(uint64_t *)(a))

/* --- the platform --- */

static void frame(void);

uint64_t clock_ms(void) {
  if (g_real_time) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u; }
  return g_now;
}
void sleep_ms(unsigned ms) {
  if (g_real_time) { struct timespec t = {ms / 1000, ms % 1000 * 1000000L}; nanosleep(&t, NULL); }
  for (unsigned i = 0; i < ms; i++) if (++g_now % 33 == 0) frame();
}
void log_text(const char *fmt, ...) {
  if (!g_verbose) return;
  va_list ap; va_start(ap, fmt); printf("  | "); vprintf(fmt, ap); va_end(ap); putchar('\n');
}
void notify(const char *fmt, ...) {
  va_list ap; va_start(ap, fmt); vsnprintf(g_last_note, sizeof g_last_note, fmt, ap); va_end(ap); log_text("note: %s", g_last_note);
}
int journal_save(const void *d, size_t n) { if (g_disk_broken) return -1; assert(n <= sizeof g_disk); if (n) memcpy(g_disk, d, n); g_disk_len = n; return 0; }
int journal_load(void *d, size_t n) { if (g_disk_len != n) return -1; memcpy(d, g_disk, n); return 0; }

static int g_auto_off;
int auto_switch_load(void) { return !g_auto_off; }
int auto_switch_save(int on) { if (g_disk_broken) return -1; g_auto_off = !on; return 0; }
static int g_unfinished_on, g_favorites_n;
static uint32_t g_favorites[300];
int favorites_load(uint32_t *k, int cap) { if (g_disk_broken) return -1; int n = g_favorites_n < cap ? g_favorites_n : cap; memcpy(k, g_favorites, 4 * (size_t)n); return n; }
int favorites_save(const uint32_t *k, int n) { if (g_disk_broken) return -1; memcpy(g_favorites, k, 4 * (size_t)n); g_favorites_n = n; return 0; }
int unfinished_load(void) { return g_unfinished_on; }
int unfinished_save(int on) { if (g_disk_broken) return -1; g_unfinished_on = on; return 0; }

static int inside(uint64_t a, size_t n) {
  return (a >= LOAD && a + n <= LOAD + IMAGE) || (a >= HEAP && a + n <= HEAP + HEAP_SIZE);
}

/* How the functions of the real game start. The stand-ins are at the same places, so a read gets this instead. */
static const struct { uint32_t at; const char *start; int lock, enter; } CODE[] = {
  {0x6CE9260, "554889e5415653837f10004889fb783c4c8d35........4c89f7e8........48", 19, 27},
  {0x6A55D70, "554889e55350837f10004889fb0f88f1000000488d3d........e8........8b", 22, 27},
  {0x6A56150, "554889e55350837f10004889fb0f8816020000488d3d........e8........48", 22, 27},
  {0x6A56BA0, "554889e541574156415541545350837f10004889fb0f88f1020000488d3d........", 30, 0},
  {0x6B995B0, "554889e55350837f10004889fb0f889a000000488d3d46a0a307e8717a46f9488b0b", 0, 0},
  {0x6C2D6A0, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6C2E620, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6C30D80, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6C2F360, "837f10007840554889e5488d3d9f429a07e8ca1c3df98a05443b2d0484c0", 0, 0},
  {0x6B98EB0, "554889e55350488d3d", 0, 0},
  {0x6A8B640, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6CBAB40, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6A7EA70, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6A7CD80, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6A7D970, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6CCE300, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6BECBA0, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6BF1680, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6CF8D50, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6B99480, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6BF0810, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6B8D6E0, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6B8E320, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6B8D780, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x6a7eb20, "554889e55350837f10004889fb0f8896000000", 0, 0},
  {0x53E7EC0, "554889e54157415641554154534881ecb80000004c8b25bde1f504498b0424488945", 0, 0},
};
static int g_other_version;
int target_read(uint64_t a, void *buf, size_t n) {
  assert((a & 0xFFF) + n <= 0x1000);
  if (!inside(a, n)) return -1;
  for (size_t i = 0; i < sizeof CODE / sizeof *CODE; i++) if (a == LOAD + CODE[i].at) {
    uint8_t *out = buf; memset(buf, 0, n);
    for (size_t k = 0; k < n && CODE[i].start[2 * k]; k++) { unsigned v = 0; if (CODE[i].start[2 * k] != '.') sscanf(CODE[i].start + 2 * k, "%2x", &v); out[k] = (uint8_t)v; }
    uint32_t d;
    if (CODE[i].lock) { d = 0xE5D3610u - (CODE[i].at + CODE[i].lock + 4); memcpy(out + CODE[i].lock, &d, 4); }
    if (CODE[i].enter) { d = 0x1040u - (CODE[i].at + CODE[i].enter + 4); memcpy(out + CODE[i].enter, &d, 4); }
    if (g_other_version) out[8] ^= 0x55;
    return 0;
  }
  memcpy(buf, (void *)a, n);
  return 0;
}
static uint64_t g_menu_at;                      /* the menu's struct in the game */
static int allowed(uint64_t a, size_t n) {      /* nothing but the hook's places, its slot and contacts' bytes is ever written */
  uint64_t o = a - LOAD;
  return (o >= STUB_AT && o + n <= STUB_AT + STUB_ROOM) || (o >= MAILBOX_AT && o + n <= MAILBOX_AT + 0x1C0) || (o == SCRIPT_SLOT && n == 8) ||
         (a >= HEAP && n == 1) || (g_menu_at && a >= g_menu_at && a + n <= g_menu_at + sizeof(struct menu_link));
}
int target_write(uint64_t a, const void *buf, size_t n) {
  assert(inside(a, n) && allowed(a, n));
  g_writes++;
  if (g_deny_writes) return -1;
  memcpy((void *)a, buf, n);
  return 0;
}
int target_check(uint64_t a) { return inside(a, 8) ? 0 : -1; }
int target_store_qword(uint64_t a, uint64_t v) { assert((a & 7) == 0); return target_write(a, &v, 8); }

/* --- the game's tables --- */

static uint64_t take(size_t n) { uint64_t at = g_heap; g_heap += (n + 31) & ~31ull; assert(g_heap < HEAP + HEAP_SIZE); return at; }
static void new_table(uint32_t at, uint32_t size) {
  uint64_t first = take(GROUPS * 16u * (1 + size));
  for (int g = 0; g < GROUPS; g++) memset((void *)(first + (uint64_t)g * 16 * (1 + size)), 0x80, 16);
  MEM32(LOAD + at) = GROUPS; MEM64(LOAD + at + 8) = first;
}
static uint64_t entry_of(uint32_t table, uint32_t size, uint64_t key, int len, int make) {
  for (uint32_t g = (uint32_t)key >> 7, n = 0; n < GROUPS; g++, n++) {
    uint64_t at = MEM64(LOAD + table + 8) + (uint64_t)(g % GROUPS) * 16 * (1 + size);
    int empty = -1;
    for (int i = 0; i < 16; i++) {
      if (MEM8(at + i) == (key & 0x7F) && memcmp((void *)(at + 16 + i * size), &key, len) == 0) return at + 16 + i * size;
      if (MEM8(at + i) & 0x80 && empty < 0) empty = i;
    }
    if (empty >= 0 && make) { MEM8(at + empty) = key & 0x7F; memset((void *)(at + 16 + empty * size), 0, size); memcpy((void *)(at + 16 + empty * size), &key, len); return at + 16 + empty * size; }
    if (memchr((void *)at, 0x80, 16)) return 0;
  }
  return 0;
}
static void drop(uint32_t table, uint32_t size, uint64_t key) {
  uint64_t e = entry_of(table, size, key, 8, 0);
  if (!e) return;
  uint64_t first = MEM64(LOAD + table + 8), stride = 16ull * (1 + size), group = (e - first) / stride * stride + first;
  MEM8(group + (e - group - 16) / size) = 0xFE;
}
static const MissionInfo *side(int i) { return &g_missions[g_known_count + i]; }
static uint32_t *flags(uint32_t key) { uint64_t e = entry_of(RECORDS, 0xD0, key, 4, 0); return e ? &MEM32(e + 0x18) : NULL; }
static int enabled(const MissionInfo *m) { return entry_of(ENABLED, 8, m->id_hash, 8, 0) != 0; }
static uint32_t *status(const MissionInfo *m) { uint64_t e = entry_of(STATUS, 16, m->id_hash, 8, 0); return e ? &MEM32(MEM64(e + 8)) : NULL; }
static uint64_t contact_state(uint32_t key) { return MEM64(MEM64(entry_of(CONTACTS, 16, key, 4, 0) + 8) + 0x158); }

/* --- the game's functions; the hook's code calls them --- */

struct ctx { uint64_t *slots, *result; int32_t count; uint32_t data_count; uint8_t data[0x30]; };
static int g_calls;
#define ENTRY() do { g_calls++; assert(((uintptr_t)__builtin_frame_address(0) & 15) == 0); } while (0)
#define CTX(n) do { ENTRY(); assert(c->count == (n) && c->data_count == 0 && c->slots && c->result && !g_lock); } while (0)
static void fn_node(struct ctx *c) { CTX(2); if (g_refuse_calls) return; uint32_t *f = flags((uint32_t)c->slots[0]); assert(f); *f = (*f & ~1u) | (c->slots[1] & 1); }
static void fn_mark(struct ctx *c) { CTX(2); if (g_refuse_calls) return; uint32_t *f = flags((uint32_t)c->slots[0]); assert(f && c->slots[1] >= 7); *f |= 1u << c->slots[1]; }
static void fn_unmark(struct ctx *c) { CTX(2); if (g_refuse_calls) return; uint32_t *f = flags((uint32_t)c->slots[0]); assert(f && c->slots[1] >= 7); *f &= ~(1u << c->slots[1]); }
static void fn_who(struct ctx *c) { CTX(1); assert(c->slots[0] == 0); *c->result = g_played_name; }
static void fn_content(struct ctx *c) {
  CTX(3);
  if (g_refuse_calls) return;
  uint64_t hash = engine_id_hash((uint8_t *)c->slots);
  if (c->slots[2]) entry_of(ENABLED, 8, hash, 8, 1); else drop(ENABLED, 8, hash);
}
static void fn_release(uint32_t key, uint32_t on) { ENTRY(); assert(g_lock == 1 && on == 0); *flags(key) &= ~4u; }
static void fn_enter(uint64_t lock) { ENTRY(); assert(lock == LOAD + 0xE5D3610 && !g_lock); g_lock = 1; }
static void fn_leave(uint64_t lock) { ENTRY(); assert(lock == LOAD + 0xE5D3610 && g_lock == 1); g_lock = 0; }
static uint64_t g_steps;
static uint32_t fn_step(uint64_t a, uint32_t b, uint64_t c, uint64_t d) { assert(((uintptr_t)__builtin_frame_address(0) & 15) == 0); assert(a == 0x1111222233334444ull && b == 77 && c == 5 && d == 6); g_steps++; return 4242; }
static uint64_t g_other_next;
__attribute__((naked)) static void fn_other_mod(void) { __asm__("mov %0, %%rax\n jmp *%%rax" : : "m"(g_other_next)); }

#define BLIPS 400
#define STRIDE 0x160
static uint64_t g_blips;
static uint32_t g_blip_gen;
static uint32_t blip_new(float x, float y, float z) {
  for (uint32_t i = 1; i < BLIPS; i++) { uint64_t b = g_blips + i * STRIDE; if (MEM32(b + 0x140)) continue;
    uint32_t h = i << 8 | (++g_blip_gen & 0xFF); MEM32(b + 0x140) = h; MEM8(b + 0x14A) = 0; float at[3] = {x, y, z}; memcpy((void *)(b + 0xD0), at, 12); return h; }
  abort();
}
static void blip_drop(uint32_t h) { uint64_t b = g_blips + (h >> 8) * STRIDE; assert(MEM32(b + 0x140) == h); MEM32(b + 0x140) = 0; }
static uint32_t g_our_icon;
static int g_icons_made;
static void fn_icon_add(struct ctx *c) { CTX(3); assert((uint32_t)c->slots[0] == 0x1857A152); float at[3]; memcpy(at, &c->slots[1], 8); memcpy(at + 2, &c->slots[2], 4); assert(!g_our_icon); g_icons_made++; *c->result = g_our_icon = blip_new(at[0], at[1], at[2]); }
static void fn_icon_remove(struct ctx *c) { CTX(1); uint64_t *cell = (uint64_t *)c->slots[0]; assert(((uintptr_t)cell & 15) == 0 && *cell == g_our_icon); blip_drop((uint32_t)*cell); *cell = 0; g_our_icon = 0; }

static uint32_t g_way;
static int g_ways_set;
static void fn_way_off(struct ctx *c) { ENTRY(); assert(c->count == 0); if (g_way) blip_drop(g_way); g_way = 0; MEM64(LOAD + 0xAEEC338) = 0; }
static void way_to(float x, float y, float z) { if (g_way) blip_drop(g_way); g_way = blip_new(x, y, z); MEM64(LOAD + 0xAEEC338) = g_blips + (g_way >> 8) * STRIDE; }
static void fn_way(struct ctx *c) { CTX(4); float at[3]; for (int i = 0; i < 3; i++) { assert(c->slots[i] >> 32 == 0); memcpy(&at[i], &c->slots[i], 4); } assert(!c->slots[3]); way_to(at[0], at[1], at[2]); g_ways_set++; }

/* doors: 0 a plain one, 1 and 2 a pair of big ones, 3 held by layer 8, 4 not locked, 5 far away */
#define DOORS 6
static uint64_t g_door[DOORS], g_object[DOORS];
static int g_opened, g_no_calls_to_doors;
static uint64_t door_id(int i) { return 0x1122334455660000ull + (uint64_t)i * 0x9E37u; }
static uint64_t fn_find(uint64_t id) { ENTRY(); assert(g_lock == 1 && !g_no_calls_to_doors); for (int i = 0; i < DOORS; i++) if (door_id(i) == id && g_door[i]) return g_door[i]; return 0; }
static void fn_wake(uint64_t id) { ENTRY(); assert(g_lock == 1); for (int i = 0; i < DOORS; i++) if (door_id(i) == id) MEM8(g_door[i] + 0x22) |= 2; }
/* each layer: which bits it decides, then what they are; checked against the doors in a real console's log */
static uint32_t merged(uint64_t d) { uint32_t state = 0; for (int k = 0; k < 14; k++) { uint64_t l = MEM64(d + 0x40 + 8 * (k ? k - 1 : 13)); state = (state & ~(uint32_t)l) | ((uint32_t)(l >> 32) & (uint32_t)l); } return state; }
static void fn_layers(uint64_t d) { ENTRY(); MEM32(d + 0x34) = merged(d); }
static void fn_layer_off(uint64_t d, uint32_t layer) { ENTRY(); assert(g_lock == 1 && layer < 14 && MEM8(d + 0x22) & 2); MEM64(d + 0x40 + 8 * layer) = 0; fn_layers(d); }
static void fn_causes(uint64_t d) { ENTRY(); assert(d); }
static void fn_open(float far, uint64_t d, uint32_t force, uint32_t how) { ENTRY(); assert(how == 2 && (far == 1.0f ? !force && !(MEM32(d + 0x34) & 1) : far == 0.0f && force)); g_opened += far == 1.0f ? 1 : -1; }
static int g_moved, g_partner_moved, g_partner_away;
static float g_partner_at[4];
/* cars: slot 3 is the one driven last */
#define CAR_STRIDE 0x100
#define KIND 0x123456789ABCDEFull
static uint64_t g_cars_at, g_car_states;
static int g_car_gone, g_car_wrecked, g_busy, g_refuse_car, g_loaded, g_grounded, g_made_cars;
static void car_put(int i, uint64_t info, const float at[3]) { uint64_t c = g_cars_at + (uint64_t)i * CAR_STRIDE; MEM32(g_car_states + 4 * (uint64_t)i) = 0x8001FFFFu; MEM64(c + 0x20) = info; float in[3] = {at[0] - 32 * floorf(at[0] / 32), at[1] - 32 * floorf(at[1] / 32), at[2]}; memcpy((void *)(c + 0x70), in, 12); *(int16_t *)(c + 0x7C) = (int16_t)floorf(at[0] / 32); *(int16_t *)(c + 0x7E) = (int16_t)floorf(at[1] / 32); }
static void car_at(int i, float at[3]) { uint64_t c = g_cars_at + (uint64_t)i * CAR_STRIDE; memcpy(at, (void *)(c + 0x70), 12); at[0] += *(int16_t *)(c + 0x7C) * 32.0f; at[1] += *(int16_t *)(c + 0x7E) * 32.0f; }
#define IS_CAR(c) assert(c->slots[0] == 0xCA5 && c->slots[1] == 0x55)
static void fn_last_car(struct ctx *c) { ENTRY(); assert(c->count == 0); if (g_cars_at) { c->result[0] = 0xCA5; c->result[1] = 0x55; } }
static void fn_exists(struct ctx *c) { CTX(2); IS_CAR(c); c->result[0] = !g_car_gone; }
static void fn_wrecked(struct ctx *c) { CTX(2); IS_CAR(c); assert(!g_car_gone); c->result[0] = (uint64_t)g_car_wrecked; }
static void fn_model(struct ctx *c) { CTX(2); IS_CAR(c); assert(!g_car_gone); c->result[0] = KIND; }
static void fn_ground(struct ctx *c) { CTX(5); IS_CAR(c); assert(c->slots[2] == 1 && !c->slots[3] && !c->slots[4]); g_grounded++; }
static void fn_load(struct ctx *c) { CTX(2); assert(c->slots[0] == KIND && !c->slots[1]); g_loaded++; }
static void fn_unload(struct ctx *c) { CTX(2); assert(c->slots[0] == KIND && g_loaded == 1); g_loaded--; }
static int32_t fn_make(uint8_t *o, uint8_t *extras, uint32_t *status) {
  ENTRY(); assert(!((uintptr_t)o & 31) && !((uintptr_t)extras & 31) && *(uint64_t *)o == KIND && g_loaded);
  for (int i = 8; i < 0xC0; i++) if (!((i >= 0x1C && i < 0x2C) || (i >= 0x30 && i < 0x34) || i == 0x3A || i == 0x45 || (i >= 0x54 && i < 0x58))) assert(!o[i]);
  for (int i = 0; i < 0x60; i++) assert(!extras[i]);
  assert(*(int32_t *)(o + 0x1C) == -1 && o[0x3A] == 1 && o[0x45] == 1 && *(float *)(o + 0x54) == 3.0f);
  if (g_busy > 0) { g_busy--; *status = 1; return -1; }
  if (g_refuse_car) { *status = 3; return -1; }
  *status = 5; g_made_cars++; car_put(7, MEM64(g_cars_at + 3 * CAR_STRIDE + 0x20), (float *)(o + 0x20)); return 7;
}
static void fn_character(struct ctx *c) { CTX(1); assert(c->slots[0] == (g_played_name == 0x072B3FF4u ? 0xD058819Fu : 0x072B3FF4u)); c->result[0] = 0xCC; c->result[1] = 0x99; }
static void fn_in_world(struct ctx *c) { CTX(2); assert(c->slots[0] == 0xCC && c->slots[1] == 0x99); c->result[0] = !g_partner_away; }
static void fn_body(struct ctx *c) { CTX(2); assert(c->slots[0] == 0xCC && c->slots[1] == 0x99 && !g_partner_away); c->result[0] = 0xBBBB6666; c->result[1] = 0x88; }
static void fn_where(struct ctx *c) { CTX(3); if (c->slots[0] == 0xCA5) { assert(!g_car_gone); car_at(3, (float *)c->result); return; } assert(c->slots[0] == 0xBBBB6666 && c->slots[1] == 0x88 && c->slots[2] == 1); memcpy(c->result, g_partner_at, 16); }
/* the switch: how many frames it takes, or that the game says no, or yes and does nothing */
static int g_switch_frames, g_switch_in, g_switch_no, g_switch_stuck, g_switched_n, g_switching_always;
static void fn_play_as(struct ctx *c) { CTX(6); assert(c->slots[0] == 0 && c->slots[1] == 0xBBBB6666 && c->slots[2] == 0x88 && !c->slots[3] && !c->slots[4] && !c->slots[5] && !g_partner_away); if (g_switch_no) return; *c->result = 1; g_switched_n++; if (!g_switch_stuck) g_switch_in = g_switch_frames + 1; }
static void fn_switching(struct ctx *c) { ENTRY(); assert(c->count == 0); *c->result = g_switch_in > 0 || g_switching_always; }
static void fn_me(struct ctx *c) { ENTRY(); assert(c->count == 0); c->result[0] = 0xAAAA5555; c->result[1] = 0x77; }
static void fn_move(struct ctx *c) { CTX(8); float at[3], last; memcpy(at, &c->slots[2], 8); memcpy(at + 2, &c->slots[3], 4); memcpy(&last, &c->slots[7], 4);
  if (c->slots[0] == 0xCA5) { car_put(3, MEM64(g_cars_at + 3 * CAR_STRIDE + 0x20), at); return; }
  assert(((c->slots[0] == 0xAAAA5555 && c->slots[1] == 0x77) || (c->slots[0] == 0xBBBB6666 && c->slots[1] == 0x88)) && c->slots[4] == 1 && c->slots[5] == 1 && c->slots[6] == 0 && last == -1.0f);
  if (c->slots[0] == 0xBBBB6666) { memcpy(g_partner_at, at, 12); g_partner_moved++; return; }
  uint64_t ped = MEM64(LOAD + PLAYER_PED); at[0] -= *(int16_t *)(ped + 0x7C) * 32.0f; at[1] -= *(int16_t *)(ped + 0x7E) * 32.0f; memcpy((void *)(ped + 0x70), at, 12); g_moved++; }

static void jump_to(uint32_t at, void *fn) { uint8_t *p = (uint8_t *)(LOAD + at); p[0] = 0x48; p[1] = 0xB8; memcpy(p + 2, &fn, 8); p[10] = 0xFF; p[11] = 0xE0; }

/* --- one frame of the game --- */

static int g_play, g_play_frames, g_play_passes;  /* 1: whoever is at the marker starts it */
static int g_held_frames, g_lingers;             /* lingers: a stranger stays, running, once the mission is over */

static int admitted(const MissionInfo *m) {
  uint64_t def = MEM64(entry_of(DEFS, 16, m->id_hash, 8, 0) + 8);
  for (uint32_t i = 0; i < (MEM32(def + 0x88) & 0xFFFF); i++) {
    uint64_t c = MEM64(MEM64(def + 0x80) + 8 * i);
    switch (MEM64(c) - LOAD) {
    case 0xA069790: if (MEM8(contact_state(MEM32(MEM64(c + 0x18))) + 0x12)) return 0; break;
    case 0xA0698D0: { uint32_t a = MEM32(c + 0xC), b = MEM32(c + 0x10), h = MEM32(LOAD + HOUR); if (!(a < b ? h >= a && h < b : h >= a || h < b)) return 0; break; }
    case 0xA06A820: if (MEM32(MEM64(c + 0x18)) != (g_played_name == 0x072B3FF4u ? JASON : LUCIA)) return 0; break;
    case 0xA069650: if (g_at_place != m->key) return 0; break;
    default: break;
    }
  }
  return 1;
}
static uint64_t location_of(const MissionInfo *m) { return MEM64(entry_of(RECORDS, 0xD0, m->location_node ? m->location_node : m->key, 4, 0) + 0x58); }

static void frame(void) {
  if (g_paused) return;
  g_frames++;
  if (g_switch_in > 0 && --g_switch_in == 0) g_played_name = g_played_name == 0x072B3FF4u ? 0xD058819Fu : 0x072B3FF4u;
  for (int i = 0; i < 3; i++) {
    uint32_t (*step)(uint64_t, uint32_t, uint64_t, uint64_t);
    memcpy(&step, (void *)(LOAD + SCRIPT_SLOT), 8);
    uint64_t before = g_steps;
    assert(step(0x1111222233334444ull, 77, 5, 6) == 4242 && g_steps == before + 1);
  }
  for (int i = 0; i < g_mission_count; i++) {
    const MissionInfo *m = &g_missions[i];
    uint32_t *f = flags(m->key), *s;
    if (!m->in_engine || !m->id_hash) continue;
    int on = enabled(m) && admitted(m) && !g_never_offer;
    s = status(m);
    if (on && !s) { uint64_t e = entry_of(STATUS, 16, m->id_hash, 8, 1); MEM64(e + 8) = take(32); s = &MEM32(MEM64(e + 8)); }
    if (!on && s && !(int32_t)*s) { drop(STATUS, 16, m->id_hash); s = NULL; }
    uint64_t where = location_of(m);
    int hub = !m->location_node || (*flags(m->location_node) & 1);
    int offered = s && hub && (*f & 1) && !(*f & 0x480) && !g_never_offer;
    if (offered) {
      *f |= 0x2000;
      if (!g_no_marker && MEM32(where + 0x38) != m->key) {
        if (MEM32(where + 0x2C)) blip_drop(MEM32(where + 0x2C));
        MEM32(where + 0x2C) = blip_new(m->position[0], m->position[1], m->position[2]); MEM32(where + 0x38) = m->key;
      }
    } else if (MEM32(where + 0x38) == m->key) {
      blip_drop(MEM32(where + 0x2C)); MEM32(where + 0x2C) = MEM32(where + 0x38) = 0;
      if (m->location_node) { MEM32(where + 0x2C) = blip_new(1, 2, 3); MEM32(where + 0x38) = m->location_node; }
    }
    if (!g_lingers && (*f & 0x2080) == 0x2080 && !(s && *s)) { if (++g_held_frames > 4) *f |= 4; }
    if (offered && g_play && !*s) { *s = 2; *f |= 0x404; g_play_frames = 0; g_play = 0; }
    else if (s && *s == 2 && ++g_play_frames > 100) {
      if (g_lingers == 3) g_play_frames = -1000000; else *s = g_lingers != 0;   /* 3: on for good */
      *f &= g_lingers == 3 ? ~4u : ~0x404u; if (g_lingers == 2) *f |= 4;
      if (g_play_passes) { *f |= 0x80; drop(ENABLED, 8, m->id_hash); }
    }
  }
}

/* --- the made-up story --- */

static uint64_t condition(uint32_t kind, uint32_t a, uint32_t b, uint32_t entry) {
  uint64_t c = take(0x40), list = take(32);
  MEM64(c) = LOAD + kind; MEM32(c + 8) = 1; MEM32(c + 0xC) = a; MEM32(c + 0x10) = b; MEM32(c + 0x14) = entry != 0;
  MEM64(c + 0x18) = list; MEM32(list) = entry;
  return c;
}
static const MissionInfo *g_plain, *g_hub, *g_contact, *g_time, *g_area, *g_lucia;

static void build(void) {
  memset((void *)HEAP, 0, g_heap ? g_heap - HEAP : 0);
  madvise((void *)LOAD, IMAGE, MADV_DONTNEED);
  g_heap = HEAP + 0x1000;
  g_paused = g_deny_writes = g_refuse_calls = g_never_offer = g_no_marker = g_writes = g_lock = g_play = g_other_version = g_held_frames = g_disk_broken = 0;
  g_at_place = 0; g_disk_len = 0; g_played_name = 0x072B3FF4u;
  g_plain = g_hub = g_contact = g_time = g_area = g_lucia = NULL;
  jump_to(0x6A55D70, fn_node); jump_to(0x6A56150, fn_mark); jump_to(0x6A56BA0, fn_unmark); jump_to(0x6CE9260, fn_content);
  jump_to(0x6B995B0, fn_who); jump_to(0x53E7EC0, fn_release); jump_to(0x6C2D6A0, fn_icon_add); jump_to(0x6C2E620, fn_icon_remove); jump_to(0x6C30D80, fn_way); jump_to(0x6C2F360, fn_way_off); jump_to(0x1040, fn_enter); jump_to(0x254BA0, fn_find); jump_to(0x6B98EB0, fn_me); jump_to(0x6A8B640, fn_move); jump_to(0x6CBAB40, fn_last_car); jump_to(0x6A7EA70, fn_exists); jump_to(0x6A7CD80, fn_wrecked); jump_to(0x6A7D970, fn_model); jump_to(0x6CCE300, fn_ground); jump_to(0x6BECBA0, fn_load); jump_to(0x6BF1680, fn_unload); jump_to(0x6CF8D50, fn_make); jump_to(0x6B99480, fn_play_as); jump_to(0x6BF0810, fn_switching); g_auto_off = g_switch_in = g_switch_no = g_switch_stuck = g_switched_n = g_switching_always = 0; g_switch_frames = 30; session_set_auto_switch(1); jump_to(0x6B8D6E0, fn_character); jump_to(0x6B8E320, fn_in_world); jump_to(0x6B8D780, fn_body); jump_to(0x6a7eb20, fn_where); g_partner_away = 0; g_partner_at[0] = 97; g_partner_at[1] = -184; g_partner_at[2] = 5; jump_to(0x33BD5A0, fn_wake); jump_to(0x23C1F80, fn_layer_off); jump_to(0x23C20A0, fn_layers); jump_to(0x23C0920, fn_causes); jump_to(0x23C0530, fn_open); jump_to(0xFF0, fn_leave); jump_to(SCRIPT_STEP, fn_step);
  MEM64(LOAD + SCRIPT_SLOT) = LOAD + SCRIPT_STEP;
  MEM32(LOAD + HOUR) = 13;
  uint64_t ped = take(0x100); float at[3] = {4, 8, 5}; memcpy((void *)(ped + 0x70), at, 12); *(int16_t *)(ped + 0x7C) = 3; *(int16_t *)(ped + 0x7E) = -6; MEM64(LOAD + PLAYER_PED) = ped; MEM32(ped + 0x50) = 0x3F800000;
  uint64_t pool = take(32); g_blips = take(BLIPS * STRIDE); MEM64(pool) = g_blips; MEM32(pool + 8) = STRIDE; MEM32(pool + 12) = BLIPS; MEM64(LOAD + 0xE685B98) = pool; g_our_icon = g_way = 0; g_icons_made = g_ways_set = 0;
  { uint64_t pool = take(0x40), info = take(0x80); g_cars_at = take(20 * CAR_STRIDE); g_car_states = take(100); MEM64(pool) = g_cars_at; MEM32(pool + 8) = CAR_STRIDE; MEM32(pool + 12) = 20; MEM64(pool + 0x20) = g_car_states; MEM64(LOAD + 0xD742FC0) = pool;
    MEM64(info + 0x60) = KIND; car_put(3, info, (float[3]){900, -700, 9}); g_car_gone = g_car_wrecked = g_busy = g_refuse_car = g_loaded = g_grounded = g_made_cars = 0; }
  new_table(0xAFAED98, 16); g_opened = g_no_calls_to_doors = 0;
  { uint64_t objects = take(0x40), first = take(100 * 0x100), states = take(400), small = take(0x60), big = take(0x60);
    MEM64(objects) = first; MEM32(objects + 8) = 0x100; MEM32(objects + 12) = 100; MEM64(objects + 0x20) = states; MEM32(objects + 0x28) = 0x80000000u; MEM64(LOAD + 0xDC08000) = objects;
    *(float *)(small + 0x40) = 1.2f; *(float *)(big + 0x40) = 6.0f;
    for (int i = 0; i < DOORS; i++) {
      uint64_t d = g_door[i] = take(0x100), o = g_object[i] = first + (uint64_t)(10 + i) * 0x100; uint32_t generation = 0x40000u * (uint32_t)(i + 1);
      MEM64(entry_of(0xAFAED98, 16, door_id(i), 8, 1) + 8) = d; MEM64(d + 0x10) = door_id(i); if (i == 1) MEM64(d + 0x18) = door_id(2);
      MEM32(d + 0x2C) = generation | (uint32_t)(10 + i); MEM32(states + 4 * (uint32_t)(10 + i)) = 0x80000000u | generation; MEM64(o + 0x20) = i == 1 || i == 2 ? big : small;
      float p[3] = {i == 5 ? 9.0f : 6.0f, 8, 5}; memcpy((void *)(o + 0x70), p, 12); *(int16_t *)(o + 0x7C) = i == 5 ? 9 : i == 2 ? 4 : 3; *(int16_t *)(o + 0x7E) = -6;
      MEM64(d + 0x40 + 8 * 13) = 0xFFFFFFFFull; MEM64(d + 0x40) = i == 3 ? 0x107000107FFFFFFull : 0x107000007FFFFFFull; MEM64(d + 0xB0) = 0x100000001ull;
      if (i != 4) MEM64(d + 0x40 + 8 * (2 + i % 5)) = 0x10007FFC1ull;
      MEM32(d + 0x34) = merged(d); } }
  new_table(RECORDS, 0xD0); new_table(DEFS, 16); new_table(STATUS, 16); new_table(ENABLED, 8); new_table(CONTACTS, 16);
  for (uint32_t k = 1; k < 9; k++) {
    uint64_t person = take(0x200), state = take(0x40);
    MEM64(entry_of(CONTACTS, 16, k * 0x9E3779B1u, 4, 1) + 8) = person;
    MEM64(person + 0x158) = state; MEM64(state) = LOAD + 0xA0B8530; MEM64(state + 0x20) = person;
  }
  for (int i = 0; i < g_mission_count; i++) {
    const MissionInfo *m = &g_missions[i];
    if (!m->in_engine) continue;
    uint64_t r = entry_of(RECORDS, 0xD0, m->key, 4, 1);
    MEM32(r + 0x18) = i % 9 == 8 ? 0x1 : i % 3 ? 0x181 : 0x1C1;
    if (!m->location_node) MEM64(r + 0x58) = take(0x40);
    else {
      uint64_t h = entry_of(RECORDS, 0xD0, m->location_node, 4, 1);
      if (!MEM64(h + 0x58)) { MEM64(h + 0x58) = take(0x40); MEM64(h + 0xA0) = take(40 * 64); MEM32(h + 0x98) = 64; MEM32(h + 0x18) |= i & 1; MEM32(MEM64(h + 0x58) + 0x2C) = blip_new(1, 2, 3); MEM32(MEM64(h + 0x58) + 0x38) = m->location_node; }
      MEM32(MEM64(h + 0xA0) + 40 * MEM32(h + 0x9C)++ + 0x20) = m->key;
    }
    if (!m->id_hash) continue;
    uint64_t d = take(0x100), list = take(64);
    MEM64(entry_of(DEFS, 16, m->id_hash, 8, 1) + 8) = d; memcpy((void *)d, m->content_id, 16); MEM32(d + 0x10) = m->key; memcpy((void *)(d + 0x30), m->position, 12); MEM64(d + 0x80) = list;
    int n = 0;
    MEM64(list + 8 * n++) = condition(0xA06AAA0, 0, 0, 0);
    if (m->character[0]) MEM64(list + 8 * n++) = condition(0xA06A820, 0, 0, m->character[0] == 'J' ? JASON : LUCIA);
    int done = MEM32(r + 0x18) >> 7 & 1;
    int kind = done && !m->location_node && m->character[0] != 'L' ? i % 7 : 0;
    if (kind == 1) { MEM64(list + 8 * n++) = condition(0xA069790, 0, 0, 0x9E3779B1u); if (!g_contact) g_contact = m; }
    if (kind == 2 && !g_time) { MEM64(list + 8 * n++) = condition(0xA0698D0, 20, 5, 0); g_time = m; }
    if (kind == 3 && !g_area) { MEM64(list + 8 * n++) = condition(0xA069650, 0, 0, 0); g_area = m; }
    if (kind == 4 && !g_plain) g_plain = m;
    if (done && m->location_node && m->character[0] != 'L' && !g_hub) g_hub = m;
    if (done && m->character[0] == 'L' && !g_lucia) g_lucia = m;
    MEM32(d + 0x88) = n;
  }
  /* The strangers: the program has to find all this itself. One has no record, one no definition, one two of them. */
  for (int i = g_known_count; i < g_mission_count; i++) {
    const MissionInfo *m = &g_missions[i];
    int n = 0, way = i - g_known_count;
    if (way != 1) MEM32(entry_of(RECORDS, 0xD0, m->key, 4, 1) + 0x18) = way == 4 ? 1 : 0x181;
    if (way != 1 && way != 5) MEM64(entry_of(RECORDS, 0xD0, m->key, 4, 1) + 0x58) = take(0x40);
    if (way == 5) { uint64_t h = entry_of(RECORDS, 0xD0, g_hub->location_node, 4, 0); MEM32(MEM64(h + 0xA0) + 40 * MEM32(h + 0x9C)++ + 0x20) = m->key; }
    for (int copy = 0; copy < (way == 2 ? 0 : way == 3 ? 2 : 1); copy++) {
      uint64_t d = take(0x100), list = take(64), id[2] = {m->key * 0x9E3779B97F4A7C15ull, (uint64_t)copy + 1}; float at[3] = {100.0f + way, -50, 7};
      MEM64(entry_of(DEFS, 16, engine_id_hash((uint8_t *)id), 8, 1) + 8) = d; memcpy((void *)d, id, 16); MEM32(d + 0x10) = m->key; memcpy((void *)(d + 0x30), at, 12); MEM64(d + 0x80) = list;
      MEM64(list + 8 * n++) = condition(0xA06AAA0, 0, 0, 0); if (way % 4 == 2) MEM64(list + 8 * n++) = condition(0xA06A820, 0, 0, way % 8 == 2 ? JASON : LUCIA);
      MEM32(d + 0x88) = n;
    }
  }
  assert(g_plain && g_hub && g_contact && g_time && g_area && g_lucia);
}

/* Everything of the story that a replay may touch, in one number. */
static uint64_t story(void) {
  uint64_t h = 1469598103934665603ull;
  for (int i = 0; i < g_mission_count; i++) {
    const MissionInfo *m = &g_missions[i];
    uint64_t v[4] = {flags(m->key) ? *flags(m->key) : 0, m->id_hash ? enabled(m) : 0, m->location_node ? *flags(m->location_node) : 0, m->id_hash && status(m) ? *status(m) + 1 : 0};
    for (int k = 0; k < 4; k++) h = (h ^ v[k]) * 1099511628211ull;
  }
  for (uint32_t k = 1; k < 9; k++) h = (h ^ MEM8(contact_state(k * 0x9E3779B1u) + 0x12)) * 1099511628211ull;
  return h;
}

/* --- the checks --- */

static int run_until(Phase p, int seconds) {
  for (int i = 0; i < seconds * 10; i++) { if (session_phase() == p) return 1; sleep_ms(100); session_tick(); }
  return session_phase() == p;
}
static uint64_t start_game(void) {
  build();
  assert(stub_install() == 0);
  session_begin();
  sleep_ms(500); assert(stub_alive() || (sleep_ms(50), stub_alive()));
  return story();
}
static void want(const MissionInfo *m) { if (session_start(m->key) != 0) { printf("%s: %s\n", m->title, last_error()); abort(); } }
static void refused(const MissionInfo *m, const char *why) {
  uint64_t was = story(); int writes = g_writes;
  assert(session_start(m->key) == -1); assert(strstr(last_error(), why)); assert(session_phase() == PHASE_IDLE && story() == was && !g_disk_len);
  assert(g_writes - writes <= 40);              /* at most the questions who is played and where the other one is */
}
static int g_own_way;
static void back(uint64_t was, const char *what) {
  if (!run_until(PHASE_IDLE, 120)) { printf("%s: stuck in phase %d: %s\n", what, session_phase(), session_text()); abort(); }
  sleep_ms(3000);
  if (story() != was) { printf("%s: the story is not as before\n", what); abort(); }
  assert(!g_disk_len && !g_our_icon && (!g_way || g_own_way)); g_own_way = 0;
  printf("ok  %s: %s\n", what, session_text());
}
static void play(int passes) { g_play = 1; g_play_passes = passes; assert(run_until(PHASE_PLAYING, 30)); }

static void test_install(void) {
  uint8_t zero[STUB_ROOM] = {0};
  build();
  g_other_version = 1; assert(stub_install() == -1 && !g_writes); puts("ok  another version: nothing written");
  build(); MEM8(LOAD + STUB_AT + 100) = 1; assert(stub_install() == -1 && !g_writes);
  build(); MEM8(LOAD + MAILBOX_AT + 0x60) = 1; assert(stub_install() == -1 && !g_writes && !stub_wait(1, 0));
  build(); assert(!stub_wait(0, 0) && stub_wait(1, 0) && stub_wait(1, BEGIN_WAIT_MS - 1) && !stub_wait(1, BEGIN_WAIT_MS) && !g_writes); puts("ok  place in use: nothing written");
  build(); MEM64(LOAD + SCRIPT_SLOT) = 0x123456789000; assert(stub_install() == -1 && !g_writes); puts("ok  another mod's hook: nothing written");
  for (int with = 0; with < 10; with++) {         /* VIModLoader on the script slot, as it leaves the game */
    build();
    uint64_t block = (take(0x8000) + 0x3FFF) & ~0x3FFFull, fn = block + 0x1240, left = LOAD + MAILBOX_AT + 0x80, code = left + 0x80;
    static const uint8_t start[20] = {0x55, 0x48, 0x89, 0xe5, 0x50, 0x57, 0x56, 0x52, 0x51, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53, 0x53, 0x48, 0xbb};
    MEM32(block) = 0x54534856; MEM64(block + 424) = 0x1240; MEM64(block + 432) = LOAD + SCRIPT_STEP;
    uint8_t to[12] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0}; void *other = (void *)fn_other_mod; memcpy(to + 2, &other, 8); memcpy((void *)fn, to, 12);
    g_other_next = LOAD + SCRIPT_STEP;
    if (with) { MEM64(left) = 3; memset((void *)(left + 8), 0x77, 80); memset((void *)code, 0x66, 140); memcpy((void *)code, start, 20); MEM64(code + 20) = left; }
    if (with == 2) MEM8(LOAD + MAILBOX_AT + 8) = 1;
    if (with == 3) MEM64(LOAD + 0xA346718) = code;
    if (with == 4) MEM64(left) = 2;
    if (with == 5) MEM8(code + 5) = 1;
    if (with == 6) MEM64(block + 432) = LOAD + 0x123456;
    if (with == 7) MEM64(block + 424) = 0x1000;
    if (with == 8) MEM32(block) = 1;
    if (with == 9) MEM64(left) = 1;           /* asked for, never fetched */
    int begun = with == 1 || with == 3 || with == 4 || with >= 6; /* only its code is there, done or not */
    assert(stub_wait(0, 0) == begun && stub_wait(0, BEGUN_WAIT_MS - 1) == begun && !stub_wait(1, BEGUN_WAIT_MS) && !g_writes);
    if (with == 3 || with == 4) assert(stub_install() == -1 && !g_writes); /* the game may still be in it */
    MEM64(LOAD + SCRIPT_SLOT) = fn; assert(!stub_wait(1, 0));
    if (with > 1 && with != 9) { assert(stub_install() == -1 && !g_writes && MEM64(LOAD + SCRIPT_SLOT) == fn); continue; }
    assert(stub_install() == 0 && MEM64(LOAD + SCRIPT_SLOT) == LOAD + STUB_AT); sleep_ms(200);
    assert(stub_alive() || (sleep_ms(50), stub_alive())); assert(stub_install() == 0 && stub_remove() == 0 && MEM64(LOAD + SCRIPT_SLOT) == fn);
    sleep_ms(200); assert(stub_install() == 0);
    assert(stub_remove() == 0);
  }
  for (int state = 0; state < 4; state++) {      /* it began, never came, and is given up */
    static const uint8_t start[20] = {0x55, 0x48, 0x89, 0xe5, 0x50, 0x57, 0x56, 0x52, 0x51, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53, 0x53, 0x48, 0xbb};
    build();
    uint64_t left = LOAD + MAILBOX_AT + 0x80, code = left + 0x80;
    MEM64(left) = (uint64_t)state; memcpy((void *)code, start, 20); MEM64(code + 20) = left;
    assert(stub_wait(1, 0) && !stub_wait(1, BEGUN_WAIT_MS));
    if (state == 2) { assert(stub_install() == -1 && !g_writes); continue; }
    assert(stub_install() == 0 && MEM64(LOAD + SCRIPT_SLOT) == LOAD + STUB_AT); sleep_ms(200); assert(stub_remove() == 0 && MEM64(LOAD + SCRIPT_SLOT) == LOAD + SCRIPT_STEP);
  }
  puts("ok  VIModLoader: in front of it, it is still called, and anything unlike it is refused");
  build(); g_deny_writes = 1; assert(stub_install() == -1 && MEM64(LOAD + SCRIPT_SLOT) == LOAD + SCRIPT_STEP); puts("ok  memory that takes nothing: the hook is not set");
  build(); assert(stub_install() == 0); sleep_ms(200); assert(stub_install() == 0); assert(stub_remove() == 0);
  assert(MEM64(LOAD + SCRIPT_SLOT) == LOAD + SCRIPT_STEP && !memcmp((void *)(LOAD + STUB_AT), zero, STUB_ROOM) && !memcmp((void *)(LOAD + MAILBOX_AT), zero, 0x130));
  sleep_ms(200); assert(stub_install() == 0); puts("ok  in, found again, out without a trace, in again");
  g_other_next = LOAD + STUB_AT; MEM64(LOAD + SCRIPT_SLOT) = (uint64_t)fn_other_mod;
  sleep_ms(200); assert(stub_remove() == 1); assert(stub_install() == 0); sleep_ms(200); assert(stub_alive() || (sleep_ms(50), stub_alive())); puts("ok  another mod on top: ours stays and works");
}

static void test_doors(void) {
  DoorCount c; uint8_t was[DOORS][0x100];
  start_game();
  for (int i = 0; i < DOORS; i++) memcpy(was[i], (void *)g_door[i], 0x100);
  assert(doors_unlock_near(DOORS_STORY, &c) == 0); assert(c.near == 5 && c.unlocked == 3 && c.held == 1 && g_opened == 2);
  for (int i = 0; i < 3; i++) assert(!(MEM32(g_door[i] + 0x34) & 1));
  assert(MEM32(g_door[3] + 0x34) & 1 && MEM32(g_door[5] + 0x34) & 1);
  assert(MEM32(g_door[0] + 0x34) == 0x1070000);                  /* unlocked, and swings as the map says */
  MEM64(g_door[0] + 0x40 + 24) = 0x100000001ull; MEM32(g_door[0] + 0x34) |= 1; assert(doors_unlock_near(DOORS_STORY, &c) == 0 && c.unlocked == 1);   /* locked again by the game */
  for (int i = 0; i < 50; i++) { sleep_ms(100); session_tick(); }
  assert(!(MEM32(g_door[0] + 0x34) & 1));                        /* not while the player is near */
  assert(!memcmp(was[3], (void *)g_door[3], 0x100));             /* locked by the map itself: not touched */
  MEM64(g_door[3] + 0x40 + 64) = 0x100000001ull; fn_layers(g_door[3]); g_opened = 0;   /* and by a script */
  assert(doors_unlock_near(DOORS_FORCE, &c) == 0 && c.unlocked == 1 && !c.held && MEM32(g_door[3] + 0x34) == 0x1070000 && g_opened == 5);
  MEM64((uint64_t)was[3] + 0x40 + 64) = MEM64(g_door[3] + 0x40 + 64);      /* the script's lock does not come back */
  *(int16_t *)(MEM64(LOAD + PLAYER_PED) + 0x7C) = 40; g_door[2] = 0;                                                             /* away, and one has left the world */
  for (int i = 0; i < 50; i++) { sleep_ms(100); session_tick(); }
  for (int i = 0; i < DOORS; i++) if (i != 2) { MEM8(g_door[i] + 0x22) = was[i][0x22]; if (memcmp(was[i], (void *)g_door[i], 0x100)) { printf("door %d is not as it was\n", i); abort(); } }
  g_no_calls_to_doors = 1; for (int i = 0; i < 50; i++) { sleep_ms(100); session_tick(); }
  puts("ok  doors: unlocked near you, big ones opened, one that is held stays, all as before once you are away");
  start_game(); { float a[3], b[3]; MEM32(MEM64(LOAD + PLAYER_PED) + 0x50) = 0x3F800000; assert(engine_player(a) == 0 && doors_step() == 0 && engine_player(b) == 0 && g_moved == 1 && g_partner_moved == 1 && !strcmp(doors_step_text(), "Moved you and your partner 2 m ahead.") && g_partner_at[0] == a[0] + 2 && fabsf(g_partner_at[1] - a[1] + .6f) < .01f && g_partner_at[2] == a[2]); assert(b[0] == a[0] + 2 && b[1] == a[1] && b[2] == a[2]);
    MEM32(MEM64(LOAD + PLAYER_PED) + 0x50) = 0; assert(doors_step() == -1 && g_moved == 1); } puts("ok  a step ahead");
  for (int way = 0; way < 4; way++) { float b[3]; start_game(); g_moved = g_partner_moved = 0; MEM32(MEM64(LOAD + PLAYER_PED) + 0x50) = 0x3F800000;
    if (way == 0) { g_partner_at[0] += 20; } if (way == 1) { float me[3]; assert(engine_player(me) == 0); memcpy(g_partner_at, me, 12); g_partner_at[2] += 3; } g_partner_away = way == 2; if (way == 3) { g_paused = 1; sleep_ms(500); }
    int asked = doors_step(); if (way == 3) { assert(asked == 1 && !g_moved && !g_partner_moved); continue; }
    assert(asked == 0 && g_moved == 1 && !g_partner_moved && !strcmp(doors_step_text(), "Moved you 2 m ahead.") && engine_player(b) == 0); }
  g_moved = 1; g_partner_moved = 0;
  puts("ok  a step alone: the partner is far, on another floor or not there; none in a pause");
  start_game(); { float a[3]; assert(engine_player(a) == 0 && doors_bring_partner() == 0 && g_partner_moved == 1 && g_partner_at[0] == a[0] + 1 && g_partner_at[1] == a[1] && g_partner_at[2] == a[2]);
    g_partner_at[0] += 500; assert(doors_bring_partner() == -1); g_partner_at[0] -= 500; g_partner_away = 1; assert(doors_bring_partner() == -1 && g_partner_moved == 1); g_partner_away = 0; g_played_name = 0xD058819F; assert(doors_bring_partner() == 0 && g_partner_moved == 2 && g_moved == 1); } puts("ok  the partner comes, from near only");
  { float a[3], b[3];
    start_game(); assert(engine_player(a) == 0 && car_bring() == 0 && g_grounded == 1 && !g_made_cars); car_at(3, b); assert(fabsf(b[0] - a[0] - 6) < .01f && fabsf(b[1] - a[1]) < .01f && strstr(car_text(), "Your car is"));
    car_put(3, MEM64(g_cars_at + 3 * CAR_STRIDE + 0x20), a); assert(car_bring() == -1 && strstr(last_error(), "already"));
    for (int way = 0; way < 2; way++) { start_game(); g_car_gone = way; g_car_wrecked = !way; g_busy = 5; if (way) { MEM32(g_car_states + 12) = 0; }
      assert(car_bring() == 0 && g_made_cars == 1 && !g_loaded && !g_grounded && strstr(car_text(), "a new one")); car_at(7, b); assert(fabsf(b[0] - a[0] - 6) < .01f && fabsf(b[2] - a[2] + .9f) < .01f);
      assert(car_bring() == -1 && g_made_cars == 1 && strstr(last_error(), "like yours")); }
    start_game(); g_car_gone = 1; g_busy = 1000; assert(car_bring() == -1 && !g_loaded && strstr(last_error(), "did not make"));
    g_busy = 0; g_refuse_car = 1; assert(car_bring() == -1 && !g_loaded && !g_made_cars);
    start_game(); g_paused = 1; sleep_ms(500); assert(car_bring() == 1); }
  puts("ok  your car comes, or a new one when it is wrecked or gone");
  start_game(); assert(doors_unlock_near(DOORS_ROOM, &c) == 0 && c.unlocked == 3 && g_opened == 3 && MEM32(g_door[3] + 0x34) & 1); puts("ok  the room's own door is opened, not one the map has locked");
  start_game(); g_paused = 1; sleep_ms(500); assert(doors_unlock_near(DOORS_STORY, &c) == 1); g_paused = 0; sleep_ms(200); assert(doors_unlock_near(DOORS_STORY, &c) == 0); puts("ok  doors in a pause");
  start_game(); MEM32(LOAD + 0xAFAED98) = 77; assert(doors_unlock_near(DOORS_STORY, &c) == -1); puts("ok  no list of doors: nothing touched");
}

/* The menu in the game, as its side of core/menu_link.h does it. */
static struct menu_link *menu_comes(void) {
  g_menu_at = take(sizeof(struct menu_link));
  struct menu_link *menu = (struct menu_link *)g_menu_at;
  memset(menu, 0, sizeof(*menu)); menu->magic = MENU_LINK_MAGIC;
  MEM64(LOAD + MENU_LINK_AT) = g_menu_at;
  return menu;
}
static void rounds(int n, int world) { while (n--) { sleep_ms(100); if (world) session_tick(); menu_link_tick(world, "Waiting."); } }
static int menu_asks(struct menu_link *menu, uint32_t what, uint32_t key) {
  assert(menu->answered == menu->asked);
  menu->what = what; menu->key = key; menu->asked++; rounds(1, 1);
  assert(menu->answered == menu->asked && menu->answer[0]);
  return (int)menu->ok;
}
static void check_menu(void) {
  uint64_t was = start_game(); uint32_t beat, list, count = 0;
  menu_link_forget(); rounds(30, 1);                                                     /* no menu: nothing happens */
  struct menu_link *menu = menu_comes();
  menu->asked = 7; menu->what = MENU_REPLAY; menu->key = g_plain->key; rounds(30, 1);    /* asked while nobody was there */
  assert(session_phase() == PHASE_IDLE && menu->answered == 7 && !menu->ok && menu->world == 1 && menu->phase == PHASE_IDLE && !strcmp(menu->state, session_text()));
  for (int i = 0; i < g_mission_count; i++) if (session_offered(&g_missions[i]) == 1) { assert(menu->missions[count].key == g_missions[i].key && menu->missions[count].chapter == g_missions[i].chapter && menu->missions[count].chapter <= SIDE && !strcmp(menu->missions[count].title, g_missions[i].title)); count++; }
  assert(count > 50 && menu->count == count && menu->list);
  beat = menu->beat; list = menu->list; rounds(100, 1); assert(menu->beat == beat + 100 && menu->list == list);
  assert(menu_asks(menu, MENU_REPLAY, g_plain->key) && session_mission() == g_plain && !strcmp(menu->mission, g_plain->title) && menu->phase != PHASE_IDLE);
  assert(!menu_asks(menu, MENU_REPLAY, g_plain->key) && !strcmp(menu->answer, last_error()));
  rounds(100, 1); assert(menu->phase == PHASE_READY && menu->count == count && menu_asks(menu, MENU_UNFINISHED, 1)); rounds(20, 1);     /* in the middle of a replay */
  { int more = 0, own = 0; for (uint32_t i = 0; i < menu->count; i++) { more += menu->missions[i].state != MENU_CAN_REPLAY; own += menu->missions[i].key == g_plain->key && menu->missions[i].state == MENU_CAN_REPLAY; } assert(more > 10 && menu->count == count + (uint32_t)more && own == 1); }
  assert(menu_asks(menu, MENU_UNFINISHED, 0)); rounds(20, 1); assert(menu->count == count); list = menu->list;
  assert(menu_asks(menu, MENU_FAVORITE, g_plain->key)); rounds(2, 1); for (uint32_t i = 0; i < count; i++) assert(!(menu->missions[i].marks & MENU_MARK_FAVORITE) == (menu->missions[i].key != g_plain->key));
  assert(menu_asks(menu, MENU_NO_FAVORITE, g_plain->key)); rounds(2, 1); for (uint32_t i = 0; i < count; i++) assert(!(menu->missions[i].marks & MENU_MARK_FAVORITE)); list = menu->list;
  rounds(100, 1); assert(menu->phase == PHASE_READY && menu->count == count && menu->list == list);
  assert(menu_asks(menu, MENU_CANCEL, 0)); rounds(1500, 1); back(was, "started and cancelled in the menu"); assert(!menu->mission[0] && menu->phase == PHASE_IDLE);
  assert(menu_asks(menu, MENU_DOORS, 0) && strstr(menu->answer, "near you")); assert(menu_asks(menu, MENU_STEP, 0)); assert(menu_asks(menu, MENU_PARTNER, 0)); assert(menu_asks(menu, MENU_CAR, 0));
  { uint32_t before = menu->count; assert(!menu->unfinished && menu_asks(menu, MENU_UNFINISHED, 1) && menu->unfinished == 1 && g_unfinished_on); for (int i = 0; i < 100; i++) { sleep_ms(100); session_tick(); menu_link_tick(1, ""); } assert(menu->count > before && menu_asks(menu, MENU_UNFINISHED, 0) && !menu->unfinished); for (int i = 0; i < 100; i++) { sleep_ms(100); session_tick(); menu_link_tick(1, ""); } assert(menu->count == before); }
  assert(menu->auto_switch == 1 && menu_asks(menu, MENU_AUTO_SWITCH, 0) && !menu->auto_switch && g_auto_off && menu_asks(menu, MENU_AUTO_SWITCH, 1) && menu->auto_switch && !g_auto_off);
  assert(!menu_asks(menu, 99, 0)); g_paused = 1; sleep_ms(500); assert(!menu_asks(menu, MENU_STEP, 0) && strstr(menu->answer, "paused")); g_paused = 0;
  menu->what = MENU_REPLAY; menu->key = g_plain->key; menu->asked++; rounds(1, 0); assert(!menu->ok && menu->answered == menu->asked && !menu->world && !strcmp(menu->answer, "Waiting."));
  menu_link_forget(); list = menu->list; rounds(20, 1); assert(menu->list && menu->list != list && menu->count == count);   /* a newer copy of the program */
  *(uint64_t *)menu = 5; menu_link_forget(); rounds(30, 1); MEM64(LOAD + MENU_LINK_AT) = 0x123456789ull; rounds(30, 1); MEM64(LOAD + MENU_LINK_AT) = 0x5000000000ull; rounds(30, 1);
  MEM64(LOAD + MENU_LINK_AT) = 0; g_menu_at = 0; menu_link_forget();
  puts("ok  the menu in the game: list, replay, cancel, help, answers, an old request, another menu's address");
}

static int g_lines[2], g_ended;
static int tell(void *to, const char *line) { assert(to == &g_ended && line[strlen(line) - 1] == '\n'); g_lines[line[0] == 'R']++; return --g_ended == 0; }
static void counts(const MissionInfo *m) { if (!status(m)) MEM64(entry_of(STATUS, 16, m->id_hash, 8, 1) + 8) = take(32); *status(m) = 1; }
/* Strangers and side jobs: only named in our list, the rest comes from the game. */
static void check_side(void) {
  uint64_t was = start_game();
  int more = g_mission_count - g_known_count, there = 0;
  for (int i = 0; i < more; i++) there += side(i)->id_hash != 0;
  assert(more > 70 && there == more - 3 && !side(1)->id_hash && !side(2)->id_hash && !side(3)->id_hash);
  refused(side(1), "no data"); assert(*flags(side(2)->key) & 0x80 && *flags(side(3)->key) & 0x80); for (int i = 2; i < 4; i++) refused(side(i), "no data");
  refused(side(4), "not finished"); assert(side(4)->id_hash);
  assert(side(5)->location_node == g_hub->location_node && !side(6)->location_node && !strcmp(side(6)->character, "Lucia") && !strcmp(side(10)->character, "Jason") && !side(7)->character[0]);
  want(side(7)); assert(run_until(PHASE_READY, 20)); { float at[3]; memcpy(at, (void *)(g_blips + (g_way >> 8) * STRIDE + 0xD0), 12); assert(at[0] == 107 && at[1] == -50); } play(1); back(was, "a stranger's mission");
  was = start_game(); want(side(5)); play(1); back(was, "a stranger's mission at a place");
  was = start_game(); want(side(7)); play(1); session_begin(); back(was, "a stranger's mission, started anew in the middle");
  start_game(); { const MissionInfo *m = side(8); g_last_note[0] = 0;
    for (int i = 0; i < 50; i++) { counts(m); sleep_ms(20); session_tick(); }
    assert(!strstr(g_last_note, "still running")); counts(m); assert(session_start(m->key) == -1 && strstr(last_error(), m->title)); counts(m); want(g_plain); assert(session_cancel() == 0); }
  for (int how = 1; how < 3; how++) {
    was = start_game(); g_lingers = how; want(side(7)); play(1); assert(run_until(PHASE_RESTORING, 40)); g_lingers = 0; assert(run_until(PHASE_WATCHING, 20) && *flags(side(7)->key) & 0x80); drop(STATUS, 16, side(7)->id_hash); back(was, "passed, but the stranger still counts as running");
  }
  was = start_game(); g_lingers = 1; want(g_plain); play(1); assert(run_until(PHASE_RESTORING, 40)); g_lingers = 0; assert(run_until(PHASE_WATCHING, 20)); drop(STATUS, 16, g_plain->id_hash); back(was, "a story mission passed, still ready to be played");
  was = start_game(); g_lingers = 1; want(g_plain); play(0); sleep_ms(4000); session_tick(); assert(session_phase() == PHASE_PLAYING && session_cancel() == 0); g_lingers = 0; assert(run_until(PHASE_WATCHING, 20)); drop(STATUS, 16, g_plain->id_hash); back(was, "not really on: one cancel is enough");
  was = start_game(); g_lingers = 3; want(side(7)); play(0); assert(!run_until(PHASE_RESTORING, 200));
  assert(session_cancel() == -1 && strstr(last_error(), "cancel again")); sleep_ms(300); assert(session_cancel() == -1); sleep_ms(70000); assert(session_cancel() == -1); sleep_ms(2500); assert(session_cancel() == 0 && run_until(PHASE_WATCHING, 20)); g_lingers = 0; drop(STATUS, 16, side(7)->id_hash); back(was, "failed, still counts as running: ended by hand");
  was = start_game(); g_lingers = 3; want(g_plain); play(1); assert(!run_until(PHASE_RESTORING, 200)); assert(session_cancel() == -1); sleep_ms(2500); assert(session_cancel() == 0 && strstr(g_last_note, "GTA Replay")); g_lingers = 0; assert(run_until(PHASE_WATCHING, 20)); drop(STATUS, 16, g_plain->id_hash); back(was, "a story mission, ended by hand");
  start_game(); g_lingers = 2; want(side(7)); play(0); sleep_ms(4000); session_tick(); session_cancel(); sleep_ms(2500); assert(session_cancel() == 0 && run_until(PHASE_IDLE, 60) && strstr(session_text(), "has not cleared it away") && !g_disk_len && *flags(side(7)->key) & 0x80 && !(*flags(side(7)->key) & 4)); g_lingers = 0; puts("ok  over, but held and running for good: ended by hand, let go, and said so");
  start_game(); counts(g_plain); want(g_hub); assert(session_cancel() == 0 && run_until(PHASE_IDLE, 60)); counts(g_plain); *status(g_plain) = 2; assert(session_start(g_hub->key) == -1 && strstr(last_error(), g_plain->title));
  counts(g_plain); *flags(g_plain->key) |= 0x400; assert(session_start(g_hub->key) == -1);
  puts("ok  a story mission that is over or only ready does not hold up the others, one that is on does");
  puts("ok  a stranger who counts as running does not hold up the others");
  start_game(); g_ended = 1 << 30; assert(missions_tell(tell, &g_ended) == 0 && g_lines[0] >= 100 + more - 2 && g_lines[1] >= 100 + more - 1); g_ended = 3; g_lines[0] = g_lines[1] = 0; assert(missions_tell(tell, &g_ended) == 0 && g_lines[0] == 3);
  start_game(); want(side(7)); assert(run_until(PHASE_READY, 20)); { uint32_t groups = MEM32(LOAD + DEFS); MEM32(LOAD + DEFS) = 77; assert(missions_find() == -1 && !side(7)->id_hash); session_begin(); assert(session_phase() == PHASE_IDLE && g_disk_len); MEM32(LOAD + DEFS) = groups; session_begin(); assert(side(7)->id_hash && session_phase() == PHASE_RESTORING && run_until(PHASE_IDLE, 60) && !g_disk_len); }
  puts("ok  tables that can't be read: the replay is put back later");
  start_game(); for (int i = 0; i < g_known_count; i++) assert(g_missions[i].title && (g_missions[i].chapter != SIDE));
}

/* The list with every mission in it, and none of the added ones can be started. */
static int state_in(const Listed *l, int n, const MissionInfo *m) { for (int i = 0; i < n; i++) if (l[i].info == m) return l[i].state; return -1; }
static void check_unfinished(void) {
  static Listed few[MENU_MISSIONS], all[MENU_MISSIONS];
  start_game(); assert(!session_unfinished()); int n = session_list(few, MENU_MISSIONS), added = 0;
  for (int i = 0; i < n; i++) assert(few[i].state == LISTED_REPLAY && session_offered(few[i].info) == 1);
  assert(session_set_unfinished(1) == 0 && g_unfinished_on); int m = session_list(all, MENU_MISSIONS); assert(m > n && m < MENU_MISSIONS);
  for (int i = 0; i < n; i++) assert(state_in(all, m, few[i].info) == LISTED_REPLAY);
  assert(state_in(all, m, side(4)) == LISTED_UNFINISHED && state_in(all, m, side(1)) != LISTED_REPLAY && state_in(all, m, side(2)) != LISTED_UNFINISHED);
  for (int i = 0; i < m; i++) { if (all[i].state == LISTED_REPLAY) continue; added++; refused(all[i].info, all[i].state == LISTED_UNFINISHED ? "Not finished yet" : "no data");
    for (int k = 0; k < m; k++) if (k != i && all[i].info->chapter != SIDE && all[k].state != LISTED_UNFINISHED) assert(strcmp(all[k].info->title, all[i].info->title)); }
  assert(added == m - n); for (int i = 0; i < g_mission_count; i++) { int there = 0; for (int k = 0; k < m; k++) there |= !strcmp(all[k].info->title, g_missions[i].title); assert(there); }
  assert(session_list(all, 5) == 5); g_disk_broken = 1; assert(session_set_unfinished(0) == -1); g_disk_broken = 0; assert(session_set_unfinished(0) == 0 && session_list(all, MENU_MISSIONS) == n);
  printf("ok  every title is in the long list: %d can be replayed, %d more with a warning or refused\n", n, added);
}

/* An unfinished mission: a warning, then the same as a replay, but passing it counts. */
static void early(const MissionInfo *m) { assert(session_start(m->key) == -1 && strstr(last_error(), "separate slot") && !g_disk_len); sleep_ms(2500); want(m); }
static void check_early(void) {
  const MissionInfo *m = NULL; uint64_t was = start_game();
  for (int i = 0; i < g_known_count && !m; i++) if (g_missions[i].id_hash && g_missions[i].in_engine && !(*flags(g_missions[i].key) & 0x80) && g_missions[i].character[0] != 'L') m = &g_missions[i];
  assert(m); refused(m, "Turn on"); session_set_unfinished(1);
  refused(m, "Not finished yet"); sleep_ms(500); refused(m, "Not finished yet"); sleep_ms(301000); refused(m, "Not finished yet"); sleep_ms(2500); refused(side(4), "Not finished yet"); refused(m, "Not finished yet");
  puts("ok  not finished: a warning, not by a double press, not after a long time, not for another one");
  start_game(); uint32_t before = *flags(m->key); was = story();
  early(m); play(0); assert(strstr(session_text(), "If you quit") && strstr(session_text(), m->title) && strstr(g_last_note, "Playing ") && strstr(g_last_note, m->title)); back(was, "not finished: failed or quit");
  was = start_game(); early(m); assert(run_until(PHASE_READY, 60) && session_cancel() == 0); back(was, "not finished: canceled");
  was = start_game(); early(m); play(1); assert(run_until(PHASE_IDLE, 120) && strstr(session_text(), "counts as finished") && strstr(g_last_note, "manual save") && !g_disk_len); sleep_ms(3000);
  assert(*flags(m->key) == (before | 0x80)); *flags(m->key) = before; assert(story() == was); *flags(m->key) |= 0x80; assert(session_offered(m) == 1); puts("ok  not finished: passed, it counts, everything else is back");
  was = story(); want(m); play(1); back(was, "and it is replayed like the others");
  was = start_game(); early(m); play(0); session_begin(); assert(strstr(session_text(), "still running")); back(was, "not finished: started anew in the middle, then failed");
  was = start_game(); early(m); play(1); while (!(*flags(m->key) & 0x80)) { sleep_ms(20); } session_begin(); assert(run_until(PHASE_IDLE, 60) && strstr(session_text(), "counts as finished") && *flags(m->key) == (before | 0x80)); puts("ok  not finished: started anew after it was passed");
  start_game(); entry_of(ENABLED, 8, m->id_hash, 8, 1); *flags(m->key) |= 1; *flags(m->key) &= ~0x400u; int ways = g_ways_set; assert(session_start(m->key) == -1 && strstr(last_error(), "open right now") && g_ways_set == ways + 1 && !g_disk_len && session_phase() == PHASE_IDLE); puts("ok  not finished, but open in the story: the way there, no change");
  start_game(); early(side(4)); play(1); assert(run_until(PHASE_IDLE, 120) && *flags(side(4)->key) & 0x80); puts("ok  a stranger's mission not finished: passed, it counts");
  start_game(); int n = 0; for (int i = 0; i < g_mission_count; i++) if (g_missions[i].id_hash && g_missions[i].in_engine && !(*flags(g_missions[i].key) & 0x80)) { was = story(); if (session_start(g_missions[i].key) != 0) { sleep_ms(2500); if (session_start(g_missions[i].key)) { printf("%s: %s\n", g_missions[i].title, last_error()); abort(); } } g_at_place = g_missions[i].key; play(0); g_at_place = 0; assert(run_until(PHASE_IDLE, 120)); sleep_ms(3000); assert(story() == was); n++; }
  printf("ok  %d missions not finished, each started and quit: the story the same after each\n", n); session_set_unfinished(0);
}

static void check_favorites(void) {
  const char *said; g_disk_broken = 1; assert(!favorites_has(g_plain->key) && action_do(MENU_FAVORITE, g_plain->key, &said) == -1 && strstr(said, "could not be read")); g_disk_broken = 0;
  g_favorites[0] = side(7)->key; g_favorites[1] = 0x1234; g_favorites_n = 2; assert(favorites_has(side(7)->key) && !favorites_has(g_plain->key));   /* from an earlier run, with one that is gone */
  uint64_t was = start_game(); assert(action_do(MENU_FAVORITE, g_plain->key, &said) == 0 && action_do(MENU_FAVORITE, g_plain->key, &said) == 0 && favorites_has(g_plain->key) && g_favorites_n == 3 && g_favorites[2] == g_plain->key && story() == was);
  assert(action_do(MENU_FAVORITE, 0x99, &said) == -1 && action_do(MENU_NO_FAVORITE, 0x99, &said) == 0 && g_favorites_n == 3);
  assert(action_do(MENU_NO_FAVORITE, side(7)->key, &said) == 0 && g_favorites_n == 2 && g_favorites[0] == 0x1234 && g_favorites[1] == g_plain->key && !favorites_has(side(7)->key));
  g_disk_broken = 1; assert(action_do(MENU_NO_FAVORITE, g_plain->key, &said) == -1 && favorites_has(g_plain->key) && action_do(MENU_FAVORITE, g_hub->key, &said) == -1 && !favorites_has(g_hub->key)); g_disk_broken = 0;
  assert(action_do(MENU_NO_FAVORITE, g_plain->key, &said) == 0 && g_favorites_n == 1); puts("ok  favorites: kept, taken out, unknown ones left alone, a file that fails");
}

/* Random events: definitions of one class, some allowed now. */
static uint64_t event(int i, float x, float y, int on) {
  uint64_t d = take(0x100), id[2] = {0xE0E0E0E000ull + (uint64_t)i, 9}, hash = engine_id_hash((uint8_t *)id); float at[3] = {x, y, 3};
  MEM64(entry_of(DEFS, 16, hash, 8, 1) + 8) = d; memcpy((void *)d, id, 16); MEM32(d + 0x10) = 0x7000u + (uint32_t)i; MEM32(d + 0x1C) = 0x042879F4; memcpy((void *)(d + 0x30), at, 12);
  if (on) entry_of(ENABLED, 8, hash, 8, 1);
  return hash;
}
static int way_at(float x) { float at[3]; assert(g_way); memcpy(at, (void *)(g_blips + (g_way >> 8) * STRIDE + 0xD0), 12); return at[0] == x; }
static void check_events(void) {
  uint64_t was = start_game(); const char *said;
  assert(action_do(MENU_EVENT, 0, &said) == -1 && strstr(said, "no random event") && !g_way);
  event(1, 150, -190, 1); event(2, 700, -180, 0); event(3, 900, -180, 1); event(4, 2100, -180, 1); event(5, 0, 0, 1); event(6, 950, -180, 1);   /* the player is at 100 -184 */
  assert(action_do(MENU_EVENT, 0, &said) == 0 && way_at(900) && strstr(said, "0.8 km") && strstr(said, "the game decides"));
  assert(action_do(MENU_EVENT, 0, &said) == 0 && way_at(2100)); assert(action_do(MENU_EVENT, 0, &said) == 0 && way_at(900));
  session_begin(); assert(action_do(MENU_EVENT, 0, &said) == 0 && way_at(900) && story() == was);
  g_paused = 1; sleep_ms(500); assert(action_do(MENU_EVENT, 0, &said) == -1 && strstr(said, "paused")); g_paused = 0; sleep_ms(200);
  want(g_plain); assert(action_do(MENU_EVENT, 0, &said) == -1 && strstr(said, "A replay is on")); assert(run_until(PHASE_READY, 20) && session_cancel() == 0); back(was, "random events: the nearest place allowed, then the next; not in a replay");
}

/* A save made in the middle of a mission. */
static void check_loaded(void) {
  start_game(); g_last_note[0] = 0; for (int i = 0; i < 200; i++) { sleep_ms(100); session_tick(); }
  assert(!g_last_note[0]);
  uint64_t was = start_game(); want(g_plain); play(0); g_last_note[0] = 0; session_begin(); assert(session_phase() == PHASE_PLAYING && !g_last_note[0]);   /* a checkpoint */
  g_disk_len = 0; session_begin(); assert(session_phase() == PHASE_IDLE); sleep_ms(200); session_tick();       /* as another menu's replay: nothing on disk */
  assert(strstr(g_last_note, g_plain->title) && strstr(g_last_note, "load your manual save") && strstr(session_text(), "still running in this save")); g_last_note[0] = 0;
  assert(session_start(g_hub->key) == -1 && strstr(last_error(), "Not in it?")); for (int i = 0; i < 20; i++) { sleep_ms(100); session_tick(); } assert(!g_last_note[0]); (void)was;
  puts("ok  a save from the middle of a mission: said once; none in one: nothing said");
}

/* Played as Jason, wanted as Lucia. */
static void check_switch(void) {
  uint64_t was = start_game(); float a[3];
  session_set_auto_switch(0); refused(g_lucia, "Switch to Lucia"); assert(!g_switched_n); session_set_auto_switch(1);
  assert(engine_player(a) == 0 && g_partner_moved >= 0); g_partner_moved = 0; g_partner_at[0] = a[0] + 3; g_partner_at[1] = a[1]; g_partner_at[2] = a[2];
  want(g_lucia); assert(session_phase() == PHASE_SWITCHING && g_switched_n == 1 && !g_partner_moved && !g_disk_len && story() == was && session_mission() == g_lucia);
  assert(session_start(g_plain->key) == -1); assert(run_until(PHASE_READY, 20) && g_played_name == 0xD058819Fu && g_switched_n == 1); play(1); back(was, "switched to Lucia, then played");
  was = start_game(); g_partner_moved = 0; g_partner_at[0] += 3000; want(g_lucia); assert(g_partner_moved == 1 && g_partner_at[0] == a[0] + 1 && g_partner_at[1] == a[1]); play(1); back(was, "Lucia was far away: brought, then switched");
  was = start_game(); want(g_lucia); sleep_ms(200); session_tick(); assert(session_cancel() == 0 && session_phase() == PHASE_IDLE && !g_disk_len && story() == was); puts("ok  canceled during the switch");
  was = start_game(); g_switch_stuck = 1; want(g_lucia); assert(run_until(PHASE_IDLE, 30) && strstr(session_text(), "did not work") && strstr(g_last_note, "did not work") && !g_disk_len && story() == was); puts("ok  a switch that never comes: nothing changed");
  was = start_game(); g_switching_always = 1; want(g_lucia); play(1); back(was, "a game that never says the switch is over");
  start_game(); g_switch_no = 1; refused(g_lucia, "does not switch to Lucia right now"); g_switch_no = 0; g_partner_away = 1; refused(g_lucia, "not around"); g_partner_away = 0;
  g_paused = 1; sleep_ms(500); refused(g_lucia, "paused"); g_paused = 0; sleep_ms(200); g_disk_broken = 1; was = story(); want(g_lucia); assert(run_until(PHASE_IDLE, 30) && strstr(session_text(), "could not be written") && story() == was); g_disk_broken = 0;
  puts("ok  no switch: the game says no, she is not there, a pause; no file: nothing changed");
}

int main(int argc, char **argv) {
  uint64_t was;
  setvbuf(stdout, NULL, _IOLBF, 0);
  assert(mmap((void *)LOAD, IMAGE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE | MAP_NORESERVE, -1, 0) == (void *)LOAD);
  assert(mmap((void *)HEAP, HEAP_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE | MAP_NORESERVE, -1, 0) == (void *)HEAP);
  g_verbose = getenv("VERBOSE") != NULL;
  if (argc > 1) {                               /* the page; the mission is played 20 s after its marker came */
    WebState web = {1, "", "/dev/null"};
    int ready = 0;
    start_game(); g_real_time = 1;
    assert(web_open(argc > 2 ? atoi(argv[2]) : 9896) == 0);
    while (!web_serve(&web, 50)) { sleep_ms(50); session_tick(); ready = session_phase() == PHASE_READY ? ready + 1 : 0; if (ready == 150) { g_play = 1; g_play_passes = 1; } }
    return 0;
  }
  test_install();
  test_doors();

  was = start_game(); want(g_plain); assert(run_until(PHASE_READY, 20)); assert(strstr(session_text(), " of you.")); assert(strstr(g_last_note, "marker"));
  printf("    \"%s\"\n", session_text());
  assert(session_start(g_hub->key) == -1); play(1); assert(session_cancel() == -1); back(was, "passed");
  was = start_game(); want(g_plain); assert(run_until(PHASE_READY, 20)); assert(g_way && g_ways_set == 1); sleep_ms(3000); session_tick(); assert(g_ways_set == 1);
  { float at[3]; memcpy(at, (void *)(g_blips + (g_way >> 8) * STRIDE + 0xD0), 12); assert(at[0] == g_plain->position[0] && at[1] == g_plain->position[1] && at[2] == g_plain->position[2]); }
  assert(session_cancel() == 0); back(was, "the waypoint goes with a cancel");
  was = start_game(); want(g_plain); assert(run_until(PHASE_READY, 20)); way_to(5, 6, 7); g_own_way = 1; assert(session_cancel() == 0); back(was, "a waypoint of the player's own stays"); assert(g_way);
  was = start_game(); want(g_plain); play(0); back(was, "failed");
  was = start_game(); want(g_plain); assert(run_until(PHASE_READY, 20)); assert(session_cancel() == 0); back(was, "canceled at the marker");
  was = start_game(); want(g_plain); session_tick(); assert(session_cancel() == 0); back(was, "canceled at once");
  was = start_game(); want(g_hub); assert(run_until(PHASE_READY, 20) && !g_icons_made); assert(session_cancel() == 0); back(was, "a place's mission, canceled");
  /* Bricked Up on the console: the place has its icon, the mission none; offered, but only seen when there */
  was = start_game(); g_no_marker = 1; want(g_hub); assert(!run_until(PHASE_READY, 300) && session_phase() == PHASE_WAITING && g_icons_made == 1 && g_our_icon && g_ways_set == 1); printf("    \"%s\"\n", session_text());
  { uint64_t ped = MEM64(LOAD + PLAYER_PED); float x = g_hub->position[0], y = g_hub->position[1]; int16_t sx = (int16_t)(x / 32), sy = (int16_t)(y / 32); float in[2] = {x - sx * 32.0f + 10, y - sy * 32.0f};
    memcpy((void *)(ped + 0x70), in, 8); MEM32(ped + 0x7C) = (uint16_t)sx | (uint32_t)(uint16_t)sy << 16; sleep_ms(1500); session_tick(); assert(strstr(session_text(), "You are there")); }
  play(1); assert(!g_our_icon || (sleep_ms(200), !g_our_icon)); back(was, "a place's mission without a marker, played");
  was = start_game(); g_no_marker = 1; want(g_plain); run_until(PHASE_READY, 100); assert(g_our_icon); assert(session_cancel() == 0); back(was, "no marker, canceled");
  was = start_game(); g_no_marker = 1; want(g_plain); run_until(PHASE_READY, 100); assert(g_our_icon); session_begin(); back(was, "no marker, started anew");
  was = start_game(); g_no_marker = 1; want(g_plain); run_until(PHASE_READY, 100); g_no_marker = 0; assert(run_until(PHASE_READY, 20)); sleep_ms(200); assert(!g_our_icon); play(1); back(was, "the marker comes late");
  was = start_game(); want(g_hub); play(1); back(was, "a marker on another node");
  check_switch();
  check_loaded();
  check_side();
  check_unfinished();
  check_early();
  check_favorites();
  check_events();

  was = start_game(); MEM8(contact_state(0x9E3779B1u) + 0x12) = 1; sleep_ms(200); was = story(); want(g_contact); assert(run_until(PHASE_READY, 20)); assert(!MEM8(contact_state(0x9E3779B1u) + 0x12));
  play(1); back(was, "a contact who was not available");

  start_game(); refused(g_time, "Not right now"); printf("ok  time of day: %s\n", last_error());
  was = story(); MEM32(LOAD + HOUR) = 22; want(g_time); play(1); back(was, "the same at night");
  start_game(); session_set_auto_switch(0); refused(g_lucia, "Switch to Lucia"); printf("ok  wrong character: %s\n", last_error());
  g_played_name = 0xD058819Fu; sleep_ms(200); was = story(); want(g_lucia); play(1); back(was, "the same as Lucia");
  for (int i = 0; i < g_mission_count; i++) if (g_missions[i].id_hash && g_missions[i].in_engine && !(*flags(g_missions[i].key) & 0x80)) { refused(&g_missions[i], "not finished"); break; }
  for (int i = 0; i < g_mission_count; i++) if (!g_missions[i].in_engine) { refused(&g_missions[i], "no data"); break; }
  assert(session_start(0x12345678) == -1); puts("ok  not finished, not replayable, not a mission: refused");

  was = start_game(); want(g_area); assert(run_until(PHASE_WAITING, 20)); assert(!run_until(PHASE_READY, 200) && session_phase() == PHASE_WAITING); assert(strstr(session_text(), "only there"));
  g_at_place = g_area->key; play(1); g_at_place = 0; back(was, "a mission that needs you at its place");
  was = start_game(); g_never_offer = 1; want(g_plain); back(was, "never offered");
  was = start_game(); want(g_plain); g_refuse_calls = 1; assert(run_until(PHASE_RESTORING, 60)); back(was, "a game that takes no changes");

  was = start_game(); g_paused = 1; sleep_ms(1000); assert(session_start(g_plain->key) == -1 && strstr(last_error(), "paused")); g_paused = 0; sleep_ms(200);
  want(g_plain); g_paused = 1; for (int i = 0; i < 3000; i++) { sleep_ms(100); session_tick(); } g_paused = 0; play(1); g_paused = 1;
  for (int i = 0; i < 3000; i++) { sleep_ms(100); session_tick(); } assert(session_phase() == PHASE_PLAYING); g_paused = 0; back(was, "five minutes of pause twice");
  /* a pause exactly while a request is on its way */
  was = start_game(); want(g_plain); g_paused = 1; session_tick(); assert(MEM32(LOAD + MAILBOX_AT + 0x10) != CALL_RUNNING); g_paused = 0; play(1); back(was, "a pause during a request");

  for (int at = 0; at < 5; at++) {              /* the program dies in each phase; the next one takes over */
    was = start_game(); want(g_plain);
    if (at == 1) sleep_ms(100), session_tick(), sleep_ms(100), session_tick();
    if (at >= 2) assert(run_until(PHASE_READY, 20));
    if (at >= 3) play(1);
    if (at == 4) assert(run_until(PHASE_RESTORING, 60)), session_tick();
    assert(stub_install() == 0); session_begin();
    char what[64]; snprintf(what, sizeof what, "started anew at point %d", at); back(was, what);
  }
  /* another save, with less done: nothing of it may change */
  start_game(); want(g_plain); assert(run_until(PHASE_READY, 20));
  { uint8_t disk[4096]; size_t n = g_disk_len; memcpy(disk, g_disk, n); was = start_game(); for (int i = 0; i < 60; i++) if (g_missions[i].in_engine) *flags(g_missions[i].key) = 1;
    sleep_ms(200); was = story(); memcpy(g_disk, disk, n); g_disk_len = n; session_begin(); assert(session_phase() == PHASE_IDLE && !g_disk_len); sleep_ms(1000); assert(story() == was); puts("ok  a left-over replay of another save: untouched"); }
  /* the save from before the replay is loaded in the middle of it */
  { uint8_t disk[4096]; size_t n; start_game(); want(g_plain); assert(run_until(PHASE_READY, 20)); n = g_disk_len; memcpy(disk, g_disk, n); was = start_game(); memcpy(g_disk, disk, n); g_disk_len = n; session_begin(); back(was, "the save from before is loaded"); }
  was = start_game(); g_disk_broken = 1; assert(session_start(g_plain->key) == -1 && story() == was && session_phase() == PHASE_IDLE); puts("ok  no room for the journal: nothing changed");

  check_menu();

  int n = 0;
  start_game();
  for (int who = 0; who < 2; who++) {
    g_played_name = who ? 0xD058819Fu : 0x072B3FF4u; MEM32(LOAD + HOUR) = 22; sleep_ms(200); was = story();
    for (int i = 0; i < g_mission_count; i++) {
      const MissionInfo *m = &g_missions[i];
      if (session_offered(m) != 1 || (m->character[0] && (m->character[0] == 'L') != who) || (!m->character[0] && who)) continue;
      want(m); g_at_place = m->key; play(i % 4 != 0); assert(run_until(PHASE_IDLE, 120)); g_at_place = 0; sleep_ms(1000);
      if (story() != was) { printf("%s: the story is not as before\n", m->title); abort(); }
      n++;
    }
  }
  int could = 0; for (int i = 0; i < g_mission_count; i++) could += session_offered(&g_missions[i]) == 1;
  printf("ok  one after another in one story: %d of %d finished missions replayed, the story the same after each\n", n, could); assert(n == could);
  assert(stub_remove() == 0); sleep_ms(200);
  printf("all ok, %d calls by the hook\n", g_calls);
}
