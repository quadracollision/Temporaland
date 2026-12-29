#define _POSIX_C_SOURCE 200809L
#include "acid.h"
#include "binary_io.h"
#include <float.h>
#include <limits.h>

static void put_acid_control(Output *out, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    put_int(out, bits, 4);
}

static float get_acid_control(Input *in)
{
    uint32_t bits = get_int(in, 4);
    float value;
    memcpy(&value, &bits, sizeof value);
    if (!(value >= 0 && value <= 1))
        in->ok = false;
    return value;
}

static void put_acid_step_effect(Output *out, const FxOverrides *effect)
{
    if (effect->count > FX_OVERRIDE_LIMIT) {
        out->ok = false;
        return;
    }
    put_data(out, effect->name, sizeof effect->name);
    put_int(out, effect->count, 1);
    for (unsigned i = 0; i < effect->count; i++) {
        const FxOverride *value = &effect->values[i];
        put_data(out, value->parameter, sizeof value->parameter);
        put_int(out, value->enabled | (value->choice << 1), 1);
        if (value->choice) {
            put_data(out, value->value.option, sizeof value->value.option);
        } else {
            uint32_t bits;
            memcpy(&bits, &value->value.number, sizeof bits);
            put_int(out, bits, 4);
        }
    }
}

static void put_acid_patch(Output *out, const AcidPatch *patch)
{
    if (patch->step_count < 1 || patch->step_count > ACID_STEPS ||
        patch->fx_count > ACID_FX_SLOTS || patch->marker_count > ACID_SLICE_MARKERS ||
        patch->sequence_fx.effect_count > ACID_STEP_FX_SLOTS ||
        patch->sample_end > ACID_END_CONTINUE || !(patch->volume >= 0.f && patch->volume <= 1.f)) {
        out->ok = false;
        return;
    }
    bool full_slices = false, full_samples = false, end_modes = false, chained_fx = false;
    unsigned step_fx_count = 0;
    for (int i = 0; i < ACID_STEPS; i++) {
        if (patch->steps[i].end_override > ACID_END_CONTINUE + 1 ||
            patch->steps[i].fx.effect_count > ACID_STEP_FX_SLOTS) {
            out->ok = false;
            return;
        }
        full_slices |= patch->steps[i].full_slice && patch->steps[i].slice;
        full_samples |= patch->steps[i].full_slice && !patch->steps[i].slice;
        end_modes |= patch->steps[i].end_override != 0;
        step_fx_count += patch->steps[i].fx.effect_count != 0;
        chained_fx |= patch->steps[i].fx.effect_count > 1;
    }
    bool precise_format = patch->clean_sample || patch->sample.precise != NULL;
    full_samples |= precise_format;
    bool sequence_fx = full_samples || patch->sequence_fx.effect_count != 0;
    bool volume = sequence_fx || patch->volume != 1.f;
    bool custom_pages = patch->page_lengths[0] || end_modes || step_fx_count || volume;
    put_data(out, precise_format ? "TACE" : full_samples ? "TACD" : sequence_fx ? "TACC" : volume ? "TACB" : chained_fx ? "TACA" : step_fx_count ? "TAC9" : end_modes ? "TAC7" : custom_pages ? "TAC6" : full_slices ? "TAC4" : patch->marker_count ? "TAC3" :
        patch->fx_count ? "TAC2" : "TAC1", 4);
    put_int(out, patch->bpm, 2);
    put_int(out, patch->step_count, 1);
    if (custom_pages)
        for (int page = 0; page < ACID_PAGES; page++)
            put_int(out, patch->page_lengths[0] ? patch->page_lengths[page] :
                SDL_clamp(patch->step_count - page * ACID_PAGE_STEPS, 0, ACID_PAGE_STEPS), 1);
    put_int(out, patch->oscillators[0], 1);
    put_int(out, patch->oscillators[1], 1);
    put_int(out, patch->sample_end, 1);
    put_acid_control(out, patch->mix);
    if (volume)
        put_acid_control(out, patch->volume);
    for (int i = 0; i < ACID_STEPS; i++) {
        const AcidStep *step = &patch->steps[i];
        put_int(out, step->key, 1);
        put_int(out, step->enabled | (step->slide << 1) | (step->accent << 2) |
            (step->full_slice << 3) | (step->end_override << 4), 1);
    }
    for (int control = 0; control < ACID_CONTROLS; control++) {
        put_acid_control(out, patch->controls[control]);
        for (int tick = 0; tick < ACID_STEPS * ACID_AUTOMATION_SUBSTEPS; tick++)
            put_int(out, patch->automation[control][tick], 2);
    }

    if (custom_pages || patch->fx_count || patch->marker_count) {
        put_int(out, patch->fx_count, 1);
        for (unsigned i = 0; i < patch->fx_count; i++)
            put_fx_curve(out, &patch->effects[i]);
    }
    if (custom_pages || patch->marker_count) {
        put_int(out, patch->marker_count, 1);
        for (unsigned i = 0; i < patch->marker_count; i++)
            put_int(out, patch->markers[i], 4);
        if (patch->marker_count)
            for (int i = 0; i < ACID_STEPS; i++)
                put_int(out, patch->steps[i].slice, 1);
    }
    if (step_fx_count || volume) {
        put_int(out, step_fx_count, 1);
        for (int i = 0; i < ACID_STEPS; i++) {
            const AcidStep *step = &patch->steps[i];
            if (step->fx.effect_count) {
                put_int(out, i, 1);
                if (chained_fx || volume)
                    put_int(out, step->fx.effect_count, 1);
                for (unsigned slot = 0; slot < step->fx.effect_count; slot++)
                    put_acid_step_effect(out, &step->fx.effects[slot]);
            }
        }
    }
    if (sequence_fx) {
        put_int(out, patch->sequence_fx.effect_count, 1);
        for (unsigned i = 0; i < patch->sequence_fx.effect_count; i++)
            put_acid_step_effect(out, &patch->sequence_fx.effects[i]);
    }
    const Pad *sample = &patch->sample;
    if (precise_format)
        put_int(out, (patch->clean_sample ? 1u : 0u) | (sample->precise ? 2u : 0u), 1);
    put_int(out, sample->frames, 4);
    if (sample->frames) {
        put_int(out, sample->first, 4);
        put_int(out, sample->last, 4);
        put_int(out, sample->root, 1);
        put_data(out, sample->name, sizeof sample->name);
        if (sample->precise) {
            size_t count = (size_t)sample->frames * JB_CHANNELS;
            for (size_t i = 0; out->ok && i < count; i++)
                if (!isfinite(sample->precise[i]))
                    out->ok = false;
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
            put_data(out, sample->precise, count * sizeof(float));
#else
            for (size_t i = 0; out->ok && i < count; i++) {
                uint32_t bits;
                memcpy(&bits, sample->precise + i, sizeof bits);
                put_int(out, bits, 4);
            }
#endif
        } else
            put_pcm(out, sample->pcm, (size_t)sample->frames * JB_CHANNELS);
    }
}

bool acid_project_save(const char *path, const AcidPatch *patch)
{
    Output out = open_output(path);
    put_acid_patch(&out, patch);
    return finish_output(&out, path);
}

bool acid_pair_save(const char *path, const AcidProject *project)
{
    Output out = open_output(path);
    put_data(&out, "TAC5", 4);
    for (int channel = 0; channel < 2; channel++)
        put_acid_patch(&out, &project->channels[channel]);
    return finish_output(&out, path);
}

static void get_acid_sample(Input *in, Pad *sample, bool precise)
{
    uint32_t frames = get_int(in, 4);
    if (!in->ok || !frames)
        return;
    sample->first = get_int(in, 4);
    sample->last = get_int(in, 4);
    sample->root = (int)get_int(in, 1);
    sample->gain = 1;
    get_data(in, sample->name, sizeof sample->name);
    sample->name[sizeof sample->name - 1] = 0;
    if (!in->ok || frames > JB_RIFF_FRAMES || sample->first >= sample->last ||
        sample->last > frames || sample->root > 127) {
        in->ok = false;
        return;
    }

    off_t start = ftello(in->file);
    if (start < 0 || fseeko(in->file, 0, SEEK_END)) {
        in->ok = false;
        return;
    }
    off_t end = ftello(in->file);
    if (end < start || (uint64_t)(end - start) < (uint64_t)frames * JB_CHANNELS * (precise ? sizeof(float) : sizeof(int16_t)) ||
        fseeko(in->file, start, SEEK_SET) || !jb_pcm_allocate(sample, frames) ||
        (precise && !jb_precise_allocate(sample, frames))) {
        in->ok = false;
        return;
    }
    sample->frames = frames;
    if (precise) {
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
        get_data(in, sample->precise, (size_t)frames * JB_CHANNELS * sizeof(float));
#else
        for (size_t i = 0; in->ok && i < (size_t)frames * JB_CHANNELS; i++) {
            uint32_t bits = get_int(in, 4);
            memcpy(sample->precise + i, &bits, sizeof bits);
        }
#endif
        for (size_t i = 0; in->ok && i < (size_t)frames * JB_CHANNELS; i++) {
            float value = sample->precise[i];
            if (!isfinite(value)) {
                in->ok = false;
                break;
            }
            sample->pcm[i] = (int16_t)lrintf(SDL_clamp(value, -1.f, 32767.f/32768.f) * 32768.f);
        }
    } else
        get_pcm(in, sample->pcm, (size_t)frames * JB_CHANNELS);
}

static void get_acid_fx(Input *in, StepFx *fx)
{
    get_fx_curve(in, fx);
    if (!fx->effect[0] || !memchr(fx->effect, 0, sizeof fx->effect) ||
        !memchr(fx->parameter, 0, sizeof fx->parameter) || fx->count != 1 ||
        fx->points[0].time || !isfinite(fx->points[0].value))
        in->ok = false;
}

static void get_acid_step_effect(Input *in, FxOverrides *effect, bool multiple)
{
    if (!multiple) {
        StepFx old = {0};
        get_acid_fx(in, &old);
        if (!in->ok)
            return;
        SDL_strlcpy(effect->name, old.effect, sizeof effect->name);
        if (old.parameter[0]) {
            effect->count = 1;
            effect->values[0] = (FxOverride){.enabled = true, .value.number = old.points[0].value};
            SDL_strlcpy(effect->values[0].parameter, old.parameter, sizeof effect->values[0].parameter);
        }
        return;
    }
    get_data(in, effect->name, sizeof effect->name);
    effect->count = get_int(in, 1);
    if (!effect->name[0] || !memchr(effect->name, 0, sizeof effect->name) || effect->count > FX_OVERRIDE_LIMIT)
        in->ok = false;
    for (unsigned i = 0; in->ok && i < effect->count; i++) {
        FxOverride *value = &effect->values[i];
        get_data(in, value->parameter, sizeof value->parameter);
        unsigned flags = get_int(in, 1);
        if (flags > 3 || !value->parameter[0] || !memchr(value->parameter, 0, sizeof value->parameter)) {
            in->ok = false;
            return;
        }
        for (unsigned earlier = 0; earlier < i; earlier++)
            if (!strcmp(value->parameter, effect->values[earlier].parameter))
                in->ok = false;
        value->enabled = flags & 1;
        value->choice = flags & 2;
        if (value->choice) {
            get_data(in, value->value.option, sizeof value->value.option);
            if (!memchr(value->value.option, 0, sizeof value->value.option))
                in->ok = false;
        } else {
            uint32_t bits = get_int(in, 4);
            memcpy(&value->value.number, &bits, sizeof bits);
            if (!isfinite(value->value.number))
                in->ok = false;
        }
    }
}

static void get_acid_patch(Input *in, AcidPatch *patch)
{
    AcidPatch result = {0};
    char magic[4] = {0};
    get_data(in, magic, sizeof magic);
    bool precise_format = !memcmp(magic, "TACE", sizeof magic);
    bool full_samples = precise_format || !memcmp(magic, "TACD", sizeof magic);
    bool sequence_fx = full_samples || !memcmp(magic, "TACC", sizeof magic);
    bool volume = sequence_fx || !memcmp(magic, "TACB", sizeof magic);
    bool chained_fx = volume || !memcmp(magic, "TACA", sizeof magic);
    bool multiple = chained_fx || !memcmp(magic, "TAC9", sizeof magic);
    bool step_fx = multiple || !memcmp(magic, "TAC8", sizeof magic);
    bool end_modes = step_fx || !memcmp(magic, "TAC7", sizeof magic);
    bool custom_pages = end_modes || !memcmp(magic, "TAC6", sizeof magic);
    bool full_slices = custom_pages || !memcmp(magic, "TAC4", sizeof magic);
    bool slices = full_slices || !memcmp(magic, "TAC3", sizeof magic);
    bool effects = slices || !memcmp(magic, "TAC2", sizeof magic);
    result.bpm = (int)get_int(in, 2);
    result.step_count = (int)get_int(in, 1);
    if (custom_pages && in->ok) {
        get_data(in, result.page_lengths, sizeof result.page_lengths);
        bool ended = false;
        int total = 0;
        for (int i = 0; i < ACID_PAGES; i++) {
            unsigned length = result.page_lengths[i];
            if (length > ACID_PAGE_STEPS || (ended && length))
                in->ok = false;
            ended |= length == 0;
            total += length;
        }
        if (total != result.step_count)
            in->ok = false;
    }
    result.oscillators[0] = get_int(in, 1);
    result.oscillators[1] = get_int(in, 1);
    unsigned sample_end = get_int(in, 1);
    if ((!effects && memcmp(magic, "TAC1", sizeof magic)) || result.bpm < 40 || result.bpm > 240 ||
        result.step_count < 1 || result.step_count > ACID_STEPS || result.oscillators[0] >= ACID_WAVES ||
        result.oscillators[1] >= ACID_WAVES || sample_end > ACID_END_CONTINUE)
        in->ok = false;
    result.sample_end = sample_end;
    result.mix = get_acid_control(in);
    result.volume = volume ? get_acid_control(in) : 1.f;
    for (int i = 0; in->ok && i < ACID_STEPS; i++) {
        int key = (int)get_int(in, 1);
        unsigned flags = get_int(in, 1);
        if (key > 127 || flags > (end_modes ? 63u : full_slices ? 15u : 7u))
            in->ok = false;
        result.steps[i] = (AcidStep){.key = key, .enabled = flags & 1,
            .slide = flags & 2, .accent = flags & 4, .full_slice = flags & 8, .end_override = flags >> 4};
    }
    for (int control = 0; in->ok && control < ACID_CONTROLS; control++) {
        result.controls[control] = get_acid_control(in);
        for (int tick = 0; in->ok && tick < ACID_STEPS * ACID_AUTOMATION_SUBSTEPS; tick++) {
            uint16_t point = get_int(in, 2);
            result.automation[control][tick] = point;
            if (point)
                result.automated |= 1u << control;
        }
    }
    if (effects && in->ok) {
        result.fx_count = get_int(in, 1);
        if (result.fx_count > ACID_FX_SLOTS)
            in->ok = false;
        for (unsigned i = 0; in->ok && i < result.fx_count; i++)
            get_acid_fx(in, &result.effects[i]);
    }
    if (slices && in->ok) {
        result.marker_count = get_int(in, 1);
        if ((!result.marker_count && !custom_pages) || result.marker_count > ACID_SLICE_MARKERS)
            in->ok = false;
        for (unsigned i = 0; in->ok && i < result.marker_count; i++) {
            result.markers[i] = get_int(in, 4);
            if (i && result.markers[i] <= result.markers[i - 1])
                in->ok = false;
        }
        for (int i = 0; in->ok && result.marker_count && i < ACID_STEPS; i++) {
            result.steps[i].slice = get_int(in, 1);
            if (result.steps[i].slice > result.marker_count + 1 ||
                (!full_samples && result.steps[i].full_slice && !result.steps[i].slice))
                in->ok = false;
        }
        for (int i = 0; in->ok && !full_samples && !result.marker_count && i < ACID_STEPS; i++)
            if (result.steps[i].full_slice)
                in->ok = false;
    }
    if (step_fx && in->ok) {
        unsigned count = get_int(in, 1);
        if ((!count && !volume) || count > ACID_STEPS)
            in->ok = false;
        for (unsigned i = 0; in->ok && i < count; i++) {
            unsigned step = get_int(in, 1);
            unsigned slots = chained_fx ? get_int(in, 1) : 1;
            if (step >= ACID_STEPS || result.steps[step].fx.effect_count || !slots || slots > ACID_STEP_FX_SLOTS) {
                in->ok = false;
            } else {
                result.steps[step].fx.effect_count = slots;
                for (unsigned slot = 0; in->ok && slot < slots; slot++)
                    get_acid_step_effect(in, &result.steps[step].fx.effects[slot], multiple);
            }
        }
    }
    if (sequence_fx && in->ok) {
        AcidFxRack *rack = &result.sequence_fx;
        rack->effect_count = get_int(in, 1);
        if ((!rack->effect_count && !full_samples) || rack->effect_count > ACID_STEP_FX_SLOTS)
            in->ok = false;
        for (unsigned i = 0; in->ok && i < rack->effect_count; i++)
            get_acid_step_effect(in, &rack->effects[i], true);
    }
    unsigned source_flags = precise_format ? get_int(in, 1) : 0;
    if (source_flags > 3)
        in->ok = false;
    result.clean_sample = source_flags & 1;
    get_acid_sample(in, &result.sample, source_flags & 2);
    if (in->ok && result.marker_count && (result.markers[0] <= result.sample.first ||
        result.markers[result.marker_count - 1] >= result.sample.last))
        in->ok = false;
    if (!in->ok) {
        jb_clear(&result.sample);
        return;
    }
    *patch = result;
}

static bool finish_acid_input(Input *in)
{
    if (in->ok && (getc(in->file) != EOF || ferror(in->file)))
        in->ok = false;
    fclose(in->file);
    return in->ok;
}

bool acid_project_load(const char *path, AcidPatch *patch)
{
    Input in = {.file = fopen(path, "rb"), .ok = true};
    if (!in.file)
        return false;
    AcidPatch result = {0};
    get_acid_patch(&in, &result);
    if (!finish_acid_input(&in)) {
        jb_clear(&result.sample);
        return false;
    }
    jb_clear(&patch->sample);
    *patch = result;
    return true;
}

static void split_legacy_patch(AcidProject *project)
{
    AcidPatch *a = &project->channels[0], *b = &project->channels[1];
    *b = *a;
    b->oscillators[0] = a->oscillators[1];
    b->oscillators[1] = a->oscillators[1] = ACID_OFF;
    b->fx_count = 0;
    memset(b->effects, 0, sizeof b->effects);
    b->sequence_fx = (AcidFxRack){0};
    if (b->oscillators[0] == ACID_SAMPLE && b->sample.pcm_refs)
        SDL_AtomicIncRef(b->sample.pcm_refs);
    else {
        b->sample = (Pad){0};
        b->marker_count = 0;
        memset(b->markers, 0, sizeof b->markers);
        for (int i = 0; i < ACID_STEPS; i++) {
            b->steps[i].slice = 0;
            b->steps[i].full_slice = false;
        }
    }
    if (b->oscillators[0] == ACID_OFF) {
        for (int i = 0; i < ACID_STEPS; i++)
            b->steps[i] = (AcidStep){.key = ACID_ROOT};
        memset(b->automation, 0, sizeof b->automation);
        b->automated = 0;
    }
}

void acid_project_clear(AcidProject *project)
{
    for (int channel = 0; channel < 2; channel++)
        jb_clear(&project->channels[channel].sample);
}

bool acid_pair_load(const char *path, AcidProject *project)
{
    Input in = {.file = fopen(path, "rb"), .ok = true};
    if (!in.file)
        return false;
    AcidProject result = {0};
    char magic[4] = {0};
    get_data(&in, magic, sizeof magic);
    bool paired = !memcmp(magic, "TAC5", sizeof magic);
    if (!paired && fseeko(in.file, 0, SEEK_SET))
        in.ok = false;
    if (in.ok)
        get_acid_patch(&in, &result.channels[0]);
    if (paired && in.ok) {
        get_acid_patch(&in, &result.channels[1]);
        if (result.channels[1].bpm != result.channels[0].bpm ||
            result.channels[1].step_count != result.channels[0].step_count)
            in.ok = false;
        /* Older per-channel versions omit the default page lengths. Compare
           the effective layout, not its implicit/explicit representation. */
        for (int page = 0; in.ok && page < ACID_PAGES; page++) {
            int lengths[2];
            for (int channel = 0; channel < 2; channel++) {
                const AcidPatch *patch = &result.channels[channel];
                lengths[channel] = patch->page_lengths[0] ? patch->page_lengths[page] :
                    SDL_clamp(patch->step_count - page * ACID_PAGE_STEPS, 0, ACID_PAGE_STEPS);
            }
            if (lengths[0] != lengths[1])
                in.ok = false;
        }
    }
    if (!finish_acid_input(&in)) {
        acid_project_clear(&result);
        return false;
    }
    if (!paired)
        split_legacy_patch(&result);
    acid_project_clear(project);
    *project = result;
    return true;
}
