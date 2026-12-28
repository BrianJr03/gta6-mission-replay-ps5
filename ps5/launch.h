#ifndef LAUNCH_H
#define LAUNCH_H
#include <stddef.h>

/* Gives an ELF to the console's own ELF loader, which runs it as a program of its own. 0, or -1 with last_error(). */
int launch_elf(const void *elf, size_t len, int port);
#endif
