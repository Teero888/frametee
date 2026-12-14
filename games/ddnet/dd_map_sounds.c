// Map sounds: the sources of a map's sound layers, played as DDNet's client
// plays them (CMapSounds) and heard as its mixer hears them (CSound::Mix).

#include "dd_internal.h"
#include "dd_map_math.h"

#include <math.h>
#include <opusfile.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// DDNet loads this many of a map's sounds at most (MAX_MAPSOUNDS).
#define MAX_MAP_SOUNDS 64
#define OPUS_RATE 48000
// A source's voice is this plus its index among the level's sources.
#define VOICE_BASE 0x4D530000u

typedef struct dd_map_sample {
  ft_audio_sample sample;
  double seconds;
  double loop_start;
} dd_map_sample_t;

typedef struct dd_map_source {
  const map_sound_source_t *source;
  const map_group_t *group;
  int sound;
  bool detail;
} dd_map_source_t;

struct dd_map_sounds {
  dd_map_sample_t samples[MAX_MAP_SOUNDS];
  dd_map_source_t *sources;
  int source_count;
};

static float fx2f(int32_t v) { return v / 1024.f; }

// As DDNet's DecodeOpus: up to two channels at 48 kHz, and the LOOP_START tag.
static bool decode_opus(const ft_engine_api *engine, const uint8_t *data, size_t size, dd_map_sample_t *out) {
  int error = 0;
  OggOpusFile *file = op_open_memory(data, size, &error);
  if (!file) return false;
  const int channels = op_channel_count(file, -1);
  const ogg_int64_t total = op_pcm_total(file, -1);
  if (channels < 1 || channels > 2 || total <= 0 || total > INT32_MAX / 2) {
    op_free(file);
    return false;
  }
  float *frames = malloc((size_t)total * (size_t)channels * sizeof(float));
  if (!frames) {
    op_free(file);
    return false;
  }
  ogg_int64_t at = 0;
  while (at < total) {
    const int read = op_read_float(file, frames + at * channels, (int)((total - at) * channels), NULL);
    if (read < 0) {
      free(frames);
      op_free(file);
      return false;
    }
    if (read == 0) break;
    at += read;
  }
  int loop_start = 0;
  const OpusTags *tags = op_tags(file, -1);
  for (int i = 0; tags && i < tags->comments; ++i) {
    const char *comment = tags->user_comments[i];
    if (!comment || strncmp(comment, "LOOP_START=", 11) != 0) continue;
    char *end;
    const long value = strtol(comment + 11, &end, 10);
    if (end != comment + 11 && *end == '\0' && value >= 0 && value < at) loop_start = (int)value;
    break;
  }
  op_free(file);
  out->sample = at > 0 ? engine->audio_sample_create(frames, (uint32_t)at, (uint32_t)channels, OPUS_RATE) : 0;
  free(frames);
  out->seconds = (double)at / OPUS_RATE;
  out->loop_start = (double)loop_start / OPUS_RATE;
  return out->sample != 0;
}

static bool load_external(const ft_engine_api *engine, const char *name, dd_map_sample_t *out) {
  char relative[256], path[1024];
  snprintf(relative, sizeof(relative), "mapres/%s.opus", name);
  dd_data_path(engine, relative, path, sizeof(path));
  FILE *f = fopen(path, "rb");
  if (!f) return false;
  bool ok = false;
  if (fseek(f, 0, SEEK_END) == 0) {
    const long size = ftell(f);
    uint8_t *data = size > 0 && fseek(f, 0, SEEK_SET) == 0 ? malloc((size_t)size) : NULL;
    if (data && fread(data, 1, (size_t)size, f) == (size_t)size) ok = decode_opus(engine, data, (size_t)size, out);
    free(data);
  }
  fclose(f);
  return ok;
}

void dd_map_sounds_load(ft_game *game, ft_level *level) {
  const map_data_t *map = &level->map;
  if (map->num_sounds <= 0) return;
  struct dd_map_sounds *sounds = calloc(1, sizeof(*sounds));
  if (!sounds) return;
  const int count = map->num_sounds < MAX_MAP_SOUNDS ? map->num_sounds : MAX_MAP_SOUNDS;
  int failed = 0;
  for (int i = 0; i < count; ++i) {
    const map_sound_t *sound = &map->sounds[i];
    const bool ok = sound->external ? sound->name && *sound->name && load_external(game->engine, sound->name, &sounds->samples[i])
                                    : sound->data && decode_opus(game->engine, sound->data, sound->size, &sounds->samples[i]);
    if (!ok) {
      dd_log(game, FT_LOG_WARN, "Map sound %d (%s) could not be loaded.", i, sound->name ? sound->name : "?");
      ++failed;
    }
  }

  int total = 0;
  for (int l = 0; l < map->num_layers; ++l)
    total += map->layers[l].type == 10 ? map->layers[l].num_sources : 0;
  sounds->sources = total ? calloc((size_t)total, sizeof(*sounds->sources)) : NULL;
  for (int g = 0; sounds->sources && g < map->num_groups; ++g) {
    const map_group_t *group = &map->groups[g];
    for (int j = 0; j < group->num_layers; ++j) {
      const map_layer_t *layer = &map->layers[group->start_layer + j];
      if (layer->type != 10 || layer->sound < 0 || layer->sound >= count || !sounds->samples[layer->sound].sample) continue;
      for (int s = 0; s < layer->num_sources; ++s)
        sounds->sources[sounds->source_count++] =
            (dd_map_source_t){.source = &layer->sources[s], .group = group, .sound = layer->sound, .detail = layer->flags & 1};
    }
  }
  if (count - failed > 0 || sounds->source_count > 0)
    dd_log(game, FT_LOG_INFO, "Map sounds: %d of %d loaded, %d sources.", count - failed, map->num_sounds, sounds->source_count);
  level->sounds = sounds;
}

void dd_map_sounds_unload(ft_game *game, ft_level *level) {
  struct dd_map_sounds *sounds = level->sounds;
  if (!sounds) return;
  for (int i = 0; i < MAX_MAP_SOUNDS; ++i)
    if (sounds->samples[i].sample) game->engine->audio_sample_destroy(sounds->samples[i].sample);
  free(sounds->sources);
  free(sounds);
  level->sounds = NULL;
}

int dd_map_sounds_count(const ft_level *level) { return level && level->sounds ? level->sounds->source_count : 0; }

// The sources heard over the step to `tick`, from where it starts: DDNet sets
// each voice to the round's time less the source's delay, and plays a source
// that does not loop once.
int dd_map_sounds_step(const ft_level *level, int tick, ft_audio_sound *out) {
  const struct dd_map_sounds *sounds = level ? level->sounds : NULL;
  if (!sounds) return 0;
  const double time = fmax(0.0, (double)tick - 1.0) / GAME_TICK_SPEED;
  const double time_ms = time * 1000.0;
  int n = 0;
  for (int i = 0; i < sounds->source_count; ++i) {
    const dd_map_source_t *s = &sounds->sources[i];
    const map_sound_source_t *src = s->source;
    const dd_map_sample_t *sample = &sounds->samples[s->sound];
    const double offset = time - src->time_delay;
    if (offset < 0.0 || (!src->loop && offset >= sample->seconds)) continue;
    // (wrapped here, where the time is exact)
    const double at = offset < sample->seconds ? offset
                                               : sample->loop_start + fmod(offset - sample->seconds, sample->seconds - sample->loop_start);
    float volume[4] = {1, 0, 0, 0}, position[4] = {0, 0, 0, 0};
    dd_map_envelope(&level->map, src->sound_env, time_ms + src->sound_env_offset, 1, volume);
    volume[0] = fminf(fmaxf(volume[0], 0.f), 1.f);
    if (volume[0] <= 0.f) continue;
    dd_map_envelope(&level->map, src->pos_env, time_ms + src->pos_env_offset, 2, position);
    out[n++] = (ft_audio_sound){.sample = sample->sample,
                                .voice = VOICE_BASE + (uint32_t)i,
                                .flags = FT_AUDIO_POSITIONED | FT_AUDIO_CLOCKED | (src->loop ? 0u : FT_AUDIO_ONCE),
                                .offset = at,
                                .volume = volume[0],
                                .pitch = 1.f,
                                .position = {fx2f(src->x) + position[0], fx2f(src->y) + position[1], 0.f},
                                .loop_start = sample->loop_start};
  }
  return n;
}

// DDNet's mixer for a map voice: the group's parallax moves the source with
// the camera, and its shape decides where it is heard, fading out by its
// falloff and panned by how far it is to the side.
bool dd_map_sounds_gains(ft_game *game, const ft_audio_sound *sound, float gain[2]) {
  const struct dd_map_sounds *sounds = game->current_level ? game->current_level->sounds : NULL;
  if (!sounds || !(sound->flags & FT_AUDIO_CLOCKED) || sound->voice < VOICE_BASE ||
      sound->voice - VOICE_BASE >= (uint32_t)sounds->source_count)
    return false;
  const dd_map_source_t *s = &sounds->sources[sound->voice - VOICE_BASE];
  const map_sound_source_t *src = s->source;
  float volume = game->settings.map_sound_volume / 100.f;
  if (s->detail && !game->settings.map_detail) volume = 0.f;
  gain[0] = gain[1] = volume;
  if (volume <= 0.f || !game->listener_set) return true;

  const float lx = game->listener[0], ly = game->listener[1];
  const float x = sound->position[0] + lx * (1.f - s->group->parallax_x / 100.f) - s->group->offset_x;
  const float y = sound->position[1] + ly * (1.f - s->group->parallax_y / 100.f) - s->group->offset_y;
  const float dx = x - lx, dy = y - ly;
  const float falloff = src->falloff / 255.f;
  float range_x, fx = 1.f, fy = 1.f;
  bool inside;
  if (src->shape == 0) {
    const float w = fx2f(src->shape_a) / 2.f, h = fx2f(src->shape_b) / 2.f;
    range_x = w;
    inside = fabsf(dx) < w && fabsf(dy) < h;
    if (inside) {
      if (fabsf(dx) > w * falloff) fx = (w - fabsf(dx)) / (w - w * falloff);
      if (fabsf(dy) > h * falloff) fy = (h - fabsf(dy)) / (h - h * falloff);
    }
  } else {
    // (a shape DDNet does not know keeps its voice's default circle)
    const float radius = src->shape == 1 ? (float)src->shape_a : 1500.f;
    const float distance = sqrtf(dx * dx + dy * dy);
    range_x = radius;
    inside = distance < radius;
    const float near = radius * falloff;
    if (inside && distance > near) fx = (radius - distance) / (radius - near);
  }
  if (!inside) {
    gain[0] = gain[1] = 0.f;
    return true;
  }
  if (src->pan) {
    if (dx > 0.f) gain[0] *= (range_x - fabsf(dx)) / range_x;
    else gain[1] *= (range_x - fabsf(dx)) / range_x;
  }
  gain[0] *= fx * fy;
  gain[1] *= fx * fy;
  return true;
}
