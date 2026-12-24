#ifndef USER_INTERFACE_H
#define USER_INTERFACE_H

#include "keybinds.h"
#include "undo_redo.h"
#include "camera/camera_timeline.h"
#include "camera/camera_window.h"
#include "render/render_profile.h"
#include <export/video_export.h>
#include <engine/game_host.h>
#include <engine/input_record.h>
#include <plugins/plugin_manager.h>
#include <stdbool.h>
#include <stdint.h>
#include <types.h>
#include <user_interface/timeline/timeline.h>

// A project switch that would discard unsaved work, held until the prompt is
// answered. Kept here so the one dialog can serve every such request.
typedef enum {
  UI_PENDING_NONE = 0,
  UI_PENDING_NEW_PROJECT,
  UI_PENDING_OPEN_PROJECT,
  UI_PENDING_LOAD_LEVEL,
  // A recording (a DDNet demo) to start a new project from.
  UI_PENDING_OPEN_RECORDING,
  // The open project, moved to another backend of its game (pending_game_index). Discards nothing.
  UI_PENDING_SWITCH_BACKEND,
} ui_pending_action_t;

struct ui_handler_t {
  struct gfx_handler_t *gfx_handler;
  ImFont *font;
  ImFont *icon_font;

  timeline_state_t timeline;
  camera_timeline_t camera_timeline;
  camera_editor_t camera_editor;
  bool timeline_window_visible;
  bool timeline_window_focused;
  bool select_timeline_tab;
  render_state_t render;
  // The viewport's whole panel; the picture is a part of it while previewing.
  ImVec2 viewport_panel_pos, viewport_panel_size;
  // Quitting while a background render runs asks first; this remembers the answer.
  bool show_quit_render_prompt;
  bool quit_confirmed;
  video_export_options_t video_options;
  video_export_job_t video_job;
  keybind_manager_t keybinds;
  undo_manager_t undo_manager;
  // The history of a project on its way to another backend of its game (switch_project_backend),
  // held here while activating that game empties undo_manager. A plugin unloaded meanwhile takes its
  // steps out of both.
  undo_manager_t parked_undo_manager;
  plugin_manager_t plugin_manager;
  tas_context_t plugin_context;
  tas_api_t plugin_api;

  ImVec2 viewport_window_pos; // Screen-space origin of the viewport image, excluding decorations.
  vec2 last_render_pos;
  vec2 recording_mouse_pos;
  bool viewport_focused;
  bool focus_viewport; // the next frame
  bool viewport_hovered;

  int current_tick;
  int fps_limit;
  // How many frames the GPU may be drawing while the next is recorded (renderer.h,
  // MAX_FRAMES_IN_FLIGHT). One waits for each frame before starting the next: the
  // GPU then idles while the CPU works, and the other way round.
  int frames_in_flight;
  float audio_volume;

  float mouse_sens;
  float mouse_max_distance;
  float lod_bias;
  float bg_color[3];

  // Every editor panel at once. Tab drops it, leaving the level under the menu
  // bar, which is where it is turned back on.
  bool show_ui;
  bool show_timeline_events_window;
  bool show_snippet_editor_window;
  bool focus_snippet_editor_window;
  // The snippet editor handles Delete and Ctrl+A itself while it has focus.
  bool snippet_editor_focused;
  bool show_effects_window;
  bool focus_effects_window;
  int effects_snippet_id;
  bool vsync;
  bool show_fps;
  // The timeline view scrolls along with the playhead.
  bool follow_playhead;
  // Game module the user last worked with. Restored on startup so a project
  // opens under the same game it was authored in.
  char preferred_game_id[32];
  // Per-game editor state is parsed before the timeline/camera exist during
  // startup, then applied as soon as those objects are initialized.
  char configured_camera_mode_id[32];
  bool configured_linked_copy_input;
  // Engine-owned prediction preferences are global within one game rather
  // than project data. The config loader fills this before a timeline exists;
  // every later timeline starts from the same per-game copy.
  prediction_settings_t configured_prediction;

  // The start screen runs in two stages: pick a game, then whatever that game
  // starts a run with. Choosing is only offered here, where nothing is open.
  enum { SPLASH_STAGE_GAME = 0,
         SPLASH_STAGE_START = 1 } splash_stage;

  char recent_projects[10][1024];
  int num_recent_projects;
  char loaded_level_name[128];
  // Full path the current level was loaded from; empty for an in-memory level.
  char loaded_level_path[1024];
  char current_project_path[1024];
  bool has_unsaved_changes;
  bool auto_save_enabled;
  int auto_save_interval_sec;
  double last_auto_save_time;
  bool show_plugin_manager;
  // the splash doubles as the "new project" screen, so it can be raised over a loaded project and
  // dismissed again without touching it
  bool show_splash;
  // Opening or replacing a project throws away unsaved work and the timeline
  // every panel is drawing from, so a request is only recorded here. It is
  // carried out at one point in the frame, once the prompt below has nothing
  // left to ask about it.
  ui_pending_action_t pending_action;
  char pending_path[1024];
  int pending_game_index; // captured when the user chooses a map; -1 uses current/default
  char pending_variant_id[FT_ID_MAX];
  bool pending_confirmed;
  bool show_unsaved_prompt;
  // What the last physics switch (UI_PENDING_SWITCH_BACKEND) has to tell, shown until dismissed: why
  // it did not happen, or what it warned about.
  char backend_switch_message[2048];
  bool backend_switch_failed;
  bool show_backend_switch_message;
};

// `intra` is the interpolation between the previous tick and the current one,
// so a game-directed camera can track what is actually drawn.
void on_camera_update(struct gfx_handler_t *handler, bool hovered, float intra);
// Selects the next camera mode the active game offers, wrapping at the end.
// The toolbar button and the keybind are one action, so both come through here
// and neither can forget to store the choice or hand the viewport the keyboard.
void ui_cycle_camera_mode(ui_handler_t *ui);
// Writes the project to its file, or asks for one first (ui_save_project_as).
void ui_quick_save(ui_handler_t *ui);
// Asks for a file and writes the project to it once the dialog answers. The dialog starts in
// <config dir>/projects.
void ui_save_project_as(ui_handler_t *ui);
void ui_check_auto_save(ui_handler_t *ui);
struct timeline_state;
void ui_mark_unsaved(ui_handler_t *ui);
void timeline_mark_unsaved(struct timeline_state *ts);
// asks for confirmation when there is unsaved work, otherwise raises the splash screen right away
void ui_request_new_project(ui_handler_t *ui);
// Opens a project, asking about unsaved work first. A NULL path opens the file
// dialog; cancelling it there asks nothing and changes nothing.
void ui_request_open_project(ui_handler_t *ui, const char *path);
// Loads a bare level under the active game, which starts an untitled project
// and so asks about unsaved work the same way.
void ui_request_load_level(ui_handler_t *ui, const char *path);
// The same, with the level opened by the game module `game_index` (a backend of the active or browsed one).
void ui_request_load_level_with(ui_handler_t *ui, const char *path, int game_index);
// Moves the open project to the game module `game_index` at the start of the next frame (see
// switch_project_backend). False when there is no project or that game is not a backend of this one.
bool ui_request_switch_backend(ui_handler_t *ui, int game_index);
// An open started from the start screen: a level, a project, or a map the
// game's own browser picked. Recorded rather than performed, so the project
// that screen is covering keeps drawing until the switch below runs.
void ui_splash_open(ui_handler_t *ui, ui_pending_action_t action, const char *path);
// The same, with the level opened by the game module `game_index` instead of the browsed one.
void ui_splash_open_with(ui_handler_t *ui, ui_pending_action_t action, const char *path, int game_index);
// Performs a project switch that has nothing left to ask about. Call at the
// top of a frame, before any rendering: it can replace the level, the timeline
// and the active game outright.
void ui_run_pending_project_switch(ui_handler_t *ui);

void ui_init_config(ui_handler_t *ui);
void camera_init(camera_t *camera);
void ui_init(ui_handler_t *ui, struct gfx_handler_t *gfx_handler);
void ui_begin_frame(ui_handler_t *ui);
// Rebuilds the default dock layout on the next frame.
void ui_reset_layout(void);
// What this frame's input does to the timeline: the input being recorded, the binds, and the
// playhead's step. Before the viewport is drawn, so that the frame shows it, not the next one.
void ui_update(ui_handler_t *ui);
void ui_render(ui_handler_t *ui);
bool ui_render_late(ui_handler_t *ui);
void ui_post_level_load(ui_handler_t *ui);
void ui_cleanup(ui_handler_t *ui);
void ui_add_recent_project(ui_handler_t *ui, const char *path);
// Hands the active game one of its UI slots to draw into, at the current
// cursor. Public so the Preferences window can host FT_UI_SETTINGS.
void ui_render_game_ui_slot(ui_handler_t *ui, ft_ui_slot slot, int track_index);
void ui_render_game_snippet_menu(ui_handler_t *ui, int snippet_id);
bool ui_icon_button(ui_handler_t *ui, const char *icon, ImVec2 size);
// Styles the next button as a toggle that reads on or off at a glance: off is a
// plain frame with dimmed text, on is the accent colour every button has. The
// Render tab's switches look the same way. Pop after the button.
void ui_toggle_style_push(bool on);
void ui_toggle_style_pop(void);

#endif
