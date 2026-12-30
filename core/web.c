#include "web.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "actions.h"
#include "favorites.h"
#include "missions.h"
#include "platform.h"
#include "session.h"
#include "stub_link.h"
#include "text.h"

#define REQUEST_CAP 4096
#define BODY_CAP 65536
#define REQUEST_MS 1500                     /* for a whole request: the replay waits meanwhile */

extern const char g_page[];

static int g_door = -1;
static char g_body[BODY_CAP];

int
web_open(int port) {
  struct sockaddr_in at = {.sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr.s_addr = htonl(INADDR_ANY)};
  int one = 1;
  g_door = socket(AF_INET, SOCK_STREAM, 0);
  if (g_door < 0) {
    return -1;
  }
  setsockopt(g_door, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  if (bind(g_door, (struct sockaddr *)&at, sizeof(at)) != 0 || listen(g_door, 8) != 0) {
    web_close();
    return -1;
  }
  return 0;
}

void
web_close(void) {
  if (g_door >= 0) {
    close(g_door);
  }
  g_door = -1;
}

static void
send_all(int s, const char *data, size_t len) {
  uint64_t end = clock_ms() + REQUEST_MS;
  while (len && clock_ms() < end) {
    ssize_t n = send(s, data, len, 0);
    if (n <= 0) {
      return;
    }
    data += n;
    len -= (size_t)n;
  }
}

static void
answer(int s, const char *status, const char *type, const char *body, size_t len) {
  char head[320];
  text_set(head, sizeof(head),
           "HTTP/1.1 %s\r\nContent-Type: %s; charset=utf-8\r\nContent-Length: %zu\r\nCache-Control: no-store\r\n"
           "X-Frame-Options: DENY\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n",
           status, type, len);
  send_all(s, head, strlen(head));
  send_all(s, body, len);
}

/* For words that go into JSON; ours are plain ASCII, this keeps it valid whatever they are. */
static void
add_string(char *out, size_t cap, const char *text) {
  text_add(out, cap, "\"");
  for (; *text; text++) {
    if (*text == '"' || *text == '\\') {
      text_add(out, cap, "\\%c", *text);
    } else if (*text >= ' ' && *text < 0x7F) {
      text_add(out, cap, "%c", *text);
    }
  }
  text_add(out, cap, "\"");
}

static void
answer_state(int s, const WebState *state) {
  static const char *const NAMES[] = {"idle", "opening", "waiting", "ready", "playing", "restoring", "watching", "switching"};
  size_t cap = sizeof(g_body);
  const MissionInfo *now = state->world ? session_mission() : NULL;
  text_set(g_body, cap, "{\"world\":%s,\"alive\":%s,\"auto\":%s,\"unfinished\":%s,\"phase\":\"%s\",\"text\":", state->world ? "true" : "false",
           state->world && stub_alive() ? "true" : "false", session_auto_switch() ? "true" : "false", session_unfinished() ? "true" : "false",
           state->world ? NAMES[session_phase()] : "idle");
  add_string(g_body, cap, state->world ? session_text() : state->text);
  text_add(g_body, cap, ",\"mission\":");
  add_string(g_body, cap, now ? now->title : "");
  text_add(g_body, cap, ",\"missions\":[");
  static Listed list[MENU_MISSIONS];
  /* Not during a replay: the one that is open has no done mark then. */
  int listed = state->world && !now ? session_list(list, MENU_MISSIONS) : 0;
  for (int i = 0; i < listed; i++) {
    const MissionInfo *m = list[i].info;
    text_add(g_body, cap, "%s{\"key\":\"%08x\",\"who\":\"%s\",\"area\":%s,\"chapter\":%d,\"state\":%d,\"favorite\":%s,\"title\":", i ? "," : "", m->key, m->character,
             list[i].state == LISTED_REPLAY && session_needs_area(m) ? "true" : "false", m->chapter, list[i].state,
             favorites_has(m->key) ? "true" : "false");
    add_string(g_body, cap, m->title);
    text_add(g_body, cap, "}");
  }
  text_add(g_body, cap, "]}");
  answer(s, "200 OK", "application/json", g_body, strlen(g_body));
}

static int
send_line(void *to, const char *line) {
  int s = *(int *)to;
  size_t used = strlen(g_body), len = strlen(line);
  if (used + len + 1 > sizeof(g_body)) {
    size_t sent = 0;
    while (sent < used) {
      ssize_t n = send(s, g_body + sent, used - sent, 0);
      if (n <= 0) {
        return -1;                          /* nobody listens any more */
      }
      sent += (size_t)n;
    }
    used = 0;
  }
  memcpy(g_body + used, line, len + 1);
  return 0;
}

/* Everything the game's story tables have, as text. Its length isn't known before, so the end of the connection ends it. */
static void
answer_story(int s, const WebState *state) {
  static const char head[] = "HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nCache-Control: no-store\r\n"
                             "X-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n";
  if (!state->world || session_phase() != PHASE_IDLE) {
    const char *text = state->world ? "A replay is on. Finish or cancel it first." : state->text;
    answer(s, "409 Conflict", "text/plain", text, strlen(text));
    return;
  }
  send_all(s, head, sizeof(head) - 1);
  text_set(g_body, sizeof(g_body), "GTA Replay story tables 1\n");
  int bad = missions_tell(send_line, &s);
  send_line(&s, bad ? "stopped\n" : "end\n");
  send_all(s, g_body, strlen(g_body));
}

static void
answer_result(int s, int bad, const char *text) {
  size_t cap = sizeof(g_body);
  text_set(g_body, cap, "{\"ok\":%s,\"text\":", bad ? "false" : "true");
  add_string(g_body, cap, text);
  text_add(g_body, cap, "}");
  answer(s, "200 OK", "application/json", g_body, strlen(g_body));
}

/* What a button asks for, 0 when there is no such button. */
static uint32_t
asked_for(const char *path, uint32_t *key) {
  static const struct {
    const char *path;
    uint32_t what;
  } BUTTONS[] = {{"/cancel", MENU_CANCEL}, {"/doors", MENU_DOORS}, {"/step", MENU_STEP}, {"/partner", MENU_PARTNER}, {"/car", MENU_CAR}, {"/event", MENU_EVENT}};
  if (strncmp(path, "/replay/", 8) == 0) {
    *key = (uint32_t)strtoul(path + 8, NULL, 16);
    return MENU_REPLAY;
  }
  if (strncmp(path, "/favorite/on/", 13) == 0 || strncmp(path, "/favorite/off/", 14) == 0) {
    int on = path[11] == 'n';
    *key = (uint32_t)strtoul(path + (on ? 13 : 14), NULL, 16);
    return on ? MENU_FAVORITE : MENU_NO_FAVORITE;
  }
  if (strcmp(path, "/switch/on") == 0 || strcmp(path, "/switch/off") == 0) {
    *key = path[9] == 'n';
    return MENU_AUTO_SWITCH;
  }
  if (strcmp(path, "/unfinished/on") == 0 || strcmp(path, "/unfinished/off") == 0) {
    *key = path[13] == 'n';
    return MENU_UNFINISHED;
  }
  for (size_t i = 0; i < sizeof(BUTTONS) / sizeof(BUTTONS[0]); i++) {
    if (strcmp(path, BUTTONS[i].path) == 0) {
      return BUTTONS[i].what;
    }
  }
  return 0;
}

static void
answer_log(int s, const char *path) {
  FILE *f = fopen(path, "r");
  size_t n = 0;
  if (f) {
    /* its end, when it is long */
    if (fseek(f, 0, SEEK_END) == 0 && ftell(f) > (long)sizeof(g_body)) {
      fseek(f, -(long)sizeof(g_body), SEEK_END);
    } else {
      rewind(f);
    }
    n = fread(g_body, 1, sizeof(g_body), f);
    fclose(f);
  }
  answer(s, "200 OK", "text/plain", g_body, n);
}

/* The whole head of a request, 0 or -1. Requests here have no body. */
static int
read_request(int s, char *text, size_t cap) {
  uint64_t end = clock_ms() + REQUEST_MS;
  size_t have = 0;
  while (have + 1 < cap && clock_ms() < end) {
    ssize_t n = recv(s, text + have, cap - 1 - have, 0);
    if (n <= 0) {
      return -1;
    }
    have += (size_t)n;
    text[have] = 0;
    if (strstr(text, "\r\n\r\n")) {
      return 0;
    }
  }
  return -1;
}

/* The value of a header, or "". */
static void
header(const char *request, const char *name, char *out, size_t cap) {
  size_t len = strlen(name);
  out[0] = 0;
  for (const char *line = strstr(request, "\r\n"); line; line = strstr(line, "\r\n")) {
    line += 2;
    if (strncasecmp(line, name, len) == 0 && line[len] == ':') {
      line += len + 1;
      line += strspn(line, " ");
      text_set(out, cap, "%.*s", (int)strcspn(line, "\r\n"), line);
      return;
    }
  }
}

static int
handle(int s, const WebState *state) {
  static char request[REQUEST_CAP];
  char value[64], *path, *end;
  uint32_t what, key = 0;
  if (read_request(s, request, sizeof(request)) != 0) {
    return 0;
  }
  /* Only by the console's number: a name could be a web site's that was pointed here. */
  header(request, "Host", value, sizeof(value));
  if (!value[0] || strspn(value, "0123456789.:") != strlen(value)) {
    answer(s, "403 Forbidden", "text/plain", "", 0);
    return 0;
  }
  int post = strncmp(request, "POST ", 5) == 0;
  if (!post && strncmp(request, "GET ", 4) != 0) {
    answer(s, "405 Method Not Allowed", "text/plain", "", 0);
    return 0;
  }
  if (post) {
    /* Another site's page can't send this header along. */
    header(request, "X-Mission-Replay", value, sizeof(value));
    if (strcmp(value, "1") != 0) {
      answer(s, "403 Forbidden", "text/plain", "", 0);
      return 0;
    }
  }
  path = request + (post ? 5 : 4);
  end = path + strcspn(path, " \r\n");
  *end = 0;
  if (!post && strcmp(path, "/") == 0) {
    answer(s, "200 OK", "text/html", g_page, strlen(g_page));
  } else if (!post && strcmp(path, "/state") == 0) {
    answer_state(s, state);
  } else if (!post && strcmp(path, "/log") == 0) {
    answer_log(s, state->log_path);
  } else if (!post && strcmp(path, "/story") == 0) {
    answer_story(s, state);
  } else if (post && (what = asked_for(path, &key)) != 0) {
    const char *said = state->text;
    int bad = !state->world || action_do(what, key, &said) != 0;
    answer_result(s, bad, said);
  } else if (post && strcmp(path, "/stop") == 0) {
    if (state->world && session_phase() != PHASE_IDLE) {
      answer_result(s, 1, "A replay is on. Finish or cancel it first.");
      return 0;
    }
    text_set(g_body, sizeof(g_body), "{\"ok\":true,\"text\":\"GTA Replay has stopped.\"}");
    answer(s, "200 OK", "application/json", g_body, strlen(g_body));
    return 1;
  } else {
    answer(s, "404 Not Found", "text/plain", "", 0);
  }
  return 0;
}

int
web_serve(const WebState *state, int ms) {
  struct pollfd ready = {.fd = g_door, .events = POLLIN};
  if (poll(&ready, 1, ms) <= 0) {
    return 0;
  }
  int s = accept(g_door, NULL, NULL);
  if (s < 0) {
    return 0;
  }
  struct timeval limit = {0, 400000};
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
  setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
  int stop = handle(s, state);
  shutdown(s, SHUT_WR);
  close(s);
  return stop;
}
