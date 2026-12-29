#ifndef JOJOBEANS_UI_H
#define JOJOBEANS_UI_H

#include "engine.h"
#include "figlib_fx.h"
#include "tape_send.h"
#include "hold_repeat.h"
#include <limits.h>

#define JB_APP_NAME "TempSamp"

enum { UI_WIDTH = 1000, UI_HEIGHT = 680, FACE_WIDTH = 456, UI_PATH = 4096, UI_FILES = 256, EXPORT_NAME_SIZE = 96 };

typedef enum { SAMPLE, PIANO, ARRANGE, MIX } Page;
typedef enum { PANEL_202, PANEL_303 } PanelStyle;
typedef enum { ROLL_FIELD_NONE, ROLL_FIELD_LEN, ROLL_FIELD_VEL, ROLL_FIELD_STEPS } RollField;
typedef enum {
    NO_FILE, IMPORT, IMPORT_KIT, OPEN_PROJECT, DEFAULT_IMPORT_DIR, DEFAULT_EXPORT_DIR, DEFAULT_EXPORT_NAME,
    SAVE_PROJECT, EXPORT_PAD, EXPORT_PATTERN, EXPORT_SONG
} FileTask;
typedef enum {
    NO_DRAG, TRIM, GAIN, PAN, ATTACK, RELEASE, ROOT, TUNE, FILTER, ECHO, CRUSH,
    FACE_VOLUME, FACE_CONTROL
} Drag;

typedef struct {
    char name[256];
    bool directory, selected;
} FileEntry;

typedef struct {
    char imports[UI_PATH], exports[UI_PATH], export_name[EXPORT_NAME_SIZE];
} FileDefaults;

typedef struct {
    pid_t pid;
    int pad;
    uint32_t generation;
    bool occupied;
    char directory[64];
} FigSoundJob;

typedef struct {
    FxJob *catalog_job, *play_job, *export_job;
    FxCatalog *catalog;
    FxCache *cache;
    uint64_t cached, rejected, desired, due;
    int pattern;
    bool song, waiting, send_to_tape;
} StepFxRuntime;

typedef struct {
    bool open, dragging, modulation;
    int slot, marker, offset, group;
    enum { FX_FOCUS_NONE, FX_FOCUS_SEARCH, FX_FOCUS_VALUE, FX_FOCUS_TIME } focus;
    char search[JB_FX_NAME], value[24], time_value[24];
    bool replace_value;
    StepFx draft;
} StepFxEditor;

typedef struct {
    Engine engine;
    TapePresence tape;
    bool shared_import;
    StepFxRuntime step_fx;
    StepFxEditor fx_editor;
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_AudioDeviceID audio, capture;
    bool running, dirty, sequence_record, chromatic, settings, panel, hold, transient_chop, full_notes;
    bool waveform_menu_open, mod_view, group_picker;
    int mod_offset, group_pick;
    bool export_keep_tails;
    int waveform_menu_x, waveform_menu_y;
    int playing_step, playing_scene, playing_pattern;
    bool is_playing;
    Page page;
    PanelStyle panel_style;
    bool face_patterns;
    int pad, pattern, octave, note_length, velocity, scene, slice_count;
    int roll_pattern, roll_pad, roll_key, roll_step, roll_page, grid;
    bool roll_group, roll_pressed, roll_box, roll_shift, roll_menu_open;
    SDL_Point roll_start, roll_end, roll_menu;
    int roll_paste_step, roll_fx_step, roll_clip_count;
    uint32_t roll_selection[128][JB_STEPS * JB_SUBSTEPS / 32];
    Note roll_clip[JB_NOTES];
    RollField roll_field;
    bool roll_replace, roll_input_changed;
    char roll_input[5];
    int fx, dial_fx, dial_y;
    float dial_value;
    uint64_t last_tap;
    uint64_t reset_deadline;
    uint32_t lit_pads;
    int key_pad[SDL_NUM_SCANCODES], key_note[SDL_NUM_SCANCODES];
    int held_pad, held_note;
    Drag drag;
    HoldRepeat repeat;
    int capture_pad, input_peak, take_peak, preview_pad;
    uint32_t preview_frame;
    char capture_name[256];
    Uint32 capture_frames;
    FILE *capture_file;
    bool capture_error;
    uint32_t resample_frames;
    int16_t resample_pcm[JB_RATE * JB_CHANNELS];
    bool resampling;
    char status[140];
    FileTask dialog, pending;
    int picker_pid;
    FILE *picker_reply;
    FileTask picker_task;
    bool picker_primary;
    FigSoundJob fig_sound;
    FileDefaults defaults;
    FileEntry files[UI_FILES];
    int file_count, file_offset, kit_part, file_anchor, file_selected;
    int batch_count;
    char batch_paths[JB_PADS][UI_PATH];
    char directory[UI_PATH], path[UI_PATH];
    size_t path_cursor, path_anchor;
    uint32_t dialog_version;
    int16_t peaks[720][2];
    int peaks_pad;
    bool trim_end;
    uint32_t peaks_last;
} App;

void ui_draw(App *app);
void ui_down(App *app, int x, int y, Uint8 button);
void ui_up(App *app);
void ui_mouse_up(App *app, int x, int y, Uint8 button);
void ui_move(App *app, int x, int y);
void ui_wheel(App *app, int direction);
void ui_key(App *app, const SDL_KeyboardEvent *key);
void ui_text(App *app, const char *text);
void ui_draw_text(App *app, int x, int y, const char *str, int scale, int rgb, int limit);
void face_draw(App *app);
void face_down(App *app, int x, int y, Uint8 button);
void face_dial(App *app, int y);
void face_key(App *app, const SDL_KeyboardEvent *key);
void app_show_panel(App *app, bool panel);
void app_choose_panel(App *app, PanelStyle style);
void app_new_project(App *app);
void app_record(App *app);
void app_cycle_input(App *app, int direction);
void app_resample(App *app);
void app_import_fig_sound(App *app, const char *patch);
void app_poll_fig_sound(App *app);
void app_cancel_fig_sound(App *app);
void app_close_fig_sound(App *app);
void app_open_dialog(App *app, FileTask task);
bool app_native_picker(App *app, bool primary);
void app_browse(App *app, const char *path);
void app_clear_file_selection(App *app);
void app_set_path(App *app, const char *path);
void app_accept_dialog(App *app);
void app_load_file_defaults(App *app);
bool app_save_file_defaults(const FileDefaults *defaults);
void app_numbered_export(App *app);
void app_trigger(App *app, int pad, int key);
void app_audition(App *app);
void app_stop(App *app);
void app_play(App *app, int pattern, bool song);
void app_sync_step_fx(App *app);
void app_free_step_fx(App *app);
void app_load_fx_catalog(App *app);
void app_send_to_tape(App *app, bool song, int pad);
void sampler_mobile_command(void *context, char *command, FILE *reply);
void app_export_fx(App *app, const char *path, int pattern, bool song, bool tails);
void app_lock(App *app);
void app_unlock(App *app);
void app_status(App *app, const char *message);

#endif
