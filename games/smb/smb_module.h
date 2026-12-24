// What the module's files share.
#ifndef SMB_MODULE_H
#define SMB_MODULE_H

#include <frametee/game_abi.h>
#include <smb/smb_game.h>

#include <stddef.h>

#define SMB_ID "smb"
#define SMB_TICKS_PER_SECOND 60
#define SMB_COUNT(array) (sizeof(array) / sizeof((array)[0]))

// --- sound (smb_sound.c) ----------------------------------------------------
// A world makes its sound only for ticks that are heard. The others leave what
// it takes to catch up: the state a while ago, and the inputs since.

enum { SOUND_RATE = 48000, SOUND_KERNEL = 16, SOUND_HISTORY = 64 };

typedef struct sound_envelope {
  bool start, loop, constant;
  uint8_t volume, divider, decay;
} sound_envelope;

typedef struct sound_unit {
  struct {
    uint16_t period;
    uint32_t wait; // cycles until its next step
    uint8_t duty, step, length;
    sound_envelope envelope;
    bool sweep, sweep_down, sweep_reload;
    uint8_t sweep_period, sweep_shift, sweep_divider;
  } pulse[2];
  struct {
    uint16_t period;
    uint32_t wait;
    uint8_t step, length, linear, linear_from;
    bool hold, reload;
  } triangle;
  struct {
    uint8_t period, length;
    uint32_t wait;
    uint16_t bits;
    bool tonal;
    sound_envelope envelope;
  } noise;
  uint8_t level; // of the DAC
  uint8_t on;    // the channels that are
  bool five_steps;
  uint8_t sequence;
  uint32_t sequence_wait;
  // Resampling.
  bool running;
  float mixed;
  double position; // of the next cycle, in frames
  double sum, high, low;
  float tail[SOUND_KERNEL];
} sound_unit;

typedef struct sound_point sound_point;

typedef struct sound_state {
  sound_point *point; // the state some ticks ago, shared by the worlds that came from it
  uint32_t count;     // ticks since
  bool current;       // `unit` is the sound unit now
  uint8_t since[SOUND_HISTORY][3];
  sound_unit unit;
} sound_state;

struct ft_world {
  smb_game_world g; // first: plugins read it
  sound_state sound;
};

void sound_init(void);
// Moves the world on by one tick, keeping its sound; `heard` makes it.
void sound_tick(ft_world *world, smb_game_input input, bool heard);
// The world's state was set some other way than by a tick.
void sound_forget(ft_world *world);
void sound_copy(sound_state *dst, const sound_state *src);
bool sound_step(const ft_world *world, ft_audio_step *out);

// --- drawing (smb_draw.c) ---------------------------------------------------

typedef struct draw_state draw_state;

typedef struct draw_settings {
  bool level;      // the rest of the level, around the screen
  float level_dim; // how dark it is, 0 to 1
  bool boxes;
} draw_settings;

draw_state *draw_create(const ft_engine_api *engine);
void draw_destroy(draw_state *draw);
void draw_frame(draw_state *draw, const draw_settings *settings, const ft_render_frame *frame);

struct ft_game {
  const ft_engine_api *engine;
  draw_state *draw;
  draw_settings settings;
};

// --- worlds (smb_world.c) ---------------------------------------------------

uint64_t next_revision(void);
void sim_power_on(smb_world *sim, const smb_rom *rom, bool pattern);
void world_input(ft_world *world, smb_game_input input); // the tick without its sound
void world_power_on(ft_world *world);                    // as its starting state says
bool world_playing(const smb_world *sim);                // a level is on the screen
bool player_there(const smb_world *sim);                 // and Mario in it
void world_clock(const smb_world *sim, char *out);       // "387", at least four bytes
int32_t world_score(const smb_world *sim);
const char *enemy_name(uint8_t kind);

extern const ft_entity_class kEntityClasses[];
extern const uint32_t kEntityClassCount;
int32_t world_entity_count(const ft_world *world, uint32_t entity_class);
bool world_prop_get(const ft_world *world, uint32_t entity_class, int32_t entity, uint32_t prop, ft_value *out);
bool world_prop_set(ft_world *world, uint32_t entity_class, int32_t entity, uint32_t prop, const ft_value *value);
void world_events(const ft_world *previous, const ft_world *world,
                  void (*emit)(void *user, const ft_timeline_event *event), void *user);

// --- ROMs and the start screen (smb_screen.c) -------------------------------

// The ROM the last level was loaded from.
extern char g_loaded_rom[1024];
bool rom_read(const ft_engine_api *engine, const char *path, smb_rom *rom);
// That one, or the first in the ROM directory.
bool rom_find(const ft_engine_api *engine, char *path, size_t path_size, smb_rom *rom);
void screen_draw(const ft_engine_api *engine, void **context, const ft_ui_frame *frame);
void screen_destroy(void *context);
void menu_draw(ft_game *game, const ft_ui_frame *frame);

// --- movies (smb_movie.c) ---------------------------------------------------

struct ft_recording {
  char name[128];
  char rom[1024], rom_name[256];
  smb_game_input *inputs; // one for each tick from power-on
  uint32_t count;
};

#define SMB_MOVIE_EXTENSIONS "fm2,fm3,bk2,tasproj,bkm,fcm,fmv"

ft_recording *movie_open(const ft_engine_api *engine, const void *data, size_t size, const char *name,
                         bool (*progress)(void *user, float fraction), void *progress_user, char *error,
                         size_t error_size);
void movie_close(ft_recording *recording);
extern const ft_exporter_desc kExporters[];
extern const uint32_t kExporterCount;
bool movie_export(const ft_engine_api *engine, uint32_t index, const ft_export_request *request);
// A track's inputs up to its last one.
bool movie_export_track(const ft_engine_api *engine, uint32_t index, const char *path, int32_t track);
// What a movie can hold: a run from power-on.
bool movie_can_hold(const ft_engine_api *engine, int32_t track, bool *pattern);

#endif
