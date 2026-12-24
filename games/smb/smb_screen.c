// Finding the ROM, and the start screen that lists it.
#include "smb_module.h"

#include <frametee/icons.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <cimgui.h>

char g_loaded_rom[1024];

// The module's ImGui is the editor's.
static void attach(const ft_engine_api *engine) {
  static bool attached = false;
  ImGuiContext *context = attached || !engine->imgui_context ? NULL : engine->imgui_context();
  if (!context) return;
  if (engine->imgui_allocators) {
    void *alloc_fn = NULL, *free_fn = NULL, *user_data = NULL;
    engine->imgui_allocators(&alloc_fn, &free_fn, &user_data);
    if (alloc_fn && free_fn) igSetAllocatorFunctions((ImGuiMemAllocFunc)alloc_fn, (ImGuiMemFreeFunc)free_fn, user_data);
  }
  igSetCurrentContext(context);
  attached = true;
}

static bool is_rom_name(const char *name) {
  const char *dot = strrchr(name, '.');
  return dot && (!strcmp(dot, ".nes") || !strcmp(dot, ".NES") || !strcmp(dot, ".Nes"));
}

static void rom_directory(const ft_engine_api *engine, char *out, size_t size) {
  engine->resolve_data_path("", out, size);
  for (size_t length = strlen(out); length && (out[length - 1] == '/' || out[length - 1] == '\\');) out[--length] = '\0';
}

bool rom_read(const ft_engine_api *engine, const char *path, smb_rom *rom) {
  void *data = NULL;
  size_t size = 0;
  if (!engine->read_file(path, &data, &size)) return false;
  const bool ok = smb_rom_load(rom, data, size);
  engine->free_file_data(data);
  return ok;
}

struct search {
  const ft_engine_api *engine;
  const char *directory;
  char *path;
  size_t path_size;
  smb_rom *rom;
  bool found;
};

static bool visit_search(void *user, const ft_directory_entry *entry) {
  struct search *s = user;
  if (entry->is_directory || !is_rom_name(entry->name)) return true;
  snprintf(s->path, s->path_size, "%s/%s", s->directory, entry->name);
  s->found = rom_read(s->engine, s->path, s->rom);
  return !s->found;
}

bool rom_find(const ft_engine_api *engine, char *path, size_t path_size, smb_rom *rom) {
  if (g_loaded_rom[0] && rom_read(engine, g_loaded_rom, rom)) return snprintf(path, path_size, "%s", g_loaded_rom), true;
  char directory[1024];
  rom_directory(engine, directory, sizeof(directory));
  struct search s = {engine, directory, path, path_size, rom, false};
  engine->visit_directory(directory, visit_search, &s);
  return s.found;
}

// --- the start screen -------------------------------------------------------

enum { MAX_ROMS = 32 };

struct rom_entry {
  char name[256], path[1280];
  bool ours, seen;
};

struct rom_list {
  const ft_engine_api *engine;
  char directory[1024];
  struct rom_entry roms[MAX_ROMS];
  int count;
  double last_look;
};

static bool visit_list(void *user, const ft_directory_entry *entry) {
  struct rom_list *list = user;
  if (entry->is_directory || !is_rom_name(entry->name)) return true;
  for (int i = 0; i < list->count; ++i)
    if (!strcmp(list->roms[i].name, entry->name)) return list->roms[i].seen = true;
  if (list->count == MAX_ROMS) return false;
  struct rom_entry *rom = &list->roms[list->count++];
  snprintf(rom->name, sizeof(rom->name), "%s", entry->name);
  snprintf(rom->path, sizeof(rom->path), "%s/%s", list->directory, entry->name);
  static smb_rom contents;
  rom->ours = rom_read(list->engine, rom->path, &contents);
  return rom->seen = true;
}

static int compare_roms(const void *a, const void *b) { return strcmp(((const struct rom_entry *)a)->name, ((const struct rom_entry *)b)->name); }

// Files put there while the screen is open show up.
static void look_for_roms(struct rom_list *list) {
  for (int i = 0; i < list->count; ++i) list->roms[i].seen = false;
  list->engine->visit_directory(list->directory, visit_list, list);
  int kept = 0;
  for (int i = 0; i < list->count; ++i)
    if (list->roms[i].seen) list->roms[kept++] = list->roms[i];
  list->count = kept;
  qsort(list->roms, (size_t)kept, sizeof(list->roms[0]), compare_roms);
}

// Sizes are for the editor's 19 px text and grow with it.
static float px(float value) { return value * igGetFontSize() / 19.f; }

void screen_draw(const ft_engine_api *engine, void **context, const ft_ui_frame *frame) {
  if (!engine || !frame || frame->slot != FT_UI_SPLASH) return;
  attach(engine);
  struct rom_list *list = *context;
  if (!list) {
    if (!(list = calloc(1, sizeof(*list)))) return;
    *context = list;
    list->engine = engine;
    rom_directory(engine, list->directory, sizeof(list->directory));
    list->last_look = -1e9;
  }
  if (igGetTime() - list->last_look >= 1.0) {
    look_for_roms(list);
    list->last_look = igGetTime();
  }
  const ImVec4 heading = {0.85f, 0.90f, 1.00f, 1.00f}, warning = {1.00f, 0.78f, 0.35f, 1.00f};

  igPushFont(NULL, igGetStyle()->FontSizeBase * 30.f / 19.f);
  igTextUnformatted("Super Mario Bros.", NULL);
  igPopFont();
  igTextDisabled("The NES game from power-on, frame for frame as on the console.");
  igSpacing();
  igSeparator();
  igSpacing();

  int ours = 0;
  for (int i = 0; i < list->count; ++i) ours += list->roms[i].ours;
  igTextColored(heading, "%s", ours > 1 ? "Your ROMs" : "Your ROM");
  if (ours) {
    igTextDisabled("Start a new project from power-on:");
    igPushStyleVar_Vec2(ImGuiStyleVar_ButtonTextAlign, (ImVec2){0.03f, 0.5f});
    igPushStyleVar_Float(ImGuiStyleVar_FrameRounding, px(6.f));
    for (int i = 0; i < list->count; ++i) {
      if (!list->roms[i].ours) continue;
      char label[320];
      snprintf(label, sizeof(label), ICON_FA_PLAY "   %s", list->roms[i].name);
      igPushID_Int(i);
      if (igButton(label, (ImVec2){-1.f, px(44.f)})) engine->request_level(list->roms[i].path);
      igPopID();
    }
    igPopStyleVar(2);
  } else {
    igTextColored(warning, ICON_FA_TRIANGLE_EXCLAMATION "  There is no Super Mario Bros. ROM in the ROM directory.");
    igPushStyleColor_Vec4(ImGuiCol_Text, *igGetStyleColorVec4(ImGuiCol_TextDisabled));
    igTextWrapped("Put the American and Japanese cartridge's (.nes) there, or open it from anywhere with Load Local on the left.");
    igPopStyleColor(1);
  }
  if (ours < list->count) {
    igSpacing();
    igTextColored(heading, "Other ROMs there");
    for (int i = 0; i < list->count; ++i)
      if (!list->roms[i].ours) igTextDisabled("%s: not that cartridge's", list->roms[i].name);
  }

  igSpacing();
  igSeparator();
  igSpacing();
  igTextColored(heading, "ROM directory");
  igSetNextItemWidth(-1.f);
  igInputText("##rom_directory", list->directory, sizeof(list->directory), ImGuiInputTextFlags_ReadOnly, NULL, NULL);
  if (igButton(ICON_FA_FOLDER_OPEN "  Open directory", (ImVec2){0.f, px(32.f)})) engine->open_path(list->directory);
}

void screen_destroy(void *context) { free(context); }

// --- the menu ---------------------------------------------------------------

static struct {
  const ft_engine_api *engine;
  uint32_t exporter;
  int32_t track;
} g_export;

static void export_chosen(void *user, const char *path) {
  (void)user;
  if (path) movie_export_track(g_export.engine, g_export.exporter, path, g_export.track);
}

void menu_draw(ft_game *game, const ft_ui_frame *frame) {
  if (!frame || (frame->slot != FT_UI_MAIN_MENU && frame->slot != FT_UI_SETTINGS)) return;
  attach(game->engine);
  if (frame->slot == FT_UI_SETTINGS) igTextDisabled("In the Render tab");
  if (frame->slot == FT_UI_SETTINGS) return;
  if (!igBeginMenu("Mario", true)) return;
  const ft_engine_api *engine = game->engine;
  const int32_t track = frame->state.selected_player >= 0 ? frame->state.selected_player : 0;
  bool pattern;
  const bool possible = movie_can_hold(engine, track, &pattern);
  for (uint32_t i = 0; i < kExporterCount; ++i) {
    char label[64], name[32];
    snprintf(label, sizeof(label), "Export %s...", kExporters[i].display_name);
    snprintf(name, sizeof(name), "run.%s", kExporters[i].file_extension);
    if (igMenuItem_Bool(label, NULL, false, possible) && engine->save_file_dialog &&
        engine->save_file_dialog(kExporters[i].filter_name, kExporters[i].file_extension, name, export_chosen, NULL)) {
      g_export.engine = engine, g_export.exporter = i, g_export.track = track;
    }
  }
  if (!possible) igTextDisabled("A movie starts at power-on, this run in a level.");
  igEndMenu();
}
