#ifndef JOJOBEANS_ENGINE_H
#define JOJOBEANS_ENGINE_H

#include <SDL.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    JB_RATE = 48000, JB_CHANNELS = 2, JB_PADS = 32, JB_PATTERNS = 8,
    JB_STEPS = 128, JB_SUBSTEPS = 8, JB_NOTES = 4096, JB_SONG = 32, JB_VOICES = 24,
    JB_C4 = 60, JB_STEP_FX = 256, JB_FX_POINTS = 16, JB_FX_NAME = 32, JB_FX_TIME = 10000,
    JB_GROUPS = 8, JB_LANES = 16, JB_GROUP_RES = 32, JB_FX_TRACKS = JB_PADS + JB_GROUPS
};

#define JB_PCM_FRAME_BYTES (JB_CHANNELS * sizeof(int16_t))
#define JB_RIFF_FRAMES ((UINT32_MAX - 36U) / JB_PCM_FRAME_BYTES)

typedef struct {
    int16_t *pcm;
    size_t mapped_bytes;
    SDL_atomic_t *pcm_refs;
    float *precise;
    size_t precise_bytes;
    uint32_t pcm_generation;
    uint32_t frames, first, last;
    float gain, pan, attack, release;
    int root, tune;
    bool reverse, loop, gated;
    char name[32];
} Pad;

typedef struct {
    /* A length of zero plays one complete pass of the trimmed sample. */
    uint8_t pad, key;
    uint16_t step, length;
    uint8_t velocity;
} Note;

typedef struct {
    uint16_t time;
    float value;
} FxPoint;

typedef struct {
    uint16_t step;
    uint8_t pad, span, count;
    bool smooth;
    char effect[JB_FX_NAME], parameter[JB_FX_NAME];
    FxPoint points[JB_FX_POINTS];
} StepFx;

enum { FX_OVERRIDE_LIMIT = 16, FX_OPTION_SIZE = 16 };
typedef union {
    float number;
    char option[FX_OPTION_SIZE];
} FxValue;

typedef struct {
    char parameter[JB_FX_NAME];
    FxValue value;
    bool enabled, choice;
} FxOverride;

typedef struct {
    char name[JB_FX_NAME];
    unsigned count;
    FxOverride values[FX_OVERRIDE_LIMIT];
} FxOverrides;

static inline bool jb_same_fx_cell(const StepFx *a, const StepFx *b)
{
    return a->pad == b->pad && a->step == b->step && a->span == b->span;
}

typedef struct {
    uint8_t group;
    StepFx curve;
} ModLane;

typedef struct {
    int steps, count, fx_count, lane_count;
    Note notes[JB_NOTES];
    StepFx effects[JB_STEP_FX];
    ModLane lanes[JB_LANES];
} Pattern;

typedef struct {
    Pad pads[JB_PADS];
    Pattern patterns[JB_PATTERNS];
    uint8_t song[JB_SONG], pad_group[JB_PADS];
    int song_length, bpm, swing;
    float master, filter, highpass, echo, crush, ring;
} Project;

typedef struct {
    int pad, key;
    double position, rate;
    float volume, left, right, level, release_level;
    uint64_t age;
    uint32_t released, gate;
    bool active, release, latched, preview, one_shot, sequenced;
} Voice;

typedef struct {
    unsigned track;
    uint64_t start, end, clock;
    float *pcm;
    const StepFx *settings;
    const Pattern *automation;
} FxRegion;

typedef struct {
    unsigned count, tracks;
    unsigned first[JB_FX_TRACKS], limit[JB_FX_TRACKS], used[JB_FX_TRACKS];
    uint8_t pad_group[JB_PADS];
    FxRegion *regions;
    float *pcm;
    size_t mapped_bytes;
} FxCache;

typedef struct {
    Project project;
    Voice voices[JB_VOICES];
    bool playing, song_mode, repeat, quiet;
    int pattern, step, scene;
    uint64_t time, step_end, frame;
    unsigned next_voice;
    float low[JB_CHANNELS], high[JB_CHANNELS], ring_phase;
    float delay[JB_RATE * JB_CHANNELS];
    uint32_t delay_pos;
    const FxCache *fx_cache;
    int64_t fx_origin;
    unsigned fx_cursor[JB_FX_TRACKS];
} Engine;

void jb_init(Engine *engine);
void jb_dispose(Project *project);
bool jb_place(Project *project, int index, Pad *sample);
void jb_clear(Pad *pad);
bool jb_pcm_adopt(Pad *pad, void *pcm, size_t mapped_bytes);
bool jb_project_snapshot(Project *copy, const Project *source);
bool jb_pcm_allocate(Pad *pad, uint32_t frames);
bool jb_precise_allocate(Pad *pad, uint32_t frames);
bool jb_pcm_map(Pad *pad, FILE *file, uint32_t frames);
uint32_t jb_trim_frames(const Pad *pad);
uint32_t jb_trim_source_frame(const Pad *pad, uint32_t offset);
bool jb_wave_read(const char *path, Pad *sample);
bool jb_wave_read_precise(const char *path, Pad *sample);
typedef void (*JbRender)(void *context, float *stereo, size_t frames);
bool jb_wave_render_float(const char *path, uint64_t duration, JbRender render, void *context);
bool jb_wave_render(const char *path, uint64_t duration, JbRender render, void *context);
bool jb_wave_write(const char *path, Engine *engine, int pattern, bool song, int pad, bool keep_tails);
bool jb_slice(Project *project, int source, int count, bool transients);
int jb_copy_trim(Project *project, int source);
bool jb_save(const char *path, const Project *project);
bool jb_load(const char *path, Project *project);
void jb_start(Engine *engine, int pattern, bool song, bool repeat);
void jb_stop(Engine *engine);
void jb_silence(Engine *engine);
void jb_trigger(Engine *engine, int pad, int key, int velocity, uint32_t gate);
void jb_trigger_full(Engine *engine, int pad, int key, int velocity);
void jb_release(Engine *engine, int pad, int key);
void jb_preview(Engine *engine, int pad);
void jb_stop_preview(Engine *engine);
void jb_latch(Engine *engine, int pad, int key, int velocity);
void jb_unlatch(Engine *engine);
void jb_render(Engine *engine, float *output, size_t frames);
int jb_current_pattern(const Engine *engine);
uint64_t jb_grid_tick(const Project *project, int substep, int steps);
uint64_t jb_full_note_frames(const Pad *pad, int key);
uint64_t jb_sequence_frames(const Project *project, int pattern, bool song, bool keep_tails);
int jb_find_note(const Pattern *pattern, int pad, int key, int step);
bool jb_add_note(Pattern *pattern, Note note);

int jb_step_fx_at(const Pattern *pattern, int pad, int step);
bool jb_set_step_fx(Pattern *pattern, int replace, const StepFx *effect);
void jb_remove_step_fx(Pattern *pattern, int index);
bool jb_set_mod_lane(Pattern *pattern, int replace, const ModLane *lane);
void jb_remove_mod_lane(Pattern *pattern, int index);
void jb_trim_mod_lanes(Pattern *pattern);
bool jb_has_step_fx(const Project *project, int pattern, bool song);
uint64_t jb_step_fx_signature(const Project *project, int pattern, bool song);
FxCache *jb_allocate_fx_cache(const Project *project, int pattern, bool song);
void jb_free_fx_cache(FxCache *cache);
void jb_render_fx_sources(Engine *engine, size_t frames, bool groups);
void jb_render_sidechain_keys(Engine *engine, float *keys[JB_PADS],
    const uint64_t ends[JB_PADS], uint64_t start, size_t frames);
void jb_attach_fx_cache(Engine *engine, const FxCache *cache);

#endif
