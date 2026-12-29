#include "acid_app.h"

#include <stdlib.h>
#include <string.h>

enum { FX_DOT_INTERVAL_MS = 300 };

static void start_project(AcidPair *pair, const AcidProject *project, int page_loop)
{
    for (int channel = 0; channel < 2; channel++)
        pair->channels[channel].patch = project->channels[channel];
    acid_pair_start_page(pair, page_loop - 1);
}

static bool has_step_fx(const AcidPatch *left, const AcidPatch *right, int page_loop)
{
    const AcidPatch *patches[] = {left, right};
    int first = page_loop ? (page_loop - 1) * ACID_PAGE_STEPS : 0;
    int end = page_loop ? first + acid_page_length(left, page_loop - 1) : ACID_STEPS;
    for (int channel = 0; channel < 2; channel++)
        for (int step = first; step < end; step++) {
            const AcidStep *note = &patches[channel]->steps[step];
            if (note->enabled && note->fx.effect_count)
                return true;
        }
    return false;
}

static void capture_key(float *key, const float *pcm, size_t frames, float volume)
{
    for (size_t i = 0; i < frames; i++)
        key[i] = volume * SDL_max(SDL_fabsf(pcm[i * 2]), SDL_fabsf(pcm[i * 2 + 1]));
}

static bool process_rack(const AcidFxRack *rack, float *pcm, const float *key, int channel,
    uint32_t frames, char *error, size_t error_size)
{
    for (unsigned i = 0; i < rack->effect_count; i++) {
        const FxOverrides *effect = &rack->effects[i];
        const float *trigger = key;
        if (fx_is_sidechain(effect->name))
            for (unsigned p = 0; p < effect->count; p++) {
                const FxOverride *setting = &effect->values[p];
                if (setting->enabled && !setting->choice && !strcmp(setting->parameter, "source") &&
                    (int)setting->value.number == channel + 1)
                    trigger = NULL;
            }
        if (!fx_process_overrides(effect, pcm, trigger, frames, error, error_size))
            return false;
    }
    return true;
}

static bool process_step(const AcidStep *note, float *pcm, const float *key, int channel,
    uint32_t frames, char *error, size_t error_size)
{
    if (!note->enabled || !note->fx.effect_count)
        return true;
    // Fade the wet signal at the step boundaries to avoid discontinuities.
    enum { FADE_FRAMES = 32 };
    float head[FADE_FRAMES * JB_CHANNELS], tail[FADE_FRAMES * JB_CHANNELS];
    unsigned fade = SDL_min(FADE_FRAMES, frames / 2);
    float *end = pcm + (size_t)(frames - fade) * JB_CHANNELS;
    size_t bytes = fade * JB_CHANNELS * sizeof *pcm;
    memcpy(head, pcm, bytes);
    memcpy(tail, end, bytes);
    if (!process_rack(&note->fx, pcm, key, channel, frames, error, error_size))
        return false;
    for (unsigned frame = 0; frame < fade; frame++) {
        float in = (float)frame / fade;
        float out = (float)(fade - 1 - frame) / fade;
        for (int channel = 0; channel < JB_CHANNELS; channel++) {
            unsigned i = frame * JB_CHANNELS + channel;
            pcm[i] = head[i] + (pcm[i] - head[i]) * in;
            end[i] = tail[i] + (end[i] - tail[i]) * out;
        }
    }
    return true;
}

static bool render_step_mix(AcidPair *pair, float *pcm, float *right, uint32_t frames, int page_loop,
                            char *error, size_t error_size)
{
    const AcidPatch *patch = &pair->channels[0].patch;
    const AcidPatch *patch_b = &pair->channels[1].patch;
    size_t step_frames = acid_step_frame(patch, 1) + 1;
    float *scratch = malloc(step_frames * (JB_CHANNELS + 2) * sizeof *scratch);
    if (!scratch) {
        SDL_strlcpy(error, "COULD NOT ALLOCATE STEP FX AUDIO", error_size);
        return false;
    }
    unsigned elapsed = 0;
    int step = page_loop ? (page_loop - 1) * ACID_PAGE_STEPS : 0;
    bool ok = true;
    for (uint32_t start = 0; start < frames;) {
        elapsed++;
        uint32_t end = SDL_min(frames, acid_step_frame(patch, elapsed));
        uint32_t count = end - start;
        float *out = pcm + (size_t)start * JB_CHANNELS;
        float *other = right ? right + (size_t)start * JB_CHANNELS : scratch;
        float *key_a = scratch + step_frames * JB_CHANNELS;
        float *key_b = key_a + step_frames;
        acid_render(&pair->channels[0], out, count);
        acid_render(&pair->channels[1], other, count);
        capture_key(key_a, out, count, patch->volume);
        capture_key(key_b, other, count, patch_b->volume);
        if (!process_step(&patch->steps[step], out, key_b, 0, count, error, error_size) ||
            !process_step(&patch_b->steps[step], other, key_a, 1, count, error, error_size)) {
            ok = false;
            break;
        }
        if (!right)
            acid_mix_channels(pair, out, other, count);
        start = end;
        step = acid_next_step(patch, step);
    }
    free(scratch);
    return ok;
}

static bool render_master_sidechain(AcidPair *pair, float *left, float *right, uint32_t frames,
    char *error, size_t error_size)
{
    const AcidPatch *patch = &pair->channels[0].patch;
    float *key = malloc((size_t)frames * sizeof *key);
    if (!key) {
        SDL_strlcpy(error, "COULD NOT ALLOCATE SIDECHAIN AUDIO", error_size);
        return false;
    }
    bool ok = true;
    for (unsigned i = 0; i < patch->fx_count && ok; i++) {
        const StepFx *fx = &patch->effects[i];
        if (!fx_is_sidechain(fx->effect))
            continue;
        bool source_b = !strcmp(fx->parameter, "source") && fx->points[0].value >= 1.5f;
        capture_key(key, source_b ? right : left, frames, pair->channels[source_b].patch.volume);
        FxOverrides settings = {.name = "keyed_sidechain"};
        if (fx->parameter[0] && strcmp(fx->parameter, "source")) {
            settings.count = 1;
            settings.values[0].enabled = true;
            settings.values[0].value.number = fx->points[0].value;
            SDL_strlcpy(settings.values[0].parameter, fx->parameter, sizeof settings.values[0].parameter);
        }
        ok = fx_process_overrides(&settings, source_b ? left : right, key, frames, error, error_size);
    }
    free(key);
    return ok;
}

static bool render_sequence_racks(const AcidPair *pair, float *pcm[2], uint32_t frames,
    char *error, size_t error_size)
{
    float *keys[2] = {0};
    bool ok = true;
    for (int channel = 0; channel < 2; channel++) {
        const AcidFxRack *rack = &pair->channels[channel].patch.sequence_fx;
        bool needs_key = false;
        for (unsigned i = 0; i < rack->effect_count; i++)
            needs_key |= fx_is_sidechain(rack->effects[i].name);
        if (!needs_key)
            continue;
        keys[channel] = malloc((size_t)frames * sizeof *keys[channel]);
        if (!keys[channel]) {
            SDL_strlcpy(error, "COULD NOT ALLOCATE SEQUENCE SIDECHAIN AUDIO", error_size);
            ok = false;
            break;
        }
        capture_key(keys[channel], pcm[1 - channel], frames, pair->channels[1 - channel].patch.volume);
    }
    for (int channel = 0; channel < 2 && ok; channel++)
        ok = process_rack(&pair->channels[channel].patch.sequence_fx, pcm[channel],
            keys[channel], channel, frames, error, error_size);
    free(keys[0]);
    free(keys[1]);
    return ok;
}

static bool has_project_fx(const AcidPatch *left, const AcidPatch *right, int page_loop)
{
    return left->fx_count || left->sequence_fx.effect_count || right->sequence_fx.effect_count ||
        has_step_fx(left, right, page_loop);
}

static float *acid_render_effects(const AcidProject *project, int page_loop, char *error, size_t error_size)
{
    const AcidPatch *patch = &project->channels[0];
    uint32_t frames = acid_playback_frames(patch, page_loop);
    float *pcm = malloc((size_t)frames * JB_CHANNELS * sizeof *pcm);
    if (!pcm) {
        SDL_strlcpy(error, "COULD NOT ALLOCATE THE FX LOOP", error_size);
        return NULL;
    }
    AcidPair copy = {0};
    start_project(&copy, project, page_loop);
    bool keyed = false;
    for (unsigned i = 0; i < patch->fx_count; i++)
        keyed |= fx_is_sidechain(patch->effects[i].effect);
    bool sequence = patch->sequence_fx.effect_count || project->channels[1].sequence_fx.effect_count;
    if (keyed || sequence) {
        float *right = malloc((size_t)frames * JB_CHANNELS * sizeof *right);
        float *channels[] = {pcm, right};
        bool ok = right && render_step_mix(&copy, pcm, right, frames, page_loop, error, error_size) &&
            (!sequence || render_sequence_racks(&copy, channels, frames, error, error_size)) &&
            (!keyed || render_master_sidechain(&copy, pcm, right, frames, error, error_size));
        if (!right)
            SDL_strlcpy(error, "COULD NOT ALLOCATE CHANNEL FX AUDIO", error_size);
        if (ok)
            acid_mix_channels(&copy, pcm, right, frames);
        free(right);
        if (!ok) {
            free(pcm);
            return NULL;
        }
    } else if (has_step_fx(patch, &project->channels[1], page_loop)) {
        if (!render_step_mix(&copy, pcm, NULL, frames, page_loop, error, error_size)) {
            free(pcm);
            return NULL;
        }
    } else {
        for (uint32_t start = 0; start < frames;) {
            uint32_t count = SDL_min(frames - start, 512);
            acid_pair_render(&copy, pcm + (size_t)start * JB_CHANNELS, count);
            start += count;
        }
    }
    if (patch->fx_count && !fx_process_chain(patch->effects, patch->fx_count, pcm, frames, error, error_size)) {
        free(pcm);
        return NULL;
    }
    return pcm;
}

static void copy_audio(void *context, float *output, size_t frames)
{
    const float **input = context;
    size_t samples = frames * JB_CHANNELS;
    memcpy(output, *input, samples * sizeof *output);
    *input += samples;
}

static bool export_page(const char *path, const AcidProject *project, int page_loop,
    char *error, size_t error_size, bool precise)
{
    const AcidPatch *patch = &project->channels[0];
    uint32_t frames = acid_playback_frames(patch, page_loop);
    if (!frames)
        return false;
    if (!has_project_fx(patch, &project->channels[1], page_loop)) {
        AcidPair copy = {0};
        start_project(&copy, project, page_loop);
        return precise ? jb_wave_render_float(path,frames,acid_pair_render,&copy) : jb_wave_render(path,frames,acid_pair_render,&copy);
    }
    float *pcm = acid_render_effects(project, page_loop, error, error_size);
    if (!pcm)
        return false;
    const float *position = pcm;
    bool ok = precise ? jb_wave_render_float(path,frames,copy_audio,&position) : jb_wave_render(path,frames,copy_audio,&position);
    free(pcm);
    return ok;
}

bool acid_export_page(const char *path, const AcidProject *project, int page_loop,
    char *error, size_t error_size)
{
    return export_page(path,project,page_loop,error,error_size,false);
}

bool acid_export_page_precise(const char *path, const AcidProject *project, int page_loop,
    char *error, size_t error_size)
{
    return export_page(path,project,page_loop,error,error_size,true);
}

bool acid_export_loop(const char *path, const AcidProject *project, char *error, size_t error_size)
{
    return acid_export_page(path, project, 0, error, error_size);
}

static int prepare_loop(void *context)
{
    AcidApp *a = context;
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
    a->fx_result = acid_render_effects(&a->fx_snapshot, a->fx_snapshot_page, a->fx_error, sizeof a->fx_error);
    SDL_AtomicSet(&a->fx_done, 1);
    return 0;
}

void acid_output(void *context, Uint8 *pcm, int bytes)
{
    AcidApp *a = context;
    size_t frames = (size_t)bytes / (sizeof(float) * JB_CHANNELS);
    uint64_t start = a->synth.channels[0].frame;
    bool wet = a->synth.channels[0].playing && a->fx_pcm &&
        a->fx_pcm_page == a->synth.channels[0].page_loop;
    bool active = a->synth.channels[0].playing || a->synth.channels[0].audition || a->synth.channels[1].audition;
    acid_pair_render(&a->synth, (float *)pcm, frames);
    if (wet) {
        const float *position = a->fx_pcm + (start % a->fx_frames) * JB_CHANNELS;
        size_t first = SDL_min(frames, a->fx_frames - start % a->fx_frames);
        copy_audio(&position, (float *)pcm, first);
        if (first < frames) {
            position = a->fx_pcm;
            copy_audio(&position, (float *)pcm + first * JB_CHANNELS, frames - first);
        }
    }
    if (a->wave_view != ACID_WAVE_SAMPLE) {
        if (active) {
            const float *stereo = (const float *)pcm;
            for (size_t i = 0; i < frames; i++) {
                size_t index = (a->monitor_written + i) % ACID_MONITOR_FRAMES;
                a->monitor_audio[index] = .5f * (stereo[i * JB_CHANNELS] + stereo[i * JB_CHANNELS + 1]);
            }
            a->monitor_written += frames;
        } else if (a->monitor_active) {
            SDL_zeroa(a->monitor_audio);
            a->monitor_written += ACID_MONITOR_INTERVAL;
        }
        a->monitor_active = active;
    }
}

bool acid_fx_poll(AcidApp *a)
{
    bool redraw = false;
    if (fx_job_ready(a->fx_catalog_job)) {
        const char *error = fx_job_error(a->fx_catalog_job);
        if (*error)
            acid_status(a, error);
        else
            a->fx_catalog = fx_job_take_catalog(a->fx_catalog_job);
        fx_job_free(a->fx_catalog_job);
        a->fx_catalog_job = NULL;
        redraw = true;
    }

    uint64_t now = SDL_GetTicks64();
    acid_lock(a);
    const AcidPatch *left = &a->synth.channels[0].patch, *right = &a->synth.channels[1].patch;
    int page_loop = a->synth.channels[0].page_loop;
    bool enabled = has_project_fx(left, right, page_loop);
    if (!enabled && !a->fx_thread && !a->fx_pcm) {
        a->fx_pending = false;
        a->fx_target_page = -1;
        acid_unlock(a);
        return redraw;
    }
    bool needed = a->synth.channels[0].playing && enabled;
    float *discard = NULL;
    if (a->fx_target_page != page_loop || memcmp(&a->fx_target.channels[0], left, sizeof *left) ||
        memcmp(&a->fx_target.channels[1], right, sizeof *right)) {
        acid_pair_snapshot(&a->synth, &a->fx_target);
        a->fx_target_page = page_loop;
        a->fx_pending = enabled;
        a->fx_due = now + 150;
        discard = a->fx_pcm;
        a->fx_pcm = NULL;
    }
    acid_unlock(a);
    free(discard);

    if (a->fx_thread && SDL_AtomicGet(&a->fx_done)) {
        SDL_WaitThread(a->fx_thread, NULL);
        a->fx_thread = NULL;
        a->fx_dots = 0;
        if (a->fx_target_page == a->fx_snapshot_page &&
            !memcmp(&a->fx_target, &a->fx_snapshot, sizeof a->fx_target)) {
            if (a->fx_result) {
                acid_lock(a);
                a->fx_pcm = a->fx_result;
                a->fx_frames = acid_playback_frames(&a->fx_snapshot.channels[0], a->fx_snapshot_page);
                a->fx_pcm_page = a->fx_snapshot_page;
                acid_unlock(a);
                a->fx_result = NULL;
                acid_status(a, "FX RENDERED");
            } else {
                acid_status(a, a->fx_error);
            }
            a->fx_pending = false;
        }
        free(a->fx_result);
        a->fx_result = NULL;
        acid_project_clear(&a->fx_snapshot);
        redraw = true;
    } else if (a->fx_thread && now >= a->fx_next_dot) {
        a->fx_dots = a->fx_dots % 3 + 1;
        a->fx_next_dot = now + FX_DOT_INTERVAL_MS;
        redraw = true;
    }

    if (needed && a->fx_pending && !a->fx_thread && now >= a->fx_due) {
        a->fx_snapshot = a->fx_target;
        a->fx_snapshot_page = a->fx_target_page;
        for (int channel = 0; channel < 2; channel++) {
            SDL_atomic_t *refs = a->fx_snapshot.channels[channel].sample.pcm_refs;
            if (refs)
                SDL_AtomicIncRef(refs);
        }
        a->fx_error[0] = '\0';
        SDL_AtomicSet(&a->fx_done, 0);
        a->fx_thread = SDL_CreateThread(prepare_loop, "acid-figlib", a);
        if (!a->fx_thread) {
            acid_project_clear(&a->fx_snapshot);
            a->fx_pending = false;
            acid_status(a, "COULD NOT START FIGLIB FX");
        } else {
            a->fx_dots = 1;
            a->fx_next_dot = now + FX_DOT_INTERVAL_MS;
        }
        redraw = true;
    }
    return redraw;
}

void acid_fx_close(AcidApp *a)
{
    fx_job_free(a->fx_catalog_job);
    if (a->fx_thread)
        SDL_WaitThread(a->fx_thread, NULL);
    acid_project_clear(&a->fx_snapshot);
    free(a->fx_catalog);
    free(a->fx_result);
    free(a->fx_pcm);
}
