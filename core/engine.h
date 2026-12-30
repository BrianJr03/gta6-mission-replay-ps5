/* Reads only: the engine's story tables the replay reads and checks. Every size and pointer read
 * from the game is checked before it is followed.
 *
 * Lookups return 1 found, 0 absent, -1 on bad data or a failed read (last_error() says which). */
#ifndef ENGINE_H
#define ENGINE_H
#include <stddef.h>
#include <stdint.h>

#define JASON 0x257E5BACu                   /* character ids, as the character condition lists them */
#define LUCIA 0x2FE5AF54u
#define MAX_REDIRECTS 64
#define MAX_CONDITIONS 64
#define MAX_LIST 64                         /* entries in one condition's list */
#define EXT_BUSY 0x12                       /* contact state object: the "unavailable" byte */

typedef struct {
  uint32_t key;
  uint64_t address;                         /* runtime address of the record */
  uint32_t flags;                           /* the node's flag word (record +0x18) */
  uint32_t reason;
} Record;

typedef struct {
  uint32_t handle, hash, key;               /* filled while the marker is active */
} Location;

typedef struct {
  uint32_t vtable;                          /* the condition's class, as a static address */
  uint32_t mask;                            /* bit 0: evaluated by the admission job */
  uint64_t address;
} Condition;

/* The engine's hash of a 16-byte content id (sub_1639B60): the key of the enabled set and status map. */
uint64_t engine_id_hash(const uint8_t id[16]);

int engine_read(uint64_t addr, void *buf, size_t len);   /* 0 or -1 */
int engine_u32(uint64_t addr, uint32_t *value);          /* 0 or -1 */
int engine_u64(uint64_t addr, uint64_t *value);          /* 0 or -1 */
/* -1 unless value is a user-space pointer aligned to align. */
int engine_check_pointer(uint64_t value, const char *what, unsigned align);

int engine_record(uint32_t key, Record *out);
/* key's node location state; 0 also when the node has none. */
int engine_location(uint32_t key, Location *out);
/* Where the game has put this mission's own icon on the map: 1 and at, 0 when it has none now. */
int engine_marker(uint32_t key, float at[3]);
/* An icon on the map by its number: 1 and at while it is there. */
int engine_blip(uint32_t handle, float at[3]);
/* The waypoint on the map: 1 and at, 0 when there is none. */
int engine_waypoint(float at[3]);
/* Where the mission's definition says it is; 0 when it doesn't. */
int engine_content_place(uint64_t content_hash, float at[3]);
/* Where the player is. 0 or -1. */
int engine_player(float at[3]);
/* Where the player is, and the place so far ahead of them. 0 or -1. */
int engine_ahead(float far, float me[3], float to[3]);
/* The missions key's node delegates its location to: 0 and *count, or -1. */
int engine_redirects(uint32_t key, uint32_t *keys, int cap, int *count);
int engine_enabled(uint64_t content_hash);
int engine_status(uint64_t content_hash, uint32_t *value);
/* The start of the same entry, for the log. */
int engine_status_words(uint64_t content_hash, uint32_t *words, int count);
/* The content object's conditions; 0 when there is no object for the hash. */
int engine_content_conditions(uint64_t content_hash, Condition *out, int cap, int *count);
/* A condition's list (+0x18, count +0x14): 0 and *count entries of entry_size bytes, or -1. */
int engine_condition_list(uint64_t cond, size_t entry_size, uint8_t *buf, size_t cap, int *count);
/* The contact's state object, checked by class and owner; 0 when it has none. */
int engine_contact_ext(uint32_t key, uint64_t *ext);
/* Its unavailable (+0x12) and cooldown (+0x13) bytes; 0 when it has no state object. */
int engine_contact_state(uint32_t key, uint8_t *busy, uint8_t *cooldown);
/* Every content definition in the game's table: raw is its first DEFINITION_BYTES. each returns 0 to go on. 0 or -1. */
#define DEFINITION_BYTES 0x90
int engine_definitions(int (*each)(void *to, uint64_t content_hash, const uint8_t *raw), void *to);
/* Every story record: key, flags, reason, and the keys that its node gives a location to. */
int engine_records(int (*each)(void *to, const Record *record, const uint32_t *redirects, int count), void *to);
/* How many story records have this flag bit, leaving out the record of key except. 0 or -1. */
int engine_done_records(uint32_t bit, uint32_t except, int *count);
#endif
