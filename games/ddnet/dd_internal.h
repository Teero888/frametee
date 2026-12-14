// Shared internals of the DDNet game module.
//
// Nothing in here crosses the ABI. The engine only ever sees the opaque
// ft_game / ft_level / ft_world handles declared in <frametee/game_abi.h>; this
// header is what the module's own translation units share with each other.

#ifndef DD_INTERNAL_H
#define DD_INTERNAL_H

#include "include/ddnet/ddnet_game.h"

#include <ddnet_map_loader.h>
#include <ddnet_physics/ddnet_physics.h>
#define CGLM_FORCE_DEPTH_ZERO_TO_ONE
#include <cglm/cglm.h>
#include <stdbool.h>
#include <stddef.h>

// DDNet physics works in pixels, 32 to a tile. The editor's world units are
// tiles, so everything crossing the ABI is scaled by this.
#define PX_PER_TILE 32.0f

// DDNet's server ticks per second.
#define GAME_TICK_SPEED 50

// Draw order inside the module's own passes. The engine sorts every command in
// the frame by this float, whichever pass produced it, so these bands are what
// actually decides the picture. They follow the DDNet client's component order
// in gameclient.cpp: m_Items (pickups, projectiles, lasers, doors) below
// m_Players (hook, weapon, tee), then m_MapLayersForeground -- the game layer
// and its entity overlays, which is why the map sits above the tees -- then the
// explosions and the nameplates.
#define DD_Z_PICKUPS 1.f
#define DD_Z_PARTICLES_BACK 2.f
#define DD_Z_LASERS 2.5f
#define DD_Z_HOOK 3.f
#define DD_Z_PROJECTILES 4.f
#define DD_Z_HOOK_HAND 4.5f
#define DD_Z_WEAPONS 5.f
#define DD_Z_WEAPON_HAND 5.5f
#define DD_Z_SKINS 6.f
#define DD_Z_MAP 7.0f
#define DD_Z_MAP_TELE_TEXT 7.1f
#define DD_Z_MAP_SPEEDUP 7.2f
#define DD_Z_MAP_SPEEDUP_TEXT 7.3f
#define DD_Z_MAP_SWITCH_TEXT 7.4f
#define DD_Z_PARTICLES_FRONT 8.0f
// Behind the nameplates, as in DDNet, where emoticons are drawn first.
#define DD_Z_EMOTICONS 8.5f
// The editor's own markers, which belong on top of the game whatever it drew.
#define DD_Z_LINES 9.0f
#define DD_Z_OVERLAYS 10.0f
#define DD_Z_CURSOR 100.0f

#define DD_MAX_SKINS 128
#define DD_SKIN_PREVIEW_LAYER (DD_MAX_SKINS - 1)
#define DD_MAX_PLAYER_SKINS DD_SKIN_PREVIEW_LAYER
#define DD_SKIN_ATLAS_W 512
#define DD_SKIN_ATLAS_H 352

// --- handles ----------------------------------------------------------------

// Physics callbacks are transient, but a demo snapshot is assembled after the
// step that raised them. Keep the callback output on the DDNet world itself so
// effects from entities that were created and destroyed in one tick are not
// lost. Only callback types that become demo events need to be retained here;
// smoke, bullet trails and confetti are client-side presentation effects.
typedef struct dd_physics_particle_event {
  float x;
  float y;
  int type;
  int client_id;
} dd_physics_particle_event_t;

// One star of a damage indicator, as DDNet sends each: angle is its final
// direction in radians (CGameContext::CreateDamageInd spreads them).
typedef struct dd_physics_damage_event {
  float x;
  float y;
  float angle;
  int client_id; // a player of the world, or -1
} dd_physics_damage_event_t;

// DDNet's sound sets by protocol id (SOUND_GUN_FIRE ... SOUND_CTF_CAPTURE; the
// menu music is left out), and the most takes one has.
#define DD_SOUND_SETS 40
#define DD_SOUND_TAKES 12

typedef struct dd_physics_sound_event {
  float x;
  float y;
  int sound_id;
  int client_id;
  bool client_side; // DDNet's client makes it (a skid): never one a server sends
} dd_physics_sound_event_t;

struct ft_level {
  // The map as loaded: its layers are drawn, and its file is what a project embeds.
  map_data_t map;
  ddnet_collision_t collision;
  ddnet_config_t config;
  ddnet_world_t prototype; // pristine world, cloned for every ft_world
  char name[128];
  bool loaded;

  // The physics layers as map.frag.glsl draws them (dd_map.c): a page table
  // and the atlas of the pages it does not hold itself. Rebuilt per level.
  ft_texture *entity_pages, *entity_atlas;
  uint32_t entity_atlas_columns, entity_atlas_per_set;
  // The tiles a speedup arrow or a number may go on, in map order (y * width
  // + x), so the overlays need not walk a large map's empty tiles (dd_overlays.c).
  size_t *overlay_tiles;
  size_t overlay_tile_count;
  struct dd_map_design *design;
  struct dd_map_sounds *sounds; // its sound layers' sources (dd_map_sounds.c)
};

// --- sprites ----------------------------------------------------------------
// game.png, 32x16 grid
typedef enum {
  GAMESKIN_HAMMER_BODY,
  GAMESKIN_GUN_BODY,
  GAMESKIN_GUN_PROJ,
  GAMESKIN_GUN_MUZZLE1,
  GAMESKIN_GUN_MUZZLE2,
  GAMESKIN_GUN_MUZZLE3,
  GAMESKIN_SHOTGUN_BODY,
  GAMESKIN_SHOTGUN_PROJ,
  GAMESKIN_SHOTGUN_MUZZLE1,
  GAMESKIN_SHOTGUN_MUZZLE2,
  GAMESKIN_SHOTGUN_MUZZLE3,
  GAMESKIN_GRENADE_BODY,
  GAMESKIN_GRENADE_PROJ,
  GAMESKIN_LASER_BODY,
  GAMESKIN_LASER_PROJ,
  GAMESKIN_NINJA_BODY,
  GAMESKIN_NINJA_MUZZLE1,
  GAMESKIN_NINJA_MUZZLE2,
  GAMESKIN_NINJA_MUZZLE3,
  GAMESKIN_HEALTH_FULL,
  GAMESKIN_HEALTH_EMPTY,
  GAMESKIN_ARMOR_FULL,
  GAMESKIN_ARMOR_EMPTY,
  GAMESKIN_HOOK_CHAIN,
  GAMESKIN_HOOK_HEAD,
  GAMESKIN_PARTICLE_0,
  GAMESKIN_PARTICLE_1,
  GAMESKIN_PARTICLE_2,
  GAMESKIN_PARTICLE_3,
  GAMESKIN_PARTICLE_4,
  GAMESKIN_PARTICLE_5,
  GAMESKIN_PARTICLE_6,
  GAMESKIN_PARTICLE_7,
  GAMESKIN_PARTICLE_8,
  GAMESKIN_STAR_0,
  GAMESKIN_STAR_1,
  GAMESKIN_STAR_2,
  GAMESKIN_PICKUP_HEALTH,
  GAMESKIN_PICKUP_ARMOR,
  GAMESKIN_PICKUP_HAMMER,
  GAMESKIN_PICKUP_GUN,
  GAMESKIN_PICKUP_SHOTGUN,
  GAMESKIN_PICKUP_GRENADE,
  GAMESKIN_PICKUP_LASER,
  GAMESKIN_PICKUP_NINJA,
  GAMESKIN_PICKUP_ARMOR_SHOTGUN,
  GAMESKIN_PICKUP_ARMOR_GRENADE,
  GAMESKIN_PICKUP_ARMOR_NINJA,
  GAMESKIN_PICKUP_ARMOR_LASER,
  GAMESKIN_PICKUP_FREEZE,
  GAMESKIN_FLAG_BLUE,
  GAMESKIN_FLAG_RED,
  GAMESKIN_SPRITE_COUNT
} dd_gameskin_sprite_t;

// particles.png, 8x8 grid
typedef enum {
  PARTICLE_SLICE,
  PARTICLE_BALL,
  PARTICLE_SPLAT01,
  PARTICLE_SPLAT02,
  PARTICLE_SPLAT03,
  PARTICLE_SMOKE,
  PARTICLE_SHELL,
  PARTICLE_EXPL01,
  PARTICLE_AIRJUMP,
  PARTICLE_HIT01,
  PARTICLE_SPRITE_COUNT
} dd_particle_sprite_t;

// extras.png, 16x16 grid
typedef enum { EXTRA_SNOWFLAKE,
               EXTRA_SPARKLE,
               EXTRA_PULLEY,
               EXTRA_HECTAGON,
               EXTRA_SPRITE_COUNT } dd_extra_sprite_t;

typedef enum { CURSOR_HAMMER,
               CURSOR_GUN,
               CURSOR_SHOTGUN,
               CURSOR_GRENADE,
               CURSOR_LASER,
               CURSOR_NINJA,
               CURSOR_SPRITE_COUNT } dd_cursor_sprite_t;

enum { DD_EMOTICON_COUNT = 16 };

// DDNet's hud.png freeze bar sprites, followed by horizontally mirrored copies
// of the same four. CFreezeBars draws half its pieces with a reversed texture
// subset; the sprite path has no free UV subset, so the mirror is baked into
// the sheet and selected by sprite index instead.
enum { DD_FREEZE_FULL_LEFT = 0,
       DD_FREEZE_FULL,
       DD_FREEZE_EMPTY,
       DD_FREEZE_EMPTY_RIGHT,
       DD_FREEZE_MIRRORED = 4,
       DD_FREEZE_SPRITE_COUNT = 8 };

// The kinds of sheet DDNet's assets come in, in the order of its asset settings (dd_assets.c).
typedef enum dd_asset_type {
  DD_ASSET_ENTITIES = 0,
  DD_ASSET_GAME,
  DD_ASSET_EMOTICONS,
  DD_ASSET_PARTICLES,
  DD_ASSET_HUD,
  DD_ASSET_EXTRAS,
  DD_ASSET_TYPE_COUNT
} dd_asset_type_t;

// The particle system tags a sprite with which sheet it came from by offsetting
// the index, the same way the engine's renderer used to.
#define PARTICLE_SPRITE_OFFSET 1000
#define EXTRA_SPRITE_OFFSET 2000

// --- animation --------------------------------------------------------------

typedef struct {
  float time;
  float x, y;
  float angle;
} dd_anim_keyframe_t;

typedef struct {
  int num_frames;
  const dd_anim_keyframe_t *frames;
} dd_anim_sequence_t;

typedef struct {
  const char *name;
  dd_anim_sequence_t body;
  dd_anim_sequence_t back_foot;
  dd_anim_sequence_t front_foot;
  dd_anim_sequence_t attach;
} dd_animation_t;

typedef struct {
  dd_anim_keyframe_t body;
  dd_anim_keyframe_t back_foot;
  dd_anim_keyframe_t front_foot;
  dd_anim_keyframe_t attach;
} dd_anim_state_t;

void dd_anim_state_set(dd_anim_state_t *s, const dd_animation_t *a, float t);
void dd_anim_state_add(dd_anim_state_t *s, const dd_animation_t *a, float t, float amt);

extern const dd_animation_t anim_base;
extern const dd_animation_t anim_idle;
extern const dd_animation_t anim_inair;
extern const dd_animation_t anim_walk;
extern const dd_animation_t anim_run_left;
extern const dd_animation_t anim_run_right;
extern const dd_animation_t anim_hammer_swing;
extern const dd_animation_t anim_ninja_swing;
extern const dd_animation_t anim_sit_left;
extern const dd_animation_t anim_sit_right;

// Weapon presentation data, from DDNet's content.py.
typedef struct {
  int firedelay;
  float offsetx;
  float offsety;
  float muzzleoffsetx;
  float muzzleoffsety;
  float muzzleduration;
  int num_muzzles;
  vec2 body_size;
  vec2 muzzle_size;
  float visual_size;
} dd_weapon_spec_t;

typedef struct {
  dd_weapon_spec_t id[DDNET_NUM_WEAPONS];
} dd_weapon_specs_t;

typedef struct {
  dd_weapon_specs_t weapons;
} dd_data_container_t;

extern const dd_data_container_t dd_game_data;

// --- particles --------------------------------------------------------------

#define DD_MAX_PARTICLES (1024 * 8)
#define DD_MAX_FLOW_EVENTS 64

typedef enum {
  GROUP_PROJECTILE_TRAIL = 0,
  GROUP_TRAIL_EXTRA,
  GROUP_EXPLOSIONS,
  GROUP_EXTRA,
  GROUP_GENERAL,
  NUM_PARTICLE_GROUPS
} dd_particle_group_t;

typedef struct {
  vec2 current_pos;
  vec2 current_vel;
  vec2 prev_pos;
  double last_sim_time;
  double prev_sim_time;
  double spawn_time;
  float life_span;
  float gravity;
  float friction;
  float flow_affected;
  uint32_t current_seed;
  int creation_tick;
  int group;
  int sprite_index;
  bool collides;

  vec2 start_pos;
  vec2 start_vel;
  float start_size;
  float end_size;
  float rot;
  float rot_speed;
  vec4 color;
  bool use_alpha_fading;
  float start_alpha;
  float end_alpha;
  uint32_t seed;
} dd_particle_t;

typedef struct {
  double time;
  vec2 pos;
  float strength;
  bool active;
  int creation_tick;
} dd_flow_event_t;

typedef struct {
  dd_particle_t *particles;
  int active_count;
  dd_flow_event_t flow_events[DD_MAX_FLOW_EVENTS];
  int next_flow_index;
  int active_flow_events;
  double current_time;
  int last_simulated_tick;
  uint32_t rng_seed;
} dd_particle_system_t;

void dd_particles_init(dd_particle_system_t *ps);
void dd_particles_reset(dd_particle_system_t *ps);
void dd_particles_cleanup(dd_particle_system_t *ps);
void dd_particles_update_sim(dd_particle_system_t *ps, const ddnet_collision_t *collision);
void dd_particles_render(dd_particle_system_t *ps, ft_game *game, int layer);
// Installs the physics' effect callbacks. Every step retains its demo events on
// `world`; visible worlds additionally spawn into their particle system.
bool dd_particles_bind(ft_game *game, ft_world *world);
// Call after the tick with the tick number from before it, and whatever
// dd_particles_bind returned.
// `was_skidding` (one byte per player, or NULL): who skidded before the step, from dd_skidding.
void dd_particles_finish(ft_game *game, ft_world *world, int tick_before, bool bound, const uint8_t *was_skidding);
// Clears the effect callbacks dd_particles_bind set on the world's worlds of the physics (a copy of a
// world has them cleared too).
void dd_world_unbind_effects(ft_world *world);
// DDNet's client skids a tee that is on the ground, fast, and steered against the way it moves.
bool dd_skidding(const ft_world *world, int player);
// A world into another (zero initialized, or one copied to before; it keeps its index), and what a world
// holds without the world itself (for one that is not on the heap).
void dd_world_copy(ft_game *game, ft_world *dst, const ft_world *src);
void dd_world_release(ft_world *world);
#if DD_UNIQUE
// Whom the effects a world of the physics of a world of Unique Race raises are of (the user_data of
// its callbacks while they are set, see dd_particles_bind): that world and the client it is of.
struct dd_space_effects {
  ft_world *world;
  int client_id;
};
#endif
// A star of a damage indicator at its final angle: kept for demo export and drawn.
void dd_damage_star(ft_world *world, float x, float y, float angle, int player);
// Advances the visible particle simulation to `tick + alpha`.
void dd_particles_advance(ft_game *game, int world_index, const ft_level *level, int tick, float alpha);
dd_particle_system_t *dd_particles_for(ft_game *game, int world_index);
void dd_particles_rewind_to_tick(dd_particle_system_t *ps, int replay_tick);

void dd_particles_create_explosion(dd_particle_system_t *ps, const ddnet_collision_t *collision, vec2 pos);
void dd_particles_create_smoke(dd_particle_system_t *ps, vec2 pos, vec2 vel, float alpha, float time_passed);
void dd_particles_create_bullet_trail(dd_particle_system_t *ps, vec2 pos, float alpha, float time_passed);
void dd_particles_create_player_death(dd_particle_system_t *ps, vec2 pos, vec4 blood_color);
void dd_particles_create_star(dd_particle_system_t *ps, vec2 pos);
void dd_particles_create_hammer_hit(dd_particle_system_t *ps, vec2 pos, float alpha);
void dd_particles_create_air_jump(dd_particle_system_t *ps, vec2 pos, float alpha);
void dd_particles_create_player_spawn(dd_particle_system_t *ps, vec2 pos, float alpha);
void dd_particles_create_confetti(dd_particle_system_t *ps, vec2 pos, float alpha);
void dd_particles_create_damage_ind(dd_particle_system_t *ps, vec2 pos, vec2 dir, float alpha);
void dd_particles_create_powerup_shine(dd_particle_system_t *ps, vec2 pos, vec2 size, float alpha);
void dd_particles_create_freezing_flakes(dd_particle_system_t *ps, vec2 pos, vec2 size, float alpha);

// --- DDNet demo timeline events ---------------------------------------------

typedef enum {
  DD_EVENT_CHAT = 0,
  DD_EVENT_BROADCAST,
  DD_EVENT_KILLMSG,
  DD_EVENT_SOUND_GLOBAL,
  DD_EVENT_EMOTICON,
  DD_EVENT_VOTE_SET,
  DD_EVENT_VOTE_STATUS,
  DD_EVENT_DDRACE_TIME,
  DD_EVENT_RECORD,
  DD_EVENT_COUNT
} dd_event_type_t;

#define DD_EVENT_PAYLOAD_MAGIC 0x44444556u /* "DDEV" */

typedef struct {
  uint32_t magic;
  int32_t type;
  int32_t team;
  int32_t client_id;
  char message[256];
  int32_t killer;
  int32_t victim;
  int32_t weapon;
  int32_t mode_special;
  int32_t sound_id;
  int32_t emoticon;
  int32_t vote_timeout;
  char reason[256];
  int32_t vote_yes;
  int32_t vote_no;
  int32_t vote_pass;
  int32_t vote_total;
  int32_t time;
  int32_t check;
  int32_t finish;
  int32_t server_time_best;
  int32_t player_time_best;
} dd_event_payload_t;

void dd_events_render(ft_game *game, const ft_ui_frame *frame);
// A finish is told by the server, which sends everyone a chat line about it ("... finished in: ...")
// and the finishing player its time and record (CGameTeams::OnFinish). The worlds tell it themselves:
// the tick the world's player `player` last finished at, -1 for none, and the server's line about it.
// A replayed player finishes like any other: the physics steps it, so its race timer keeps up.
int dd_finish_tick(const ft_world *world, int player);
void dd_finish_line(ft_game *game, int world_index, const ft_world *world, int player, char *out, size_t out_size);
bool dd_event_decode(const ft_timeline_event *event, dd_event_payload_t *out);
// The eyes (EYE_*) a server gives the tee of a player who sends `emoticon`, for two seconds from the
// tick after it (sv_emotional_tees, CGameContext::OnSetEmoticonNetMessage).
enum { DD_EMOTICON_EYE_TICKS = 2 * GAME_TICK_SPEED };
int dd_emoticon_eyes(int emoticon);
// The eyes the newest emoticon of each of the frame's world's first `count` players gives its tee, -1
// for none: not one sent before the tee last spawned, nor one of a replayed tee, whose recording has
// its eyes.
void dd_frame_emoticon_eyes(ft_game *game, const ft_render_frame *frame, int8_t *eyes, int count);
// An authored timeline event carrying `payload`; `summary` backs its text.
void dd_event_make(int world_index, int tick, const dd_event_payload_t *payload, ft_timeline_event *out, char *summary,
                   size_t summary_size);

// --- graphics ---------------------------------------------------------------

// Instance layout of the tee shader. Must match data/games/ddnet/shaders/skin.vert.
typedef struct {
  vec2 pos;
  float scale;
  int skin_index;
  int eye_state;
  vec4 body;
  vec4 back_foot;
  vec4 front_foot;
  vec4 attach;
  vec2 dir;
  vec3 col_body;
  vec3 col_feet;
  int col_custom;
  int mode; // 0 whole tee, 1 just a hand
  // Fades the whole instance. The shader's output is premultiplied, so this
  // scales colour and coverage together.
  float alpha;
} dd_skin_instance_t;

enum { DD_SKIN_MODE_TEE = 0,
       DD_SKIN_MODE_HAND = 1 };

typedef struct {
  char name[64];
  bool used;
  bool loaded;
} dd_skin_slot_t;

// DDNet text is rendered by the game module, through a pipeline of its own in
// the ordinary render queue. This keeps it inside the viewport render target
// and gives it exactly the same camera transform and clipping as the map and
// players. DDNet keeps the fill and the outline in two separate textures and
// composes them in one pass, which is what lets it colour the outline
// independently. The same here, with the two in the channels of one layer,
// and one layer per outline thickness so the ring can also match the size
// DDNet would have baked for a given screen size.
enum { DD_TEXT_OUTLINE_VARIANTS = 4 };

typedef struct {
  uint32_t codepoint;
  uint32_t glyph_index;
  uint32_t layer; // its first sprite in its page; one per outline variant, thinnest first
  uint32_t width; // the bitmap's, without the margin each sprite adds (dd_text.c)
  uint32_t height;
  float offset_x;
  float offset_y;
  float advance_x;
  bool visible;
  uint8_t face; // index into dd_text_renderer_t.faces: kerning only applies within one font
  uint8_t page; // index into dd_text_renderer_t.pages
} dd_text_glyph_t;

// A glyph's coverage for one outline variant, over that variant's margin: the
// fill and the ring around it, interleaved.
typedef struct {
  uint32_t width, height;
  uint8_t *coverage; // NULL for an empty glyph, and once the page is done growing
} dd_text_sprite_t;

// Baked glyphs and the array texture drawn from them, one layer per sprite. The
// first page holds the common repertoire, baked up front; the others fill as
// text needs more.
typedef struct {
  ft_texture *texture;
  dd_text_sprite_t *sprites;
  uint32_t sprite_count, sprite_capacity;
  uint32_t uploaded_sprites; // how many of them the texture has: glyphs past it draw as the replacement
  uint32_t layer_width, layer_height; // the texture's: its biggest sprite
  uint32_t glyph_count, glyph_capacity;
  bool full;
  uint8_t tier; // the size its glyphs are baked at (dd_text.c)
} dd_text_page_t;

// Glyphs by codepoint, sorted.
typedef struct {
  dd_text_glyph_t *glyphs;
  uint32_t count, capacity;
} dd_text_glyph_table_t;

// DD_TEXT_TIERS: the sizes glyphs are baked at, 64 px doubling (dd_text.c).
enum { DD_TEXT_MAX_FACES = 16, DD_TEXT_MAX_PAGES = 10, DD_TEXT_MAX_RETIRED = 8, DD_TEXT_TIERS = 3 };

typedef struct {
  void *library;
  // The font stack, as DDNet's: DejaVu Sans, then every fallback font found.
  void *faces[DD_TEXT_MAX_FACES];
  int face_count;
  void *font_data[DD_TEXT_MAX_FACES];
  int font_data_count;
  void *face; // faces[0], which also bakes the entity numbers
  ft_pipeline *pipeline;
  dd_text_page_t pages[DD_TEXT_MAX_PAGES];
  int page_count;
  // Page textures replaced this frame: draws may still be queued on them, so they go at the next frame.
  ft_texture *retired_textures[DD_TEXT_MAX_RETIRED];
  int retired_count;
  ft_texture *entity_source_textures[3];
  ft_atlas *entity_atlases[3];
  // Every glyph looked up so far, by codepoint; one no font has points at the replacement's sprites.
  // The first table is the 64 px glyphs every text is laid out with; the others hold the same
  // glyphs baked bigger, for text that is drawn bigger, as far as any has been.
  dd_text_glyph_table_t tables[DD_TEXT_TIERS];
  float baked_size;
  // cl_text_entities_size, as a percentage. The entity number sheets bake it
  // in, so changing it re-uploads them exactly as CMapImages does.
  int entity_scale;
} dd_text_renderer_t;

enum { DD_DESIGN_TILE, DD_DESIGN_TILE_BORDER, DD_DESIGN_QUAD, DD_DESIGN_VARIANTS };

typedef struct {
  bool ready;

  ft_texture *speedup_arrow_texture;
  ft_texture *key_arrow_texture;
  ft_atlas *gameskin;
  ft_atlas *particles;
  ft_atlas *extras;
  ft_atlas *emoticons;
  // DDNet's editor/speed_arrow.png: a single sprite covering the whole sheet.
  ft_atlas *speedup_arrow;
  ft_atlas *freeze_bar;
  // DDNet's arrow.png, the key press icons above a tee: one sprite.
  ft_atlas *key_arrow;
  // The crosshair uses its own sprite table over the same sheet.
  ft_atlas *cursor;
  dd_text_renderer_t text;
  ft_sprite_rect cursor_rects[CURSOR_SPRITE_COUNT];
  ft_sprite_rect gameskin_rects[GAMESKIN_SPRITE_COUNT];
  ft_sprite_rect particle_rects[PARTICLE_SPRITE_COUNT];
  ft_sprite_rect extra_rects[EXTRA_SPRITE_COUNT];
  ft_sprite_rect emoticon_rects[DD_EMOTICON_COUNT];
  ft_sprite_rect speedup_arrow_rect;
  ft_sprite_rect freeze_bar_rects[DD_FREEZE_SPRITE_COUNT];
  ft_sprite_rect key_arrow_rect;

  // Tee rendering: one array texture of skin sheets, one of their grayscale
  // versions for tinting, and the pipeline that composes them.
  ft_texture *skin_array;
  ft_texture *skin_color_array;
  ft_pipeline *skin_pipeline;
  dd_skin_slot_t skins[DD_MAX_SKINS];
  int default_skin;
  int ninja_skin;
  // How opaque the world being drawn is (ft_render_frame.opacity): every tee, weapon, hook,
  // particle and shape drawn is faded by it. 1 outside a world's entities.
  float world_alpha;
  int spec_skin;

  // Level rendering.
  ft_texture *entities;
  ft_pipeline *map_pipeline;
  // The map design's pipelines, one per variant of its fragment stage (see design_frag.glsl.inc).
  ft_pipeline *design[DD_DESIGN_VARIANTS];
  ft_texture *design_white, *design_white_tiles;
  ft_mesh *map_mesh;

  dd_skin_instance_t *skin_batch;
  uint32_t skin_batch_count;
  uint32_t skin_batch_capacity;
  // Hands batch separately: they draw at their own depth, behind the bodies.
  dd_skin_instance_t *hand_batch;
  uint32_t hand_batch_count;
  uint32_t hand_batch_capacity;
  // Hook hands sit behind weapons, while hands gripping a weapon sit in front.
  // They cannot share one z-sorted draw batch.
  dd_skin_instance_t *hook_hand_batch;
  uint32_t hook_hand_batch_count;
  uint32_t hook_hand_batch_capacity;
  // Tees drawn as part of the HUD rather than the world -- the chat's avatars.
  // They need their own batch because a batch carries one z for all of it, and
  // theirs has to clear the map and the overlays the world tees sit under.
  dd_skin_instance_t *overlay_batch;
  uint32_t overlay_batch_count;
  uint32_t overlay_batch_capacity;

  ft_sprite_draw *weapon_batch;
  uint32_t weapon_batch_count;
  uint32_t weapon_batch_capacity;

  ft_sprite_draw *hook_batch;
  uint32_t hook_batch_count;
  uint32_t hook_batch_capacity;

  ft_sprite_draw *particle_batch_front;
  uint32_t particle_batch_front_count;
  uint32_t particle_batch_front_capacity;

  ft_sprite_draw *particle_batch_back;
  uint32_t particle_batch_back_count;
  uint32_t particle_batch_back_capacity;

  ft_sprite_draw *particle_batch_extra_front;
  uint32_t particle_batch_extra_front_count;
  uint32_t particle_batch_extra_front_capacity;

  ft_sprite_draw *particle_batch_extra_back;
  uint32_t particle_batch_extra_back_count;
  uint32_t particle_batch_extra_back_capacity;

  ft_sprite_draw *particle_batch_gameskin_front;
  uint32_t particle_batch_gameskin_front_count;
  uint32_t particle_batch_gameskin_front_capacity;

  ft_sprite_draw *particle_batch_gameskin_back;
  uint32_t particle_batch_gameskin_back_count;
  uint32_t particle_batch_gameskin_back_capacity;

  int last_skin_index;
} dd_gfx_t;

// Presentation settings. These belong to the game, not the editor, which is why
// they moved out of the engine's ui_handler_t.
typedef struct {
  // The map's own tile layers. Every other visibility toggle below already
  // belongs to the game; what counts as "the level" does too, since only the
  // game knows what it is made of.
  bool render_map;
  bool entities_view;
  bool map_detail;
  // snd_ambient_volume against snd_game_volume, in percent.
  int map_sound_volume;
  bool render_players;
  // cl_show_others_alpha: the opacity, in percent, of what belongs to a tee in
  // another team than the one the world is seen as (see dd_team_alpha).
  int others_alpha;
  bool render_weapons;
  bool render_particles;
  bool render_pickups;
  // The reach of every pickup, drawn whether the pickups themselves are or not.
  bool pickup_hitboxes;
  bool render_cursor; // crosshairs at all; the two below say on whom
  bool render_cursor_follow;
  bool render_cursor_all; // a crosshair on every player, not only the followed one
  bool render_chat;
  // cl_chat_size and cl_chat_width. DDNet keeps width/size at or above
  // CHAT_FONTSIZE_WIDTH_RATIO so the two never fight each other.
  int chat_font_size;
  int chat_width;
  // cl_chat_teamcolors: the names of players in a ddrace team in its colour.
  bool chat_team_colors;
  bool render_nameplates;
  bool render_emoticons;
  bool render_freeze_bars;
  bool render_entity_text;
  // DDNet's cl_text_entities_size, 20 to 100 percent.
  int entity_text_size;
  bool render_speedups;
  bool render_doors;
  // The cl_nameplates_* family, in DDNet's units: the two sizes are the
  // percentages a font size is derived from and the offset is world pixels.
  int nameplate_size;
  bool nameplate_clan;
  int nameplate_clan_size;
  int nameplate_offset;
  // cl_nameplates_teamcolors: the plates of tees in a ddrace team in its colour.
  bool nameplate_team_colors;
  // cl_show_direction (on for every player: the editor has no own tee) and
  // cl_direction_size, a percentage like the nameplate sizes.
  bool show_key_presses;
  int key_press_size;
  bool center_dot;
  float cursor_scale;
  // The race HUD (dd_race_hud.c): DDNet's timer at the top, and under it the checkpoint splits.
  bool render_timer;
  bool render_splits;
  // The speed HUD (dd_speed_hud.c): the number with its bar, the velocity ramp's plot, whether
  // both show the fastest the tee has been so far instead of its speed at each tick, and how far
  // along the map the tee is.
  bool render_speed;
  bool render_speed_curve;
  bool speed_hold_top;
  bool render_position;
} dd_settings_t;

typedef struct {
  bool enabled;
  int track_count;
  bool *tracks;
  int32_t *pings;
} dd_demo_export_world_t;

struct ft_game {
  const ft_engine_api *engine;
  ft_level *current_level;
  dd_gfx_t gfx;
  dd_settings_t settings;
  // One particle system per world the engine shows, indexed by world_index.
  dd_particle_system_t *particles;
  int particle_count;
  // The ddrace team of every player of every world, as its last entity pass drew
  // it, by world index: what a merged chat shows of a player of another world.
  uint8_t (*seen_teams)[DDNET_MAX_CLIENTS];
  int seen_team_worlds;
  // By world index: the fastest each world's tees were at every checkpoint (dd_race_hud.c).
  struct dd_race_splits_t *race_splits;
  int race_split_worlds;
  // By world index: the fastest each world's tees had been by every tick (dd_speed_hud.c).
  struct dd_speed_history_t *speed_history;
  int speed_history_worlds;
  bool headless;
  // Worlds stepped while this is set make their effects whatever the engine
  // presents (a demo export reads them from the worlds it asks the timeline for).
  bool physics_events_forced;

  // The start screen this game shows before a run: its map browser. Held by
  // pointer so this header stays free of the browser's own types.
  struct dd_skin_browser_t *skin_browser;
  struct dd_player_panel_t *player_panel;
  // DDNet's assets and the window choosing them (dd_assets.c).
  struct dd_assets_t *assets;
  bool show_assets;
  bool show_skin_browser;
  bool show_events;

  // DDNet owns its demo configuration: ranges, group/track selection and
  // protocol-specific ping values never enter the game-independent editor.
  bool open_demo_export;
  int demo_export_start_tick;
  int demo_export_end_tick;
  char demo_export_error[160];
  dd_demo_export_world_t *demo_export_worlds;
  int demo_export_world_count;
  bool preserve_demo_export_on_level_load;
  // Set once the save dialog's answer has been written; the window then closes.
  bool demo_export_done;

  // DDNet ghost export configuration
  bool open_ghost_export;
  int ghost_export_world;
  int ghost_export_track;
  int ghost_export_start_tick;
  int ghost_export_end_tick;
  int ghost_export_detected_start;
  int ghost_export_detected_end;
  float ghost_export_detected_time;
  bool ghost_export_has_finish;
  char ghost_export_error[160];
  bool ghost_export_done;

  // This game's cache directory with a trailing separator, resolved once on the
  // main thread: recordings open on worker threads and keep their demo files
  // and reconstructions here.
  char cache_dir[1024];

  // Sound (dd_audio.c): every take of every sound set, and where the camera
  // was last drawn from, which is where sounds are heard from.
  ft_audio_sample sound_samples[DD_SOUND_SETS][DD_SOUND_TAKES];
  int sound_take_count[DD_SOUND_SETS];
  float listener[2];
  bool listener_set;
};

// --- sound (dd_audio.c) ------------------------------------------------------
void dd_audio_load(ft_game *game);
void dd_audio_unload(ft_game *game);
bool dd_world_audio(ft_game *game, const ft_world *world, ft_audio_step *out);
void dd_audio_listen(ft_game *game, const ft_rect *visible);
void dd_audio_spatialize(ft_game *game, int32_t world_index, const ft_audio_sound *sound, float gain[2]);
bool dd_event_audio(ft_game *game, const ft_timeline_event *event, ft_audio_sound *out);
uint32_t dd_audio_ambient(ft_game *game, int32_t world_index, int64_t key, ft_audio_sound *out, uint32_t capacity);

// --- map sounds (dd_map_sounds.c) -------------------------------------------
void dd_map_sounds_load(ft_game *game, ft_level *level);
void dd_map_sounds_unload(ft_game *game, ft_level *level);
int dd_map_sounds_count(const ft_level *level);
// The sources heard over the step to `tick`, written to `out`
// (dd_map_sounds_count of them at most): how many.
int dd_map_sounds_step(const ft_level *level, int tick, ft_audio_sound *out);
// The gains of a map source's voice; false for any other sound.
bool dd_map_sounds_gains(ft_game *game, const ft_audio_sound *sound, float gain[2]);

void dd_log(ft_game *game, ft_log_level level, const char *fmt, ...);

// The engine's resolve_data_path and resolve_cache_path for DDNet's directories (data/games/ddnet/ and
// its cache), from both builds of the module: the Unique Race one has DDNet's assets, and shares the
// skins and maps DDNet downloads.
size_t dd_data_path(const ft_engine_api *engine, const char *relative, char *out, size_t out_size);
size_t dd_cache_path(const ft_engine_api *engine, const char *relative, char *out, size_t out_size);

// --- recordings (dd_recording.c): DDNet demos replayed on the timeline ------
ft_recording *dd_recording_open(ft_game *game, const void *data, size_t size, const char *name,
                                bool (*progress)(void *user, float fraction), void *progress_user, char *error,
                                size_t error_size);
void dd_recording_destroy(ft_game *game, ft_recording *recording);
bool dd_recording_info(ft_game *game, const ft_recording *recording, ft_recording_info *out);
bool dd_recording_player(ft_game *game, const ft_recording *recording, uint32_t index, ft_recording_player *out);
bool dd_recording_level_matches(ft_game *game, const ft_recording *recording, const ft_level *level);
void dd_recording_tick_flags(ft_game *game, const ft_recording *recording, int32_t player, int32_t first_tick, uint32_t count,
                             uint8_t *out);
bool dd_recording_input(ft_game *game, const ft_recording *recording, int32_t player, int32_t tick, void *out_record);
void dd_recording_events(ft_game *game, const ft_recording *recording, const int32_t *world_players, uint32_t player_count,
                         void (*emit)(void *user, const ft_timeline_event *event), void *user);
// Steps a world; `playback` (NULL: nobody) names the players that replay a recording. Every world
// step goes through here, so players whose replay ended carry on under the physics.
void dd_recording_world_step(ft_game *game, ft_world *world, const void *inputs, const ft_player_playback *playback,
                             uint32_t player_count);
// Puts the players `playback` names where the recording shows them, without a step.
void dd_recording_world_place(ft_game *game, ft_world *world, const ft_player_playback *playback, uint32_t player_count);
// A world's replay bookkeeping, kept in step with its characters.
void dd_replay_copy(ft_world *dst, const ft_world *src);
void dd_replay_free(ft_world *world);
void dd_replay_insert_player(ft_world *world, int index);
void dd_replay_remove_player(ft_world *world, int index);
// The player replays a recording that does not have it at this tick: not drawn.
bool dd_replay_absent(const ft_world *world, int player);
// The player replays a recording that has it paused with /spec at this tick: out of the game,
// drawn where it waits with the x_spec skin, like DDNet does.
bool dd_replay_paused(const ft_world *world, int player);
// The player is out of the game in /spec at this tick: replayed so, or taken out of the world by
// the physics. Drawn like dd_replay_paused.
bool dd_player_specced(const ft_world *world, int player);
// The player is paused with its tee in the world (/spec where that keeps the tee there), or its
// record says it sits: DDNet's client shows the tee sitting with its eyes closed.
bool dd_player_inactive(const ft_world *world, int player);
// An effect the physics raised for this player is to be dropped (see ft_world::replay_muted).
bool dd_replay_muted(const ft_world *world, int player);
// The player replays a recording.
bool dd_replay_active(const ft_world *world, int player);
// Recorded projectiles and lasers live in the recording, outside the physics
// entity lists. Write them with the export's client IDs and shared tick clock.
struct dd_snapshot_builder;
// An item of a demo snapshot, or NULL when DDNet takes no more of them.
void *dd_demo_add_item(struct dd_snapshot_builder *builder, int type, int id, int size);
bool dd_recording_snap_entities(const ft_world *world, struct dd_snapshot_builder *builder, const int *client_ids,
                                int client_count, int demo_tick, int *next_item_id);
// The shared drawing of one projectile (interpolated between two positions in
// tiles) and one laser.
void dd_render_projectile(ft_game *game, const vec2 from, const vec2 to, float intra, int type, int tick, int start_tick);
void dd_render_laser(ft_game *game, const vec2 from, const vec2 to, bool rifle, float age_ticks, float bounce_delay_ms, int tick,
                     float intra);
// Draws the replayed recording's projectiles and lasers, as the recording has
// them at the world's replay tick, as seen by the world's player `viewer` (-1
// for none; see dd_team_alpha).
void dd_recording_render_entities(ft_game *game, const ft_world *world, float intra, int viewer);

bool dd_gfx_create(ft_game *game);
void dd_gfx_destroy(ft_game *game);
bool dd_text_create(ft_game *game);
void dd_text_destroy(ft_game *game);
// Once per frame before any text: releases glyph atlases replaced during the last one.
void dd_text_frame_begin(ft_game *game);
float dd_text_width(ft_game *game, float size, const char *text);
void dd_text_draw(ft_game *game, float z, ft_vec2 position, float size, ft_color color, const char *text);
// The full form: an outline colour of its own, and the on-screen pixel size the
// outline thickness should be chosen for. DDNet picks that from the size it
// bakes a glyph at -- the real screen size for HUD text like chat, and a fixed
// interface size for world text like nameplates, which is why it is a separate
// argument rather than derived from `size`.
void dd_text_draw_outlined(ft_game *game, float z, ft_vec2 position, float size, ft_color color, ft_color outline,
                           float outline_reference_px, const char *text);
enum { DD_ENTITY_TEXT_TOP = 0,
       DD_ENTITY_TEXT_CENTER,
       DD_ENTITY_TEXT_BOTTOM,
       DD_ENTITY_TEXT_STYLE_COUNT };
void dd_entity_text_draw(ft_game *game, float z, int style, int x, int y, int value, ft_color color);
// Re-bakes the entity number sheets when cl_text_entities_size changes.
void dd_text_set_entity_scale(ft_game *game, int scale);
// Resolves a skin name to a layer in the skin array, loading it on demand.
// Returns the default skin's layer when the named one cannot be loaded.
int dd_gfx_skin_index(ft_game *game, const char *name);
// Loads a skin chosen by the DDNet browser from an arbitrary local path.
int dd_gfx_load_skin_path(ft_game *game, const char *name, const char *path);
// Where a skin called `name` lives, in the order this module looks: its cache,
// the skins shipped beside the game, then the client's own directories.
bool dd_gfx_find_skin_file(ft_game *game, const char *name, char *out, size_t out_size);
// Optional tinting for a thumbnail: the colours a particular tee wears, or NULL
// for the plain skin as it comes.
typedef struct dd_skin_colors_t {
  vec3 body;
  vec3 feet;
  bool custom;
} dd_skin_colors_t;

// Renders one thumbnail through the same pipeline and texture arrays used by
// the in-game tee renderer.
bool dd_gfx_render_skin_preview(ft_game *game, const char *name, const char *path, const dd_skin_colors_t *colors,
                                ft_texture *destination, uint32_t destination_x, uint32_t destination_y);

void dd_skin_browser_render(ft_game *game, const ft_ui_frame *frame);
void dd_skin_browser_cleanup(ft_game *game);
// Downloads a skin by name into the module's cache, or reports the copy that is
// already there. Shared with the player panel, which fetches the same way.
bool dd_skin_fetch(ft_game *game, const char *name, char *out_path, size_t out_size);

// The panel this game draws for the selected player: nickname, clan, skin and
// tee colours. What a player can be customised into is DDNet's own business, so
// the window belongs to the module rather than to the editor.
void dd_player_panel_render(ft_game *game, const ft_ui_frame *frame);
void dd_player_panel_cleanup(ft_game *game);
bool dd_demo_export(ft_game *game, const ft_export_request *request);
bool dd_demo_export_with_pings(ft_game *game, const ft_export_request *request, const int32_t *player_pings);
void dd_export_window_open(ft_game *game);
void dd_export_window_render(ft_game *game);
void dd_export_window_cleanup(ft_game *game);
size_t dd_export_project_save(ft_game *game, void *out, size_t out_size);
bool dd_export_project_load(ft_game *game, const void *data, size_t size);
void dd_ghost_export_window_open(ft_game *game);
void dd_ghost_export_window_render(ft_game *game);
bool dd_ghost_scan_track(ft_game *game, int world_index, int local_player,
                         int *out_start_tick, int *out_end_tick,
                         float *out_time, bool *out_has_finish);
bool dd_ghost_export(ft_game *game, int world_index, int local_player, int start_tick, int end_tick, const char *path);
bool dd_ghost_export_request(ft_game *game, const ft_export_request *request);

void dd_draw_sprite(ft_game *game, ft_atlas *atlas, float z, vec2 pos, vec2 size, float rotation, uint32_t sprite, vec4 color);
void dd_draw_sprites(ft_game *game, ft_atlas *atlas, float z, const ft_sprite_draw *draws, uint32_t count);
void dd_draw_line(ft_game *game, float z, vec2 a, vec2 b, vec4 color, float thickness);
void dd_draw_circle(ft_game *game, float z, vec2 center, float radius, vec4 color, uint32_t segments);
void dd_draw_triangle(ft_game *game, float z, vec2 a, vec2 b, vec2 c, vec4 color);
// The engine's anti-aliased shapes, in the world's opacity like the ones above.
void dd_draw_polyline_smooth(ft_game *game, float z, const ft_vec2 *points, uint32_t count, vec4 color, float thickness, bool closed);
void dd_draw_polygon_smooth(ft_game *game, float z, const ft_vec2 *points, uint32_t count, vec4 color);

void dd_skins_begin(ft_game *game);
void dd_skin_push(ft_game *game, vec2 pos, float scale, int skin, int eye, vec2 dir, const dd_anim_state_t *anim, vec3 col_body, vec3 col_feet,
                  bool custom);
void dd_hand_push(ft_game *game, vec2 pos, float scale, int skin, float angle, vec3 col_body, bool custom, bool hook_hand);
void dd_weapon_push(ft_game *game, vec2 pos, vec2 size, float rotation, uint32_t sprite);
void dd_hook_push(ft_game *game, const ft_sprite_draw *draw);
void dd_particle_push(ft_game *game, int atlas_type, int layer, vec2 pos, vec2 size, float rotation, uint32_t sprite, vec4 color);
void dd_skins_flush(ft_game *game);
// A tee in HUD space: an explicit alpha, and its own flush so it can be drawn
// from a pass that runs after the world's tees have already gone out.
void dd_skin_push_overlay(ft_game *game, vec2 pos, float scale, int skin, int eye, vec2 dir, const dd_anim_state_t *anim,
                          vec3 col_body, vec3 col_feet, bool custom, float alpha);
void dd_skins_flush_overlay(ft_game *game);

// Retrieves the sprite rectangle a draw needs for its aspect ratio.
const ft_sprite_rect *dd_sprite_rect(ft_game *game, ft_atlas *atlas, uint32_t index);

void dd_render(ft_game *game, const ft_render_frame *frame);
void dd_render_world_overlays(ft_game *game, const ft_render_frame *frame);
// Screen-space text with DDNet's outline: `x`, `y` (the top of the line) and `size` in pixels.
void dd_draw_text_screen(ft_game *game, float x, float y, float size, ft_color color, const char *text);
// The race HUD: the timer and the checkpoint splits. The update, before a frame is drawn, takes
// the other worlds' splits from the timeline; the render draws the active world's HUD.
void dd_race_hud_update(ft_game *game, const ft_engine_state *state);
void dd_race_hud_render(ft_game *game, const ft_render_frame *frame);
void dd_race_hud_cleanup(ft_game *game);
// The tee the HUD is about (dd_race_hud.c).
int dd_hud_player(const ft_render_frame *frame);

void dd_speed_hud_update(ft_game *game, const ft_engine_state *state);
void dd_speed_hud_render(ft_game *game, const ft_render_frame *frame);
void dd_speed_hud_cleanup(ft_game *game);
// DDNet's VelocityRamp(), for a speed in units per second (dd_speed_hud.c).
float dd_velocity_ramp(const ddnet_tuning_values_t *tuning, float speed);
void dd_map_overlays_create(ft_level *level);
void dd_map_overlays_destroy(ft_level *level);
void dd_render_map_overlays(ft_game *game, const ft_render_frame *frame);
void dd_render_doors(ft_game *game, const ft_render_frame *frame);
// The player the frame is about (ft_render_frame.focus_player), or -1.
int dd_focus_player(const ft_render_frame *frame);
// The player of the frame's world that the world is seen as, DDNet's local or
// spectated player: the frame's focus, else the selected one, else the first one
// the camera animation follows; -1 for none.
int dd_view_player(const ft_render_frame *frame);
// The team whose switch states a frame shows: the one of the tee it follows (team 0 without one).
int dd_view_team(const ft_render_frame *frame);
// The ddrace team of player `player` of world `world_index` as it was last drawn (team 0 when
// it was not).
int dd_seen_team(const ft_game *game, int world_index, int player);
// CGameClient::IsOtherTeam with cl_show_others_alpha: the opacity of what belongs
// to the world's player `player` (its tee, hook, weapon, plate, shots and the
// effects it makes) seen as `viewer`. Faded when the two are in different teams
// or one of them is in a solo part; 1 without a viewer.
float dd_team_alpha(const ft_game *game, const ft_world *world, int viewer, int player);

enum { DD_CAMERA_FREE = 0,
       DD_CAMERA_FOLLOW,
       DD_CAMERA_MODE_COUNT };
extern const ft_camera_mode dd_camera_modes[DD_CAMERA_MODE_COUNT];
bool dd_camera_update(ft_game *game, const ft_camera_frame *frame, ft_camera *inout);
bool dd_player_label(ft_game *game, const ft_world *world, int32_t player, char *out, size_t out_size);
uint32_t dd_status_lines(ft_game *game, const ft_world *world, int32_t player, float alpha, char *out, uint32_t max_lines,
                         uint32_t line_size);

void dd_map_create(ft_game *game, ft_level *level);
void dd_map_destroy(ft_game *game, ft_level *level);
void dd_map_design_create(ft_game *game, ft_level *level);
void dd_map_design_destroy(ft_game *game, ft_level *level);
void dd_map_design_render(ft_game *game, const ft_render_frame *frame);
void dd_map_render(ft_game *game, const ft_render_frame *frame);

// The sheets of DDNet's assets (dd_assets.c): made from the selection at once
// while the resources are created, and swapped once a frame, before anything
// is drawn, when the selection changed. The settings are the selection as the
// config keeps it: a pack per type, and the parts taken from other packs.
void dd_assets_load(ft_game *game);
void dd_assets_load_type(ft_game *game, int type);
void dd_assets_update(ft_game *game);
const char *dd_assets_setting(ft_game *game, int type, bool mix);
void dd_assets_set_setting(ft_game *game, int type, bool mix, const char *value);
void dd_assets_release_gpu(ft_game *game);
void dd_assets_cleanup(ft_game *game);
void dd_assets_window_render(ft_game *game);
// Makes what draws from a sheet draw from these pixels, a sheet of `type` the
// size of any pack of it. Only where no frame is being drawn.
bool dd_gfx_install_sheet(ft_game *game, int type, const uint8_t *pixels, int width, int height);
// The entities sheet as a texture array of its 256 tiles.
ft_texture *dd_map_entities_texture(ft_game *game, const uint8_t *pixels, int width, int height);

// PNG decoding lives with the other graphics code so only one translation unit
// instantiates stb_image.
unsigned char *dd_decode_png(const void *data, size_t size, int *out_w, int *out_h, int *out_channels);
void dd_free_png(unsigned char *pixels);

#endif // DD_INTERNAL_H
