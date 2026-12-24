// Super Mario Bros. for FrameTee: the game module around libs/smb_physics.
//
// A world is the console from power-on, one video frame per tick. The user's
// ROM is the level. The other files draw it (smb_draw.c), play its sound
// (smb_sound.c), read and write movies (smb_movie.c) and know what is where in
// its memory (smb_world.c).
#include "smb_module.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct ft_level {
  smb_rom rom;
};

static ft_game *game_create(const ft_engine_api *engine) {
  ft_game *game = calloc(1, sizeof(*game));
  if (!game) return NULL;
  game->engine = engine;
  game->settings = (draw_settings){.level = true, .level_dim = 0.45f};
  sound_init();
  return game;
}

static void game_destroy(ft_game *game) { free(game); }

// --- the level: the ROM -----------------------------------------------------

static ft_level *level_load_path(ft_game *game, const char *path, const char *variant_id) {
  (void)variant_id;
  ft_level *level = calloc(1, sizeof(*level));
  if (!level) return NULL;
  if (!rom_read(game->engine, path, &level->rom)) {
    char message[1200];
    snprintf(message, sizeof(message), "%s is not the ROM of the American and Japanese Super Mario Bros. cartridge", path);
    game->engine->log(FT_LOG_ERROR, SMB_ID, message);
    free(level);
    return NULL;
  }
  snprintf(g_loaded_rom, sizeof(g_loaded_rom), "%s", path);
  return level;
}

static void level_destroy(ft_game *game, ft_level *level) {
  (void)game;
  free(level);
}

static bool level_info(ft_game *game, const ft_level *level, ft_level_info *out) {
  (void)game, (void)level;
  *out = (ft_level_info){.struct_size = sizeof(*out), .name = "Super Mario Bros.", .bounds = {0.f, 0.f, 4096.f, 240.f},
                         .default_spawn = {48.f, 192.f}};
  return true;
}

// --- worlds -----------------------------------------------------------------

static ft_world *world_create(ft_game *game, const ft_world_desc *desc) {
  (void)game;
  ft_world *world = calloc(1, sizeof(*world));
  if (!world) return NULL;
  world->g.rom = desc->level ? &desc->level->rom : NULL; // the editor makes some before there is a level
  world_power_on(world);
  return world;
}

static void world_destroy(ft_game *game, ft_world *world) {
  (void)game;
  if (world) sound_forget(world);
  free(world);
}

static void world_copy(ft_game *game, ft_world *dst, const ft_world *src) {
  (void)game;
  if (dst == src) return;
  dst->g = src->g;
  sound_copy(&dst->sound, &src->sound);
}

static void step(ft_game *game, ft_world *world, smb_game_input input) {
  if (world->g.rom && game->engine->audio_enabled && game->engine->audio_enabled()) {
    sound_tick(world, input, game->engine->audio_heard());
  } else {
    if (world->sound.point) sound_forget(world);
    world_input(world, input);
  }
}

static void world_step(ft_game *game, ft_world *world, const void *inputs, uint32_t player_count) {
  smb_game_input input = {0};
  if (inputs && player_count) memcpy(&input, inputs, sizeof(input));
  step(game, world, input);
}

static bool world_audio(ft_game *game, const ft_world *world, ft_audio_step *out) {
  (void)game;
  return sound_step(world, out);
}

static int32_t world_tick(ft_game *game, const ft_world *world) {
  (void)game;
  return world->g.tick;
}

static int32_t world_player_count(ft_game *game, const ft_world *world) {
  (void)game, (void)world;
  return 1;
}

static bool world_player_view(ft_game *game, const ft_world *world, int32_t player, ft_player_view *out) {
  (void)game;
  ft_value position, x, y;
  // Away from a level there is no Mario, and paths break there.
  if (player != 0 || !player_there(&world->g.sim) || !world_prop_get(world, FT_ENTITY_CLASS_PLAYER, 0, 0, &position) ||
      !world_prop_get(world, FT_ENTITY_CLASS_PLAYER, 0, 1, &x) || !world_prop_get(world, FT_ENTITY_CLASS_PLAYER, 0, 2, &y))
    return false;
  const uint8_t *ram = world->g.sim.ram;
  *out = (ft_player_view){.struct_size = sizeof(*out), .position = position.as.v, .velocity = {(float)x.as.f, (float)y.as.f}};
  out->flags = ram[SMB_MODE] == 1 && ram[SMB_PLAYER_TASK] == 8 ? FT_PLAYER_ALIVE : FT_PLAYER_DISABLED;
  if (ram[SMB_MODE] == 2 && ram[SMB_WORLD] == 7) out->flags |= FT_PLAYER_FINISHED;
  out->run_start_tick = 0;
  return true;
}

// --- inputs -----------------------------------------------------------------

enum { FIELD_RESET = 16, FIELD_POWER, FIELD_COUNT };
static const uint8_t kBits[8] = {SMB_LEFT, SMB_RIGHT, SMB_UP, SMB_DOWN, SMB_A, SMB_B, SMB_SELECT, SMB_START};

#define BUTTON(id, name, flags, ...) {id, name, NULL, FT_INPUT_BOOL, flags, 0, 1, 0, 0, 0, 0, NULL, 0, __VA_ARGS__}
#define PAD(id, name, flags)                                                                                           \
  BUTTON(id "left", name "Left", (flags) | FT_INPUT_FLAG_MIRROR_X, {0.30f, 0.70f, 1.f, 1.f}),                          \
      BUTTON(id "right", name "Right", (flags) | FT_INPUT_FLAG_MIRROR_X, {0.30f, 0.70f, 1.f, 1.f}),                    \
      BUTTON(id "up", name "Up", flags, {0.30f, 0.70f, 1.f, 1.f}),                                                     \
      BUTTON(id "down", name "Down", flags, {0.30f, 0.70f, 1.f, 1.f}),                                                 \
      BUTTON(id "a", name "A", flags, {1.f, 0.45f, 0.35f, 1.f}), BUTTON(id "b", name "B", flags, {1.f, 0.70f, 0.30f, 1.f}), \
      BUTTON(id "select", name "Select", flags, {0.70f, 0.70f, 0.75f, 1.f}),                                           \
      BUTTON(id "start", name "Start", flags, {0.70f, 0.70f, 0.75f, 1.f})
static const ft_input_field kFields[FIELD_COUNT] = {
    PAD("", "", FT_INPUT_FLAG_TIMELINE_LANE),
    PAD("p2_", "Pad 2 ", 0),
    BUTTON("reset", "Reset", FT_INPUT_FLAG_TRIGGER, {0.8f, 0.5f, 1.f, 1.f}),
    BUTTON("power", "Power cycle", FT_INPUT_FLAG_TRIGGER, {0.8f, 0.5f, 1.f, 1.f}),
};
#undef PAD
#undef BUTTON

#define CONTROL(id, name, category, key, field, flags) {id, name, NULL, category, key, field, 1, flags, NULL}
static const ft_input_control kControls[] = {
    CONTROL("left", "Left", "Pad 1", "A", 0, 0),
    CONTROL("right", "Right", "Pad 1", "D", 1, 0),
    CONTROL("up", "Up", "Pad 1", "W", 2, 0),
    CONTROL("down", "Down", "Pad 1", "S", 3, 0),
    CONTROL("a", "A (jump)", "Pad 1", "Space", 4, 0),
    CONTROL("b", "B (run, fire)", "Pad 1", "LeftShift", 5, 0),
    CONTROL("select", "Select", "Pad 1", "Q", 6, 0),
    CONTROL("start", "Start", "Pad 1", "Enter", 7, 0),
    CONTROL("p2_left", "Left", "Pad 2", NULL, 8, 0),
    CONTROL("p2_right", "Right", "Pad 2", NULL, 9, 0),
    CONTROL("p2_up", "Up", "Pad 2", NULL, 10, 0),
    CONTROL("p2_down", "Down", "Pad 2", NULL, 11, 0),
    CONTROL("p2_a", "A (jump)", "Pad 2", NULL, 12, 0),
    CONTROL("p2_b", "B (run, fire)", "Pad 2", NULL, 13, 0),
    CONTROL("p2_select", "Select", "Pad 2", NULL, 14, 0),
    CONTROL("p2_start", "Start", "Pad 2", NULL, 15, 0),
    CONTROL("reset", "Reset", "Console", NULL, FIELD_RESET, FT_CONTROL_PRESSED),
    CONTROL("power", "Power cycle", "Console", NULL, FIELD_POWER, FT_CONTROL_PRESSED),
};
#undef CONTROL

static const ft_input_schema kInputSchema = {
    .struct_size = sizeof(ft_input_schema),
    .record_size = sizeof(smb_game_input),
    .record_align = _Alignof(smb_game_input),
    .fields = kFields,
    .field_count = FIELD_COUNT,
    .controls = kControls,
    .control_count = SMB_COUNT(kControls),
};

static void input_default(ft_game *game, void *record) {
  (void)game;
  memset(record, 0, sizeof(smb_game_input));
}

static uint8_t *field_byte(smb_game_input *input, uint32_t field, uint8_t *bit) {
  *bit = field < 16 ? kBits[field & 7] : field == FIELD_RESET ? SMB_GAME_RESET : SMB_GAME_POWER;
  return field < 16 ? &input->pad[field >> 3] : &input->commands;
}

static int64_t input_get(ft_game *game, const void *record, uint32_t field) {
  (void)game;
  if (field >= FIELD_COUNT) return 0;
  smb_game_input input;
  uint8_t bit;
  memcpy(&input, record, sizeof(input));
  return (*field_byte(&input, field, &bit) & bit) != 0;
}

static void input_set(ft_game *game, void *record, uint32_t field, int64_t value) {
  (void)game;
  if (field >= FIELD_COUNT) return;
  smb_game_input input;
  uint8_t bit;
  memcpy(&input, record, sizeof(input));
  uint8_t *byte = field_byte(&input, field, &bit);
  *byte = (uint8_t)(value ? *byte | bit : *byte & ~bit);
  memcpy(record, &input, sizeof(input));
}

static void input_describe(ft_game *game, const void *record, char *out, size_t out_size) {
  size_t n = 0;
  if (out_size) out[0] = '\0';
  for (uint32_t field = 0; field < FIELD_COUNT && n < out_size; ++field)
    if (input_get(game, record, field)) n += (size_t)snprintf(out + n, out_size - n, "%s%s", n ? " + " : "", kFields[field].display_name);
}

// --- objects, events and texts ----------------------------------------------

static int32_t entity_count(ft_game *game, const ft_world *world, uint32_t entity_class) {
  (void)game;
  return world_entity_count(world, entity_class);
}

static bool entity_prop_get(ft_game *game, const ft_world *world, uint32_t entity_class, int32_t entity, uint32_t prop, ft_value *out) {
  (void)game;
  return world_prop_get(world, entity_class, entity, prop, out);
}

static bool entity_prop_set(ft_game *game, ft_world *world, uint32_t entity_class, int32_t entity, uint32_t prop, const ft_value *value) {
  (void)game;
  return world_prop_set(world, entity_class, entity, prop, value);
}

static void collect_events(ft_game *game, const ft_world *previous, const ft_world *world,
                           void (*emit)(void *user, const ft_timeline_event *event), void *user) {
  (void)game;
  if (previous && world) world_events(previous, world, emit, user);
}

static uint32_t status_lines(ft_game *game, const ft_world *world, int32_t player, float alpha, char *out, uint32_t max_lines,
                             uint32_t line_size) {
  (void)game, (void)player, (void)alpha;
  const uint8_t *ram = world->g.sim.ram;
  uint32_t n = 0;
#define LINE(...)                                                                                                      \
  do {                                                                                                                 \
    if (n < max_lines) snprintf(out + (size_t)n++ * line_size, line_size, __VA_ARGS__);                                \
  } while (0)
  LINE("frame %d   lag %d%s", world->g.tick, world->g.lag, world->g.tick && !world->g.sim.read_pads ? "   lag frame" : "");
  if (!player_there(&world->g.sim)) return n;
  char clock[4];
  world_clock(&world->g.sim, clock);
  LINE("world %d-%d   time %s   score %d", ram[SMB_WORLD] + 1, ram[SMB_LEVEL_NUMBER] + 1, clock, world_score(&world->g.sim));
  // The corner the game itself counts from.
  LINE("x %.4f   y %.4f", ram[SMB_X_PAGE] * 256.0 + ram[SMB_X] + ram[SMB_X_FRACTION] / 256.0,
       (ram[SMB_Y_PAGE] - 1) * 256.0 + ram[SMB_Y] + ram[SMB_Y_FRACTION] / 256.0);
  LINE("speed %d (%.4f)   down %.4f", (int8_t)ram[SMB_X_SPEED], ((int8_t)ram[SMB_X_SPEED] + ram[SMB_X_FORCE] / 256.0) / 16.0,
       (int8_t)ram[SMB_Y_SPEED] + ram[SMB_Y_FORCE] / 256.0);
  ft_value state;
  if (world_prop_get(world, FT_ENTITY_CLASS_PLAYER, 0, 14, &state)) LINE("%s", state.as.s);
  LINE("21-frame rule in %d   random %02X %02X", ram[SMB_TIMERS_SLOW] + 1, ram[SMB_RANDOM], ram[SMB_RANDOM + 1]);
#undef LINE
  return n;
}

static bool player_label(ft_game *game, const ft_world *world, int32_t player, char *out, size_t out_size) {
  (void)game, (void)player;
  const uint8_t *ram = world->g.sim.ram;
  if (ram[SMB_MODE] == 0) return false;
  snprintf(out, out_size, ram[SMB_MODE] == 2 && ram[SMB_WORLD] == 7 ? "Finished" : "%d-%d", ram[SMB_WORLD] + 1, ram[SMB_LEVEL_NUMBER] + 1);
  return true;
}

// --- the camera -------------------------------------------------------------

enum { CAMERA_GAME, CAMERA_MARIO, CAMERA_FREE };
static const ft_camera_mode kCameraModes[] = {
    {"game", "Console", "Moves with the console's screen", FT_CAMERA_MODE_DIRECTED, 240.f * 16.f / 9.f},
    {"mario", "Mario", "Keeps Mario in the middle", FT_CAMERA_MODE_DIRECTED, 240.f * 16.f / 9.f},
    {"free", "Free", "Free camera", FT_CAMERA_MODE_FREE, 0.f},
};

static bool camera_update(ft_game *game, const ft_camera_frame *frame, ft_camera *inout) {
  (void)game;
  if (!frame->world || (frame->mode != CAMERA_GAME && frame->mode != CAMERA_MARIO)) return false;
  const uint8_t *ram = frame->world->g.sim.ram;
  float x = ram[SMB_LEFT_PAGE] * 256.f + ram[SMB_LEFT_X] + 128.f;
  if (frame->mode == CAMERA_MARIO && world_playing(&frame->world->g.sim)) x = ram[SMB_X_PAGE] * 256.f + ram[SMB_X] + 8.f;
  inout->position = (ft_vec2){x, 120.f};
  return true;
}

// --- drawing ----------------------------------------------------------------

static bool resources_create(ft_game *game) {
  if (!game->draw) game->draw = draw_create(game->engine);
  return true;
}

static void resources_destroy(ft_game *game) {
  draw_destroy(game->draw);
  game->draw = NULL;
}

static void render(ft_game *game, const ft_render_frame *frame) {
  if (game->draw) draw_frame(game->draw, &game->settings, frame);
}

enum { SETTING_LEVEL, SETTING_LEVEL_DIM, SETTING_BOXES };
static const ft_setting_desc kSettings[] = {
    {"show_level", "Level around the screen", NULL, "Level", FT_VALUE_BOOL, 0, 0, FT_SETTING_RENDER},
    {"level_dim", "Darken it by", NULL, "Level", FT_VALUE_FLOAT, 0, 1, FT_SETTING_RENDER},
    {"show_boxes", "Hitboxes", NULL, "Level", FT_VALUE_BOOL, 0, 0, FT_SETTING_RENDER},
};

static uint32_t setting_count(ft_game *game) {
  (void)game;
  return SMB_COUNT(kSettings);
}

static const ft_setting_desc *setting_desc(ft_game *game, uint32_t index) {
  (void)game;
  return index < SMB_COUNT(kSettings) ? &kSettings[index] : NULL;
}

static bool setting_get(ft_game *game, uint32_t index, ft_value *out) {
  switch (index) {
  case SETTING_LEVEL: *out = (ft_value){.kind = FT_VALUE_BOOL, .as.b = game->settings.level}; return true;
  case SETTING_LEVEL_DIM: *out = (ft_value){.kind = FT_VALUE_FLOAT, .as.f = game->settings.level_dim}; return true;
  case SETTING_BOXES: *out = (ft_value){.kind = FT_VALUE_BOOL, .as.b = game->settings.boxes}; return true;
  default: return false;
  }
}

static bool setting_set(ft_game *game, uint32_t index, const ft_value *value) {
  if (index >= SMB_COUNT(kSettings) || value->kind != kSettings[index].kind) return false;
  if (index == SETTING_LEVEL) game->settings.level = value->as.b;
  if (index == SETTING_LEVEL_DIM) game->settings.level_dim = (float)fmin(fmax(value->as.f, 0.0), 1.0);
  if (index == SETTING_BOXES) game->settings.boxes = value->as.b;
  return true;
}

// --- movies -----------------------------------------------------------------

static ft_recording *recording_open(ft_game *game, const void *data, size_t size, const char *name,
                                    bool (*progress)(void *user, float fraction), void *progress_user, char *error, size_t error_size) {
  return movie_open(game->engine, data, size, name, progress, progress_user, error, error_size);
}

static void recording_destroy(ft_game *game, ft_recording *recording) {
  (void)game;
  movie_close(recording);
}

static bool recording_info(ft_game *game, const ft_recording *recording, ft_recording_info *out) {
  (void)game;
  *out = (ft_recording_info){.struct_size = sizeof(*out), .name = recording->name, .first_tick = 0, .last_tick = (int32_t)recording->count - 1,
                             .player_count = 1, .level_path = recording->rom, .level_name = recording->rom_name};
  return true;
}

static bool recording_player(ft_game *game, const ft_recording *recording, uint32_t index, ft_recording_player *out) {
  (void)game;
  if (index) return false;
  *out = (ft_recording_player){.struct_size = sizeof(*out), .name = "Mario", .first_tick = 0, .last_tick = (int32_t)recording->count - 1, .suggested = true};
  return true;
}

static bool recording_level_matches(ft_game *game, const ft_recording *recording, const ft_level *level) {
  (void)game, (void)recording;
  return level != NULL; // there is one ROM
}

static void recording_tick_flags(ft_game *game, const ft_recording *recording, int32_t player, int32_t first_tick, uint32_t count, uint8_t *out) {
  (void)game, (void)player;
  for (uint32_t i = 0; i < count; ++i) {
    const int64_t tick = (int64_t)first_tick + i;
    out[i] = tick >= 0 && tick < recording->count ? FT_RECORDING_TICK_PRESENT : 0;
  }
}

static bool recording_input(ft_game *game, const ft_recording *recording, int32_t player, int32_t tick, void *out_record) {
  (void)game;
  if (player || tick < 0 || (uint32_t)tick >= recording->count) return false;
  memcpy(out_record, &recording->inputs[tick], sizeof(smb_game_input));
  return true;
}

static void world_step_playback(ft_game *game, ft_world *world, const void *inputs, const ft_player_playback *playback, uint32_t player_count) {
  smb_game_input input = {0};
  if (player_count && playback[0].recording) recording_input(game, playback[0].recording, 0, playback[0].tick, &input);
  else if (player_count && inputs) memcpy(&input, inputs, sizeof(input));
  step(game, world, input);
}

static uint32_t exporter_count(ft_game *game) {
  (void)game;
  return kExporterCount;
}

static const ft_exporter_desc *exporter_desc(ft_game *game, uint32_t index) {
  (void)game;
  return index < kExporterCount ? &kExporters[index] : NULL;
}

static bool export_run(ft_game *game, uint32_t index, const ft_export_request *request) { return movie_export(game->engine, index, request); }

// --- the module -------------------------------------------------------------

static ft_game_module g_module = {
    .struct_size = sizeof(ft_game_module),
    .abi_version = FT_GAME_ABI_VERSION,
    .abi_revision = FT_GAME_ABI_REVISION,
    .info = {.struct_size = sizeof(ft_game_info),
             .id = SMB_ID,
             .display_name = "Super Mario Bros.",
             .version = "0.1.0",
             .author = "Teero",
             .thumbnail = "thumbnail.png",
             .world_size = sizeof(ft_world)},
    .constraints = {.struct_size = sizeof(ft_game_constraints),
                    .caps = FT_CAP_HEADLESS | FT_CAP_EXPORTERS | FT_CAP_RECORDINGS | FT_CAP_RENDERS_LEVEL | FT_CAP_TIMELINE_EVENTS,
                    .dimensions = FT_DIMENSIONS_2D,
                    .min_players = 1,
                    .max_players = 1,
                    .ticks_per_second = SMB_TICKS_PER_SECOND,
                    .units_per_tile = 16.f,
                    .default_camera_height = 15.f,
                    .view_area = 240.f * 240.f * 16.f / 9.f, // the screen's height in a wide window
                    .camera_modes = kCameraModes,
                    .camera_mode_count = SMB_COUNT(kCameraModes),
                    .level_extension = "nes",
                    .level_filter_name = "Super Mario Bros. ROM",
                    .recording_extension = SMB_MOVIE_EXTENSIONS,
                    .recording_filter_name = "Movie"},
    .input_schema = &kInputSchema,
    .entity_classes = kEntityClasses,
    .create = game_create,
    .destroy = game_destroy,
    .level_load_path = level_load_path,
    .level_destroy = level_destroy,
    .level_info = level_info,
    .world_create = world_create,
    .world_destroy = world_destroy,
    .world_copy = world_copy,
    .world_step = world_step,
    .world_tick = world_tick,
    .world_player_count = world_player_count,
    .world_player_view = world_player_view,
    .input_default = input_default,
    .input_get = input_get,
    .input_set = input_set,
    .input_describe = input_describe,
    .entity_prop_get = entity_prop_get,
    .entity_prop_set = entity_prop_set,
    .entity_count = entity_count,
    .render = render,
    .resources_create = resources_create,
    .resources_destroy = resources_destroy,
    .collect_events = collect_events,
    .exporter_count = exporter_count,
    .exporter_desc = exporter_desc,
    .export_run = export_run,
    .status_lines = status_lines,
    .player_label = player_label,
    .camera_update = camera_update,
    .setting_count = setting_count,
    .setting_desc = setting_desc,
    .setting_get = setting_get,
    .setting_set = setting_set,
    .ui = menu_draw,
    .splash = screen_draw,
    .splash_destroy = screen_destroy,
    .recording_open = recording_open,
    .recording_destroy = recording_destroy,
    .recording_info = recording_info,
    .recording_player = recording_player,
    .recording_level_matches = recording_level_matches,
    .recording_tick_flags = recording_tick_flags,
    .recording_input = recording_input,
    .world_step_playback = world_step_playback,
    .world_audio = world_audio,
};

FT_GAME_EXPORT const ft_game_module *ft_game_module_entry(uint32_t engine_abi_version) {
  g_module.entity_class_count = kEntityClassCount;
  return engine_abi_version == FT_GAME_ABI_VERSION ? &g_module : NULL;
}
