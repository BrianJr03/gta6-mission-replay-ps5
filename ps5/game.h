#ifndef GAME_H
#define GAME_H
#include <stdint.h>
#include <sys/types.h>

/* GTA VI's process as it was last looked up; -1 when it is not running. */
pid_t target_pid(void);
/* Looks it up again: its pid, or -1. */
pid_t target_find(void);
/* Load address of its eboot; 0 when it is not running. */
uint64_t target_base(void);
#endif
