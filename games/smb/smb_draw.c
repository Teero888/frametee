// The console's picture where it is in the level, the rest of the level around
// it, the other groups' Marios and the boxes the game checks for contact.
#include "smb_module.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum {
  WIDTH = 256,
  HEIGHT = 240,
  STATUS_HEIGHT = 32, // the game's score line, which is no part of the level
  MAX_PAGES = 32,
  AREAS = 4, // kept at a time
  GHOSTS = 32,
  GHOST_WIDTH = 32,
  GHOST_HEIGHT = 48,
};

static const float kZLevel = 0.f, kZScreen = 1.f, kZGhost = 2.f, kZBoxes = 3.f;

typedef struct area_map {
  uint32_t key; // of the area, or 0
  uint64_t used;
  int pages;
} area_map;

struct draw_state {
  const ft_engine_api *engine;
  ft_pipeline *pipeline;
  ft_mesh *quad;
  ft_texture *screen, *level, *ghosts;
  uint32_t palette[512];
  uint32_t pixels[HEIGHT][WIDTH];
  smb_picture picture;
  uint64_t shown; // the revision on `screen`
  uint32_t shown_area;
  uint64_t clock;
  area_map areas[AREAS];
  uint64_t ghost_shown[GHOSTS];
  int ghost_x[GHOSTS], ghost_y[GHOSTS]; // on that group's screen
};

// --- colours ----------------------------------------------------------------

// The console puts out a composite signal, a square wave at one of twelve
// phases between two voltages. These are the voltages, and this is what a
// television makes of them.
static uint32_t composite_color(int color) {
  static const double kLow[4] = {0.350, 0.518, 0.962, 1.550}, kHigh[4] = {1.094, 1.506, 1.962, 1.962};
  const double tint = 4.0, saturation = 0.75, gamma = 1.05; // the knobs, set by eye
  const double black = 0.518, white = 1.962, dimmed = 0.746, pi = 3.14159265358979323846;
  const int hue = color & 15, brightness = hue < 14 ? color >> 4 & 3 : 1, emphasis = color >> 6;
  double y = 0.0, i = 0.0, q = 0.0;
  for (int phase = 0; phase < 12; ++phase) {
    const bool on = (hue + phase) % 12 < 6;
    double level = hue == 0 ? kHigh[brightness] : hue > 12 ? kLow[brightness] : on ? kHigh[brightness] : kLow[brightness];
    if (hue < 14 && ((emphasis & 1 && phase < 6) || (emphasis & 2 && (phase + 4) % 12 < 6) || (emphasis & 4 && (phase + 8) % 12 < 6)))
      level *= dimmed;
    level = (level - black) / (white - black) / 12.0;
    y += level;
    i += 2.0 * saturation * level * cos(pi * (phase + tint) / 6.0);
    q += 2.0 * saturation * level * sin(pi * (phase + tint) / 6.0);
  }
  const double rgb[3] = {y + 0.946882 * i + 0.623557 * q, y - 0.274788 * i - 0.635691 * q, y - 1.108545 * i + 1.709007 * q};
  uint32_t out = 0xff000000u;
  for (int c = 0; c < 3; ++c) {
    const double value = rgb[c] <= 0.0 ? 0.0 : pow(rgb[c], gamma);
    out |= (uint32_t)(fmin(value, 1.0) * 255.0 + 0.5) << (8 * c);
  }
  return out;
}

// --- resources --------------------------------------------------------------

static ft_texture *create_texture(const ft_engine_api *api, uint32_t width, uint32_t height, uint32_t layers) {
  void *blank = calloc((size_t)width * height * layers, 4);
  const ft_texture_desc desc = {.struct_size = sizeof(desc), .pixels = blank, .width = width, .height = height,
                                .layers = layers, .format = FT_TEXTURE_RGBA8, .linear_filter = true};
  ft_texture *texture = blank ? api->texture_create(&desc) : NULL;
  free(blank);
  return texture;
}

typedef struct quad_uniforms {
  float rect[4], from[4], tint[4], light[4];
  float layer, pad[3];
} quad_uniforms;

draw_state *draw_create(const ft_engine_api *api) {
  if (!api->pipeline_create || !api->texture_create || !api->mesh_create) return NULL;
  draw_state *draw = calloc(1, sizeof(*draw));
  if (!draw) return NULL;
  draw->engine = api;
  for (int i = 0; i < 512; ++i) draw->palette[i] = composite_color(i);

  char path[1024];
  void *vertex = NULL, *fragment = NULL;
  size_t vertex_size = 0, fragment_size = 0;
  api->resolve_data_path("shaders/picture.vert.spv", path, sizeof(path));
  bool ok = api->read_file(path, &vertex, &vertex_size);
  api->resolve_data_path("shaders/picture.frag.spv", path, sizeof(path));
  ok = ok && api->read_file(path, &fragment, &fragment_size);
  if (ok) {
    // The texture is an array: its layers are pages and groups.
    const ft_vertex_attr attrs[] = {{0, offsetof(ft_vertex, pos), FT_VERTEX_FLOAT2}};
    const ft_pipeline_desc desc = {.struct_size = sizeof(desc),
                                   .vertex_spirv = vertex, .vertex_spirv_size = vertex_size,
                                   .fragment_spirv = fragment, .fragment_spirv_size = fragment_size,
                                   .instance_attrs = attrs, .instance_attr_count = 1,
                                   .texture_count = 1, .alpha_blend = true, .straight_alpha = true};
    draw->pipeline = api->pipeline_create(&desc);
  }
  if (vertex) api->free_file_data(vertex);
  if (fragment) api->free_file_data(fragment);
  const ft_vertex vertices[4] = {{{0, 0}, {1, 1, 1}, {0, 0}}, {{1, 0}, {1, 1, 1}, {1, 0}}, {{1, 1}, {1, 1, 1}, {1, 1}}, {{0, 1}, {1, 1, 1}, {0, 1}}};
  const uint32_t indices[6] = {0, 1, 2, 0, 2, 3};
  draw->quad = api->mesh_create(vertices, 4, sizeof(ft_vertex), indices, 6);
  // Two layers at least: with one, the engine would not make it an array.
  draw->screen = create_texture(api, WIDTH, HEIGHT, 2);
  draw->level = create_texture(api, WIDTH, HEIGHT, AREAS * MAX_PAGES);
  draw->ghosts = create_texture(api, GHOST_WIDTH, GHOST_HEIGHT, GHOSTS);
  if (!draw->pipeline || !draw->quad || !draw->screen || !draw->level || !draw->ghosts) {
    api->log(FT_LOG_ERROR, SMB_ID, "cannot create the graphics resources");
    draw_destroy(draw);
    return NULL;
  }
  return draw;
}

void draw_destroy(draw_state *draw) {
  if (!draw) return;
  const ft_engine_api *api = draw->engine;
  if (draw->screen) api->texture_destroy(draw->screen);
  if (draw->level) api->texture_destroy(draw->level);
  if (draw->ghosts) api->texture_destroy(draw->ghosts);
  if (draw->quad) api->mesh_destroy(draw->quad);
  if (draw->pipeline) api->pipeline_destroy(draw->pipeline);
  free(draw);
}

// `rect` in the world, `from` in the texture.
static void draw_quad(draw_state *draw, const ft_camera *camera, float z, ft_texture *texture, int layer, ft_rect rect,
                      ft_rect from, const float tint[4], const float light[4]) {
  const ft_rect view = camera->visible;
  if (view.w <= 0.f || view.h <= 0.f || rect.x > view.x + view.w || rect.x + rect.w < view.x || rect.y > view.y + view.h ||
      rect.y + rect.h < view.y)
    return;
  quad_uniforms u = {.from = {from.x, from.y, from.x + from.w, from.y + from.h}, .layer = (float)layer};
  u.rect[0] = (rect.x - view.x) / view.w * 2.f - 1.f;
  u.rect[1] = (rect.y - view.y) / view.h * 2.f - 1.f;
  u.rect[2] = (rect.x + rect.w - view.x) / view.w * 2.f - 1.f;
  u.rect[3] = (rect.y + rect.h - view.y) / view.h * 2.f - 1.f;
  memcpy(u.tint, tint, sizeof(u.tint));
  memcpy(u.light, light, sizeof(u.light));
  draw->engine->draw_mesh(draw->pipeline, z, draw->quad, &texture, 1, &u, sizeof(u));
}

// --- the level --------------------------------------------------------------

static uint32_t area_key(const smb_world *sim) {
  return 0x80000000u | (uint32_t)sim->ram[SMB_WORLD] << 16 | (uint32_t)sim->ram[SMB_AREA_KIND] << 8 | sim->ram[SMB_AREA_INDEX];
}

// One screen of background as picture memory has it.
static void draw_page(draw_state *draw, const smb_world *sim, const smb_rom *rom, int page) {
  const uint8_t *table = sim->vram + (page & 1) * 0x400;
  const uint8_t *tiles = rom->chr + (sim->control & 0x10 ? 0x1000 : 0);
  const uint32_t sky = draw->palette[sim->palette[0] & 0x3f];
  for (int y = 0; y < HEIGHT; ++y) {
    for (int x = 0; x < WIDTH; ++x) {
      const int column = x >> 3, row = y >> 3;
      const uint8_t *tile = tiles + table[row * 32 + column] * 16 + (y & 7);
      const int dot = (tile[0] >> (7 - (x & 7)) & 1) | (tile[8] >> (7 - (x & 7)) & 1) << 1;
      const int four = table[0x3c0 + (row >> 2) * 8 + (column >> 2)] >> ((row & 2) << 1 | (column & 2)) & 3;
      draw->pixels[y][x] = dot && y >= STATUS_HEIGHT ? draw->palette[sim->palette[four << 2 | dot] & 0x3f] : sky;
    }
  }
}

// Lets a copy of the game load the area from its start and build all of it,
// with nothing in it moving, and draws each page once it is there.
static int build_area(draw_state *draw, const ft_world *world, int slot) {
  static smb_world sim;
  const smb_rom *rom = world->g.rom;
  const smb_game_input nothing = {0};
  sim = world->g.sim;
  uint8_t *ram = sim.ram;
  for (int i = 0; i < 4 && sim.pc != 0x8057; ++i) smb_game_tick(&sim, rom, nothing); // done with its frame
  ram[SMB_AREA_POINTER] = (uint8_t)((ram[SMB_AREA_KIND] & 3) << 5 | (ram[SMB_AREA_INDEX] & 31));
  ram[SMB_ENTRANCE_PAGE] = ram[SMB_ENTRANCE_KIND] = ram[SMB_HALFWAY_PAGE] = 0;
  ram[SMB_PAUSED] = ram[SMB_PLAYER_TASK] = 0;
  ram[SMB_SKIP_INTRO] = 1;
  ram[SMB_MODE] = 1;
  ram[SMB_MODE_TASK] = 0;
  for (int i = 0; i < 300 && (ram[SMB_MODE_TASK] != 3 || i < 2); ++i) {
    ram[SMB_SCREEN_TIMER] = 0;
    smb_game_tick(&sim, rom, nothing);
  }
  int drawn = 0, end = MAX_PAGES;
  for (int i = 0; i < 6000 && drawn < end && ram[SMB_MODE] == 1 && ram[SMB_MODE_TASK] == 3; ++i) {
    ram[SMB_TIMERS_HELD] = 1;
    ram[SMB_PLAYER_TASK] = 9; // waits for the timers
    ram[SMB_LOOP_COMMAND] = 0;
    ram[SMB_SCREEN_TIMER] = 0;
    const int built = ram[SMB_LEVEL_PAGE] * 16 + ram[SMB_LEVEL_COLUMN];
    if (!ram[SMB_LEVEL_TASK]) {
      const uint16_t data = (uint16_t)((ram[SMB_AREA_DATA] | ram[SMB_AREA_DATA + 1] << 8) + ram[SMB_LEVEL_DATA_AT]);
      if (end == MAX_PAGES && data >= 0x8000 && rom->prg[data & 0x7fff] == 0xfd) end = ram[SMB_LEVEL_PAGE] + 2;
      if (end > MAX_PAGES) end = MAX_PAGES;
      if (built >= drawn * 16 + 20) {
        draw_page(draw, &sim, rom, drawn);
        draw->engine->texture_update_layer(draw->level, (uint32_t)(slot * MAX_PAGES + drawn), draw->pixels, WIDTH, HEIGHT);
        ++drawn;
        continue;
      }
      ram[SMB_SCROLL_COUNT] = 0x20;
    }
    smb_game_tick(&sim, rom, nothing);
  }
  return drawn;
}

static const area_map *find_area_map(draw_state *draw, const ft_world *world) {
  const uint32_t key = area_key(&world->g.sim);
  area_map *oldest = &draw->areas[0];
  for (int i = 0; i < AREAS; ++i) {
    if (draw->areas[i].key == key) {
      draw->areas[i].used = ++draw->clock;
      return &draw->areas[i];
    }
    if (draw->areas[i].used < oldest->used) oldest = &draw->areas[i];
  }
  oldest->pages = build_area(draw, world, (int)(oldest - draw->areas));
  oldest->key = key;
  oldest->used = ++draw->clock;
  return oldest;
}

// --- the frame --------------------------------------------------------------

static float screen_left(const smb_world *sim) { return sim->ram[SMB_LEFT_PAGE] * 256.f + sim->ram[SMB_LEFT_X]; }

static const float kNoLight[4] = {0.f, 0.f, 0.f, 0.f};

static void draw_screen(draw_state *draw, const draw_settings *settings, const ft_world *world, const ft_camera *camera) {
  // The console draws a state while it works out the next one.
  if (draw->shown != world->g.revision) {
    smb_world next = world->g.sim;
    const smb_input nothing = {{0, 0}, false};
    // The sprites are made a tick ahead: a starting state has none of its own yet.
    if (world->g.tick == 0 && world->g.start.set & SMB_START_WORLD) smb_world_tick(&next, world->g.rom, nothing);
    smb_world_tick_full(&next, world->g.rom, &nothing, 1, NULL, &draw->picture);
    for (int y = 0; y < HEIGHT; ++y)
      for (int x = 0; x < WIDTH; ++x) draw->pixels[y][x] = draw->palette[draw->picture.dots[y][x] & 0x1ff];
    draw->engine->texture_update_layer(draw->screen, 0, draw->pixels, WIDTH, HEIGHT);
    draw->shown = world->g.revision;
  }
  const bool playing = world_playing(&world->g.sim);
  draw->shown_area = playing ? area_key(&world->g.sim) : 0;
  const float full[4] = {1.f, 1.f, 1.f, 1.f};
  if (playing && settings->level) {
    const area_map *area = find_area_map(draw, world);
    const int slot = (int)(area - draw->areas);
    const float dark = 1.f - settings->level_dim, tint[4] = {dark, dark, dark, 1.f};
    for (int page = 0; page < area->pages; ++page)
      draw_quad(draw, camera, kZLevel, draw->level, slot * MAX_PAGES + page, (ft_rect){page * 256.f, 0.f, WIDTH, HEIGHT},
                (ft_rect){0.f, 0.f, WIDTH, HEIGHT}, tint, kNoLight);
  }
  draw_quad(draw, camera, kZScreen, draw->screen, 0, (ft_rect){screen_left(&world->g.sim), 0.f, WIDTH, HEIGHT},
            (ft_rect){0.f, 0.f, WIDTH, HEIGHT}, full, kNoLight);
}

// Another group's Mario, from the eight sprites he is made of.
static void draw_ghost(draw_state *draw, const ft_render_frame *frame, const ft_camera *camera) {
  const smb_world *sim = &frame->world->g.sim;
  const int index = frame->world_index;
  if (index < 0 || index >= GHOSTS || !draw->shown_area || !world_playing(sim) || area_key(sim) != draw->shown_area) return;
  if (draw->ghost_shown[index] != frame->world->g.revision) {
    static uint32_t pixels[GHOST_HEIGHT][GHOST_WIDTH];
    memset(pixels, 0, sizeof(pixels));
    const uint8_t *tiles = frame->world->g.rom->chr + (sim->ram[SMB_PPU_CONTROL] & 8 ? 0x1000 : 0);
    int left = 256, top = 256;
    for (int pass = 0; pass < 2; ++pass) {
      for (int i = 7; i >= 0; --i) { // the first sprites are in front
        const uint8_t *s = sim->ram + SMB_SPRITES + (uint8_t)(sim->ram[SMB_SPRITES_AT] + i * 4);
        if (s[0] >= 0xef) continue;
        if (!pass) {
          if (s[3] < left) left = s[3];
          if (s[0] + 1 < top) top = s[0] + 1;
          continue;
        }
        for (int y = 0; y < 8; ++y) {
          for (int x = 0; x < 8; ++x) {
            const uint8_t *tile = tiles + s[1] * 16 + (s[2] & 0x80 ? 7 - y : y);
            const int bit = s[2] & 0x40 ? x : 7 - x, dot = (tile[0] >> bit & 1) | (tile[8] >> bit & 1) << 1;
            const int px = s[3] - left + x, py = s[0] + 1 - top + y;
            if (dot && px < GHOST_WIDTH && py < GHOST_HEIGHT) pixels[py][px] = draw->palette[sim->palette[0x10 | (s[2] & 3) << 2 | dot] & 0x3f];
          }
        }
      }
    }
    draw->ghost_x[index] = left;
    draw->ghost_y[index] = top;
    draw->engine->texture_update_layer(draw->ghosts, (uint32_t)index, pixels, GHOST_WIDTH, GHOST_HEIGHT);
    draw->ghost_shown[index] = frame->world->g.revision;
  }
  const float tint[4] = {1.f, 1.f, 1.f, frame->opacity}, light[4] = {frame->accent.r, frame->accent.g, frame->accent.b, 0.35f};
  draw_quad(draw, camera, kZGhost, draw->ghosts, index,
            (ft_rect){screen_left(sim) + draw->ghost_x[index], (float)draw->ghost_y[index], GHOST_WIDTH, GHOST_HEIGHT},
            (ft_rect){0.f, 0.f, GHOST_WIDTH, GHOST_HEIGHT}, tint, light);
}

static void draw_box(const ft_engine_api *api, const smb_world *sim, int box, ft_color color, float width) {
  const uint8_t *b = sim->ram + SMB_BOX + box * 4;
  if (b[2] < b[0] || b[3] < b[1] || b[1] == 0xff) return; // off the screen
  const float left = screen_left(sim);
  const ft_vec2 corners[4] = {{left + b[0], b[1]}, {left + b[2], b[1]}, {left + b[2], b[3]}, {left + b[0], b[3]}};
  api->draw_polygon_smooth(kZBoxes, corners, 4, (ft_color){color.r, color.g, color.b, color.a * 0.25f});
  api->draw_polyline_smooth(kZBoxes + 0.1f, corners, 4, color, width, true);
}

static void draw_boxes(draw_state *draw, const ft_render_frame *frame, const ft_camera *camera) {
  const smb_world *sim = &frame->world->g.sim;
  const uint8_t *ram = sim->ram;
  if (!world_playing(sim) || ram[SMB_PLAYER_TASK] == 0) return;
  const float width = camera->viewport.x > 0.f ? camera->visible.w / camera->viewport.x * 1.5f : 0.5f;
  const float a = frame->opacity;
  draw_box(draw->engine, sim, SMB_OBJ_PLAYER, (ft_color){0.3f, 1.f, 0.4f, a}, width);
  for (int i = 0; i < 6; ++i)
    if (ram[SMB_ENEMY_ACTIVE + i])
      draw_box(draw->engine, sim, SMB_OBJ_ENEMY + i,
               ram[SMB_ENEMY_KIND + i] == 0x2e ? (ft_color){0.4f, 0.8f, 1.f, a} : (ft_color){1.f, 0.3f, 0.3f, a}, width);
  for (int i = 0; i < 2; ++i)
    if (ram[SMB_FIREBALL_STATE + i]) draw_box(draw->engine, sim, SMB_OBJ_FIREBALL + i, (ft_color){1.f, 0.8f, 0.2f, a}, width);
  for (int i = 0; i < 9; ++i)
    if (ram[SMB_MISC_STATE + i] & 0x80) draw_box(draw->engine, sim, SMB_OBJ_FIREBALL + 2 + i, (ft_color){1.f, 0.3f, 0.3f, a}, width);
}

void draw_frame(draw_state *draw, const draw_settings *settings, const ft_render_frame *frame) {
  if (!frame->world || !frame->world->g.rom) return;
  const ft_camera *camera = &frame->state.camera;
  if (frame->pass == FT_PASS_LEVEL_BACKGROUND) draw_screen(draw, settings, frame->world, camera);
  if (frame->pass == FT_PASS_ENTITIES && !frame->active && frame->opacity > 0.f) draw_ghost(draw, frame, camera);
  if (frame->pass == FT_PASS_OVERLAY && settings->boxes && frame->active) draw_boxes(draw, frame, camera);
}
