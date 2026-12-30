/* What the game's own tables say about the missions that data/side.tsv only names. */
#include "missions.h"

#include <stdio.h>
#include <string.h>

#include "addresses.h"
#include "conditions.h"
#include "engine.h"
#include "platform.h"
#include "text.h"

#define DEF_KEY 0x10
#define DEF_PLACE 0x30
#define CHARACTER_CLASS 0xA06A820u
#define MORE (g_mission_count - g_known_count)
#define MORE_MAX 96

typedef struct {
  int definitions[MORE_MAX];                /* how many have this one's key */
  int checked, agree;                       /* the same look at the missions we know */
} Search;

static int
index_of(uint32_t key) {
  for (int i = 0; i < g_mission_count; i++) {
    if (g_missions[i].key == key) {
      return i;
    }
  }
  return -1;
}

static int
take_definition(void *to, uint64_t content_hash, const uint8_t *raw) {
  Search *search = to;
  uint32_t key;
  memcpy(&key, raw + DEF_KEY, sizeof(key));
  int i = key ? index_of(key) : -1;
  if (i < 0) {
    return 0;
  }
  if (i < g_known_count) {
    search->checked++;
    search->agree += g_missions[i].id_hash == content_hash;
    return 0;
  }
  if (search->definitions[i - g_known_count]++ == 0) {
    memcpy(g_missions[i].content_id, raw, 16);
    memcpy(g_missions[i].position, raw + DEF_PLACE, 12);
    g_missions[i].id_hash = content_hash;
  }
  return 0;
}

static int
take_record(void *to, const Record *record, const uint32_t *redirects, int count) {
  (void)to;
  int i = index_of(record->key);
  if (i >= g_known_count) {
    g_missions[i].in_engine = 1;
  }
  for (int k = 0; k < count; k++) {
    i = index_of(redirects[k]);
    if (i >= g_known_count && redirects[k] != record->key) {
      g_missions[i].location_node = record->key;
    }
  }
  return 0;
}

/* "Jason" or "Lucia" when the game lets only that one start it. */
static const char *
who_may(uint64_t content_hash) {
  Condition conditions[MAX_CONDITIONS];
  uint8_t list[MAX_LIST * 8];
  int n, entries;
  if (engine_content_conditions(content_hash, conditions, MAX_CONDITIONS, &n) != 1) {
    return "";
  }
  for (int i = 0; i < n; i++) {
    uint32_t id;
    if (conditions[i].vtable != CHARACTER_CLASS || engine_condition_list(conditions[i].address, 8, list, sizeof(list), &entries) != 0 ||
        entries != 1) {
      continue;
    }
    memcpy(&id, list, sizeof(id));
    const char *name = character_name(id);
    return name ? name : "";
  }
  return "";
}

int
missions_find(void) {
  Search search = {0};
  int ready = 0;
  if (MORE > MORE_MAX) {
    set_error("the list is too long for this build");
    return -1;
  }
  for (int i = g_known_count; i < g_mission_count; i++) {
    MissionInfo *m = &g_missions[i];
    memset(m->content_id, 0, sizeof(m->content_id));
    memset(m->position, 0, sizeof(m->position));
    m->id_hash = 0;
    m->in_engine = 0;
    m->location_node = 0;
    m->character = "";
  }
  int bad = engine_definitions(take_definition, &search) != 0 || engine_records(take_record, NULL) != 0;
  for (int i = g_known_count; i < g_mission_count; i++) {
    MissionInfo *m = &g_missions[i];
    int definitions = search.definitions[i - g_known_count];
    /* With more than one there is no telling which of them is the mission. */
    if (bad || definitions != 1 || !m->in_engine) {
      log_text("  not to be replayed: %08x %s, %d definitions, %s record", m->key, m->title, definitions, m->in_engine ? "a" : "no");
      m->id_hash = 0;
      m->in_engine = 0;
      continue;
    }
    m->character = who_may(m->id_hash);
    ready++;
  }
  log_text("strangers and side jobs: %d of %d are in this game; %d of %d known missions are where they should be", ready, MORE,
           search.agree, search.checked);
  return bad ? -1 : 0;
}

/* --- the whole list, to find out what else there is --- */

typedef struct {
  int (*put)(void *to, const char *line);
  void *to;
} Out;

static int
tell_definition(void *to, uint64_t content_hash, const uint8_t *raw) {
  Out *out = to;
  char line[1024];
  uint32_t status = 0;
  Condition conditions[MAX_CONDITIONS];
  int n = 0, known = engine_status(content_hash, &status);
  text_set(line, sizeof(line), "D ");
  for (int i = 0; i < DEFINITION_BYTES; i++) {
    text_add(line, sizeof(line), "%02x", raw[i]);
  }
  text_add(line, sizeof(line), " enabled %d status %d %d conditions", engine_enabled(content_hash), known, (int)status);
  engine_content_conditions(content_hash, conditions, MAX_CONDITIONS, &n);
  for (int i = 0; i < n; i++) {
    text_add(line, sizeof(line), " %x", conditions[i].vtable);
  }
  text_add(line, sizeof(line), "\n");
  return out->put(out->to, line);
}

static int
tell_record(void *to, const Record *record, const uint32_t *redirects, int count) {
  Out *out = to;
  char line[1024];
  text_set(line, sizeof(line), "R %08x flags %05x reason %u places", record->key, record->flags, record->reason);
  for (int i = 0; i < count; i++) {
    text_add(line, sizeof(line), " %08x", redirects[i]);
  }
  text_add(line, sizeof(line), "\n");
  return out->put(out->to, line);
}

int
missions_tell(int (*put)(void *to, const char *line), void *to) {
  Out out = {put, to};
  return engine_definitions(tell_definition, &out) != 0 || engine_records(tell_record, &out) != 0 ? -1 : 0;
}
