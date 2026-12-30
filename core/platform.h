/* What the core needs from the system and the game's process: ps5/ on the console, tests/ on a PC. */
#ifndef PLATFORM_H
#define PLATFORM_H
#include <stddef.h>
#include <stdint.h>

/* Game memory at runtime addresses. Each returns 0, or -1 (unmapped, game gone). A read must not cross a 4 KB page. */
int target_read(uint64_t addr, void *buf, size_t len);
int target_write(uint64_t addr, const void *buf, size_t len);
/* One aligned 8-byte store: the game sees the old or the new value, never a mix. */
int target_store_qword(uint64_t addr, uint64_t value);

/* Do the ways to read and to write lead to the same value there? 0 or -1. Only for the game's data, before any write. */
int target_check(uint64_t addr);

uint64_t clock_ms(void);
void sleep_ms(unsigned ms);
void log_text(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
/* A message on the console's screen, also logged. */
void notify(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* The file that says what a replay has changed. Both return 0, or -1. A save of 0 bytes removes it. */
int journal_save(const void *data, size_t len);
int journal_load(void *data, size_t len);

/* The player's choice whether a replay may switch between Jason and Lucia; it may until they say no. A save returns 0 or -1. */
int auto_switch_load(void);
int auto_switch_save(int on);
/* The same for whether the lists show missions that are not finished; they do not until the player says so. */
int unfinished_load(void);
int unfinished_save(int on);

/* The keys of the favorite missions. Load returns how many there are, 0 without a file, -1 when it can't be read. */
int favorites_load(uint32_t *keys, int cap);
int favorites_save(const uint32_t *keys, int count);
#endif
