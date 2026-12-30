/* From gta6-mission-replay (payload/core/engine.c, GPL-3.0, PhialsBasement), with the addresses of 01.003.001. */
#include "engine.h"

#include <math.h>
#include <string.h>

#include "addresses.h"
#include "platform.h"
#include "text.h"

#define READ_CHUNK 4096
#define MISSION_TABLE 0xC2BCCB8u            /* {u32 buckets, pad, ptr}; buckets 0xD10 = 16 ctrl + 16 records */
#define MISSION_BUCKET 0xD10
#define MISSION_RECORD 0xD0
#define STATUS_TABLE 0xC2B8668u             /* 16 x {u64 id hash, ptr status}; status u32 at +0 */
#define ENABLED_SET 0xAF7F230u              /* 16 x u64 id hash */
#define OBJECT_MAP 0xC2B8220u               /* 16 x {u64 id hash, ptr content object} */
#define CONTACT_TABLE 0xB09E280u            /* 16 x {u32 key, ptr contact} */
#define PTR_BUCKET 0x110                    /* buckets of 16-byte {key, ptr} entries */
#define PTR_ENTRY 16
#define SET_BUCKET 0x90                     /* buckets of 8-byte entries */
#define SET_ENTRY 8
#define REC_FLAGS 0x18
#define REC_REASON 0x20
#define NODE_OFFSET 8                       /* node = record + 8 */
#define NODE_LOCSTATE 0x50                  /* node +0x50 -> location state */
#define LOC_HANDLE 0x2C
#define LOC_HASH 0x30
#define BLIP_PLACE 0xD0
#define BLIP_HANDLE 0x140
#define BLIP_HIDDEN 0x14A
#define LOC_KEY 0x38
#define NODE_REDIRECTS 0x90                 /* u32 capacity, u32 count, ptr to 40-byte elements */
#define REDIRECT_ENTRY 40
#define REDIRECT_KEY 0x20
#define OBJ_PLACE 0x30
#define OBJ_CONDITIONS 0x80
#define OBJ_CONDITION_COUNT 0x88
#define COND_MASK 0x08
#define COND_COUNT 0x14
#define COND_LIST 0x18
#define CONTACT_EXT 344                     /* contact +344 -> state object */
#define EXT_VTABLE 0xA0B8530u
#define EXT_COOLDOWN 0x13
#define EXT_OWNER 0x20
#define GROUP 16                            /* slots per bucket */
#define CTRL_EMPTY 0x80                     /* an empty slot ends a probe; 0xFE (deleted) doesn't */
#define CTRL_FREE_BIT 0x80                  /* set on empty and deleted slots */
#define MAX_BUCKETS (1u << 16)
#define MAX_BUCKET_BYTES MISSION_BUCKET
#define MASK64 0xFFFFFFFFFFFFFFFFull

/* --- the content id hash (sub_1639B60) --- */

static uint64_t
rotr(uint64_t x, unsigned n) {
  return (x >> n) | (x << (64 - n));
}

static uint64_t
fmix(uint64_t k) {
  k = 0xFF51AFD7ED558CCDull * (k ^ (k >> 33));
  k = 0xC4CEB9FE1A85EC53ull * (k ^ (k >> 33));
  return k ^ (k >> 33);
}

uint64_t
engine_id_hash(const uint8_t id[16]) {
  static const uint8_t zero[16];
  if (memcmp(id, zero, sizeof(zero)) == 0) {
    return 0;
  }
  uint64_t v6, v7;
  memcpy(&v6, id, 8);
  memcpy(&v7, id + 8, 8);
  uint64_t v8 = rotr(0x4CF5AD432745937Full * ((0x88A129EA80000000ull * v6) | ((0x87C37B91114253D5ull * v6) >> 33)), 37);
  uint64_t a = 5 * v8 + 1390208809ull;
  uint64_t t = rotr(0x87C37B91114253D5ull * ((0x4E8B26FE00000000ull * v7) | ((0x4CF5AD432745937Full * v7) >> 31)), 33);
  uint64_t v9 = (5 * (t + a) + 944331445ull) ^ 0x10;
  uint64_t v10 = v9 + (a ^ 0x10);
  return fmix(v10) + fmix(v10 + v9);
}

/* --- reads --- */

int
engine_read(uint64_t addr, void *buf, size_t len) {
  uint8_t *out = buf;
  for (size_t done = 0; done < len;) {
    size_t chunk = READ_CHUNK - ((addr + done) & (READ_CHUNK - 1));   /* never across a page */
    chunk = chunk < len - done ? chunk : len - done;
    if (target_read(addr + done, out + done, chunk) != 0) {
      set_error("can't read the game's memory at %#llx", (unsigned long long)(addr + done));
      return -1;
    }
    done += chunk;
  }
  return 0;
}

int
engine_u32(uint64_t addr, uint32_t *value) {
  return engine_read(addr, value, sizeof(*value));
}

int
engine_u64(uint64_t addr, uint64_t *value) {
  return engine_read(addr, value, sizeof(*value));
}

int
engine_check_pointer(uint64_t value, const char *what, unsigned align) {
  if (value < USER_MIN || value >= USER_MAX || value % align != 0) {
    set_error("%s is not a heap pointer: %#llx", what, (unsigned long long)value);
    return -1;
  }
  return 0;
}

static uint32_t
get32(const uint8_t *p) {
  uint32_t v;
  memcpy(&v, p, sizeof(v));
  return v;
}

static uint64_t
get64(const uint8_t *p) {
  uint64_t v;
  memcpy(&v, p, sizeof(v));
  return v;
}

/* (buckets, bucket pointer) of a swiss table header: a power of two up to max_buckets, and a heap pointer. */
static int
swiss_header(uint64_t count_at, uint64_t ptr_at, const char *what, uint32_t max_buckets, uint32_t *buckets,
             uint64_t *ptr) {
  if (engine_u32(count_at, buckets) != 0 || engine_u64(ptr_at, ptr) != 0) {
    return -1;
  }
  if (*buckets == 0 || *buckets > max_buckets || (*buckets & (*buckets - 1)) != 0) {
    set_error("%s: %u buckets is not a power of two up to %u", what, *buckets, max_buckets);
    return -1;
  }
  return engine_check_pointer(*ptr, what, 16);
}

static int
table_header(uint32_t table, uint32_t *buckets, uint64_t *ptr) {
  char what[32];
  text_set(what, sizeof(what), "table %#x", table);
  return swiss_header(RT(table), RT(table) + 8, what, MAX_BUCKETS, buckets, ptr);
}

/* The engine's probe: bucket (low 32 bits of key >> 7) & mask, ctrl byte key & 0x7F, the next bucket
 * until one has an empty slot. Copies the entry_size-byte entry and its address on 1. */
static int
swiss_probe(uint32_t table, uint64_t key, size_t key_size, size_t stride, size_t entry_size, uint8_t *entry,
            uint64_t *entry_at) {
  uint32_t buckets;
  uint64_t ptr;
  uint8_t raw[MAX_BUCKET_BYTES];
  if (stride > sizeof(raw) || table_header(table, &buckets, &ptr) != 0) {
    return -1;
  }
  uint32_t bucket = ((uint32_t)key >> 7) & (buckets - 1);
  for (uint32_t tried = 0; tried < buckets; tried++) {
    uint64_t at = ptr + (uint64_t)bucket * stride;
    if (engine_read(at, raw, stride) != 0) {
      return -1;
    }
    for (int slot = 0; slot < GROUP; slot++) {
      size_t off = GROUP + slot * entry_size;
      if (raw[slot] == (key & 0x7F) && memcmp(raw + off, &key, key_size) == 0) {
        memcpy(entry, raw + off, entry_size);
        *entry_at = at + off;
        return 1;
      }
    }
    if (memchr(raw, CTRL_EMPTY, GROUP) != NULL) {
      return 0;
    }
    bucket = (bucket + 1) & (buckets - 1);
  }
  return 0;
}

int
engine_record(uint32_t key, Record *out) {
  uint8_t raw[MISSION_RECORD];
  uint64_t at;
  if (key == 0) {
    set_error("mission key 0");
    return -1;
  }
  int found = swiss_probe(MISSION_TABLE, key, 4, MISSION_BUCKET, MISSION_RECORD, raw, &at);
  if (found != 1) {
    return found;
  }
  out->key = key;
  out->address = at;
  out->flags = get32(raw + REC_FLAGS);
  out->reason = get32(raw + REC_REASON);
  return 1;
}

int
engine_location(uint32_t key, Location *out) {
  Record rec;
  uint64_t ls;
  uint8_t raw[LOC_KEY + 4 - LOC_HANDLE];
  int found = engine_record(key, &rec);
  if (found != 1) {
    return found;
  }
  if (engine_u64(rec.address + NODE_OFFSET + NODE_LOCSTATE, &ls) != 0) {
    return -1;
  }
  if (ls == 0) {
    return 0;
  }
  if (engine_check_pointer(ls, "a location state", 8) != 0 || engine_read(ls + LOC_HANDLE, raw, sizeof(raw)) != 0) {
    return -1;
  }
  out->handle = get32(raw);
  out->hash = get32(raw + (LOC_HASH - LOC_HANDLE));
  out->key = get32(raw + (LOC_KEY - LOC_HANDLE));
  return 1;
}

int
engine_redirects(uint32_t key, uint32_t *keys, int cap, int *count) {
  Record rec;
  uint8_t head[16];
  uint8_t element[REDIRECT_ENTRY];
  *count = 0;
  int found = engine_record(key, &rec);
  if (found != 1) {
    return found;
  }
  if (engine_read(rec.address + NODE_OFFSET + NODE_REDIRECTS, head, sizeof(head)) != 0) {
    return -1;
  }
  uint32_t capacity = get32(head), n = get32(head + 4);
  uint64_t list = get64(head + 8);
  if (n == 0) {
    return 0;
  }
  if (n > capacity || n > MAX_REDIRECTS || (int)n > cap) {
    set_error("node %08x: redirect count %u, capacity %u", key, n, capacity);
    return -1;
  }
  if (engine_check_pointer(list, "a redirect list", 8) != 0) {
    return -1;
  }
  for (uint32_t i = 0; i < n; i++) {
    if (engine_read(list + (uint64_t)i * REDIRECT_ENTRY, element, sizeof(element)) != 0) {
      return -1;
    }
    keys[i] = get32(element + REDIRECT_KEY);
  }
  *count = (int)n;
  return 0;
}

int
engine_enabled(uint64_t content_hash) {
  uint8_t entry[SET_ENTRY];
  uint64_t at;
  return swiss_probe(ENABLED_SET, content_hash, 8, SET_BUCKET, SET_ENTRY, entry, &at);
}

int
engine_status(uint64_t content_hash, uint32_t *value) {
  uint8_t entry[PTR_ENTRY];
  uint64_t at;
  int found = swiss_probe(STATUS_TABLE, content_hash, 8, PTR_BUCKET, PTR_ENTRY, entry, &at);
  if (found != 1) {
    return found;
  }
  uint64_t ptr = get64(entry + 8);
  if (engine_check_pointer(ptr, "a status entry", 4) != 0 || engine_u32(ptr, value) != 0) {
    return -1;
  }
  return 1;
}

int
engine_status_words(uint64_t content_hash, uint32_t *words, int count) {
  uint8_t entry[PTR_ENTRY];
  uint64_t at;
  int found = swiss_probe(STATUS_TABLE, content_hash, 8, PTR_BUCKET, PTR_ENTRY, entry, &at);
  if (found != 1) {
    return found;
  }
  uint64_t ptr = get64(entry + 8);
  return engine_check_pointer(ptr, "a status entry", 4) == 0 && engine_read(ptr, words, 4 * (size_t)count) == 0 ? 1 : -1;
}

/* The pointer stored after key in a {key, ptr} table found by the probe; 0 when absent. */
static int
pointer_entry(uint32_t table, uint64_t key, size_t key_size, const char *what, uint64_t *ptr) {
  uint8_t entry[PTR_ENTRY];
  uint64_t at;
  int found = swiss_probe(table, key, key_size, PTR_BUCKET, PTR_ENTRY, entry, &at);
  if (found != 1) {
    return found;
  }
  *ptr = get64(entry + 8);
  return engine_check_pointer(*ptr, what, 8) == 0 ? 1 : -1;
}

int
engine_content_conditions(uint64_t content_hash, Condition *out, int cap, int *count) {
  uint64_t obj, list;
  uint16_t n;
  *count = 0;
  int found = pointer_entry(OBJECT_MAP, content_hash, 8, "a content object", &obj);
  if (found != 1) {
    return found;
  }
  if (engine_read(obj + OBJ_CONDITION_COUNT, &n, sizeof(n)) != 0) {
    return -1;
  }
  if (n > MAX_CONDITIONS || n > cap) {
    set_error("content object %#llx: %u conditions", (unsigned long long)obj, n);
    return -1;
  }
  if (n == 0) {
    return 1;
  }
  if (engine_u64(obj + OBJ_CONDITIONS, &list) != 0 || engine_check_pointer(list, "a condition list", 8) != 0) {
    return -1;
  }
  for (int i = 0; i < n; i++) {
    uint64_t cond, vtable;
    if (engine_u64(list + 8ull * i, &cond) != 0 || engine_check_pointer(cond, "a condition", 8) != 0 ||
        engine_u64(cond, &vtable) != 0 || engine_u32(cond + COND_MASK, &out[i].mask) != 0) {
      return -1;
    }
    out[i].vtable = (uint32_t)(vtable - BASE);
    out[i].address = cond;
  }
  *count = n;
  return 1;
}

int
engine_content_place(uint64_t content_hash, float at[3]) {
  uint64_t obj;
  int found = pointer_entry(OBJECT_MAP, content_hash, 8, "a content object", &obj);
  if (found != 1) {
    return found;
  }
  if (engine_read(obj + OBJ_PLACE, at, 12) != 0) {
    return -1;
  }
  return at[0] != 0.0f || at[1] != 0.0f;
}

int
engine_blip(uint32_t handle, float at[3]) {
  uint64_t pool;
  uint8_t head[16], hidden;
  uint32_t now;
  if (engine_u64(RT(BLIP_POOL), &pool) != 0 || engine_check_pointer(pool, "the map's icons", 8) != 0 ||
      engine_read(pool, head, sizeof(head)) != 0) {
    return -1;
  }
  uint64_t first = get64(head), stride = get32(head + 8);
  if (!handle || handle >> 8 >= get32(head + 12) || stride <= BLIP_HIDDEN) {
    return 0;
  }
  uint64_t blip = first + stride * (handle >> 8);
  if (engine_check_pointer(blip, "a map icon", 8) != 0 || engine_u32(blip + BLIP_HANDLE, &now) != 0 ||
      engine_read(blip + BLIP_HIDDEN, &hidden, 1) != 0 || engine_read(blip + BLIP_PLACE, at, 12) != 0) {
    return -1;
  }
  return now == handle && !hidden && (at[0] != 0.0f || at[1] != 0.0f);
}

int
engine_waypoint(float at[3]) {
  uint64_t blip;
  uint8_t hidden;
  if (engine_u64(RT(WAYPOINT_BLIP), &blip) != 0) {
    return -1;
  }
  if (blip == 0) {
    return 0;
  }
  if (engine_check_pointer(blip, "the waypoint", 8) != 0 || engine_read(blip + BLIP_HIDDEN, &hidden, 1) != 0 ||
      engine_read(blip + BLIP_PLACE, at, 12) != 0) {
    return -1;
  }
  return !hidden;
}

int
engine_marker(uint32_t key, float at[3]) {
  uint32_t buckets;
  uint64_t ptr, state;
  uint8_t raw[MISSION_BUCKET], where[LOC_KEY + 4 - LOC_HANDLE];
  if (table_header(MISSION_TABLE, &buckets, &ptr) != 0) {
    return -1;
  }
  /* On its own record or on that of another, such as the place it belongs to. */
  for (uint32_t b = 0; b < buckets; b++) {
    if (engine_read(ptr + (uint64_t)b * MISSION_BUCKET, raw, sizeof(raw)) != 0) {
      return -1;
    }
    for (int slot = 0; slot < GROUP; slot++) {
      state = get64(raw + GROUP + slot * MISSION_RECORD + NODE_OFFSET + NODE_LOCSTATE);
      if ((raw[slot] & CTRL_FREE_BIT) || state < USER_MIN || state >= USER_MAX || (state & 7) ||
          engine_read(state + LOC_HANDLE, where, sizeof(where)) != 0 || get32(where + (LOC_KEY - LOC_HANDLE)) != key) {
        continue;
      }
      int there = engine_blip(get32(where), at);
      if (there) {
        return there;
      }
    }
  }
  return 0;
}

int
engine_player(float at[3]) {
  uint64_t ped;
  int16_t square[2];
  if (engine_u64(RT(PLAYER_PED), &ped) != 0 || engine_check_pointer(ped, "the player", 8) != 0 ||
      engine_read(ped + ENTITY_POSITION, at, 12) != 0 || engine_read(ped + ENTITY_SQUARE, square, sizeof(square)) != 0) {
    return -1;
  }
  at[0] += (float)square[0] * SQUARE_M;
  at[1] += (float)square[1] * SQUARE_M;
  return 0;
}

int
engine_ahead(float far, float me[3], float to[3]) {
  uint64_t ped;
  float ahead[2];
  if (engine_player(me) != 0 || engine_u64(RT(PLAYER_PED), &ped) != 0 ||
      engine_read(ped + ENTITY_FORWARD, ahead, sizeof(ahead)) != 0) {
    return -1;
  }
  float length = sqrtf(ahead[0] * ahead[0] + ahead[1] * ahead[1]);
  if (!(length > 0.5f && length < 1.5f)) {
    set_error("the way you face could not be read. Stand still, then try again");
    return -1;
  }
  to[0] = me[0] + ahead[0] / length * far;
  to[1] = me[1] + ahead[1] / length * far;
  to[2] = me[2];
  return 0;
}

int
engine_condition_list(uint64_t cond, size_t entry_size, uint8_t *buf, size_t cap, int *count) {
  uint32_t n;
  uint64_t list;
  *count = 0;
  if (engine_u32(cond + COND_COUNT, &n) != 0) {
    return -1;
  }
  if (n > MAX_LIST || n * entry_size > cap) {
    set_error("condition %#llx: %u entries", (unsigned long long)cond, n);
    return -1;
  }
  if (n == 0) {
    return 0;
  }
  if (engine_u64(cond + COND_LIST, &list) != 0 || engine_check_pointer(list, "a condition's list", 4) != 0 ||
      engine_read(list, buf, n * entry_size) != 0) {
    return -1;
  }
  *count = (int)n;
  return 0;
}

int
engine_contact_ext(uint32_t key, uint64_t *ext) {
  uint64_t contact, vtable, owner;
  int found = pointer_entry(CONTACT_TABLE, key, 4, "a contact", &contact);
  if (found != 1) {
    return found;
  }
  if (engine_u64(contact + CONTACT_EXT, ext) != 0) {
    return -1;
  }
  if (*ext == 0) {
    return 0;
  }
  if (engine_check_pointer(*ext, "a contact state", 8) != 0 || engine_u64(*ext, &vtable) != 0 ||
      engine_u64(*ext + EXT_OWNER, &owner) != 0) {
    return -1;
  }
  if (vtable != RT(EXT_VTABLE) || owner != contact) {
    set_error("contact %08x state object %#llx has the wrong class or owner", key, (unsigned long long)*ext);
    return -1;
  }
  return 1;
}

int
engine_contact_state(uint32_t key, uint8_t *busy, uint8_t *cooldown) {
  uint64_t ext;
  uint8_t bytes[2];
  int found = engine_contact_ext(key, &ext);
  if (found != 1) {
    return found;
  }
  if (engine_read(ext + EXT_BUSY, bytes, sizeof(bytes)) != 0) {
    return -1;
  }
  *busy = bytes[0];
  *cooldown = bytes[EXT_COOLDOWN - EXT_BUSY];
  return 1;
}

int
engine_done_records(uint32_t bit, uint32_t except, int *count) {
  uint32_t buckets;
  uint64_t ptr;
  uint8_t raw[MISSION_BUCKET];
  *count = 0;
  if (table_header(MISSION_TABLE, &buckets, &ptr) != 0) {
    return -1;
  }
  for (uint32_t b = 0; b < buckets; b++) {
    if (engine_read(ptr + (uint64_t)b * MISSION_BUCKET, raw, sizeof(raw)) != 0) {
      return -1;
    }
    for (int slot = 0; slot < GROUP; slot++) {
      const uint8_t *record = raw + GROUP + slot * MISSION_RECORD;
      *count += !(raw[slot] & CTRL_FREE_BIT) && get32(record) != except && (get32(record + REC_FLAGS) >> bit & 1);
    }
  }
  return 0;
}

int
engine_definitions(int (*each)(void *to, uint64_t content_hash, const uint8_t *raw), void *to) {
  uint32_t buckets;
  uint64_t ptr;
  uint8_t bucket[PTR_BUCKET], raw[DEFINITION_BYTES];
  if (table_header(OBJECT_MAP, &buckets, &ptr) != 0) {
    return -1;
  }
  for (uint32_t b = 0; b < buckets; b++) {
    if (engine_read(ptr + (uint64_t)b * PTR_BUCKET, bucket, sizeof(bucket)) != 0) {
      return -1;
    }
    for (int slot = 0; slot < GROUP; slot++) {
      const uint8_t *entry = bucket + GROUP + slot * PTR_ENTRY;
      uint64_t at = get64(entry + 8);
      if ((bucket[slot] & CTRL_FREE_BIT) || at < USER_MIN || at >= USER_MAX || (at & 7) ||
          engine_read(at, raw, sizeof(raw)) != 0 || engine_id_hash(raw) != get64(entry)) {
        continue;                           /* one that is not what it should be doesn't hide the others */
      }
      if (each(to, get64(entry), raw) != 0) {
        return 0;
      }
    }
  }
  return 0;
}

int
engine_records(int (*each)(void *to, const Record *record, const uint32_t *redirects, int count), void *to) {
  uint32_t buckets, keys[MAX_REDIRECTS];
  uint64_t ptr;
  uint8_t raw[MISSION_BUCKET];
  if (table_header(MISSION_TABLE, &buckets, &ptr) != 0) {
    return -1;
  }
  for (uint32_t b = 0; b < buckets; b++) {
    uint64_t at = ptr + (uint64_t)b * MISSION_BUCKET;
    if (engine_read(at, raw, sizeof(raw)) != 0) {
      return -1;
    }
    for (int slot = 0; slot < GROUP; slot++) {
      const uint8_t *entry = raw + GROUP + slot * MISSION_RECORD;
      int count = 0;
      if (raw[slot] & CTRL_FREE_BIT) {
        continue;
      }
      Record record = {get32(entry), at + (uint64_t)(entry - raw), get32(entry + REC_FLAGS), get32(entry + REC_REASON)};
      if (get32(entry + NODE_OFFSET + NODE_REDIRECTS + 4) != 0 && engine_redirects(record.key, keys, MAX_REDIRECTS, &count) != 0) {
        count = 0;
      }
      if (each(to, &record, keys, count) != 0) {
        return 0;
      }
    }
  }
  return 0;
}
