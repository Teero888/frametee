// What the Super Mario Bros. module shares with plugins written for it: its
// input record and what a world (ft_world) starts with. The simulation itself
// is libs/smb_physics, which a plugin links on its own; it has no globals.
#ifndef SMB_GAME_H
#define SMB_GAME_H

#include <smb_physics/smb_physics.h>
#include <smb/smb_ram.h>

#include <stdbool.h>
#include <stdint.h>

// One tick's input: the buttons of both pads (SMB_A and so on), and the
// console's own.
enum { SMB_GAME_RESET = 1, SMB_GAME_POWER = 2 };
typedef struct smb_game_input {
  uint8_t pad[2];
  uint8_t commands; // SMB_GAME_*, at the end of the tick
  uint8_t unused;
} smb_game_input;

// How a world starts: at power-on, or wherever a starting state puts it.
enum {
  SMB_START_WORLD = 1 << 0,
  SMB_START_LEVEL = 1 << 1,
  SMB_START_POSITION = 1 << 2,
  SMB_START_X_SPEED = 1 << 3,
  SMB_START_Y_SPEED = 1 << 4,
  SMB_START_POWER = 1 << 5,
  SMB_START_LIVES = 1 << 6,
  SMB_START_COINS = 1 << 7,
  SMB_START_SCORE = 1 << 8,
  SMB_START_TIME = 1 << 9,
  SMB_START_STAR = 1 << 10,
  SMB_START_SECOND_QUEST = 1 << 11,
  SMB_START_AREA = 1 << 12,
  SMB_START_MEMORY = 1 << 13, // leaves it a run from power-on
};
typedef struct smb_game_start {
  uint32_t set; // SMB_START_*
  uint8_t world, level; // from 0
  uint8_t area; // as in SMB_AREA_POINTER: a level can have several
  uint8_t power, lives, coins, star;
  bool second_quest;
  bool memory_pattern; // memory starts as 00 00 00 00 FF FF FF FF, as in FCEUX and BizHawk
  int8_t x_speed, y_speed;
  int32_t x, y; // of the middle of Mario, in 1/256 pixels
  int32_t score, time;
} smb_game_start;

// An ft_world of this game begins with this.
typedef struct smb_game_world {
  smb_world sim;
  const smb_rom *rom;
  int32_t tick;
  int32_t lag; // ticks so far in which the game did not read the pads
  uint64_t revision; // different for every state
  smb_game_input input; // of the last tick
  smb_game_start start;
} smb_game_world;

#define SMB_GAME_WORLD(world) ((const smb_game_world *)(const void *)(world))

// Moves a world on by one tick, without its sound.
static inline void smb_game_tick(smb_world *sim, const smb_rom *rom, smb_game_input input) {
  smb_world_tick(sim, rom, (smb_input){{input.pad[0], input.pad[1]}, (input.commands & SMB_GAME_RESET) != 0});
}

#endif
