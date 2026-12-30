/* GTA Replay for GTA VI 01.003.001 on PS5: plays finished story missions again, then puts the story back.
 *
 * The missions are picked on a web page that this program serves on port 9896. It waits for the game, checks that it is
 * the version it knows before it writes anything, and goes on until the game closes, "Stop" is pressed on the page, or a
 * newer copy is started. The log is /data/mission-replay/replay.log, also on the page. */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/user.h>
#include <time.h>
#include <unistd.h>

#include <ps5/kernel.h>
#include <ps5/mdbg.h>

#include "addresses.h"
#include "engine.h"
#include "game.h"
#include "launch.h"
#include "menu_link.h"
#include "missions.h"
#include "platform.h"
#include "session.h"
#include "stub_link.h"
#include "text.h"
#include "web.h"

#define VERSION "26"
#define VIMOD_PORT 7441                     /* VIModLoader has it as long as it runs */
#define RETRY_FOR_MS 20000                  /* what is in the way may be another mod that is still going in */
#define LOG_DIR "/data/mission-replay"
#define LOG_PATH LOG_DIR "/replay.log"
#define OLD_LOG_PATH LOG_DIR "/replay-before.log"
#define JOURNAL_PATH LOG_DIR "/replay.state"
#define JOURNAL_NEW LOG_DIR "/replay.state.new"
#define FAVORITES_PATH LOG_DIR "/favorites"      /* the keys of the favorite missions, 4 bytes each */
#define FAVORITES_NEW LOG_DIR "/favorites.new"
#define NO_MENU_PATH LOG_DIR "/no-menu"        /* a file here: leave the menu in the game out */
#define NO_SWITCH_PATH LOG_DIR "/no-auto-switch"    /* a file here: the player switches between Jason and Lucia */
#define UNFINISHED_PATH LOG_DIR "/show-unfinished"    /* a file here: the lists show unfinished missions, too */
#define PORT 9896
#define LOADER_PORT 9021                    /* the ELF loader that Payload Manager starts everything with */
#define MENU_TRIES 3
#define MENU_RETRY_MS 10000
#define TAKEOVER_MS 40000                   /* an older copy may be putting a story back */
#define SETTLE_MS 5000                      /* the world is there: let the story load to its end */
#define TICK_MS 100
#define LOOK_MS 1000

typedef struct {
  char unused[45];
  char message[3075];
} notify_request_t;
int sceKernelSendNotificationRequest(int, notify_request_t *, size_t, int);
int sceKernelGetAppInfo(pid_t pid, void *info);

uint64_t g_base;
static FILE *g_log;
static pid_t g_pid = -1;
static int g_other;                         /* a GTA VI runs, but not PPSA38500 */

/* --- the system, for the core --- */

uint64_t
clock_ms(void) {
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return (uint64_t)now.tv_sec * 1000u + (uint64_t)now.tv_nsec / 1000000u;
}

void
sleep_ms(unsigned ms) {
  usleep(ms * 1000u);
}

static void
log_line(const char *fmt, va_list ap) {
  if (!g_log) {
    return;
  }
  fprintf(g_log, "%9.1f ", (double)clock_ms() / 1000.0);
  vfprintf(g_log, fmt, ap);
  fputc('\n', g_log);
  fflush(g_log);
}

void
log_text(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  log_line(fmt, ap);
  va_end(ap);
}

void
notify(const char *fmt, ...) {
  static notify_request_t request;
  va_list ap;
  memset(&request, 0, sizeof(request));
  va_start(ap, fmt);
  vsnprintf(request.message, sizeof(request.message), fmt, ap);
  va_end(ap);
  log_text("on screen: %s", request.message);
  sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}

/* A new file under another name first: a crash leaves the old or the new one, never half of one. No data: no file. */
static int
save_file(const char *path, const char *new_path, const void *data, size_t len) {
  if (len == 0) {
    return unlink(path) == 0 || access(path, F_OK) != 0 ? 0 : -1;
  }
  int f = open(new_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (f < 0) {
    return -1;
  }
  int bad = write(f, data, len) != (ssize_t)len;
  bad |= fsync(f) != 0;
  bad |= close(f) != 0;
  return bad || rename(new_path, path) != 0 ? -1 : 0;
}

int
journal_save(const void *data, size_t len) {
  return save_file(JOURNAL_PATH, JOURNAL_NEW, data, len);
}

int
favorites_save(const uint32_t *keys, int count) {
  return save_file(FAVORITES_PATH, FAVORITES_NEW, keys, (size_t)count * sizeof(keys[0]));
}

int
favorites_load(uint32_t *keys, int cap) {
  int f = open(FAVORITES_PATH, O_RDONLY);
  if (f < 0) {
    return access(FAVORITES_PATH, F_OK) != 0 ? 0 : -1;
  }
  ssize_t n = read(f, keys, (size_t)cap * sizeof(keys[0]));
  close(f);
  return n < 0 ? -1 : (int)((size_t)n / sizeof(keys[0]));
}

int
journal_load(void *data, size_t len) {
  int f = open(JOURNAL_PATH, O_RDONLY);
  if (f < 0) {
    return -1;
  }
  ssize_t n = read(f, data, len);
  close(f);
  return n == (ssize_t)len ? 0 : -1;
}

/* A choice is a file that is there or not. */
static int
file_there(const char *path, int there) {
  if (!there) {
    return unlink(path) == 0 || access(path, F_OK) != 0 ? 0 : -1;
  }
  int f = open(path, O_WRONLY | O_CREAT, 0666);
  return f >= 0 && close(f) == 0 ? 0 : -1;
}

int
auto_switch_load(void) {
  return access(NO_SWITCH_PATH, F_OK) != 0;
}

int
auto_switch_save(int on) {
  return file_there(NO_SWITCH_PATH, !on);
}

int
unfinished_load(void) {
  return access(UNFINISHED_PATH, F_OK) == 0;
}

int
unfinished_save(int on) {
  return file_there(UNFINISHED_PATH, on);
}

/* --- the game --- */

int
target_read(uint64_t addr, void *buf, size_t len) {
  return g_pid > 0 && mdbg_copyout(g_pid, (intptr_t)addr, buf, len) == 0 ? 0 : -1;
}

static int
has_title(pid_t pid, const char *title) {
  uint8_t info[0x200] = {0};
  if (sceKernelGetAppInfo(pid, info) != 0) {
    return 0;
  }
  for (int i = 0; i < 0x80; i++) {
    if (memcmp(info + i, title, 9) == 0) {
      return 1;
    }
  }
  return 0;
}

pid_t
target_pid(void) {
  return g_pid;
}

pid_t
target_find(void) {
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
  size_t len = 0;
  pid_t found = -1;
  g_other = 0;
  if (sysctl(mib, 4, NULL, &len, NULL, 0) != 0 || len == 0) {
    return g_pid = -1;
  }
  len += len / 4;
  uint8_t *all = malloc(len);
  if (all && sysctl(mib, 4, all, &len, NULL, 0) == 0) {
    for (size_t at = 0; at + sizeof(struct kinfo_proc) <= len;) {
      struct kinfo_proc *p = (struct kinfo_proc *)(all + at);
      if (p->ki_structsize < (int)sizeof(*p)) {
        break;
      }
      if (strcmp(p->ki_comm, "eboot.bin") == 0) {
        if (has_title(p->ki_pid, "PPSA38500")) {
          found = p->ki_pid;
        } else {
          g_other |= has_title(p->ki_pid, "PPSA01547") || has_title(p->ki_pid, "PPSA29660");
        }
      }
      at += (size_t)p->ki_structsize;
    }
  }
  free(all);
  return g_pid = found;
}

uint64_t
target_base(void) {
  uint32_t handle = 0;
  if (g_pid <= 0 || kernel_dynlib_handle(g_pid, "eboot.bin", &handle) != 0) {
    return 0;
  }
  intptr_t base = kernel_dynlib_mapbase_addr(g_pid, handle);
  return base > 0 ? (uint64_t)base : 0;
}

/* The player stands in the world and the story's records are there. */
static int
world_is_there(void) {
  uint64_t ped;
  Record record;
  if (!g_base || engine_u64(RT(PLAYER_PED), &ped) != 0 || ped < USER_MIN || ped >= USER_MAX) {
    return 0;
  }
  for (int i = 0; i < g_mission_count; i++) {
    if (g_missions[i].in_engine) {
      return engine_record(g_missions[i].key, &record) == 1;
    }
  }
  return 0;
}

/* --- one copy at a time --- */

/* Asks a copy that is running already to stop. 1 when it won't: it has a replay open. */
static int
ask_older_copy(void) {
  static const char ASK[] = "POST /stop HTTP/1.1\r\nHost: 127.0.0.1\r\nX-Mission-Replay: 1\r\n\r\n";
  struct sockaddr_in at = {.sin_family = AF_INET, .sin_port = htons(PORT), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  struct timeval limit = {5, 0};
  char said[1024];
  size_t have = 0;
  int s = socket(AF_INET, SOCK_STREAM, 0);
  said[0] = 0;
  if (s < 0) {
    return 0;
  }
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
  if (connect(s, (struct sockaddr *)&at, sizeof(at)) == 0 && send(s, ASK, sizeof(ASK) - 1, 0) > 0) {
    ssize_t n;
    while (have + 1 < sizeof(said) && (n = recv(s, said + have, sizeof(said) - 1 - have, 0)) > 0) {
      have += (size_t)n;
      said[have] = 0;
    }
  }
  close(s);
  return strstr(said, "\"ok\":false") != NULL;
}

static int
take_the_door(void) {
  uint64_t end = clock_ms() + TAKEOVER_MS;
  while (web_open(PORT) != 0) {
    if (ask_older_copy()) {
      notify("GTA Replay is running already and has a replay open. Finish or cancel that one first.");
      return -1;
    }
    if (clock_ms() >= end) {
      notify("GTA Replay could not start: port %d is in use.", PORT);
      return -1;
    }
    sleep_ms(500);
  }
  return 0;
}

/* The console's address on the network, "" when not known. */
static void
own_address(char out[INET_ADDRSTRLEN]) {
  struct ifaddrs *all, *one;
  out[0] = 0;
  if (getifaddrs(&all) != 0) {
    return;
  }
  for (one = all; one; one = one->ifa_next) {
    if (one->ifa_addr && one->ifa_addr->sa_family == AF_INET && !(one->ifa_flags & IFF_LOOPBACK) && (one->ifa_flags & IFF_UP)) {
      struct sockaddr_in *in = (struct sockaddr_in *)(void *)one->ifa_addr;
      if (in->sin_addr.s_addr && inet_ntop(AF_INET, &in->sin_addr, out, INET_ADDRSTRLEN)) {
        break;
      }
    }
  }
  freeifaddrs(all);
}

/* --- the run --- */

typedef enum { NO_GAME, NO_WORLD, IN_WORLD, REFUSED } Where;

static WebState g_web = {0, "GTA VI is not running. Start it and load your save.", LOG_PATH};
static char g_refused[256];

static void
tell_ready(void) {
  char address[INET_ADDRSTRLEN];
  own_address(address);
  if (address[0]) {
    notify("GTA Replay is ready. On your phone or computer, open http://%s:%d", address, PORT);
  } else {
    notify("GTA Replay is ready. On your phone or computer, open the PS5's address with :%d behind it.", PORT);
  }
}

extern const uint8_t g_menu_elf[], g_menu_elf_end[];     /* ps5/menu.S */

static int g_menu_tries;
static uint64_t g_menu_next;

/* Starts the menu in the game, once in each run of the game, unless one is there. In the world only: Leonida Enhanced
 * is in the game by then, and has to be first. */
static void
start_menu(void) {
  uint64_t there;
  size_t len = (size_t)(g_menu_elf_end - g_menu_elf);
  if (g_menu_tries >= MENU_TRIES || clock_ms() < g_menu_next || len == 0) {
    return;
  }
  if (engine_u64(RT(MENU_LINK_AT), &there) != 0) {
    return;
  }
  if (there || access(NO_MENU_PATH, F_OK) == 0) {
    log_text(there ? "a menu is in the game already" : "the menu is switched off by " NO_MENU_PATH);
    g_menu_tries = MENU_TRIES;
    return;
  }
  int sent = launch_elf(g_menu_elf, len, LOADER_PORT);
  log_text("the menu: %s", sent == 0 ? "started" : last_error());
  g_menu_next = clock_ms() + MENU_RETRY_MS;
  g_menu_tries = sent == 0 ? MENU_TRIES : g_menu_tries + 1;
  if (sent != 0 && g_menu_tries >= MENU_TRIES) {
    notify("GTA Replay: the menu in the game could not start. The web page works without it.");
  }
}

static Where
refuse(void) {
  text_set(g_refused, sizeof(g_refused), "Stopped: %s.", last_error());
  notify("GTA Replay: %s", g_refused);
  g_web.text = g_refused;
  return REFUSED;
}

static uint64_t g_waits;                    /* since when for VIModLoader, 0: not */
static uint64_t g_tries;                    /* since when the hook does not go in, 0: not */

/* Its port is taken. Asking for it by a connection would keep VIModLoader busy. */
static int
vimod_runs(void) {
  struct sockaddr_in at = {.sin_family = AF_INET, .sin_port = htons(VIMOD_PORT), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  int s = socket(AF_INET, SOCK_STREAM, 0);
  int taken = s >= 0 && bind(s, (struct sockaddr *)&at, sizeof(at)) != 0 && errno == EADDRINUSE;
  if (s >= 0) {
    close(s);
  }
  return taken;
}

static Where
enter_world(uint64_t *seen) {
  if (stub_wait(vimod_runs(), g_waits ? clock_ms() - g_waits : 0)) {
    if (!g_waits) {
      g_waits = clock_ms();
      log_text("VIModLoader is still loading: waiting for it");
      g_web.text = "Waiting until VIModLoader is done loading.";
    }
    *seen = clock_ms();                       /* and SETTLE_MS more once it is done */
    return NO_WORLD;
  }
  if (g_waits) {
    log_text("waited %u s for VIModLoader", (unsigned)((clock_ms() - g_waits) / 1000));
  }
  log_text("in the world: pid %d, base %#llx", (int)g_pid, (unsigned long long)g_base);
  if (target_check(RT(SCRIPT_SLOT)) != 0) {
    set_error("the game's memory can't be written on this console");
    return refuse();
  }
  if (stub_install() != 0) {
    if (!g_tries) {
      g_tries = clock_ms();
    }
    if (clock_ms() - g_tries >= RETRY_FOR_MS) {
      return refuse();
    }
    log_text("not yet: %s", last_error());
    *seen = clock_ms();
    return NO_WORLD;
  }
  g_waits = 0;
  g_tries = 0;
  g_web.world = 1;
  session_begin();
  tell_ready();
  return IN_WORLD;
}

/* Once a second: is the game still there, and where is it? */
static Where
look(Where now, uint64_t *seen) {
  pid_t before = g_pid;
  target_find();
  if (g_pid <= 0 || (before > 0 && g_pid != before)) {
    if (now != NO_GAME) {
      log_text("the game closed");
    }
    g_base = 0;
    g_waits = 0;
    g_tries = 0;
    menu_link_forget();
    g_menu_tries = 0;
    g_menu_next = 0;
    g_web.world = 0;
    g_web.text = g_other ? "This GTA VI is not PPSA38500, the only one this build is for."
                         : "GTA VI is not running. Start it and load your save.";
    *seen = 0;
    if (g_pid <= 0) {
      return NO_GAME;
    }
    now = NO_GAME;
  }
  if (now == REFUSED) {
    return now;
  }
  if (now == NO_GAME) {
    g_base = target_base();
    if (!g_base) {
      return NO_GAME;
    }
    log_text("GTA VI: pid %d, base %#llx", (int)g_pid, (unsigned long long)g_base);
    g_web.text = "Waiting until you are in the world with your save loaded.";
    now = NO_WORLD;
  }
  if (!world_is_there()) {
    if (now == IN_WORLD) {
      log_text("out of the world");             /* another save is loading, or the main menu */
      g_web.world = 0;
      g_web.text = "Waiting until you are in the world with your save loaded.";
    }
    *seen = 0;
    return NO_WORLD;
  }
  if (now == NO_WORLD) {
    if (!*seen) {
      *seen = clock_ms();
    }
    return clock_ms() - *seen >= SETTLE_MS ? enter_world(seen) : NO_WORLD;
  }
  return now;
}

int
main(void) {
  uint64_t next = 0, seen = 0;
  Where where = NO_GAME;
  int stop = 0;
  syscall(SYS_thr_set_name, -1, "mission-replay.elf");
  signal(SIGPIPE, SIG_IGN);
  if (take_the_door() != 0) {
    return 1;
  }
  mkdir(LOG_DIR, 0777);
  rename(LOG_PATH, OLD_LOG_PATH);
  g_log = fopen(LOG_PATH, "w");
  log_text("GTA Replay " VERSION ", firmware %#x", kernel_get_fw_version());
  notify("GTA Replay: waiting until you are in the world with your save loaded.");
  while (!stop) {
    if (clock_ms() >= next) {
      where = look(where, &seen);
      next = clock_ms() + LOOK_MS;
    }
    if (where == IN_WORLD) {
      session_tick();
      start_menu();
    }
    if (g_base) {
      menu_link_tick(where == IN_WORLD, g_web.text);
    }
    stop = web_serve(&g_web, TICK_MS);
  }
  web_close();
  if (where == IN_WORLD) {
    int left = stub_remove();
    log_text(left == 0 ? "the hook is out" : left > 0 ? "another mod hooked in after us: the hook stays, doing nothing"
                                                      : "the hook could not be taken out");
  }
  notify("GTA Replay has stopped.");
  return 0;
}
