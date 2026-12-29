#ifndef TEMPORAMAN_ACID_H
#define TEMPORAMAN_ACID_H

#include "engine.h"

enum { ACID_PAGE_STEPS = 16, ACID_STEPS = 128, ACID_ROOT = 36, ACID_AUTOMATION_SUBSTEPS = 8 };
enum { ACID_PAGES = ACID_STEPS / ACID_PAGE_STEPS };
enum { ACID_FX_SLOTS = 4, ACID_STEP_FX_SLOTS = 4, ACID_SLICE_MARKERS = 15 };
typedef enum {
    ACID_OFF, ACID_SAW, ACID_SQUARE, ACID_TRIANGLE, ACID_SINE, ACID_SAMPLE,
#define ACID_WAVE(name, label, loop) ACID_##name,
#include "acid_waves.def"
#undef ACID_WAVE
    ACID_WAVES
} AcidWave;
typedef enum { ACID_CUTOFF, ACID_RESONANCE, ACID_ENV, ACID_DECAY, ACID_GLIDE, ACID_ACCENT, ACID_CONTROLS } AcidControl;
typedef enum { ACID_END_STOP, ACID_END_LOOP, ACID_END_CONTINUE } AcidSampleEnd;

typedef struct {
    uint8_t effect_count;
    FxOverrides effects[ACID_STEP_FX_SLOTS];
} AcidFxRack;

typedef struct {
    int key;
    bool enabled, slide, accent;
    uint8_t slice;
    bool full_slice;
    uint8_t end_override; /* Zero inherits the channel value from older projects. */
    AcidFxRack fx;
} AcidStep;

typedef struct {
    AcidStep steps[ACID_STEPS];
    AcidWave oscillators[2];
    Pad sample;
    int bpm, step_count;
    uint8_t page_lengths[ACID_PAGES];
    float mix, volume, controls[ACID_CONTROLS];
    // Zero leaves a subdivision empty. The other values encode 0 to 1.
    uint16_t automation[ACID_CONTROLS][ACID_STEPS * ACID_AUTOMATION_SUBSTEPS];
    unsigned automated;
    AcidSampleEnd sample_end;
    bool clean_sample; /* Optional stereo/uncoloured source path; FigLib racks still run. */
    unsigned fx_count;
    StepFx effects[ACID_FX_SLOTS];
    AcidFxRack sequence_fx;
    unsigned marker_count;
    uint32_t markers[ACID_SLICE_MARKERS];
} AcidPatch;

typedef struct {
    uint32_t first, last, age;
    double position;
    float rate, gain;
    bool loop;
} AcidSliceVoice;

typedef struct {
    AcidPatch patch;
    bool playing, active, audition, automation_record, sample_link;
    int step, last_note, automation_tick, touched_control;
    int page_loop; /* 0 plays the whole pattern, otherwise the page number. */
    unsigned control_phase;
    unsigned audition_slice;
    uint8_t audition_end_override;
    uint64_t frame, step_start, boundary, gate;
    float live[ACID_CONTROLS], automation_target[ACID_CONTROLS];
    float pitch, target, slide_from, slide_progress, amp, env, accent_env;
    float phase[2], filter[2];
    double sample_pos, audition_pos, bank_pos[2];
    AcidSliceVoice slice_voices[JB_VOICES];
    unsigned slice_voice_count;
    float slice_filter[2];
} Acid;

typedef struct {
    AcidPatch channels[2];
} AcidProject;

typedef struct {
    Acid channels[2];
} AcidPair;

void acid_init(Acid *acid);
void acid_start(Acid *acid);
void acid_stop(Acid *acid);
void acid_render(void *context, float *stereo, size_t frames);
void acid_read_clean(const Pad *sample, bool loop, double *position, float pitch, bool sustain, float stereo[2]);
void acid_clean_voices(Acid *acid, float stereo[2]);
float acid_sample_weight(const AcidPatch *patch);
uint32_t acid_frames(const AcidPatch *patch);
uint32_t acid_playback_frames(const AcidPatch *patch, int page_loop);
uint32_t acid_step_frame(const AcidPatch *patch, unsigned elapsed_steps);
int acid_page_length(const AcidPatch *patch, int page);
int acid_page_offset(const AcidPatch *patch, int page);
int acid_clamp_step(const AcidPatch *patch, int step);
int acid_next_step(const AcidPatch *patch, int step);
/* Returns notes shifted, or -1 if any note would leave the existing pitch range. */
int acid_transpose_notes(AcidPatch *patch, int semitones);
bool acid_set_page_length(AcidPair *pair, int page, int length);
bool acid_copy_page(AcidPair *pair, int page);
bool acid_delete_page(AcidPair *pair, int page);
int acid_page_after_move(int page, int from, int to);
bool acid_reorder_page(AcidPair *pair, int from, int to);
Pad acid_slice_sample(const AcidPatch *patch, unsigned slice);
AcidSampleEnd acid_sample_end(const AcidPatch *patch, unsigned override);
Pad acid_playback_sample(const AcidPatch *patch, unsigned slice, AcidSampleEnd end);
bool acid_step_can_play_full(const AcidPatch *patch, const AcidStep *step);
unsigned acid_slice_at(const AcidPatch *patch, uint32_t frame);
bool acid_add_marker(AcidPatch *patch, uint32_t frame);
void acid_remove_marker(AcidPatch *patch, unsigned index);
int acid_slide_destination(const AcidPatch *patch, int source);
void acid_set_control(Acid *acid, AcidControl control, float value);
void acid_end_touch(Acid *acid);
void acid_clear_automation(Acid *acid);
bool acid_project_save(const char *path, const AcidPatch *patch);
bool acid_project_load(const char *path, AcidPatch *patch);
bool acid_pair_save(const char *path, const AcidProject *project);
bool acid_pair_load(const char *path, AcidProject *project);
void acid_pair_init(AcidPair *pair);
void acid_pair_clear(AcidPair *pair);
bool acid_bank_load(const char *path);
void acid_bank_close(void);
bool acid_wave_available(AcidWave wave);
const char *acid_wave_name(AcidWave wave);
float acid_bank_sample(AcidWave wave, double *position, float rate);
void acid_pair_start(AcidPair *pair);
void acid_pair_start_page(AcidPair *pair, int page);
void acid_pair_stop(AcidPair *pair);
void acid_mix_channels(const AcidPair *pair, float *left, const float *right, size_t frames);
void acid_pair_render(void *context, float *stereo, size_t frames);
void acid_pair_snapshot(const AcidPair *pair, AcidProject *project);
void acid_project_clear(AcidProject *project);

#endif
