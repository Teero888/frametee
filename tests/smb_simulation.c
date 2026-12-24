#include "plugin_api.h"
#include <smb/smb_game.h>
#include <stdio.h>
#include <string.h>

// A headless Super Mario Bros. plugin, the way a bruteforcer is written: the
// generic simulation API, and smb_physics called directly on a copy of the
// world the engine hands over (smb/smb_game.h). Both have to stay the same.

FT_PLUGIN_ABI_EXPORT()
FT_API const char *plugin_game_id(void) { return "smb"; }
FT_API void *plugin_init(tas_context_t *context, const tas_api_t *api) { return context->is_headless ? (void *)api : NULL; }
FT_API void plugin_shutdown(void *data) { (void)data; }

static void scripted_input(const tas_api_t *api, smb_game_input *input, int tick) {
  api->input_default(input);
  if (tick < 100) {
    api->input_set(input, api->input_field_index("start"), tick >= 40 && tick < 45);
    return;
  }
  api->input_set(input, api->input_field_index("right"), 1);
  api->input_set(input, api->input_field_index("b"), 1);
  api->input_set(input, api->input_field_index("a"), tick / 23 % 3 != 0);
}

FT_API int plugin_cli(void *data, int argc, const char **argv) {
  const tas_api_t *api = data;
  if (!api) return 1;
  ft_world *a = NULL, *b = NULL;
  int result = 1;
#define CHECK(condition)                                                \
  do {                                                                  \
    if (!(condition)) {                                                 \
      fprintf(stderr, "smb simulation plugin: %s failed\n", #condition); \
      goto cleanup;                                                     \
    }                                                                   \
  } while (0)
  const ft_world *initial = api->get_initial_world();
  CHECK(initial && api->world_player_count(initial) == 1 && api->world_tick(initial) == 0);
  CHECK(api->input_record_size() == sizeof(smb_game_input));
  a = api->clone_world(initial), b = api->clone_world(initial);
  CHECK(a && b);
  const smb_game_world *start = SMB_GAME_WORLD(initial);
  static smb_world own;
  own = start->sim;
  enum { TICKS = 1500 };
  static smb_game_input run[TICKS];
  for (int tick = 0; tick < TICKS; ++tick) {
    scripted_input(api, &run[tick], tick);
    CHECK(api->step_world(a, &run[tick], 1));
    CHECK(api->step_world(b, &run[tick], 1));
    smb_game_tick(&own, start->rom, run[tick]);
    CHECK(memcmp(&own, &SMB_GAME_WORLD(a)->sim, sizeof(own)) == 0);
  }
  CHECK(memcmp(&own, &SMB_GAME_WORLD(b)->sim, sizeof(own)) == 0);
  CHECK(api->world_tick(a) == TICKS && api->world_tick(initial) == 0);
  CHECK(own.ram[SMB_MODE] == 1);
  ft_player_view view;
  CHECK(api->world_player_view(a, 0, &view) && view.position.x > 300.f);

  // The run as a group of its own ends the same way.
  const int group = api->do_export_run_to_group("test", 0, TICKS, run, sizeof(run[0]));
  CHECK(group >= 0);
  static smb_game_input late[TICKS];
  for (int tick = 0; tick < TICKS; ++tick) scripted_input(api, &late[tick], tick < 400 ? tick : tick - 30);
  CHECK(api->do_export_run_to_group("another", 0, TICKS, late, sizeof(late[0])) == group + 1);
  if (argc > 0) CHECK(api->save_project_snapshot(argv[argc - 1])); // where to leave the project
  printf("smb simulation plugin: ok, Mario at %.2f, %.2f\n", view.position.x, view.position.y);
  result = 0;
cleanup:
  if (a) api->destroy_world(a);
  if (b) api->destroy_world(b);
  return result;
}
