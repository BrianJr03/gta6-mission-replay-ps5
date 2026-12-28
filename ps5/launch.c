#include "launch.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "platform.h"
#include "text.h"

#define SEND_MS 15000

int
launch_elf(const void *elf, size_t len, int port) {
  struct sockaddr_in at = {.sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  struct timeval limit = {5, 0};
  const char *next = elf;
  uint64_t end = clock_ms() + SEND_MS;
  int s = socket(AF_INET, SOCK_STREAM, 0);
  if (s < 0) {
    set_error("no socket (%s)", strerror(errno));
    return -1;
  }
  setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
  if (connect(s, (struct sockaddr *)&at, sizeof(at)) != 0) {
    set_error("the ELF loader on port %d did not answer (%s)", port, strerror(errno));
    close(s);
    return -1;
  }
  while (len && clock_ms() < end) {
    ssize_t n = send(s, next, len, 0);
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      break;
    }
    next += n;
    len -= (size_t)n;
  }
  close(s);
  if (len) {
    set_error("the ELF loader did not take it all, %zu bytes were left", len);
    return -1;
  }
  return 0;
}
