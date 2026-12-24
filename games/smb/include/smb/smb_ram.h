// Where the game keeps what the module shows, in smb_world.ram.
#ifndef SMB_RAM_H
#define SMB_RAM_H

enum {
  // What moves: Mario, then six enemies (the last slot is for power-ups and
  // the flag), two fireballs, four blocks and nine hammers and coins. Each
  // property is an array over them.
  SMB_OBJ_PLAYER = 0,
  SMB_OBJ_ENEMY = 1,
  SMB_OBJ_FIREBALL = 7,
  SMB_OBJ_MISC = 13,
  SMB_X_SPEED = 0x57, // 1/16 pixels
  SMB_X_PAGE = 0x6d,
  SMB_X = 0x86,
  SMB_Y_SPEED = 0x9f, // pixels
  SMB_Y_PAGE = 0xb5,  // 1 on the screen, 0 above it
  SMB_Y = 0xce,
  SMB_X_FRACTION = 0x400,
  SMB_Y_FRACTION = 0x416,
  SMB_Y_FORCE = 0x433,
  SMB_BOX = 0x4ac, // left, top, right, bottom; the hammers' follow the fireballs'

  SMB_FRAME = 0x09,
  SMB_PLAYER_TASK = 0x0e,
  SMB_ENEMY_ACTIVE = 0x0f,
  SMB_ENEMY_KIND = 0x16,
  SMB_PLAYER_STATE = 0x1d, // 0 ground, 1 jump, 2 fall, 3 climb
  SMB_ENEMY_STATE = 0x1e,
  SMB_FIREBALL_STATE = 0x24,
  SMB_MISC_STATE = 0x2a,
  SMB_POWER_UP_KIND = 0x39,
  SMB_AREA_DATA = 0xe7,
  SMB_SPRITES = 0x200, // Y, tile, look, X

  SMB_SPRITES_AT = 0x6e4,
  SMB_X_FORCE = 0x705,
  SMB_PLAYER_SPEED = 0x700, // without its sign
  SMB_RUNNING_SPEED = 0x703,
  SMB_ENTRANCE = 0x710,
  SMB_LEFT_PAGE = 0x71a,
  SMB_LEFT_X = 0x71c,
  SMB_LEVEL_TASK = 0x71f,
  SMB_LEVEL_PAGE = 0x725,
  SMB_LEVEL_COLUMN = 0x726,
  SMB_LEVEL_DATA_AT = 0x72c,
  SMB_SCROLL_COUNT = 0x73d,
  SMB_LOOP_COMMAND = 0x745,
  SMB_TIMERS_HELD = 0x747,
  SMB_AREA_KIND = 0x74e, // 0 water, 1 ground, 2 underground, 3 castle
  SMB_AREA_INDEX = 0x74f,
  SMB_AREA_POINTER = 0x750,
  SMB_ENTRANCE_PAGE = 0x751,
  SMB_ENTRANCE_KIND = 0x752,
  SMB_PLAYER_NUMBER = 0x753,
  SMB_PLAYER_SMALL = 0x754,
  SMB_POWER = 0x756, // 0 small, 1 big, 2 fire
  SMB_NEW_TIME = 0x757,
  SMB_LIVES = 0x75a,
  SMB_HALFWAY_PAGE = 0x75b,
  SMB_LEVEL_NUMBER = 0x75c,
  SMB_COINS = 0x75e,
  SMB_WORLD = 0x75f,
  SMB_AREA_NUMBER = 0x760,
  SMB_SKIP_INTRO = 0x769,
  SMB_HARD_MODE = 0x76a,
  SMB_MODE = 0x770, // 0 title, 1 game, 2 castle won, 3 game over
  SMB_MODE_TASK = 0x772,
  SMB_SCREEN_OFF = 0x774,
  SMB_PAUSED = 0x776,
  SMB_PPU_CONTROL = 0x778,
  SMB_PLAYERS = 0x77a,
  SMB_PLAYER_COINS = 0x7ed, // the two digits shown
  SMB_EVENT_MUSIC_PLAYING = 0x7b1, // 1 is a death's
  SMB_TIMERS_SLOW = 0x77f, // counts 21 ticks down
  SMB_STAR_TIMER = 0x79f,
  SMB_SCREEN_TIMER = 0x7a0,
  SMB_DEMO_TIMER = 0x7a2,
  SMB_RANDOM = 0x7a7,

  // Decimal digits, one to a byte.
  SMB_SCORES = 0x7dd,
  SMB_CLOCK = 0x7f8,
  SMB_WORLD_SELECT = 0x7fc,
  SMB_CONTINUE_WORLD = 0x7fd,
};

#endif
