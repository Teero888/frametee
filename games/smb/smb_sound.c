// The console's sound unit, played from what the game writes to it
// (smb_world_tick_full), and what a world keeps so that it can be heard from
// any moment on.
#include "smb_module.h"

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

// --- the unit ---------------------------------------------------------------

// The editor's tick is a 60th of a second, a hair longer than the console's
// frame of 29780.5 cycles, so the sound is stretched by as much.
static const double kFramesPerCycle = SOUND_RATE / 60.0 / 29780.5;

static const uint8_t kLengths[32] = {10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60, 10, 14, 12, 26, 14,
                                     12, 16,  24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
static const uint16_t kNoisePeriods[16] = {4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068};
static const uint8_t kDuty[4] = {0x02, 0x06, 0x1e, 0xf9}; // a bit for each eighth
static const uint32_t kSequence[2][4] = {{7457, 7456, 7458, 7459}, {7457, 7456, 7458, 14910}};

// A step in the output, band-limited: its slope, for each of 64 places
// between two frames.
enum { KERNEL_PHASES = 64 };
static float g_kernel[KERNEL_PHASES][SOUND_KERNEL];

void sound_init(void) {
  const double pi = 3.14159265358979323846, cutoff = 0.9;
  for (int phase = 0; phase < KERNEL_PHASES; ++phase) {
    double sum = 0.0, taps[SOUND_KERNEL];
    for (int i = 0; i < SOUND_KERNEL; ++i) {
      const double at = i - (SOUND_KERNEL / 2 - 1) - (double)phase / KERNEL_PHASES;
      const double window = 0.42 + 0.5 * cos(2 * pi * at / SOUND_KERNEL) + 0.08 * cos(4 * pi * at / SOUND_KERNEL);
      const double x = pi * cutoff * at;
      taps[i] = window * (fabs(x) < 1e-9 ? 1.0 : sin(x) / x);
      sum += taps[i];
    }
    for (int i = 0; i < SOUND_KERNEL; ++i) g_kernel[phase][i] = (float)(taps[i] / sum);
  }
}

static void unit_reset(sound_unit *u) {
  memset(u, 0, sizeof(*u));
  u->noise.bits = 1;
  u->sequence_wait = kSequence[0][0];
  u->pulse[0].wait = u->pulse[1].wait = u->triangle.wait = u->noise.wait = 1;
}

static uint8_t envelope_volume(const sound_envelope *e) { return e->constant ? e->volume : e->decay; }

static void envelope_clock(sound_envelope *e) {
  if (e->start) {
    e->start = false;
    e->decay = 15;
    e->divider = e->volume;
  } else if (e->divider) {
    --e->divider;
  } else {
    e->divider = e->volume;
    if (e->decay) --e->decay;
    else if (e->loop) e->decay = 15;
  }
}

static int sweep_target(const sound_unit *u, int i) {
  const int period = u->pulse[i].period, change = period >> u->pulse[i].sweep_shift;
  return u->pulse[i].sweep_down ? period - change - (i == 0) : period + change;
}

static bool pulse_silent(const sound_unit *u, int i) { return u->pulse[i].period < 8 || sweep_target(u, i) > 0x7ff; }

static void clock_quarter(sound_unit *u) {
  envelope_clock(&u->pulse[0].envelope);
  envelope_clock(&u->pulse[1].envelope);
  envelope_clock(&u->noise.envelope);
  if (u->triangle.reload) u->triangle.linear = u->triangle.linear_from;
  else if (u->triangle.linear) --u->triangle.linear;
  if (!u->triangle.hold) u->triangle.reload = false;
}

static void clock_half(sound_unit *u) {
  for (int i = 0; i < 2; ++i) {
    if (u->pulse[i].length && !u->pulse[i].envelope.loop) --u->pulse[i].length;
    if (!u->pulse[i].sweep_divider && u->pulse[i].sweep && u->pulse[i].sweep_shift && !pulse_silent(u, i)) {
      const int target = sweep_target(u, i);
      u->pulse[i].period = (uint16_t)(target < 0 ? 0 : target);
    }
    if (!u->pulse[i].sweep_divider || u->pulse[i].sweep_reload) {
      u->pulse[i].sweep_divider = u->pulse[i].sweep_period;
      u->pulse[i].sweep_reload = false;
    } else {
      --u->pulse[i].sweep_divider;
    }
  }
  if (u->triangle.length && !u->triangle.hold) --u->triangle.length;
  if (u->noise.length && !u->noise.envelope.loop) --u->noise.length;
}

static void envelope_write(sound_envelope *e, uint8_t value) {
  e->loop = value & 0x20;
  e->constant = value & 0x10;
  e->volume = value & 15;
}

static void unit_write(sound_unit *u, uint8_t reg, uint8_t value) {
  const int i = reg >> 2 & 1;
  switch (reg) {
  case 0x00:
  case 0x04:
    u->pulse[i].duty = value >> 6;
    envelope_write(&u->pulse[i].envelope, value);
    break;
  case 0x01:
  case 0x05:
    u->pulse[i].sweep = value & 0x80;
    u->pulse[i].sweep_period = value >> 4 & 7;
    u->pulse[i].sweep_down = value & 8;
    u->pulse[i].sweep_shift = value & 7;
    u->pulse[i].sweep_reload = true;
    break;
  case 0x02:
  case 0x06: u->pulse[i].period = (uint16_t)((u->pulse[i].period & 0x700) | value); break;
  case 0x03:
  case 0x07:
    u->pulse[i].period = (uint16_t)((u->pulse[i].period & 0xff) | (value & 7) << 8);
    if (u->on & 1 << i) u->pulse[i].length = kLengths[value >> 3];
    u->pulse[i].step = 0;
    u->pulse[i].envelope.start = true;
    break;
  case 0x08:
    u->triangle.hold = value & 0x80;
    u->triangle.linear_from = value & 0x7f;
    break;
  case 0x0a: u->triangle.period = (uint16_t)((u->triangle.period & 0x700) | value); break;
  case 0x0b:
    u->triangle.period = (uint16_t)((u->triangle.period & 0xff) | (value & 7) << 8);
    if (u->on & 4) u->triangle.length = kLengths[value >> 3];
    u->triangle.reload = true;
    break;
  case 0x0c: envelope_write(&u->noise.envelope, value); break;
  case 0x0e:
    u->noise.tonal = value & 0x80;
    u->noise.period = value & 15;
    break;
  case 0x0f:
    if (u->on & 8) u->noise.length = kLengths[value >> 3];
    u->noise.envelope.start = true;
    break;
  case 0x11: u->level = value & 0x7f; break; // the game plays no samples
  case 0x15:
    u->on = value;
    if (!(value & 1)) u->pulse[0].length = 0;
    if (!(value & 2)) u->pulse[1].length = 0;
    if (!(value & 4)) u->triangle.length = 0;
    if (!(value & 8)) u->noise.length = 0;
    break;
  case 0x17:
    u->five_steps = value & 0x80;
    u->sequence = 0;
    u->sequence_wait = kSequence[u->five_steps][0];
    if (u->five_steps) clock_quarter(u), clock_half(u);
    break;
  default: break;
  }
}

static bool triangle_runs(const sound_unit *u) { return u->triangle.length && u->triangle.linear && u->triangle.period >= 2; }

static float unit_mix(const sound_unit *u) {
  int pulses = 0;
  for (int i = 0; i < 2; ++i)
    if (u->pulse[i].length && kDuty[u->pulse[i].duty] >> u->pulse[i].step & 1 && !pulse_silent(u, i))
      pulses += envelope_volume(&u->pulse[i].envelope);
  const int triangle = u->triangle.step < 16 ? 15 - u->triangle.step : u->triangle.step - 16;
  const int noise = u->noise.length && !(u->noise.bits & 1) ? envelope_volume(&u->noise.envelope) : 0;
  const double rest = triangle / 8227.0 + noise / 12241.0 + u->level / 22638.0;
  return (float)((pulses ? 95.88 / (8128.0 / pulses + 100.0) : 0.0) + (rest > 0.0 ? 159.79 / (1.0 / rest + 100.0) : 0.0));
}

// The frames of one tick and those its last steps still reach into. A tick is
// 800 of them; one that starts the console over is a few times as long.
enum { MAX_FRAMES = 8192 };

static void unit_step(sound_unit *u, float *slopes, double cycle) {
  const float mixed = unit_mix(u);
  if (mixed == u->mixed) return;
  const float by = mixed - u->mixed;
  u->mixed = mixed;
  const double at = u->position + cycle * kFramesPerCycle;
  const int frame = (int)at, phase = (int)((at - frame) * KERNEL_PHASES);
  if (frame >= MAX_FRAMES) return;
  for (int i = 0; i < SOUND_KERNEL; ++i) slopes[frame + i] += by * g_kernel[phase][i];
}

static void unit_run(sound_unit *u, float *slopes, uint32_t from, uint32_t to) {
  while (from < to) {
    uint32_t next = to - from;
    for (int i = 0; i < 2; ++i)
      if (u->pulse[i].wait < next) next = u->pulse[i].wait;
    const bool triangle = triangle_runs(u);
    if (triangle && u->triangle.wait < next) next = u->triangle.wait;
    if (u->noise.wait < next) next = u->noise.wait;
    if (u->sequence_wait < next) next = u->sequence_wait;
    from += next;
    for (int i = 0; i < 2; ++i) {
      if ((u->pulse[i].wait -= next)) continue;
      u->pulse[i].wait = 2 * (u->pulse[i].period + 1u);
      u->pulse[i].step = (u->pulse[i].step + 1) & 7;
    }
    if (triangle && !(u->triangle.wait -= next)) {
      u->triangle.wait = u->triangle.period + 1u;
      u->triangle.step = (u->triangle.step + 1) & 31;
    }
    if (!(u->noise.wait -= next)) {
      u->noise.wait = kNoisePeriods[u->noise.period];
      const uint16_t bit = (u->noise.bits ^ u->noise.bits >> (u->noise.tonal ? 6 : 1)) & 1;
      u->noise.bits = (uint16_t)(u->noise.bits >> 1 | bit << 14);
    }
    if (!(u->sequence_wait -= next)) {
      clock_quarter(u);
      if (u->sequence & 1) clock_half(u);
      u->sequence = (u->sequence + 1) & 3;
      u->sequence_wait = kSequence[u->five_steps][u->sequence];
    }
    unit_step(u, slopes, from);
  }
}

// One tick of the game's writes, into stereo frames if there is room for them.
static uint32_t unit_tick(sound_unit *u, const smb_sound *sound, uint32_t cycles, int16_t *pcm) {
  static _Thread_local float slopes[MAX_FRAMES + SOUND_KERNEL];
  memset(slopes, 0, sizeof(slopes));
  memcpy(slopes, u->tail, sizeof(u->tail));
  if (!u->running) { // whatever is on already is no step
    u->running = true;
    u->mixed = unit_mix(u);
    u->sum = u->high = u->mixed;
  }
  uint32_t at = 0;
  for (int i = 0; i < sound->count; ++i) {
    const uint32_t cycle = sound->writes[i].cycle < cycles ? sound->writes[i].cycle : cycles;
    if (cycle > at) unit_run(u, slopes, at, cycle), at = cycle;
    unit_write(u, sound->writes[i].reg, sound->writes[i].value);
    unit_step(u, slopes, at);
  }
  unit_run(u, slopes, at, cycles);

  const double end = u->position + cycles * kFramesPerCycle;
  const uint32_t frames = end < MAX_FRAMES ? (uint32_t)end : MAX_FRAMES;
  u->position = end < MAX_FRAMES ? end - frames : 0.0;
  // What the console's own circuit does: nothing below 37 Hz, less from 14 kHz.
  const double high = 1.0 - exp(-2.0 * 3.14159265358979323846 * 37.0 / SOUND_RATE);
  const double low = 1.0 - exp(-2.0 * 3.14159265358979323846 * 14000.0 / SOUND_RATE);
  for (uint32_t i = 0; i < frames; ++i) {
    u->sum += slopes[i];
    u->high += (u->sum - u->high) * high;
    u->low += (u->sum - u->high - u->low) * low;
    if (!pcm) continue;
    const double value = u->low * 32000.0;
    pcm[2 * i] = pcm[2 * i + 1] = (int16_t)(value > 32767.0 ? 32767.0 : value < -32768.0 ? -32768.0 : value);
  }
  memcpy(u->tail, slopes + frames, sizeof(u->tail));
  return frames;
}

// --- what a world keeps -----------------------------------------------------

struct sound_point {
  atomic_int uses;
  sound_point *before; // SOUND_HISTORY ticks earlier, with what was pressed since
  uint8_t inputs[SOUND_HISTORY][3];
  smb_world sim;
  bool pattern;
  bool known; // `unit` was worked out; under the lock, as that is
  sound_unit unit;
};

static atomic_flag g_lock = ATOMIC_FLAG_INIT;

static sound_point *point_use(sound_point *point) {
  if (point) atomic_fetch_add_explicit(&point->uses, 1, memory_order_relaxed);
  return point;
}

static void point_drop(sound_point *point) {
  while (point && atomic_fetch_sub_explicit(&point->uses, 1, memory_order_acq_rel) == 1) {
    sound_point *before = point->before;
    free(point);
    point = before;
  }
}

static uint32_t advance(smb_world *sim, const smb_rom *rom, const uint8_t input[3], bool pattern, sound_unit *unit,
                        int16_t *pcm) {
  static _Thread_local smb_sound sound;
  const uint64_t start = sim->cycles;
  const smb_input in = {{input[0], input[1]}, (input[2] & SMB_GAME_RESET) != 0};
  smb_world_tick_full(sim, rom, &in, 1, &sound, NULL);
  const uint32_t frames = unit_tick(unit, &sound, (uint32_t)(sim->cycles - start), pcm);
  if (input[2] & SMB_GAME_POWER) sim_power_on(sim, rom, pattern);
  return frames;
}

// The unit as it is now. Playing a few seconds again is enough for that: by
// then the music has set every channel anew.
static void catch_up(ft_world *world) {
  enum { POINTS = 4 };
  sound_state *s = &world->sound;
  if (s->current) return;
  static _Thread_local smb_world sim;
  while (atomic_flag_test_and_set_explicit(&g_lock, memory_order_acquire)) {}
  sound_point *path[POINTS + 1], *point = s->point;
  int count = 0;
  while (!point->known && point->before && count < POINTS) path[count++] = point, point = point->before;
  if (!point->known) unit_reset(&point->unit), point->known = true;
  while (count) {
    sound_point *next = path[--count];
    sim = point->sim;
    next->unit = point->unit;
    for (int i = 0; i < SOUND_HISTORY; ++i) advance(&sim, world->g.rom, next->inputs[i], next->pattern, &next->unit, NULL);
    next->known = true;
    point = next;
  }
  s->unit = point->unit;
  atomic_flag_clear_explicit(&g_lock, memory_order_release);
  sim = point->sim;
  for (uint32_t i = 0; i < s->count; ++i) advance(&sim, world->g.rom, s->since[i], point->pattern, &s->unit, NULL);
  s->current = true;
}

static sound_point *point_create(const ft_world *world) {
  sound_point *point = calloc(1, sizeof(*point));
  if (!point) return NULL;
  atomic_init(&point->uses, 1);
  point->sim = world->g.sim;
  point->pattern = world->g.start.memory_pattern;
  return point;
}

// The last heard tick of this thread.
static _Thread_local struct {
  uint64_t revision;
  uint32_t frames;
  int16_t pcm[2 * MAX_FRAMES];
} t_heard;

void sound_tick(ft_world *world, smb_game_input input, bool heard) {
  sound_state *s = &world->sound;
  if (!s->point && !(s->point = point_create(world))) return world_input(world, input);
  const uint8_t bytes[3] = {input.pad[0], input.pad[1], input.commands};
  if (heard) {
    catch_up(world);
    t_heard.frames = advance(&world->g.sim, world->g.rom, bytes, world->g.start.memory_pattern, &s->unit, t_heard.pcm);
    world->g.lag += !world->g.sim.read_pads;
    ++world->g.tick;
    world->g.input = input;
    t_heard.revision = world->g.revision = next_revision();
  } else {
    s->current = false;
    world_input(world, input);
  }
  memcpy(s->since[s->count++], bytes, 3);
  if (s->count < SOUND_HISTORY) return;
  sound_point *point = point_create(world);
  if (!point) return sound_forget(world);
  memcpy(point->inputs, s->since, sizeof(s->since));
  if ((point->known = s->current)) point->unit = s->unit;
  point->before = s->point;
  s->point = point;
  s->count = 0;
}

void sound_forget(ft_world *world) {
  point_drop(world->sound.point);
  world->sound.point = NULL;
  world->sound.count = 0;
  world->sound.current = false;
}

void sound_copy(sound_state *dst, const sound_state *src) {
  sound_point *old = dst->point;
  *dst = *src;
  point_use(dst->point);
  point_drop(old);
}

bool sound_step(const ft_world *world, ft_audio_step *out) {
  if (!t_heard.frames || t_heard.revision != world->g.revision) return false;
  out->pcm = t_heard.pcm;
  out->pcm_frames = t_heard.frames;
  out->pcm_rate = SOUND_RATE;
  return true;
}
