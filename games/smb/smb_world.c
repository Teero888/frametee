// Worlds: how they start, what is in them and what happens there.
#include "smb_module.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint64_t next_revision(void) {
  static atomic_uint_fast64_t revision;
  return atomic_fetch_add_explicit(&revision, 1, memory_order_relaxed) + 1;
}

// --- ticks ------------------------------------------------------------------

void sim_power_on(smb_world *sim, const smb_rom *rom, bool pattern) {
  uint8_t ram[0x800];
  if (pattern)
    for (size_t i = 0; i < sizeof(ram); ++i) ram[i] = i & 4 ? 0xff : 0;
  smb_world_init(sim, rom, pattern ? ram : NULL);
}

void world_input(ft_world *world, smb_game_input input) {
  smb_game_world *g = &world->g;
  if (g->rom) smb_game_tick(&g->sim, g->rom, input);
  g->lag += !g->sim.read_pads;
  if (g->rom && input.commands & SMB_GAME_POWER) sim_power_on(&g->sim, g->rom, g->start.memory_pattern);
  ++g->tick;
  g->input = input;
  g->revision = next_revision();
}

bool world_playing(const smb_world *sim) {
  return sim->ram[SMB_MODE] == 2 || (sim->ram[SMB_MODE] < 2 && sim->ram[SMB_MODE_TASK] == 3);
}

bool player_there(const smb_world *sim) { return world_playing(sim) && sim->ram[SMB_PLAYER_TASK] != 0; }

// --- the starting state -----------------------------------------------------

static uint8_t rom_byte(const smb_rom *rom, uint16_t address) { return rom->prg[address & 0x7fff]; }

// The areas of each world, in the order they are played.
static uint8_t world_area(const smb_rom *rom, uint8_t world, uint8_t area) {
  return rom_byte(rom, (uint16_t)(0x9cbc + (uint8_t)(rom_byte(rom, (uint16_t)(0x9cb4 + world)) + area)));
}

// Which of them a level begins in. Walking to a pipe (0x29) is a part of the
// level it leads to.
static uint8_t level_area(const smb_rom *rom, uint8_t world, uint8_t level) {
  uint8_t area = 0;
  for (int levels = 0; levels < level && area < 32; ++area) levels += (world_area(rom, world, area) & 0x7f) != 0x29;
  return area;
}

static void wait_until(smb_world *sim, const smb_rom *rom, int address, uint8_t value) {
  for (int i = 0; i < 600 && sim->ram[address] != value; ++i) smb_game_tick(sim, rom, (smb_game_input){0});
}

static void set_digits(uint8_t *digits, int count, int32_t value) {
  while (count--) digits[count] = (uint8_t)(value % 10), value /= 10;
}

static int32_t get_digits(const uint8_t *digits, int count) {
  int32_t value = 0;
  for (int i = 0; i < count; ++i) value = value * 10 + digits[i] % 10;
  return value;
}

// Starts the game from its title screen, on the level asked for.
static void enter_level(smb_world *sim, const smb_rom *rom, const smb_game_start *start) {
  uint8_t *ram = sim->ram;
  const uint32_t set = start->set;
  wait_until(sim, rom, SMB_MODE_TASK, 3);
  ram[SMB_CONTINUE_WORLD] = start->world;
  for (int i = 0; i < 8 && ram[SMB_MODE] != 1; ++i) smb_game_tick(sim, rom, (smb_game_input){{SMB_A | SMB_START, 0}, 0, 0});

  const uint8_t level = set & SMB_START_LEVEL ? start->level : 0;
  uint8_t area = level_area(rom, start->world, level), pointer = world_area(rom, start->world, area);
  if (set & SMB_START_AREA) {
    if ((world_area(rom, start->world, area + 1) & 0x7f) == start->area) ++area;
    pointer = start->area;
  }
  ram[SMB_AREA_NUMBER] = area;
  ram[SMB_LEVEL_NUMBER] = level;
  ram[SMB_AREA_POINTER] = pointer;
  ram[SMB_SKIP_INTRO] = 1;
  ram[SMB_HARD_MODE] = set & SMB_START_SECOND_QUEST ? start->second_quest : 0;
  if (set & SMB_START_POWER) ram[SMB_POWER] = start->power, ram[SMB_PLAYER_SMALL] = !start->power;
  if (set & SMB_START_LIVES) ram[SMB_LIVES] = start->lives;
  if (set & SMB_START_COINS) ram[SMB_COINS] = start->coins, set_digits(ram + SMB_PLAYER_COINS, 2, start->coins);
  if (set & SMB_START_SCORE) set_digits(ram + SMB_SCORES, 6, start->score / 10);
  if (set & SMB_START_POSITION) ram[SMB_HALFWAY_PAGE] = (uint8_t)((start->x / 256 - 8) >> 8);
  for (int i = 0; i < 600 && ram[SMB_MODE_TASK] != 3; ++i) {
    ram[SMB_SCREEN_TIMER] = 0; // castles show the lives whatever is skipped
    smb_game_tick(sim, rom, (smb_game_input){0});
  }

  for (int i = 0; i < 8 && (!ram[SMB_PLAYER_TASK] || !get_digits(ram + SMB_CLOCK, 3)); ++i) smb_game_tick(sim, rom, (smb_game_input){0}); // Mario and the clock come next

  if (set & (SMB_START_POSITION | SMB_START_X_SPEED | SMB_START_Y_SPEED)) {
    for (int i = 0; i < 200 && ram[SMB_PLAYER_TASK] != 8; ++i) {
      if (set & SMB_START_POSITION) ram[SMB_ENTRANCE] = 2, ram[SMB_ENTRANCE_KIND] = 0; // no walking in
      smb_game_tick(sim, rom, (smb_game_input){0});
    }
  }
  if (set & SMB_START_POSITION) {
    const int32_t x = start->x - 8 * 256, y = start->y - 24 * 256 + 256 * 256;
    ram[SMB_X_PAGE] = (uint8_t)(x >> 16);
    ram[SMB_X] = (uint8_t)(x >> 8);
    ram[SMB_X_FRACTION] = (uint8_t)(x & 0xf0);
    ram[SMB_Y_PAGE] = (uint8_t)(y >> 16);
    ram[SMB_Y] = (uint8_t)(y >> 8);
    ram[SMB_Y_FRACTION] = (uint8_t)y;
    ram[SMB_PLAYER_STATE] = 2; // falling, until there is ground
  }
  if (set & SMB_START_X_SPEED) {
    ram[SMB_X_SPEED] = (uint8_t)start->x_speed;
    ram[SMB_X_FORCE] = 0;
    ram[SMB_PLAYER_SPEED] = (uint8_t)abs(start->x_speed);
  }
  if (set & SMB_START_Y_SPEED) {
    ram[SMB_Y_SPEED] = (uint8_t)start->y_speed;
    if (start->y_speed) ram[SMB_PLAYER_STATE] = start->y_speed < 0 ? 1 : 2;
  }
  if (set & SMB_START_TIME) set_digits(ram + SMB_CLOCK, 3, start->time);
  if (set & SMB_START_STAR) ram[SMB_STAR_TIMER] = start->star;
}

void world_power_on(ft_world *world) {
  smb_game_world *g = &world->g;
  sound_forget(world);
  if (g->rom) sim_power_on(&g->sim, g->rom, g->start.memory_pattern);
  if (g->rom && g->start.set & SMB_START_WORLD) enter_level(&g->sim, g->rom, &g->start);
  g->tick = 0;
  g->lag = 0;
  g->input = (smb_game_input){0};
  g->revision = next_revision();
}

// --- what is there ----------------------------------------------------------

const char *enemy_name(uint8_t kind) {
  static const char *const kNames[] = {
      [0x00] = "Green Koopa Troopa", [0x01] = "Red Koopa Troopa", [0x02] = "Buzzy Beetle", [0x03] = "Red Koopa Troopa",
      [0x04] = "Green Koopa Troopa", [0x05] = "Hammer Brother", [0x06] = "Little Goomba", [0x07] = "Bloober",
      [0x08] = "Bullet Bill", [0x09] = "Koopa Paratroopa", [0x0a] = "Grey Cheep Cheep", [0x0b] = "Red Cheep Cheep",
      [0x0c] = "Podoboo", [0x0d] = "Piranha Plant", [0x0e] = "Green Koopa Paratroopa", [0x0f] = "Red Koopa Paratroopa",
      [0x10] = "Flying Koopa Paratroopa", [0x11] = "Lakitu", [0x12] = "Spiny", [0x14] = "Flying Cheep Cheep",
      [0x15] = "Bowser's flame", [0x16] = "Firework", [0x17] = "Bullet Bills or Cheep Cheeps", [0x18] = "End of a frenzy",
      [0x1b] = "Firebar", [0x1c] = "Firebar", [0x1d] = "Firebar", [0x1e] = "Firebar", [0x1f] = "Long firebar",
      [0x24] = "Balance lift", [0x25] = "Lift", [0x26] = "Lift", [0x27] = "Lift", [0x28] = "Lift", [0x29] = "Lift",
      [0x2a] = "Lift", [0x2b] = "Small lift", [0x2c] = "Small lift", [0x2d] = "Bowser", [0x2e] = "Power-up",
      [0x2f] = "Vine", [0x30] = "Flag", [0x31] = "Castle's flag", [0x32] = "Jumping board", [0x33] = "Bullet Bill",
      [0x34] = "Warp zone", [0x35] = "Mushroom Retainer",
  };
  return kind < SMB_COUNT(kNames) && kNames[kind] ? kNames[kind] : "Unknown";
}

static const char *power_up_name(uint8_t kind) {
  static const char *const kNames[] = {"Magic Mushroom", "Fire Flower", "Starman", "1up Mushroom"};
  return kind < SMB_COUNT(kNames) ? kNames[kind] : "Power-up";
}

static const char *player_state_name(const uint8_t *ram) {
  switch (ram[SMB_PLAYER_TASK]) {
  case 1: return "climbing on";
  case 2: return "going into a pipe";
  case 3: return "going down a pipe";
  case 4: return "on the flagpole";
  case 5: return "level done";
  case 6: return "losing a life";
  case 0: case 7: return "entering";
  case 9: return "changing size";
  case 10: return "hurt";
  case 11: return "dying";
  case 12: return "getting fire";
  default: break;
  }
  static const char *const kStates[] = {"on the ground", "jumping", "falling", "climbing"};
  return kStates[ram[SMB_PLAYER_STATE] & 3];
}

// Where one of the things that move is: its left upper corner, in pixels from
// the level's start and from the top of the screen.
static void object_place(const uint8_t *ram, int object, double *x, double *y) {
  *x = ram[SMB_X_PAGE + object] * 256.0 + ram[SMB_X + object] + ram[SMB_X_FRACTION + object] / 256.0;
  *y = (ram[SMB_Y_PAGE + object] - 1) * 256.0 + ram[SMB_Y + object] + ram[SMB_Y_FRACTION + object] / 256.0;
}

int32_t world_score(const smb_world *sim) {
  return get_digits(sim->ram + SMB_SCORES + (sim->ram[SMB_PLAYER_NUMBER] ? 6 : 0), 6) * 10;
}

void world_clock(const smb_world *sim, char *out) {
  for (int i = 0; i < 3; ++i) out[i] = (char)('0' + sim->ram[SMB_CLOCK + i] % 10);
  out[3] = '\0';
}

enum { CLASS_PLAYER = FT_ENTITY_CLASS_PLAYER, CLASS_ENEMY, CLASS_POWER_UP, CLASS_FIREBALL, CLASS_HAMMER, CLASS_COUNT };

enum {
  PLAYER_POSITION, PLAYER_X_SPEED, PLAYER_Y_SPEED, PLAYER_WORLD, PLAYER_LEVEL, PLAYER_AREA, PLAYER_POWER, PLAYER_LIVES,
  PLAYER_COINS, PLAYER_SCORE, PLAYER_TIME, PLAYER_STAR, PLAYER_SECOND_QUEST, PLAYER_MEMORY, PLAYER_STATE, PLAYER_PROPS
};
#define START (FT_PROP_STARTING | FT_PROP_WRITABLE)
static const ft_prop_desc kPlayerProps[PLAYER_PROPS] = {
    {"position", "Position", "Mario", "pixels", FT_VALUE_VEC2, START | FT_PROP_SUMMARY, 0, 0},
    {"x_speed", "Speed right", "Mario", "pixels/tick", FT_VALUE_FLOAT, START | FT_PROP_SUMMARY, -8, 7.9375},
    {"y_speed", "Speed down", "Mario", "pixels/tick", FT_VALUE_FLOAT, START | FT_PROP_SUMMARY, -8, 8},
    {"world", "World (0: power-on)", "Level", NULL, FT_VALUE_INT, START, 0, 256},
    {"level", "Level", "Level", NULL, FT_VALUE_INT, START, 1, 4},
    {"area", "Area code (-1: the level's)", "Level", NULL, FT_VALUE_INT, START, -1, 127},
    {"power", "0 small, 1 super, 2 fiery", "Mario", NULL, FT_VALUE_INT, START, 0, 2},
    {"lives", "Lives", "Status", NULL, FT_VALUE_INT, START, 1, 128},
    {"coins", "Coins", "Status", NULL, FT_VALUE_INT, START, 0, 99},
    {"score", "Score", "Status", NULL, FT_VALUE_INT, START, 0, 9999990},
    {"time", "Time (-1: the level's)", "Status", NULL, FT_VALUE_INT, START, -1, 999},
    {"star", "Starman time left", "Mario", "x 21 ticks", FT_VALUE_INT, START, 0, 255},
    {"second_quest", "Second quest", "Level", NULL, FT_VALUE_BOOL, START, 0, 0},
    {"memory_pattern", "Memory filled as in FCEUX at power-on", "Console", NULL, FT_VALUE_BOOL, START, 0, 0},
    {"state", "State", "Mario", NULL, FT_VALUE_STRING, FT_PROP_SUMMARY, 0, 0},
};
#undef START

enum { THING_POSITION, THING_X_SPEED, THING_Y_SPEED, THING_KIND, THING_STATE, THING_SLOT, THING_PROPS };
static const ft_prop_desc kThingProps[THING_PROPS] = {
    {"position", "Position", NULL, "pixels", FT_VALUE_VEC2, FT_PROP_SUMMARY, 0, 0},
    {"x_speed", "Speed right", NULL, "pixels/tick", FT_VALUE_FLOAT, 0, 0, 0},
    {"y_speed", "Speed down", NULL, "pixels/tick", FT_VALUE_FLOAT, 0, 0, 0},
    {"kind", "Kind", NULL, NULL, FT_VALUE_STRING, FT_PROP_SUMMARY, 0, 0},
    {"state", "State", NULL, NULL, FT_VALUE_INT, 0, 0, 0},
    {"slot", "Slot", NULL, NULL, FT_VALUE_INT, FT_PROP_IDENTITY, 0, 0},
};

const ft_entity_class kEntityClasses[CLASS_COUNT] = {
    {"player", "Mario", kPlayerProps, PLAYER_PROPS},
    {"enemy", "Enemies", kThingProps, THING_PROPS},
    {"power_up", "Power-ups", kThingProps, THING_PROPS},
    {"fireball", "Fireballs", kThingProps, THING_PROPS},
    {"hammer", "Hammers", kThingProps, THING_PROPS},
};
const uint32_t kEntityClassCount = CLASS_COUNT;

// The slot of a class' nth entity, or how many there are for n = -1.
static int find_slot(const uint8_t *ram, uint32_t entity_class, int32_t n) {
  int count = 0;
  const int slots = entity_class == CLASS_ENEMY || entity_class == CLASS_POWER_UP ? 6 : entity_class == CLASS_FIREBALL ? 2 : 9;
  for (int i = 0; i < slots; ++i) {
    const bool power_up = ram[SMB_ENEMY_KIND + i] == 0x2e;
    bool there = false;
    switch (entity_class) {
    case CLASS_ENEMY: there = ram[SMB_ENEMY_ACTIVE + i] && !power_up; break;
    case CLASS_POWER_UP: there = ram[SMB_ENEMY_ACTIVE + i] && power_up; break;
    case CLASS_FIREBALL: there = ram[SMB_FIREBALL_STATE + i] != 0; break;
    case CLASS_HAMMER: there = ram[SMB_MISC_STATE + i] & 0x80; break;
    default: break;
    }
    if (there && count++ == n) return i;
  }
  return n < 0 ? count : -1;
}

int32_t world_entity_count(const ft_world *world, uint32_t entity_class) {
  if (entity_class == CLASS_PLAYER) return 1;
  if (entity_class >= CLASS_COUNT || !world_playing(&world->g.sim)) return 0;
  return find_slot(world->g.sim.ram, entity_class, -1);
}

// The starting state itself, for as long as no game was started.
static bool start_prop_get(const smb_game_start *s, uint32_t prop, ft_value *out) {
#define IF_SET(bit, value, otherwise) (s->set & SMB_START_##bit ? (value) : (otherwise))
  *out = (ft_value){.kind = kPlayerProps[prop].kind};
  switch (prop) {
  case PLAYER_POSITION: out->as.v = (ft_vec2){IF_SET(POSITION, s->x / 256.f, 0.f), IF_SET(POSITION, s->y / 256.f, 0.f)}; break;
  case PLAYER_X_SPEED: out->as.f = IF_SET(X_SPEED, s->x_speed / 16.0, 0.0); break;
  case PLAYER_Y_SPEED: out->as.f = IF_SET(Y_SPEED, s->y_speed, 0); break;
  case PLAYER_WORLD: out->as.i = IF_SET(WORLD, s->world + 1, 0); break;
  case PLAYER_LEVEL: out->as.i = IF_SET(LEVEL, s->level, 0) + 1; break;
  case PLAYER_AREA: out->as.i = IF_SET(AREA, s->area, -1); break;
  case PLAYER_POWER: out->as.i = IF_SET(POWER, s->power, 0); break;
  case PLAYER_LIVES: out->as.i = IF_SET(LIVES, s->lives, 2) + 1; break;
  case PLAYER_COINS: out->as.i = IF_SET(COINS, s->coins, 0); break;
  case PLAYER_SCORE: out->as.i = IF_SET(SCORE, s->score, 0); break;
  case PLAYER_TIME: out->as.i = IF_SET(TIME, s->time, -1); break;
  case PLAYER_STAR: out->as.i = IF_SET(STAR, s->star, 0); break;
  case PLAYER_SECOND_QUEST: out->as.b = IF_SET(SECOND_QUEST, s->second_quest, false); break;
  case PLAYER_MEMORY: out->as.b = s->memory_pattern; break;
  default: return false;
  }
#undef IF_SET
  return true;
}

static bool player_prop_get(const smb_game_world *g, uint32_t prop, ft_value *out) {
  const uint8_t *ram = g->sim.ram;
  if (ram[SMB_MODE] == 0 && prop < PLAYER_STATE && !(prop <= PLAYER_Y_SPEED && player_there(&g->sim))) return start_prop_get(&g->start, prop, out);
  switch (prop) {
  case PLAYER_POSITION: {
    if (!player_there(&g->sim)) return start_prop_get(&(smb_game_start){0}, prop, out);
    double x, y;
    object_place(ram, SMB_OBJ_PLAYER, &x, &y);
    *out = (ft_value){.kind = FT_VALUE_VEC2, .as.v = {(float)(x + 8.0), (float)(y + 24.0)}}; // the middle when small
  } break;
  case PLAYER_X_SPEED:
    *out = (ft_value){.kind = FT_VALUE_FLOAT, .as.f = ((int8_t)ram[SMB_X_SPEED] + ram[SMB_X_FORCE] / 256.0) / 16.0};
    break;
  case PLAYER_Y_SPEED:
    *out = (ft_value){.kind = FT_VALUE_FLOAT, .as.f = (int8_t)ram[SMB_Y_SPEED] + ram[SMB_Y_FORCE] / 256.0};
    break;
  case PLAYER_WORLD: *out = (ft_value){.kind = FT_VALUE_INT, .as.i = ram[SMB_WORLD] + 1}; break;
  case PLAYER_LEVEL: *out = (ft_value){.kind = FT_VALUE_INT, .as.i = ram[SMB_LEVEL_NUMBER] + 1}; break;
  case PLAYER_AREA: *out = (ft_value){.kind = FT_VALUE_INT, .as.i = (ram[SMB_AREA_KIND] & 3) << 5 | (ram[SMB_AREA_INDEX] & 31)}; break;
  case PLAYER_POWER: *out = (ft_value){.kind = FT_VALUE_INT, .as.i = ram[SMB_POWER]}; break;
  case PLAYER_LIVES: *out = (ft_value){.kind = FT_VALUE_INT, .as.i = (uint8_t)(ram[SMB_LIVES] + 1)}; break;
  case PLAYER_COINS: *out = (ft_value){.kind = FT_VALUE_INT, .as.i = ram[SMB_COINS]}; break;
  case PLAYER_SCORE: *out = (ft_value){.kind = FT_VALUE_INT, .as.i = world_score(&g->sim)}; break;
  case PLAYER_TIME: *out = (ft_value){.kind = FT_VALUE_INT, .as.i = get_digits(ram + SMB_CLOCK, 3)}; break;
  case PLAYER_STAR: *out = (ft_value){.kind = FT_VALUE_INT, .as.i = ram[SMB_STAR_TIMER]}; break;
  case PLAYER_SECOND_QUEST: *out = (ft_value){.kind = FT_VALUE_BOOL, .as.b = ram[SMB_HARD_MODE] != 0}; break;
  case PLAYER_MEMORY: *out = (ft_value){.kind = FT_VALUE_BOOL, .as.b = g->start.memory_pattern}; break;
  case PLAYER_STATE: *out = (ft_value){.kind = FT_VALUE_STRING, .as.s = player_state_name(ram)}; break;
  default: return false;
  }
  return true;
}

bool world_prop_get(const ft_world *world, uint32_t entity_class, int32_t entity, uint32_t prop, ft_value *out) {
  if (entity_class == CLASS_PLAYER) return entity == 0 && player_prop_get(&world->g, prop, out);
  if (entity_class >= CLASS_COUNT || entity < 0 || !world_playing(&world->g.sim)) return false;
  const uint8_t *ram = world->g.sim.ram;
  const int slot = find_slot(ram, entity_class, entity);
  if (slot < 0) return false;
  const int object = slot + (entity_class == CLASS_FIREBALL ? SMB_OBJ_FIREBALL : entity_class == CLASS_HAMMER ? SMB_OBJ_MISC : SMB_OBJ_ENEMY);
  switch (prop) {
  case THING_POSITION: {
    double x, y;
    object_place(ram, object, &x, &y);
    const bool small = entity_class == CLASS_FIREBALL;
    *out = (ft_value){.kind = FT_VALUE_VEC2, .as.v = {(float)(x + (small ? 4.0 : 8.0)), (float)(y + (small ? 4.0 : entity_class == CLASS_HAMMER ? 8.0 : 16.0))}};
  } break;
  case THING_X_SPEED: *out = (ft_value){.kind = FT_VALUE_FLOAT, .as.f = (int8_t)ram[SMB_X_SPEED + object] / 16.0}; break;
  case THING_Y_SPEED:
    *out = (ft_value){.kind = FT_VALUE_FLOAT, .as.f = (int8_t)ram[SMB_Y_SPEED + object] + ram[SMB_Y_FORCE + object] / 256.0};
    break;
  case THING_KIND:
    *out = (ft_value){.kind = FT_VALUE_STRING,
                      .as.s = entity_class == CLASS_ENEMY      ? enemy_name(ram[SMB_ENEMY_KIND + slot])
                              : entity_class == CLASS_POWER_UP ? power_up_name(ram[SMB_POWER_UP_KIND])
                              : entity_class == CLASS_FIREBALL ? "Fireball"
                                                               : "Hammer"};
    break;
  case THING_STATE:
    *out = (ft_value){.kind = FT_VALUE_INT,
                      .as.i = ram[slot + (entity_class == CLASS_FIREBALL ? SMB_FIREBALL_STATE : entity_class == CLASS_HAMMER ? SMB_MISC_STATE : SMB_ENEMY_STATE)]};
    break;
  case THING_SLOT: *out = (ft_value){.kind = FT_VALUE_INT, .as.i = slot}; break;
  default: return false;
  }
  return true;
}

static int64_t clamped(int64_t value, int64_t least, int64_t most) { return value < least ? least : value > most ? most : value; }

// Only a world's start can be set: past it, the state only changes by input.
bool world_prop_set(ft_world *world, uint32_t entity_class, int32_t entity, uint32_t prop, const ft_value *value) {
  if (entity_class != CLASS_PLAYER || entity != 0 || prop >= PLAYER_PROPS || world->g.tick != 0) return false;
  if (value->kind != kPlayerProps[prop].kind) return false;
  smb_game_start *s = &world->g.start;
// Whatever is as the game has it anyway is not set.
#define SET(bit, on) (s->set = (on) ? s->set | SMB_START_##bit : s->set & ~(uint32_t)SMB_START_##bit)
  switch (prop) {
  case PLAYER_POSITION: {
    const double x = isfinite(value->as.v.x) ? value->as.v.x : 0.0, y = isfinite(value->as.v.y) ? value->as.v.y : 0.0;
    s->x = (int32_t)(fmin(fmax(x, 8.0), 32.0 * 256.0) * 256.0);
    s->y = (int32_t)(fmin(fmax(y, -100.0), 255.0) * 256.0);
    SET(POSITION, x > 0.0);
  } break;
  case PLAYER_X_SPEED: s->x_speed = (int8_t)clamped(llround(value->as.f * 16.0), -127, 127); SET(X_SPEED, s->x_speed); break;
  case PLAYER_Y_SPEED: s->y_speed = (int8_t)clamped(llround(value->as.f), -127, 127); SET(Y_SPEED, s->y_speed); break;
  case PLAYER_WORLD: s->world = (uint8_t)clamped(value->as.i - 1, 0, 255); SET(WORLD, value->as.i > 0); break;
  case PLAYER_LEVEL: s->level = (uint8_t)clamped(value->as.i - 1, 0, 3); SET(LEVEL, s->level); break;
  case PLAYER_AREA: s->area = (uint8_t)clamped(value->as.i, 0, 127); SET(AREA, value->as.i >= 0); break;
  case PLAYER_POWER: s->power = (uint8_t)clamped(value->as.i, 0, 2); SET(POWER, s->power); break;
  case PLAYER_LIVES: s->lives = (uint8_t)clamped(value->as.i - 1, 0, 127); SET(LIVES, s->lives != 2); break;
  case PLAYER_COINS: s->coins = (uint8_t)clamped(value->as.i, 0, 99); SET(COINS, s->coins); break;
  case PLAYER_SCORE: s->score = (int32_t)clamped(value->as.i, 0, 9999990); SET(SCORE, s->score); break;
  case PLAYER_TIME: s->time = (int32_t)clamped(value->as.i, 0, 999); SET(TIME, value->as.i >= 0); break;
  case PLAYER_STAR: s->star = (uint8_t)clamped(value->as.i, 0, 255); SET(STAR, s->star); break;
  case PLAYER_SECOND_QUEST: s->second_quest = value->as.b; SET(SECOND_QUEST, value->as.b); break;
  case PLAYER_MEMORY: s->memory_pattern = value->as.b; SET(MEMORY, value->as.b); break;
  default: return false;
  }
#undef SET
  world_power_on(world);
  return true;
}

// --- events -----------------------------------------------------------------

void world_events(const ft_world *previous, const ft_world *world,
                  void (*emit)(void *user, const ft_timeline_event *event), void *user) {
  const uint8_t *before = previous->g.sim.ram, *now = world->g.sim.ram;
  const ft_color level = {0.45f, 0.75f, 1.f, 1.f}, good = {0.4f, 0.9f, 0.45f, 1.f}, bad = {1.f, 0.4f, 0.35f, 1.f};
  char text[64];
  ft_timeline_event event = {.struct_size = sizeof(event), .world_index = -1, .tick = world->g.tick, .player = 0};
#define EMIT(kind, tint, ...)                                                                                          \
  do {                                                                                                                 \
    snprintf(text, sizeof(text), __VA_ARGS__);                                                                         \
    event.category = kind, event.text = text, event.color = tint;                                                      \
    emit(user, &event);                                                                                                \
  } while (0)
  const int number = now[SMB_WORLD] + 1, stage = now[SMB_LEVEL_NUMBER] + 1;
  if (now[SMB_MODE] == 1 && (before[SMB_MODE] == 0 || before[SMB_WORLD] != now[SMB_WORLD] || before[SMB_LEVEL_NUMBER] != now[SMB_LEVEL_NUMBER]))
    EMIT("level", level, "World %d-%d", number, stage);
  if (now[SMB_MODE] == 3 && before[SMB_MODE] != 3) EMIT("level", bad, "Game over");
  if (now[SMB_MODE] == 2 && before[SMB_MODE] != 2)
    EMIT("clear", good, now[SMB_WORLD] == 7 ? "Saved the princess" : "World %d-%d cleared", number, stage);
  if (now[SMB_MODE] == 1 && before[SMB_MODE] == 1) {
    if (now[SMB_PLAYER_TASK] == 4 && before[SMB_PLAYER_TASK] != 4) EMIT("clear", good, "Flagpole %d-%d", number, stage);
    if (now[SMB_EVENT_MUSIC_PLAYING] == 1 && before[SMB_EVENT_MUSIC_PLAYING] != 1) EMIT("death", bad, "Died in %d-%d", number, stage);
    if (now[SMB_POWER] > before[SMB_POWER]) EMIT("item", good, now[SMB_POWER] == 1 ? "Super Mario" : "Fiery Mario");
    if (now[SMB_POWER] < before[SMB_POWER] && now[SMB_PLAYER_TASK] >= 9) EMIT("item", bad, "Hurt");
    if (now[SMB_STAR_TIMER] && !before[SMB_STAR_TIMER]) EMIT("item", good, "Starman");
    if (now[SMB_LIVES] == (uint8_t)(before[SMB_LIVES] + 1) && now[SMB_PLAYER_NUMBER] == before[SMB_PLAYER_NUMBER]) EMIT("item", good, "1up");
  }
#undef EMIT
}
