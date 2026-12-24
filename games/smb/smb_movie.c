// Movies of the emulators runs are made on: they open as recordings, and runs
// are written as movies for FCEUX and BizHawk.
#include "smb_module.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include <stb_image.h> // for its inflate

// A movie as its file has it: an entry for each of the emulator's frames,
// which are not quite the game's ticks.
typedef struct movie {
  smb_game_input *frames; // `commands` come before the frame here
  uint32_t count, room;
  char rom[80]; // its checksum, in hexadecimal
  int lead;     // the emulator's frames before the first one the game reads, usually
  int more;     // so many more after a reset
  bool exact;   // `lead` is right: FrameTee wrote it
  bool failed;  // out of memory
} movie;

typedef struct text { const char *at, *end; } text;

static bool fail(char *error, size_t size, const char *format, ...) {
  va_list args;
  va_start(args, format);
  vsnprintf(error, size, format, args);
  va_end(args);
  return false;
}

static void add_frame(movie *m, uint8_t commands, uint8_t pad1, uint8_t pad2) {
  if (m->count == m->room) {
    const uint32_t room = m->room ? m->room * 2 : 1 << 14;
    smb_game_input *frames = m->failed ? NULL : realloc(m->frames, room * sizeof(*frames));
    if (!frames) {
      m->failed = true;
      return;
    }
    m->frames = frames;
    m->room = room;
  }
  m->frames[m->count++] = (smb_game_input){{pad1, pad2}, commands & 3, 0};
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static bool next_line(text *t, text *line) {
  if (t->at >= t->end) return false;
  const char *stop = memchr(t->at, '\n', (size_t)(t->end - t->at));
  line->at = t->at;
  line->end = stop ? stop : t->end;
  t->at = stop ? stop + 1 : t->end;
  if (line->end > line->at && line->end[-1] == '\r') --line->end;
  return true;
}

// The value of a "key value" line, or false.
static bool line_value(text line, const char *key, char *out, size_t size) {
  const size_t length = strlen(key);
  if ((size_t)(line.end - line.at) <= length || strncmp(line.at, key, length) != 0 || line.at[length] != ' ') return false;
  snprintf(out, size, "%.*s", (int)(line.end - line.at - (ptrdiff_t)length - 1), line.at + length + 1);
  return true;
}

static uint8_t text_pad(const char *at, const char *end) {
  static const uint8_t kOrder[8] = {SMB_RIGHT, SMB_LEFT, SMB_DOWN, SMB_UP, SMB_START, SMB_SELECT, SMB_B, SMB_A};
  uint8_t pad = 0;
  for (int i = 0; i < 8 && at + i < end; ++i)
    if (at[i] != ' ' && at[i] != '.') pad |= kOrder[i];
  return pad;
}

static uint8_t reversed(uint8_t bits) {
  uint8_t out = 0;
  for (int i = 0; i < 8; ++i) out |= (uint8_t)((bits >> i & 1) << (7 - i));
  return out;
}

// --- FCEUX's .fm2 and .fm3 -----------------------------------------------------------

static size_t decode_base64(const char *in, uint8_t *out, size_t size) {
  uint32_t bits = 0;
  int have = 0;
  size_t n = 0;
  for (; *in; ++in) {
    const int c = (unsigned char)*in;
    const int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
    if (v < 0) break;
    bits = bits << 6 | (uint32_t)v;
    if ((have += 6) >= 8 && n < size) have -= 8, out[n++] = (uint8_t)(bits >> have);
  }
  return n;
}

static bool read_fm2(movie *m, const uint8_t *data, size_t size, char *error, size_t error_size) {
  text all = {(const char *)data, (const char *)data + size}, line;
  char value[256];
  bool port[2] = {false, false}, four = false, binary = false;
  size_t length = SIZE_MAX;
  while (all.at < all.end && *all.at != '|' && next_line(&all, &line)) {
    if (line_value(line, "palFlag", value, sizeof(value)) && value[0] == '1') return fail(error, error_size, "the movie is for the PAL version");
    if (line_value(line, "savestate", value, sizeof(value))) return fail(error, error_size, "the movie starts from a savestate, not from power-on");
    if (line_value(line, "port0", value, sizeof(value))) port[0] = value[0] == '1';
    if (line_value(line, "port1", value, sizeof(value))) port[1] = value[0] == '1';
    if (line_value(line, "fourscore", value, sizeof(value))) four = value[0] == '1';
    if (line_value(line, "comment", value, sizeof(value)) && !strcmp(value, "author FrameTee")) m->exact = true;
    if (line_value(line, "binary", value, sizeof(value))) binary = value[0] == '1';
    if (line_value(line, "length", value, sizeof(value))) length = strtoul(value, NULL, 10); // more follows in an .fm3
    if (line_value(line, "romChecksum", value, sizeof(value))) {
      uint8_t sum[32];
      const size_t n = strncmp(value, "base64:", 7) == 0 ? decode_base64(value + 7, sum, sizeof(sum)) : 0;
      for (size_t i = 0; i < n; ++i) snprintf(m->rom + 2 * i, 3, "%02x", sum[i]);
    }
  }
  if (binary) {
    const size_t record = four ? 5 : 1u + port[0] + port[1];
    const uint8_t *p = (const uint8_t *)all.at + (all.at < all.end);
    for (; (size_t)(data + size - p) >= record && m->count < length && !m->failed; p += record) {
      const uint8_t one = four || port[0] ? reversed(p[1]) : 0, two = four ? reversed(p[2]) : port[1] ? reversed(p[1 + port[0]]) : 0;
      add_frame(m, p[0], one, two);
    }
    return true;
  }
  while (m->count < length && next_line(&all, &line)) {
    if (line.at >= line.end || *line.at != '|') continue;
    const char *part[4] = {line.at + 1, line.end, line.end, line.end};
    int parts = 1;
    for (const char *c = line.at + 1; c < line.end && parts < 4; ++c)
      if (*c == '|') part[parts++] = c + 1;
    if (parts < 2) continue;
    add_frame(m, (uint8_t)atoi(part[0]), text_pad(part[1], part[2] > part[1] ? part[2] - (parts > 2) : line.end), parts > 3 ? text_pad(part[2], part[3] - 1) : 0);
  }
  return true;
}

// --- FCEU's .fcm and Famtasia's .fmv ----------------------------------------

static bool read_fcm(movie *m, const uint8_t *data, size_t size, char *error, size_t error_size) {
  static const uint8_t kOrder[8] = {SMB_A, SMB_B, SMB_SELECT, SMB_START, SMB_UP, SMB_DOWN, SMB_LEFT, SMB_RIGHT};
  if (size < 48 || le32(data + 4) != 2) return fail(error, error_size, "this version of .fcm is not supported");
  if (data[8] & 4) return fail(error, error_size, "the movie is for the PAL version");
  const uint32_t count = le32(data + 12), length = le32(data + 20), start = le32(data + 28);
  if (count > 1u << 22) return fail(error, error_size, "the movie is damaged"); // 19 hours
  for (int i = 0; i < 16; ++i) snprintf(m->rom + 2 * i, 3, "%02x", data[32 + i]);
  const uint8_t *p = start < size ? data + start : data + size, *end = length < (size_t)(data + size - p) ? p + length : data + size;
  uint8_t pads[4] = {0}, commands = 0;
  bool first = true, power_on = data[8] & 2;
  while (p < end) {
    const uint8_t update = *p++, bytes = update >> 5 & 3;
    uint32_t wait = 0;
    for (int i = 0; i < bytes && p < end; ++i) wait |= (uint32_t)*p++ << (8 * i);
    for (; wait && m->count < count; --wait) add_frame(m, commands, pads[0], pads[1]), commands = 0;
    if (!(update & 0x80)) {
      pads[update >> 3 & 3] ^= kOrder[update & 7];
    } else if ((update & 0x1f) == 1 || (update & 0x1f) == 2) {
      if (first && !m->count) power_on = true;
      else commands |= update & 3;
      first = false;
    }
  }
  while (m->count < count && !m->failed) add_frame(m, commands, pads[0], pads[1]), commands = 0;
  return power_on || fail(error, error_size, "the movie starts from a savestate, not from power-on");
}

static bool read_fmv(movie *m, const uint8_t *data, size_t size, char *error, size_t error_size) {
  static const uint8_t kOrder[8] = {SMB_RIGHT, SMB_LEFT, SMB_UP, SMB_DOWN, SMB_B, SMB_A, SMB_SELECT, SMB_START};
  if (size < 144) return fail(error, error_size, "the movie is cut off");
  if (data[4] & 0x80) return fail(error, error_size, "the movie starts from a savestate, not from power-on");
  const bool port[2] = {data[5] & 0x80, data[5] & 0x40};
  m->lead = 0;
  const size_t record = (size_t)port[0] + port[1];
  for (const uint8_t *p = data + 144; record && (size_t)(data + size - p) >= record; p += record) {
    uint8_t pads[2] = {0, 0};
    for (int i = 0, at = 0; i < 2; ++i) {
      if (!port[i]) continue;
      for (int bit = 0; bit < 8; ++bit)
        if (p[at] >> bit & 1) pads[i] |= kOrder[bit];
      ++at;
    }
    add_frame(m, 0, pads[0], pads[1]);
  }
  return true;
}

// --- BizHawk's .bk2, .tasproj and .bkm --------------------------------------

// A file in a zip archive, unpacked; NULL if it is not there.
static char *unzip(const uint8_t *data, size_t size, const char *name, size_t *out_size) {
  if (size < 22) return NULL;
  size_t end = size - 22;
  while (end && le32(data + end) != 0x06054b50) --end;
  if (le32(data + end) != 0x06054b50) return NULL;
  size_t at = le32(data + end + 16);
  for (int files = data[end + 10] | data[end + 11] << 8; files > 0 && at < size && size - at >= 46 && le32(data + at) == 0x02014b50; --files) {
    const uint8_t *entry = data + at;
    const size_t name_size = entry[28] | entry[29] << 8;
    const uint32_t packed = le32(entry + 20), unpacked = le32(entry + 24), local = le32(entry + 42);
    const int method = entry[10] | entry[11] << 8;
    at += 46 + name_size + (entry[30] | entry[31] << 8) + (entry[32] | entry[33] << 8);
    if (at > size || name_size < strlen(name) || strncmp((const char *)entry + 46, name, strlen(name)) != 0) continue;
    // Some have no extension.
    if (name_size > strlen(name) && entry[46 + strlen(name)] != '.') continue;
    if (local > size || size - local < 30 || unpacked > 1u << 29) return NULL;
    const size_t from = (size_t)local + 30 + (data[local + 26] | data[local + 27] << 8) + (data[local + 28] | data[local + 29] << 8);
    if (from > size || packed > size - from) return NULL;
    char *out = malloc((size_t)unpacked + 1);
    if (!out) return NULL;
    bool ok = false;
    if (method == 0 && packed == unpacked) memcpy(out, data + from, unpacked), ok = true;
    if (method == 8) ok = stbi_zlib_decode_noheader_buffer(out, (int)unpacked, (const char *)data + from, (int)packed) == (int)unpacked;
    if (!ok) {
      free(out);
      return NULL;
    }
    out[unpacked] = '\0';
    *out_size = unpacked;
    return out;
  }
  return NULL;
}

// The buttons in the order the log's key names them.
typedef struct log_button { uint8_t command, pad, bit; bool number; } log_button;

static int read_log_key(text key, log_button *buttons, int room) {
  static const struct { const char *name; uint8_t bit; } kNames[] = {
      {"A", SMB_A}, {"B", SMB_B}, {"Select", SMB_SELECT}, {"Start", SMB_START}, {"Up", SMB_UP}, {"Down", SMB_DOWN}, {"Left", SMB_LEFT}, {"Right", SMB_RIGHT}};
  int count = 0;
  while (key.at < key.end && count < room) {
    const char *stop = key.at;
    while (stop < key.end && *stop != '|' && *stop != '#') ++stop;
    char name[64];
    snprintf(name, sizeof(name), "%.*s", (int)(stop - key.at), key.at);
    key.at = stop + 1;
    if (!name[0]) continue;
    log_button b = {0};
    if (strcmp(name, "Reset") == 0) b.command = SMB_GAME_RESET;
    else if (strcmp(name, "Power") == 0) b.command = SMB_GAME_POWER;
    else if (strcmp(name, "Reset Cycle") == 0) b.number = true;
    else if ((strncmp(name, "P1 ", 3) == 0 || strncmp(name, "P2 ", 3) == 0))
      for (size_t i = 0; i < SMB_COUNT(kNames); ++i)
        if (strcmp(name + 3, kNames[i].name) == 0) b.pad = (uint8_t)(name[1] - '1'), b.bit = kNames[i].bit;
    buttons[count++] = b;
  }
  return count;
}

static void read_log(movie *m, text all) {
  log_button buttons[64];
  int count = 0;
  text line;
  while (next_line(&all, &line)) {
    if (line.end - line.at > 7 && strncmp(line.at, "LogKey:", 7) == 0) {
      count = read_log_key((text){line.at + 7, line.end}, buttons, 64);
    } else if (line.at < line.end && *line.at == '|') {
      smb_game_input in = {0};
      int n = 0;
      for (const char *c = line.at; c < line.end && n < count; ++c) {
        if (*c == '|') continue;
        if (buttons[n].number) { // up to a comma
          while (c < line.end && *c != ',') ++c;
        } else if (*c != '.' && *c != ' ') {
          in.commands |= buttons[n].command;
          in.pad[buttons[n].pad] |= buttons[n].bit;
        }
        ++n;
      }
      add_frame(m, in.commands, in.pad[0], in.pad[1]);
    }
  }
}

static bool read_header(movie *m, text all, char *error, size_t error_size) {
  text line;
  char value[128];
  m->lead = 1, m->more = 1;
  while (next_line(&all, &line)) {
    if (line_value(line, "Author", value, sizeof(value)) && !strcmp(value, "FrameTee")) m->exact = true;
    if (line_value(line, "Core", value, sizeof(value)) && strncmp(value, "Quick", 5) == 0) m->lead = m->more = 0;
    if ((line_value(line, "StartsFromSavestate", value, sizeof(value)) || line_value(line, "StartsFromSaveRam", value, sizeof(value))) &&
        (value[0] == '1' || value[0] == 't' || value[0] == 'T'))
      return fail(error, error_size, "the movie starts from a savestate, not from power-on");
    if (line_value(line, "Platform", value, sizeof(value)) && strcmp(value, "NES") != 0) return fail(error, error_size, "the movie is for another console (%s)", value);
    if (line_value(line, "PAL", value, sizeof(value)) && (value[0] == '1' || value[0] == 'T' || value[0] == 't')) return fail(error, error_size, "the movie is for the PAL version");
    if (line_value(line, "SHA1", value, sizeof(value)) || line_value(line, "MD5", value, sizeof(value))) {
      const char *sum = strrchr(value, ':');
      snprintf(m->rom, sizeof(m->rom), "%.64s", sum ? sum + 1 : value);
      for (char *c = m->rom; *c; ++c) *c = (char)tolower((unsigned char)*c);
    }
  }
  return true;
}

static bool read_bk2(movie *m, const uint8_t *data, size_t size, char *error, size_t error_size) {
  size_t header_size = 0, log_size = 0;
  char *header = unzip(data, size, "Header", &header_size), *input = unzip(data, size, "Input Log", &log_size);
  bool ok = header && input ? read_header(m, (text){header, header + header_size}, error, error_size) : fail(error, error_size, "not a BizHawk movie");
  if (ok) read_log(m, (text){input, input + log_size});
  free(header), free(input);
  return ok;
}

// Whether the file's start has it.
static bool has_text(const uint8_t *data, size_t size, const char *what) {
  const size_t length = strlen(what);
  for (size_t i = 0; i + length <= size && i < 4096; ++i)
    if (!memcmp(data + i, what, length)) return true;
  return false;
}

static bool read_bkm(movie *m, const uint8_t *data, size_t size, char *error, size_t error_size) {
  text all = {(const char *)data, (const char *)data + size}, line;
  if (!read_header(m, all, error, error_size)) return false;
  while (next_line(&all, &line)) {
    if (line.at >= line.end || *line.at != '|') continue;
    const char *one = memchr(line.at + 1, '|', (size_t)(line.end - line.at - 1));
    const char *two = one ? memchr(one + 1, '|', (size_t)(line.end - one - 1)) : NULL;
    if (one) add_frame(m, 0, text_pad(one + 1, two ? two : line.end), two ? text_pad(two + 1, line.end) : 0);
  }
  return true;
}

// --- from frames to ticks ---------------------------------------------------
// Emulators start their first frame at different moments, and FCEUX's usual
// picture unit misses a frame of lag now and then. So the movie is tried from
// each of a few frames on, and with one frame more where the console lags,
// for the way it gets furthest in the game.

typedef struct attempt {
  smb_world sim;
  uint32_t tick, last_progress;
  int64_t frame; // the movie's, which the next tick reads
  int finished, cleared, level;
  uint32_t best; // the furthest level, and how far there
  uint8_t mode;
} attempt;

enum { MAX_HOLDS = 64, MAX_LAGS = 256, AHEAD = 9000 };

typedef struct aligner {
  const movie *m;
  const smb_rom *rom;
  const uint8_t *memory;
  int offset;
  uint32_t holds[MAX_HOLDS]; // the ticks that do not use up a frame
  int hold_count;
  bool (*progress)(void *user, float fraction);
  void *user;
  bool cancelled;
} aligner;

static smb_game_input frame_at(const movie *m, int64_t i) { return i >= 0 && i < m->count ? m->frames[i] : (smb_game_input){0}; }

static bool held(const aligner *a, uint32_t tick) {
  for (int i = 0; i < a->hold_count; ++i)
    if (a->holds[i] == tick) return true;
  return false;
}

static void begin(const aligner *a, attempt *t) {
  memset(t, 0, sizeof(*t));
  smb_world_init(&t->sim, a->rom, a->memory);
  t->frame = a->offset;
  t->level = -1;
}

static smb_game_input advance(const aligner *a, attempt *t, bool hold) {
  smb_game_input in = frame_at(a->m, t->frame);
  in.commands = hold ? 0 : frame_at(a->m, t->frame + 1).commands;
  smb_game_tick(&t->sim, a->rom, in);
  if (in.commands) {
    if (in.commands & SMB_GAME_POWER) smb_world_init(&t->sim, a->rom, a->memory);
    t->frame += 1 + (a->offset > 0 ? a->offset : 0) + a->m->more;
    t->level = -1, t->mode = 0;
  } else if (!hold) {
    ++t->frame;
  }
  const uint8_t *ram = t->sim.ram;
  const int level = ram[SMB_WORLD] * 4 + ram[SMB_LEVEL_NUMBER];
  if (ram[SMB_MODE] == 1 && ram[SMB_MODE_TASK] == 3) {
    if (t->level >= 0 && level > t->level) ++t->cleared, t->last_progress = t->tick;
    const uint32_t far = (uint32_t)(level << 16 | ram[SMB_X_PAGE] << 8 | ram[SMB_X]);
    if (level < 32 && ram[SMB_PLAYER_TASK] == 8 && far > t->best) t->best = far;
    t->level = level;
  }
  if (ram[SMB_MODE] == 2 && t->mode != 2) {
    ++t->cleared, t->last_progress = t->tick;
    t->finished += ram[SMB_WORLD] == 7;
  }
  t->mode = ram[SMB_MODE];
  ++t->tick;
  return in;
}

static void finish(aligner *a, attempt *t, uint32_t limit) {
  while (t->frame < a->m->count && t->tick < limit && !a->cancelled) {
    advance(a, t, held(a, t->tick));
    if (!(t->tick & 0x3fff) && a->progress && !a->progress(a->user, (float)t->tick / (float)(a->m->count + 1) * 0.9f)) a->cancelled = true;
  }
}

static bool better(const attempt *a, const attempt *b) {
  if (!a->finished != !b->finished) return a->finished;
  if (a->cleared != b->cleared) return a->cleared > b->cleared;
  return a->best >> 16 > b->best >> 16;
}

static bool further(const attempt *a, const attempt *b) { return better(a, b) || (!better(b, a) && a->best > b->best); }

static void find_holds(aligner *a, attempt *best) {
  attempt *lags = malloc(MAX_LAGS * sizeof(*lags)), *t = malloc(3 * sizeof(*t)), *top = t + 1, *full = t + 2;
  while (lags && t && !best->finished && a->hold_count < MAX_HOLDS && !a->cancelled) {
    const uint32_t limit = best->last_progress + AHEAD;
    int count = 0;
    int64_t found = -1;
    begin(a, t);
    while (t->frame < a->m->count && t->tick <= limit && count < MAX_LAGS) {
      lags[count] = *t;
      const bool hold = held(a, t->tick);
      advance(a, t, hold);
      if (!t->sim.read_pads && !hold && t->tick > 9) ++count;
    }
    *top = *t;
    for (int i = 0; i < count && !a->cancelled; ++i) {
      *t = lags[i];
      const uint32_t tick = t->tick;
      advance(a, t, true);
      finish(a, t, limit);
      if (better(t, top)) *top = *t, found = tick;
    }
    if (found < 0) break;
    a->holds[a->hold_count++] = (uint32_t)found;
    begin(a, full);
    finish(a, full, UINT32_MAX);
    if (!better(full, best)) {
      --a->hold_count;
      break;
    }
    *best = *full;
  }
  free(lags), free(t);
}

static bool to_ticks(aligner *a, ft_recording *recording, bool *wants_pattern) {
  int offsets[] = {a->m->lead, 2, 3, 1, 4, 0, 5, -1}; // ties go to the first
  enum { OFFSETS = SMB_COUNT(offsets), START = 12000 };
  attempt *tries = malloc((OFFSETS + 2) * sizeof(*tries));
  if (!tries) return false;
  attempt *best = tries + OFFSETS, *full = best + 1;
  const int count = a->m->exact ? 1 : OFFSETS;
  int top = 0, chosen = -1;
  for (int i = 0; i < count; ++i) {
    a->offset = offsets[i];
    begin(a, &tries[i]);
    finish(a, &tries[i], START);
    if (further(&tries[i], &tries[top])) top = i;
  }
  for (int i = 0; i < count && !a->cancelled; ++i) {
    if (further(&tries[top], &tries[i])) continue;
    a->offset = offsets[i];
    *full = tries[i];
    finish(a, full, UINT32_MAX);
    if (chosen < 0 || further(full, best)) *best = *full, chosen = i;
  }
  a->offset = offsets[chosen < 0 ? 0 : chosen];
  if (!a->m->exact) find_holds(a, best);
  // Nearly no movie cares what memory holds at power-on.
  uint8_t memory[0x800];
  for (size_t i = 0; i < sizeof(memory); ++i) memory[i] = i & 4 ? 0xff : 0;
  a->memory = memory;
  begin(a, full);
  finish(a, full, UINT32_MAX);
  *wants_pattern = better(full, best);
  a->memory = NULL;
  const uint32_t room = a->m->count + MAX_HOLDS + 1;
  recording->inputs = malloc(room * sizeof(*recording->inputs));
  if (recording->inputs && !a->cancelled) {
    begin(a, full);
    while (full->frame < a->m->count && recording->count < room) recording->inputs[recording->count++] = advance(a, full, held(a, full->tick));
  }
  free(tries);
  return recording->inputs && !a->cancelled;
}

ft_recording *movie_open(const ft_engine_api *engine, const void *data, size_t size, const char *name,
                         bool (*progress)(void *user, float fraction), void *progress_user, char *error,
                         size_t error_size) {
  const uint8_t *bytes = data;
  movie m = {.lead = 2};
  bool ok;
  if (size > 48 && !memcmp(bytes, "FCM\x1a", 4)) ok = read_fcm(&m, bytes, size, error, error_size);
  else if (size > 4 && !memcmp(bytes, "FMV\x1a", 4)) ok = read_fmv(&m, bytes, size, error, error_size);
  else if (size > 4 && !memcmp(bytes, "PK\x03\x04", 4)) ok = read_bk2(&m, bytes, size, error, error_size);
  else if (size > 9 && !memcmp(bytes, "version 3", 9)) ok = read_fm2(&m, bytes, size, error, error_size);
  else if (has_text(bytes, size, "MovieVersion BizHawk")) ok = read_bkm(&m, bytes, size, error, error_size);
  else ok = fail(error, error_size, "not a movie of FCEUX, BizHawk, FCEU or Famtasia");
  // The cartridge's checksums, with the file's header and without.
  static const char *const kRoms[] = {"8e3630186e35d477231bf8fd50e54cdd", "811b027eaf99c2def7b933c5208636de",
                                      "facee9c577a5262dbe33ac4930bb0b58c8c037f7", "ea343f4e445a9050d4b4fbac2c77d0693b1d0922",
                                      "33d23c2f2cfa4c9efec87f7bc1321ce3ce6c89bd", "f94bb9bb55f325d9af8a0fff80b9376d"};
  bool known = !m.rom[0];
  for (size_t i = 0; i < SMB_COUNT(kRoms); ++i) known = known || !strcmp(m.rom, kRoms[i]);
  if (ok && !known) ok = fail(error, error_size, "the movie is for another ROM (checksum %s)", m.rom);
  if (ok && m.failed) ok = fail(error, error_size, "out of memory");
  if (ok && !m.count) ok = fail(error, error_size, "the movie is empty");

  ft_recording *recording = ok ? calloc(1, sizeof(*recording)) : NULL;
  smb_rom *rom = ok ? malloc(sizeof(*rom)) : NULL;
  if (ok && (!recording || !rom)) ok = fail(error, error_size, "out of memory");
  if (ok && !rom_find(engine, recording->rom, sizeof(recording->rom), rom)) {
    char directory[1024];
    engine->resolve_data_path("", directory, sizeof(directory));
    ok = fail(error, error_size, "the movie needs the Super Mario Bros. ROM: put it into %s", directory);
  }
  if (ok) {
    snprintf(recording->name, sizeof(recording->name), "%s", name ? name : "movie");
    const char *base = recording->rom;
    for (const char *c = base; *c; ++c)
      if (*c == '/' || *c == '\\') base = c + 1;
    snprintf(recording->rom_name, sizeof(recording->rom_name), "%.255s", base);
    aligner a = {.m = &m, .rom = rom, .progress = progress, .user = progress_user};
    bool wants_pattern = false;
    ok = to_ticks(&a, recording, &wants_pattern) || fail(error, error_size, a.cancelled ? "cancelled" : "out of memory");
    if (ok && wants_pattern)
      engine->log(FT_LOG_WARN, SMB_ID, "The movie needs memory filled as in FCEUX at power-on: turn that on in the starting state.");
  }
  free(rom);
  free(m.frames);
  if (ok) return recording;
  movie_close(recording);
  return NULL;
}

void movie_close(ft_recording *recording) {
  if (recording) free(recording->inputs);
  free(recording);
}

// --- writing movies ---------------------------------------------------------

const ft_exporter_desc kExporters[] = {
    {"fm2", "FCEUX movie", "fm2", "FCEUX movie"},
    {"bk2", "BizHawk movie", "bk2", "BizHawk movie"},
};
const uint32_t kExporterCount = SMB_COUNT(kExporters);

typedef struct buffer {
  char *data;
  size_t size, room;
  bool failed;
} buffer;

static void put(buffer *b, const void *data, size_t size) {
  if (b->failed) return;
  if (b->size + size > b->room) {
    const size_t room = (b->size + size) * 2 + 4096;
    char *grown = realloc(b->data, room);
    if (!grown) {
      b->failed = true;
      return;
    }
    b->data = grown, b->room = room;
  }
  memcpy(b->data + b->size, data, size);
  b->size += size;
}
static void put_text(buffer *b, const char *s) { put(b, s, strlen(s)); }
static void put_number(buffer *b, uint32_t v, int bytes) {
  uint8_t out[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
  put(b, out, (size_t)bytes);
}

static void put_fm2_frame(buffer *b, smb_game_input in) {
  char line[] = "|0|........|........||\n";
  line[1] = (char)('0' + in.commands);
  for (int p = 0; p < 2; ++p)
    for (int i = 0; i < 8; ++i)
      if (in.pad[p] & "\x01\x02\x04\x08\x10\x20\x40\x80"[i]) line[3 + p * 9 + i] = "RLDUTSBA"[i];
  put_text(b, line);
}

static void put_bk2_frame(buffer *b, smb_game_input in) {
  char line[] = "|..|........|........|\r\n";
  if (in.commands & SMB_GAME_POWER) line[1] = 'P';
  if (in.commands & SMB_GAME_RESET) line[2] = 'r';
  for (int p = 0; p < 2; ++p)
    for (int i = 0; i < 8; ++i)
      if (in.pad[p] & "\x08\x04\x02\x01\x10\x20\x40\x80"[i]) line[4 + p * 9 + i] = "UDLRSsBA"[i];
  put_text(b, line);
}

static uint32_t crc32_of(const char *data, size_t size) {
  uint32_t crc = 0xffffffffu;
  for (size_t i = 0; i < size; ++i) {
    crc ^= (uint8_t)data[i];
    for (int bit = 0; bit < 8; ++bit) crc = crc >> 1 ^ (crc & 1 ? 0xedb88320u : 0);
  }
  return ~crc;
}

// Files into a zip archive, as they are.
typedef struct zip_file { const char *name; const char *data; size_t size; } zip_file;

static void put_zip(buffer *b, const zip_file *files, int count) {
  buffer directory = {0};
  for (int i = 0; i < count; ++i) {
    const uint32_t at = (uint32_t)b->size, crc = crc32_of(files[i].data, files[i].size), size = (uint32_t)files[i].size;
    for (int central = 0; central < 2; ++central) {
      buffer *out = central ? &directory : b;
      put_number(out, central ? 0x02014b50 : 0x04034b50, 4);
      if (central) put_number(out, 20, 2);
      put_number(out, 20, 2), put_number(out, 0, 2), put_number(out, 0, 2);
      put_number(out, 0, 2), put_number(out, 0x21, 2); // the first day there is
      put_number(out, crc, 4), put_number(out, size, 4), put_number(out, size, 4);
      put_number(out, (uint32_t)strlen(files[i].name), 2), put_number(out, 0, 2);
      if (central) put_number(out, 0, 2), put_number(out, 0, 2), put_number(out, 0, 2), put_number(out, 0, 4), put_number(out, at, 4);
      put_text(out, files[i].name);
    }
    put(b, files[i].data, files[i].size);
  }
  const uint32_t start = (uint32_t)b->size;
  put(b, directory.data, directory.size);
  put_number(b, 0x06054b50, 4), put_number(b, 0, 4);
  put_number(b, (uint32_t)count, 2), put_number(b, (uint32_t)count, 2);
  put_number(b, (uint32_t)directory.size, 4), put_number(b, start, 4), put_number(b, 0, 2);
  b->failed = b->failed || directory.failed;
  free(directory.data);
}

// The emulators have frames before the game first reads the pads: `before` at
// power-on, two after a reset, which is on the first of them.
static void put_ticks(buffer *b, const ft_engine_api *api, const ft_export_request *request, int32_t track, int before,
                      void (*put_frame)(buffer *, smb_game_input)) {
  const smb_game_input nothing = {0};
  for (int i = 0; i < before; ++i) put_frame(b, nothing);
  for (int32_t tick = 0; tick <= request->end_tick; ++tick) {
    smb_game_input in = nothing;
    api->get_player_input(track, tick, &in);
    const smb_game_input command = {{0, 0}, in.commands & 3, 0};
    in.commands = 0;
    put_frame(b, in);
    for (int i = 0; command.commands && i < 2; ++i) put_frame(b, i ? nothing : command);
    if (request->progress && tick % 4096 == 0) request->progress(request->progress_user, (float)tick / (float)(request->end_tick + 1), NULL);
  }
}

bool movie_can_hold(const ft_engine_api *api, int32_t track, bool *pattern) {
  *pattern = false;
  const uint32_t groups = api->timeline_world_count ? api->timeline_world_count() : 0;
  for (uint32_t i = 0; i < groups; ++i) {
    ft_timeline_world_info info = {.struct_size = sizeof(info)};
    const ft_world *previous = NULL, *first = NULL;
    if (api->timeline_player_track(i, 0) != track || !api->timeline_world_info(i, &info)) continue;
    if (!api->timeline_world_pair(i, info.start_offset, &previous, &first) || !first) continue;
    *pattern = first->g.start.memory_pattern;
    return !(first->g.start.set & SMB_START_WORLD);
  }
  return true;
}

bool movie_export_track(const ft_engine_api *api, uint32_t index, const char *path, int32_t track) {
  int32_t start = 0, end = 0, last = 0;
  if (!api->timeline_range || !api->timeline_range(&start, &end)) return false;
  static const smb_game_input kNothing;
  for (int32_t tick = 0; tick <= end; ++tick) {
    smb_game_input in = kNothing;
    if (api->get_player_input(track, tick, &in) && memcmp(&in, &kNothing, sizeof(in)) != 0) last = tick;
  }
  const ft_export_request request = {.struct_size = sizeof(request), .path = path, .end_tick = last, .players = &track, .player_count = 1};
  return movie_export(api, index, &request);
}

bool movie_export(const ft_engine_api *api, uint32_t index, const ft_export_request *request) {
  if (index >= kExporterCount || !request->path || request->end_tick < 0) return false;
  const int32_t track = request->players && request->player_count ? request->players[0] : 0;
  bool pattern;
  if (!movie_can_hold(api, track, &pattern)) {
    api->log(FT_LOG_ERROR, SMB_ID, "The run has a starting state of its own. A movie can only start from power-on.");
    return false;
  }
  buffer out = {0};
  if (index == 0) {
    put_text(&out, "version 3\nemuVersion 22020\nrerecordCount 0\npalFlag 0\nromFilename Super Mario Bros. (World)\n"
                   "romChecksum base64:jjYwGG411HcjG/j9UOVM3Q==\nguid 46524D45-5445-4553-4D42-000000000001\nfourscore 0\n"
                   "microphone 0\nport0 1\nport1 1\nport2 0\nFDS 0\nNewPPU 0\n");
    put_text(&out, pattern ? "RAMInitOption 0\n" : "RAMInitOption 2\n");
    put_text(&out, "comment author FrameTee\n");
    put_ticks(&out, api, request, track, 2, put_fm2_frame);
  } else {
    buffer input = {0};
    put_text(&input, "[Input]\r\nLogKey:#Power|Reset|#P1 Up|P1 Down|P1 Left|P1 Right|P1 Start|P1 Select|P1 B|P1 A|"
                     "#P2 Up|P2 Down|P2 Left|P2 Right|P2 Start|P2 Select|P2 B|P2 A|\r\n");
    put_ticks(&input, api, request, track, 1, put_bk2_frame);
    put_text(&input, "[/Input]\r\n");
    static const char kHeader[] = "MovieVersion BizHawk v2.0\r\nAuthor FrameTee\r\nCore NesHawk\r\nPlatform NES\r\n"
                                  "emuVersion Version 2.10\r\nOriginalEmuVersion Version 2.10\r\nGameName Super Mario Bros\r\n"
                                  "SHA1 EA343F4E445A9050D4B4FBAC2C77D0693B1D0922\r\nBoardName NROM\r\nrerecordCount 0\r\n";
    char settings[1024];
    snprintf(settings, sizeof(settings),
             "{\"o\":{\"$type\":\"BizHawk.Emulation.Cores.Nintendo.NES.NES+NESSyncSettings, BizHawk.Emulation.Cores\","
             "\"BoardProperties\":{},\"RegionOverride\":0,\"Controls\":{\"Famicom\":false,\"NesLeftPort\":\"ControllerNES\","
             "\"NesRightPort\":\"ControllerNES\",\"FamicomExpPort\":\"UnpluggedFam\"},\"VSDipswitches\":{\"Dip_Switch_1\":false,"
             "\"Dip_Switch_2\":false,\"Dip_Switch_3\":false,\"Dip_Switch_4\":false,\"Dip_Switch_5\":false,\"Dip_Switch_6\":false,"
             "\"Dip_Switch_7\":false,\"Dip_Switch_8\":false},\"InitialWRamStatePattern\":[%s]}}\r\n",
             pattern ? "0,0,0,0,255,255,255,255" : "0");
    const zip_file files[] = {{"Header.txt", kHeader, sizeof(kHeader) - 1}, {"Comments.txt", "\r\n", 2}, {"Subtitles.txt", "\r\n", 2},
                              {"SyncSettings.json", settings, strlen(settings)}, {"Input Log.txt", input.data, input.size}};
    put_zip(&out, files, SMB_COUNT(files));
    out.failed = out.failed || input.failed;
    free(input.data);
  }
  FILE *file = out.failed ? NULL : fopen(request->path, "wb");
  bool ok = file && fwrite(out.data, 1, out.size, file) == out.size;
  if (file) ok = fclose(file) == 0 && ok;
  free(out.data);
  if (ok) api->log(FT_LOG_INFO, SMB_ID, "Wrote the movie.");
  else api->log(FT_LOG_ERROR, SMB_ID, "Cannot write the movie.");
  return ok;
}
