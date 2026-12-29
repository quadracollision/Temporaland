#ifndef TEMPORAMAN_ACID_APP_H
#define TEMPORAMAN_ACID_APP_H
#include "acid.h"
#include "figlib_fx.h"
#include "tape_send.h"
#include <sys/types.h>

enum { ACID_WIDTH = 400, ACID_HEIGHT = 300, WAVE_W = 380 };
enum { ACID_MONITOR_FRAMES = 1024, ACID_MONITOR_BANDS = 32,
    ACID_MONITOR_COLUMNS = WAVE_W / 2, ACID_MONITOR_INTERVAL = JB_RATE / 30 };
typedef enum { ACID_SAMPLE_IMPORT, ACID_WAV_EXPORT, ACID_PROJECT_OPEN, ACID_PROJECT_SAVE, ACID_SAMPLE_CROP, ACID_TAPE_SEND, ACID_SHARE_SAMPLE, ACID_SHARE_PAGE } AcidFileTask;
typedef enum { ACID_WAVE_SAMPLE, ACID_WAVE_LINE, ACID_WAVE_SPECTRUM } AcidWaveView;
typedef enum { ACID_FX_MASTER, ACID_FX_STEP, ACID_FX_SEQUENCE } AcidFxScope;
typedef struct AcidSession AcidSession;

typedef struct {
    AcidPair synth;
    AcidSession *session;
    TapePresence tape;
    int channel, channel_step[2], media_channel, picker_channel, record_channel;
    int media_page, media_tape_track;
    int note_click_step; /* One-based step number armed by a note-cell click. */
    SDL_Keycode last_note_key;
    bool page_edit, page_view;
    int page_draft, page_drag, page_hover;
    unsigned theme, sound_theme, sequence_theme;
    uint64_t clear_deadline;
    SDL_Renderer *renderer;
    SDL_Surface *logo_art, *wordmark_art;
    SDL_Texture *logo_texture, *wordmark_texture;
    SDL_AudioDeviceID output, input;
    FILE *take;
    uint32_t taken;
    int peak, selected, drag, source, drag_marker;
    pid_t picker_pid;
    int picker_fd;
    AcidFileTask picker_task, media_task;
    SDL_Thread *media_thread;
    SDL_atomic_t media_done;
    AcidProject media_project;
    Pad media_sample;
    char media_path[4096], project_path[4096];
    bool capture_error, running, shared_import;
    char source_name[256], status[100];
    int16_t peaks[WAVE_W][2];
    uint32_t wave_start, wave_span;
    AcidWaveView wave_view;
    bool wave_menu, input_menu, slice_menu, monitor_active, wave_press_moved;
    bool transpose_menu, transpose_current;
    int transpose_amount;
    int wave_menu_x, wave_menu_y, wave_menu_point;
    int wave_press_x, wave_press_y, slice_menu_x, slice_menu_y;
    unsigned slice_preview;
    float monitor_audio[ACID_MONITOR_FRAMES], monitor_window[ACID_MONITOR_FRAMES];
    uint64_t monitor_written, monitor_drawn;
    uint8_t spectrum[ACID_MONITOR_BANDS][ACID_MONITOR_COLUMNS];
    SDL_Texture *spectrum_texture;
    bool fx_open, fx_picker;
    AcidFxScope fx_scope;
    int fx_slot, fx_offset;
    int fx_expanded, fx_control_page, fx_dropdown, fx_drag_index, fx_drag_y;
    float fx_drag_value;
    char fx_search[JB_FX_NAME];
    int wave_slot, wave_offset;
    char wave_search[32];
    FxCatalog *fx_catalog;
    FxJob *fx_catalog_job;
    SDL_Thread *fx_thread;
    SDL_atomic_t fx_done;
    AcidProject fx_target, fx_snapshot;
    int fx_target_page, fx_snapshot_page, fx_pcm_page;
    uint64_t fx_due, fx_next_dot;
    unsigned fx_dots;
    bool fx_pending;
    float *fx_result, *fx_pcm;
    uint32_t fx_frames;
    char fx_error[140], media_error[140];
} AcidApp;

static inline Acid *acid_current(AcidApp *a)
{
    return &a->synth.channels[a->channel];
}

void acid_status(AcidApp *a, const char *message);
void acid_lock(AcidApp *a);
void acid_unlock(AcidApp *a);
void acid_import(AcidApp *a, const char *path);
bool acid_import_empty(AcidApp *a, const char *path);
void acid_open(AcidApp *a);
void acid_export(AcidApp *a);
void acid_send_to_tape(AcidApp *a, bool whole);
void acid_open_project(AcidApp *a);
void acid_save_project(AcidApp *a);
bool acid_media_poll(AcidApp *a);
void acid_media_close(AcidApp *a);
void acid_session_restore(AcidApp *a);
void acid_session_poll(AcidApp *a);
void acid_session_close(AcidApp *a);
void acid_source_next(AcidApp *a);
void acid_record(AcidApp *a);
void acid_drain(AcidApp *a);
void acid_capture_finish(AcidApp *a);
uint32_t acid_wave_frame(const AcidApp *a, int pixel);
int64_t acid_wave_pixel(const AcidApp *a, double frame);
void acid_wave_zoom(AcidApp *a, int pixel, int amount);
void acid_refresh_wave(AcidApp *a);
void acid_crop_sample(AcidApp *a);
void acid_monitor_spectrum(const float samples[ACID_MONITOR_FRAMES], uint8_t bands[ACID_MONITOR_BANDS]);
void acid_select_channel(AcidApp *a, int channel);
void acid_mobile_play(AcidApp *a, bool page);
void acid_mobile_command(void *context, char *command, FILE *reply);
void acid_mobile_file(AcidApp *a, const char *path, AcidFileTask task);
void acid_send_to_track(AcidApp *a, int track);
bool acid_fx_poll(AcidApp *a);
void acid_fx_close(AcidApp *a);
void acid_output(void *context, Uint8 *pcm, int bytes);
bool acid_export_page(const char *path, const AcidProject *project, int page_loop,
    char *error, size_t error_size);
bool acid_export_page_precise(const char *path, const AcidProject *project, int page_loop,
    char *error, size_t error_size);
bool acid_export_clean_source(const char *path, const Pad *sample);
bool acid_export_loop(const char *path, const AcidProject *project, char *error, size_t error_size);
#endif
