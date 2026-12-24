// The Super Mario Bros. module without an editor around it.
//
//   smb_module_test MODULE                    the module's tables
//   smb_module_test MODULE ROM                worlds, starting states, sound and movies
//   smb_module_test MODULE ROM play MOVIE..   how far each gets; MOVIE=INPUTS compares with
//                                             an input file of smb_physics' tools
//   smb_module_test MODULE ROM write N OUT MOVIE   exports it with exporter N
#include <frametee/game_abi.h>
#include <smb/smb_game.h>
#include <smb/smb_ram.h>

#include <assert.h>
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *g_rom;
static bool g_sound, g_heard;
static const smb_game_input *g_inputs; // what the "timeline" holds
static uint32_t g_input_count;
static ft_world *g_start;
static const ft_game_module *m;
static ft_game *game;
static ft_level *level;

static void engine_log(ft_log_level log_level, const char *category, const char *message) {
  (void)log_level;
  printf("  [%s] %s\n", category, message);
}
static size_t resolve(const char *relative, char *out, size_t size) { return (size_t)snprintf(out, size, "%s", relative && *relative ? relative : "roms"); }
static bool read_file(const char *path, void **out, size_t *size) {
  FILE *f = fopen(!strncmp(path, "roms/", 5) ? g_rom : path, "rb");
  if (!f) return false;
  fseek(f, 0, SEEK_END);
  *size = (size_t)ftell(f);
  rewind(f);
  *out = malloc(*size ? *size : 1);
  const bool ok = *out && fread(*out, 1, *size, f) == *size;
  fclose(f);
  return ok;
}
static uint32_t visit_directory(const char *path, ft_directory_visitor visitor, void *user) {
  (void)path;
  const ft_directory_entry entry = {.name = "game.nes"};
  if (g_rom) visitor(user, &entry);
  return g_rom != NULL;
}
static bool audio_enabled(void) { return g_sound; }
static bool audio_heard(void) { return g_heard; }
static bool get_player_input(int32_t player, int32_t tick, void *out) {
  assert(player == 0);
  if (tick < 0 || (uint32_t)tick >= g_input_count) return false;
  memcpy(out, &g_inputs[tick], sizeof(*g_inputs));
  return true;
}
static uint32_t world_count(void) { return 1; }
static bool world_info(uint32_t i, ft_timeline_world_info *out) {
  *out = (ft_timeline_world_info){.struct_size = sizeof(*out), .start_offset = 0};
  return i == 0;
}
static bool world_pair(uint32_t i, int32_t tick, const ft_world **previous, const ft_world **current) {
  (void)tick;
  *previous = *current = g_start;
  return i == 0;
}
static int32_t player_track(uint32_t world, uint32_t player) { return (int32_t)(world + player); }

static const ft_engine_api api = {
    .struct_size = sizeof(ft_engine_api), .log = engine_log, .resolve_data_path = resolve, .read_file = read_file,
    .free_file_data = free, .visit_directory = visit_directory, .audio_enabled = audio_enabled, .audio_heard = audio_heard,
    .get_player_input = get_player_input, .timeline_world_count = world_count, .timeline_world_info = world_info,
    .timeline_world_pair = world_pair, .timeline_player_track = player_track};

static ft_world *new_world(void) {
  const ft_world_desc desc = {.struct_size = sizeof(desc), .level = level, .player_count = 1};
  ft_world *world = m->world_create(game, &desc);
  assert(world);
  return world;
}

static void step(ft_world *world, smb_game_input input) { m->world_step(game, world, &input, 1); }
static const uint8_t *ram(const ft_world *world) { return SMB_GAME_WORLD(world)->sim.ram; }
static bool same(const ft_world *a, const ft_world *b) {
  return memcmp(&SMB_GAME_WORLD(a)->sim, &SMB_GAME_WORLD(b)->sim, sizeof(smb_world)) == 0 && SMB_GAME_WORLD(a)->tick == SMB_GAME_WORLD(b)->tick;
}

static void check_tables(void) {
  assert(m->constraints.max_players == 1 && m->constraints.ticks_per_second == 60);
  assert(m->input_schema->record_size == sizeof(smb_game_input));
  char text[512];
  for (uint32_t i = 0; i < m->input_schema->field_count; ++i) {
    smb_game_input record;
    m->input_default(game, &record);
    for (uint32_t j = 0; j < m->input_schema->field_count; ++j) assert(m->input_get(game, &record, j) == 0);
    m->input_set(game, &record, i, 1);
    for (uint32_t j = 0; j < m->input_schema->field_count; ++j) assert(m->input_get(game, &record, j) == (i == j));
    m->input_describe(game, &record, text, sizeof(text));
    assert(strcmp(text, m->input_schema->fields[i].display_name) == 0);
    m->input_set(game, &record, i, 0);
    const smb_game_input none = {0};
    assert(memcmp(&record, &none, sizeof(none)) == 0);
  }
  for (uint32_t i = 0; i < m->setting_count(game); ++i) {
    ft_value value;
    assert(m->setting_get(game, i, &value) && value.kind == m->setting_desc(game, i)->kind && m->setting_set(game, i, &value));
  }
  ft_world *world = m->world_create(game, &(ft_world_desc){.struct_size = sizeof(ft_world_desc), .player_count = 1});
  assert(world); // the editor has worlds before it has a level
  step(world, (smb_game_input){0});
  ft_player_view view;
  m->world_player_view(game, world, 0, &view);
  m->world_destroy(game, world);
}

// Something that starts the game and gets somewhere.
static smb_game_input some_input(uint32_t tick) {
  smb_game_input in = {0};
  if (tick < 100) in.pad[0] = tick >= 40 && tick < 45 ? SMB_START : 0;
  else in.pad[0] = (uint8_t)(SMB_RIGHT | SMB_B | (tick / 23 % 3 ? SMB_A : 0));
  return in;
}

static void check_worlds(void) {
  ft_world *a = new_world(), *b = new_world(), *c = new_world();
  for (uint32_t t = 0; t < 1500; ++t) {
    step(a, some_input(t));
    if (t == 700) m->world_copy(game, b, a);
    if (t > 700) step(b, some_input(t));
  }
  assert(same(a, b) && m->world_tick(game, a) == 1500);
  char lines[8][128];
  const uint32_t count = m->status_lines(game, a, 0, 0.f, lines[0], 8, 128);
  assert(count >= 6);
  for (uint32_t i = 0; i < count; ++i) printf("  %s\n", lines[i]);
  // A reset goes back to the title but keeps the memory; power does not.
  step(a, (smb_game_input){{0, 0}, SMB_GAME_RESET, 0});
  step(b, (smb_game_input){{0, 0}, SMB_GAME_POWER, 0});
  for (int i = 0; i < 60; ++i) step(a, (smb_game_input){0}), step(b, (smb_game_input){0}), step(c, (smb_game_input){0});
  assert(ram(a)[SMB_MODE] == 0 && ram(b)[SMB_MODE] == 0);
  assert(!memcmp(ram(b), ram(c), 0x800));
  m->world_destroy(game, a), m->world_destroy(game, b), m->world_destroy(game, c);
}

static uint32_t find_prop(const char *id) {
  const ft_entity_class *player = &m->entity_classes[FT_ENTITY_CLASS_PLAYER];
  for (uint32_t i = 0; i < player->prop_count; ++i)
    if (!strcmp(player->props[i].id, id)) return i;
  assert(!"no such property");
  return 0;
}
static bool set_int(ft_world *w, const char *id, int64_t v) { return m->entity_prop_set(game, w, FT_ENTITY_CLASS_PLAYER, 0, find_prop(id), &(ft_value){.kind = FT_VALUE_INT, .as.i = v}); }
static ft_value get(const ft_world *w, const char *id) {
  ft_value v = {0};
  assert(m->entity_prop_get(game, w, FT_ENTITY_CLASS_PLAYER, 0, find_prop(id), &v));
  return v;
}

static void check_starts(void) {
  // Applied as they are shown, all the properties change nothing.
  const ft_entity_class *player = &m->entity_classes[FT_ENTITY_CLASS_PLAYER];
  ft_world *fresh = new_world(), *applied = new_world();
  for (uint32_t i = 0; i < player->prop_count; ++i) {
    ft_value value;
    if (!(player->props[i].flags & FT_PROP_STARTING)) continue;
    assert(m->entity_prop_get(game, fresh, FT_ENTITY_CLASS_PLAYER, 0, i, &value));
    assert(m->entity_prop_set(game, applied, FT_ENTITY_CLASS_PLAYER, 0, i, &value));
  }
  assert(same(fresh, applied));
  assert(set_int(applied, "world", 1) && ram(applied)[SMB_MODE] == 1 && get(applied, "time").as.i >= 400);
  assert(set_int(applied, "world", 0) && same(fresh, applied));
  m->world_destroy(game, fresh), m->world_destroy(game, applied);
  for (int number = 1; number <= 8; ++number)
    for (int stage = 1; stage <= 4; ++stage) {
      ft_world *w = new_world();
      assert(set_int(w, "world", number) && set_int(w, "level", stage));
      assert(m->world_tick(game, w) == 0 && ram(w)[SMB_MODE] == 1 && ram(w)[SMB_MODE_TASK] == 3);
      assert(get(w, "world").as.i == number && get(w, "level").as.i == stage);
      for (int i = 0; i < 300; ++i) step(w, (smb_game_input){0});
      assert(ram(w)[SMB_WORLD] == number - 1 && ram(w)[SMB_LEVEL_NUMBER] == stage - 1);
      m->world_destroy(game, w);
    }
  ft_world *w = new_world();
  assert(set_int(w, "world", 3) && set_int(w, "level", 2) && set_int(w, "power", 2) && set_int(w, "lives", 9));
  assert(set_int(w, "coins", 57) && set_int(w, "score", 123450) && set_int(w, "time", 222) && set_int(w, "star", 20));
  assert(m->entity_prop_set(game, w, FT_ENTITY_CLASS_PLAYER, 0, find_prop("position"), &(ft_value){.kind = FT_VALUE_VEC2, .as.v = {1000.5f, 150.f}}));
  assert(m->entity_prop_set(game, w, FT_ENTITY_CLASS_PLAYER, 0, find_prop("x_speed"), &(ft_value){.kind = FT_VALUE_FLOAT, .as.f = 2.5}));
  assert(get(w, "power").as.i == 2 && get(w, "lives").as.i == 9 && get(w, "coins").as.i == 57);
  assert(get(w, "score").as.i == 123450 && get(w, "time").as.i == 222 && get(w, "star").as.i == 20);
  assert(get(w, "x_speed").as.f == 2.5 && get(w, "position").as.v.x == 1000.5f && get(w, "position").as.v.y == 150.f);
  for (int i = 0; i < 60; ++i) step(w, (smb_game_input){{SMB_RIGHT | SMB_B, 0}, 0, 0});
  printf("  a second on from 1000.5, 150: %.2f, %.2f, %s\n", get(w, "position").as.v.x, get(w, "position").as.v.y, get(w, "state").as.s);
  assert(get(w, "power").as.i == 2 && get(w, "lives").as.i == 9 && get(w, "coins").as.i == 57 && get(w, "score").as.i >= 123450);
  assert(get(w, "time").as.i <= 222 && get(w, "time").as.i > 215 && ram(w)[SMB_WORLD] == 2 && ram(w)[SMB_LEVEL_NUMBER] == 1);
  assert(!set_int(w, "coins", 1)); // it is no start any more
  m->world_destroy(game, w);
}

static void check_sound(void) {
  enum { TICKS = 1200 };
  float *pcm = malloc(TICKS * 900 * sizeof(float));
  uint32_t from[TICKS + 1];
  from[0] = 0;
  assert(pcm);
  g_sound = g_heard = true;
  ft_world *a = new_world(), *b = new_world(), *silent = new_world();
  double loudest = 0.0;
  for (uint32_t t = 0; t < TICKS; ++t) {
    step(a, some_input(t));
    ft_audio_step s = {.struct_size = sizeof(s)};
    assert(m->world_audio(game, a, &s) && s.pcm_rate == 48000);
    assert(s.pcm_frames >= 799 && s.pcm_frames <= 801); // a tick is no whole number of cycles
    from[t + 1] = from[t] + s.pcm_frames;
    for (uint32_t i = 0; i < s.pcm_frames; ++i) {
      pcm[from[t] + i] = s.pcm[i * 2] / 32768.f;
      if (fabsf(pcm[from[t] + i]) > loudest) loudest = fabsf(pcm[from[t] + i]);
    }
  }
  assert(loudest > 0.05 && loudest <= 1.0);
  // Heard now and then, from copies: the same sound.
  double worst = 0.0;
  for (uint32_t t = 0; t < TICKS; ++t) {
    g_heard = t % 170 > 90;
    step(b, some_input(t));
    if (t % 97 == 0) {
      ft_world *copy = new_world();
      m->world_copy(game, copy, b), m->world_copy(game, b, copy);
      m->world_destroy(game, copy);
    }
    ft_audio_step s = {.struct_size = sizeof(s)};
    if (!g_heard || !m->world_audio(game, b, &s)) continue;
    for (uint32_t i = 0; i < s.pcm_frames && t % 170 > 95; ++i) {
      const double off = fabs(s.pcm[i * 2] / 32768.0 - pcm[from[t] + i]);
      if (off > worst) worst = off;
    }
  }
  g_sound = g_heard = false;
  for (uint32_t t = 0; t < TICKS; ++t) step(silent, some_input(t));
  printf("  loudest %.3f, off by at most %.6f after silence\n", loudest, worst);
  assert(worst < 1e-3);
  assert(!memcmp(ram(a), ram(b), 0x800) && !memcmp(ram(a), ram(silent), 0x800));
  m->world_destroy(game, a), m->world_destroy(game, b), m->world_destroy(game, silent);
  free(pcm);
}

static ft_recording *open_movie(const char *path) {
  void *data = NULL;
  size_t size = 0;
  char error[512] = "";
  if (!read_file(path, &data, &size)) return printf("cannot read %s\n", path), NULL;
  ft_recording *r = m->recording_open(game, data, size, path, NULL, NULL, error, sizeof(error));
  if (!r) printf("%s: %s\n", path, error);
  free(data);
  return r;
}

static uint32_t movie_inputs(const ft_recording *r, smb_game_input **out) {
  ft_recording_info info = {0};
  assert(m->recording_info(game, r, &info));
  const uint32_t count = (uint32_t)(info.last_tick + 1);
  *out = calloc(count + 1, sizeof(**out));
  assert(*out);
  for (uint32_t t = 0; t < count; ++t) assert(m->recording_input(game, r, 0, (int32_t)t, &(*out)[t]));
  return count;
}

static bool export_to(uint32_t exporter, const char *path, const smb_game_input *inputs, uint32_t count) {
  g_inputs = inputs, g_input_count = count;
  g_start = new_world();
  const int32_t players[1] = {0};
  const ft_export_request request = {.struct_size = sizeof(request), .path = path, .end_tick = (int32_t)count - 1, .players = players, .player_count = 1};
  const bool ok = m->export_run(game, exporter, &request);
  m->world_destroy(game, g_start);
  return ok;
}

static void check_movies(void) {
  enum { TICKS = 3000 };
  smb_game_input in[TICKS];
  for (uint32_t t = 0; t < TICKS; ++t) in[t] = some_input(t % 2000);
  in[1999].commands = SMB_GAME_RESET;
  in[2500].pad[1] = SMB_A | SMB_LEFT;
  for (uint32_t e = 0; e < m->exporter_count(game); ++e) {
    char path[64];
    snprintf(path, sizeof(path), "smb_module_test.%s", m->exporter_desc(game, e)->file_extension);
    assert(export_to(e, path, in, TICKS));
    ft_recording *r = open_movie(path);
    assert(r);
    smb_game_input *back;
    const uint32_t count = movie_inputs(r, &back);
    assert(count >= TICKS);
    for (uint32_t t = 0; t < TICKS; ++t)
      if (memcmp(&back[t], &in[t], sizeof(*in))) {
        printf("  %s: tick %u is %02x %02x %x, not %02x %02x %x\n", path, t, back[t].pad[0], back[t].pad[1], back[t].commands, in[t].pad[0], in[t].pad[1], in[t].commands);
        assert(!"the movie changed");
      }
    // Playing it back is stepping with its inputs.
    ft_world *stepped = new_world(), *played = new_world();
    for (uint32_t t = 0; t < TICKS; ++t) {
      const ft_player_playback playback = {.recording = r, .tick = m->world_tick(game, played)};
      step(stepped, in[t]);
      m->world_step_playback(game, played, NULL, &playback, 1);
    }
    assert(same(stepped, played));
    m->world_destroy(game, stepped), m->world_destroy(game, played);
    free(back);
    m->recording_destroy(game, r);
    remove(path);
  }
  // Broken files are refused, not read past their end.
  char error[128];
  for (size_t size = 0; size < 200; ++size) {
    uint8_t *bad = malloc(size + 1);
    static const char kMagic[][16] = {"FCM\x1a\x02\0\0\0", "FMV\x1a", "PK\x03\x04", "version 3\n|0|"};
    for (int k = 0; k < 4; ++k) {
      memset(bad, 0x7f, size);
      memcpy(bad, kMagic[k], size < 8 ? size : 8);
      ft_recording *r = m->recording_open(game, bad, size, "bad", NULL, NULL, error, sizeof(error));
      if (r) m->recording_destroy(game, r);
    }
    free(bad);
  }
}

static int play(char *arg) {
  char *expected = strchr(arg, '=');
  if (expected) *expected++ = '\0';
  ft_recording *r = open_movie(arg);
  if (!r) return 1;
  smb_game_input *in;
  const uint32_t count = movie_inputs(r, &in);
  ft_world *w = new_world();
  int best = 0, finished = 0, resets = 0;
  for (uint32_t t = 0; t < count; ++t) {
    step(w, in[t]);
    const uint8_t *now = ram(w);
    if (now[SMB_MODE] == 1 && now[SMB_WORLD] * 4 + now[SMB_LEVEL_NUMBER] > best) best = now[SMB_WORLD] * 4 + now[SMB_LEVEL_NUMBER];
    finished |= now[SMB_MODE] == 2 && now[SMB_WORLD] == 7;
    resets += in[t].commands != 0;
  }
  int bad = 0;
  char note[128] = "";
  if (expected) {
    FILE *f = fopen(expected, "rb");
    uint8_t head[8], frame[3];
    if (f && fread(head, 1, 8, f) == 8) {
      uint32_t t = 0;
      for (; t < count && fread(frame, 1, 3, f) == 3; ++t)
        if (frame[0] != in[t].commands || frame[1] != in[t].pad[0] || frame[2] != in[t].pad[1]) break;
      const uint32_t length = head[4] | head[5] << 8 | head[6] << 16 | (uint32_t)head[7] << 24;
      bad = t != length || count != length;
      snprintf(note, sizeof(note), bad ? "  DIFFERS at %u of %u" : "  as in the corpus", t, length);
    } else bad = 1, snprintf(note, sizeof(note), "  no %s", expected);
    if (f) fclose(f);
  }
  printf("%-28s %7u ticks  to %d-%d%s  resets %d%s\n", arg, count, best / 4 + 1, best % 4 + 1, finished ? ", finished" : "", resets, note);
  fflush(stdout);
  free(in);
  m->world_destroy(game, w);
  m->recording_destroy(game, r);
  return bad;
}

int main(int argc, char **argv) {
  assert(argc > 1);
  setvbuf(stdout, NULL, _IOLBF, 0);
  void *library = dlopen(argv[1], RTLD_LAZY);
  if (!library) return fprintf(stderr, "%s\n", dlerror()), 1;
  ft_game_module_entry_fn entry;
  *(void **)&entry = dlsym(library, FT_GAME_MODULE_ENTRY_NAME);
  assert(entry && (m = entry(FT_GAME_ABI_VERSION)));
  game = m->create(&api);
  assert(game);
  int bad = 0;
  check_tables();
  if (argc > 2) {
    g_rom = argv[2];
    level = m->level_load_path(game, "roms/game.nes", NULL);
    assert(level);
    if (argc > 3 && !strcmp(argv[3], "play")) {
      for (int i = 4; i < argc; ++i) bad += play(argv[i]);
    } else if (argc > 6 && !strcmp(argv[3], "write")) {
      ft_recording *r = open_movie(argv[6]);
      assert(r);
      smb_game_input *in;
      const uint32_t count = movie_inputs(r, &in);
      bad = !export_to((uint32_t)atoi(argv[4]), argv[5], in, count);
      free(in);
      m->recording_destroy(game, r);
    } else {
      check_worlds(), printf("worlds: ok\n");
      check_starts(), printf("starting states: ok\n");
      check_sound(), printf("sound: ok\n");
      check_movies(), printf("movies: ok\n");
    }
    m->level_destroy(game, level);
  }
  m->destroy(game);
  dlclose(library);
  return bad != 0;
}
