#define _POSIX_C_SOURCE 200809L
#include "engine.h"

#include <fcntl.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static Pad defaults(void)
{
    return (Pad){.gain = 1, .release = .08f, .root = JB_C4};
}

void jb_init(Engine *engine)
{
    memset(engine, 0, sizeof *engine);
    for (int i = 0; i < JB_PADS; i++)
        engine->project.pads[i] = defaults();
    for (int i = 0; i < JB_PATTERNS; i++)
        engine->project.patterns[i].steps = 16;
    engine->project.bpm = 110;
    engine->project.filter = 1;
    engine->project.master = 1;
    engine->project.song_length = 1;
}

void jb_clear(Pad *pad)
{
    if (!pad->pcm_refs || SDL_AtomicDecRef(pad->pcm_refs)) {
        if (pad->precise_bytes)
            munmap(pad->precise, pad->precise_bytes);
        else
            free(pad->precise);
        free(pad->pcm_refs);
        if (pad->mapped_bytes)
            munmap(pad->pcm, pad->mapped_bytes);
        else
            free(pad->pcm);
    }
    *pad = defaults();
}

void jb_dispose(Project *project)
{
    for (int i = 0; i < JB_PADS; i++)
        jb_clear(&project->pads[i]);
}

bool jb_pcm_adopt(Pad *pad, void *pcm, size_t mapped_bytes)
{
    SDL_atomic_t *refs = malloc(sizeof *refs);
    if (!refs)
        return false;
    static SDL_atomic_t generations;
    SDL_AtomicSet(refs, 1);
    pad->pcm_generation = (uint32_t)SDL_AtomicAdd(&generations, 1);
    pad->pcm_refs = refs;
    pad->precise = NULL;
    pad->precise_bytes = 0;
    pad->mapped_bytes = mapped_bytes;
    pad->pcm = pcm;
    return true;
}

bool jb_project_snapshot(Project *copy, const Project *source)
{
    *copy = *source;
    for (int i = 0; i < JB_PADS; i++) {
        Pad *pad = &copy->pads[i];
        if (pad->pcm_refs)
            SDL_AtomicIncRef(pad->pcm_refs);
        else if (pad->pcm) {
            pad->pcm = NULL;
            pad->mapped_bytes = 0;
            if (!jb_pcm_allocate(pad, pad->frames)) {
                for (int j = 0; j < i; j++)
                    jb_clear(&copy->pads[j]);
                return false;
            }
            memcpy(pad->pcm, source->pads[i].pcm, pad->frames * JB_PCM_FRAME_BYTES);
        }
    }
    return true;
}

bool jb_pcm_map(Pad *pad, FILE *file, uint32_t frames)
{
    size_t bytes = frames * JB_PCM_FRAME_BYTES;
    void *memory = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fileno(file), 0);
    if (memory == MAP_FAILED)
        return false;
    if (jb_pcm_adopt(pad, memory, bytes))
        return true;
    munmap(memory, bytes);
    return false;
}

bool jb_pcm_allocate(Pad *pad, uint32_t frames)
{
    size_t bytes = frames * JB_PCM_FRAME_BYTES;
    if (bytes <= 8 * 1024 * 1024) {
        void *pcm = malloc(bytes);
        if (pcm && jb_pcm_adopt(pad, pcm, 0))
            return true;
        free(pcm);
        return false;
    }
    FILE *file = tmpfile();
    if (!file)
        return false;
    bool ok = !posix_fallocate(fileno(file), 0, (off_t)bytes) && jb_pcm_map(pad, file, frames);
    fclose(file);
    return ok;
}

bool jb_precise_allocate(Pad *pad, uint32_t frames)
{
    size_t bytes = (size_t)frames * JB_CHANNELS * sizeof(float);
    if (!bytes || pad->precise)
        return false;
    /* Float sources share the existing sample refcount. Large buffers are
       file-backed, like PCM storage, rather than duplicated in heap RAM. */
    if (bytes <= 8 * 1024 * 1024) {
        pad->precise = malloc(bytes);
        return pad->precise != NULL;
    }
    FILE *file = tmpfile();
    if (!file)
        return false;
    void *memory = MAP_FAILED;
    if (!posix_fallocate(fileno(file), 0, (off_t)bytes))
        memory = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fileno(file), 0);
    fclose(file);
    if (memory == MAP_FAILED)
        return false;
    pad->precise = memory;
    pad->precise_bytes = bytes;
    return true;
}

bool jb_place(Project *project, int index, Pad *sample)
{
    Pad *current = &project->pads[index];
    if (!sample->pcm || !sample->frames)
        return false;
    jb_clear(current);
    *current = *sample;
    *sample = defaults();
    return true;
}

uint32_t jb_trim_frames(const Pad *pad)
{
    return pad->last >= pad->first ? pad->last - pad->first : pad->frames - pad->first + pad->last;
}

uint32_t jb_trim_source_frame(const Pad *pad, uint32_t offset)
{
    uint32_t source = pad->first + offset;
    return source < pad->frames ? source : source - pad->frames;
}

static uint32_t near_transient(const Pad *pad, uint32_t center, uint32_t radius)
{
    const uint32_t window = JB_RATE / 200;
    if (radius < window || center - radius < window ||
        center + radius + window > jb_trim_frames(pad))
        return center;

    uint32_t best = center;
    float strongest = .045f;
    for (uint32_t frame = center - radius; frame <= center + radius; frame += window / 4) {
        long before = 0, after = 0;
        for (uint32_t i = 0; i < window; i += 4) {
            size_t pre = jb_trim_source_frame(pad, frame - window + i) * JB_CHANNELS;
            size_t post = jb_trim_source_frame(pad, frame + i) * JB_CHANNELS;
            for (int channel = 0; channel < JB_CHANNELS; channel++) {
                before += abs(pad->pcm[pre + channel]);
                after += abs(pad->pcm[post + channel]);
            }
        }
        float rise = (float)(after - before) / (32768 * JB_CHANNELS * (window / 4));
        float distance = fabsf((float)frame - center) / radius;
        float strength = rise * (1 - .25f * distance);
        if (strength > strongest) {
            strongest = strength;
            best = frame;
        }
    }
    return best;
}

static int copy_slices(Project *project, const Pad *pad, const uint32_t *ends, int count)
{
    int targets[JB_PADS], found = 0;
    for (int i = 0; i < JB_PADS && found < count; i++)
        if (!project->pads[i].pcm)
            targets[found++] = i;
    if (found != count)
        return -1;

    Pad slices[JB_PADS] = {0};
    uint32_t first = 0;
    for (int i = 0; i < count; i++) {
        uint32_t last = ends[i];
        uint32_t frames = last - first;
        slices[i] = *pad;
        slices[i].pcm = NULL;
        slices[i].pcm_refs = NULL;
        slices[i].mapped_bytes = 0;
        if (!jb_pcm_allocate(&slices[i], frames)) {
            for (int j = 0; j < i; j++)
                jb_clear(&slices[j]);
            return -1;
        }
        uint32_t start = jb_trim_source_frame(pad, first);
        uint32_t contiguous = pad->frames - start;
        if (contiguous > frames)
            contiguous = frames;
        memcpy(slices[i].pcm, pad->pcm + start * JB_CHANNELS, contiguous * JB_PCM_FRAME_BYTES);
        if (contiguous < frames)
            memcpy(slices[i].pcm + contiguous * JB_CHANNELS, pad->pcm, (frames - contiguous) * JB_PCM_FRAME_BYTES);
        slices[i].frames = slices[i].last = frames;
        slices[i].first = 0;
        if (count == 1) {
            snprintf(slices[i].name, sizeof slices[i].name, "%.27s CUT", pad->name);
        } else {
            char number[12];
            snprintf(number, sizeof number, "%d", i + 1);
            snprintf(slices[i].name, sizeof slices[i].name, "%.25s %.2s", pad->name, number);
        }
        first = last;
    }
    for (int i = 0; i < count; i++)
        project->pads[targets[i]] = slices[i];
    return targets[0];
}

bool jb_slice(Project *project, int source, int count, bool transients)
{
    const Pad *pad = &project->pads[source];
    uint32_t length = jb_trim_frames(pad);
    if (!pad->pcm || count < 2 || count > JB_PADS - 1 || length < (uint32_t)count)
        return false;
    uint32_t ends[JB_PADS];
    for (int i = 0; i < count; i++) {
        uint32_t last = (uint32_t)((uint64_t)length * (i + 1) / count);
        ends[i] = transients && i + 1 < count ? near_transient(pad, last, length / (uint32_t)count / 3) : last;
    }
    return copy_slices(project, pad, ends, count) >= 0;
}

int jb_copy_trim(Project *project, int source)
{
    const Pad *pad = &project->pads[source];
    uint32_t length = jb_trim_frames(pad);
    if (!pad->pcm || !length)
        return -1;
    return copy_slices(project, pad, &length, 1);
}

int jb_find_note(const Pattern *pattern, int pad, int key, int step)
{
    for (int i = 0; i < pattern->count; i++) {
        Note note = pattern->notes[i];
        if (note.pad == pad && note.key == key && note.step == step)
            return i;
    }
    return -1;
}

bool jb_add_note(Pattern *pattern, Note note)
{
    if (note.step >= pattern->steps * JB_SUBSTEPS ||
        note.step + note.length > pattern->steps * JB_SUBSTEPS || pattern->count == JB_NOTES ||
        jb_find_note(pattern, note.pad, note.key, note.step) >= 0)
        return false;
    pattern->notes[pattern->count++] = note;
    return true;
}

static float limit(float sample)
{
    float over = fabsf(sample) - .9f;
    if (over <= 0)
        return sample;
    return copysignf(.9f + .1f * over / (.1f + over), sample);
}

static double note_rate(const Pad *pad, int key)
{
    return exp2((key - pad->root + pad->tune) / 12.0);
}

uint64_t jb_full_note_frames(const Pad *pad, int key)
{
    uint32_t length = jb_trim_frames(pad);
    if (!pad->pcm || !length)
        return 0;
    double rate = note_rate(pad, key);
    return pad->reverse ? (uint64_t)floor((length - 1) / rate) + 1 : (uint64_t)ceil(length / rate);
}

static Voice *trigger(Engine *engine, int index, int key, int velocity, uint32_t gate)
{
    Pad *pad = &engine->project.pads[index];
    uint32_t length = jb_trim_frames(pad);
    if (!pad->pcm || !length)
        return NULL;
    unsigned slot = engine->next_voice++ % JB_VOICES;
    for (unsigned i = 0; i < JB_VOICES; i++) {
        if (!engine->voices[i].active) {
            slot = i;
            break;
        }
    }
    engine->voices[slot] = (Voice){
        .active = true, .pad = index, .key = key, .gate = gate,
        .position = pad->reverse ? length - 1 : 0,
        .rate = note_rate(pad, key),
        .volume = velocity / 127.0f,
        .left = 1 - fmaxf(pad->pan, 0), .right = 1 + fminf(pad->pan, 0)
    };
    return &engine->voices[slot];
}

void jb_trigger(Engine *engine, int index, int key, int velocity, uint32_t gate)
{
    trigger(engine, index, key, velocity, gate);
}

static Voice *trigger_full(Engine *engine, int pad, int key, int velocity)
{
    Voice *voice = trigger(engine, pad, key, velocity, UINT32_MAX - 1);
    if (voice)
        voice->one_shot = true;
    return voice;
}

void jb_trigger_full(Engine *engine, int pad, int key, int velocity)
{
    trigger_full(engine, pad, key, velocity);
}

void jb_stop_preview(Engine *engine)
{
    for (int i = 0; i < JB_VOICES; i++)
        if (engine->voices[i].preview)
            engine->voices[i].active = false;
}

void jb_preview(Engine *engine, int pad)
{
    jb_stop_preview(engine);
    Voice *voice = trigger_full(engine, pad, engine->project.pads[pad].root, 127);
    if (voice)
        voice->preview = true;
}

static void release_voice(Voice *v)
{
    if (!v->release) {
        v->release_level = v->level;
        v->release = true;
    }
}

void jb_latch(Engine *engine, int pad, int key, int velocity)
{
    Voice *latest = NULL;
    for (int i = 0; i < JB_VOICES; i++) {
        Voice *voice = &engine->voices[i];
        if (voice->active && !voice->one_shot && voice->pad == pad && voice->key == key &&
            voice->gate >= UINT32_MAX - 1 && !voice->release &&
            (!latest || voice->age < latest->age))
            latest = voice;
    }
    if (!latest) {
        latest = trigger(engine, pad, key, velocity, UINT32_MAX);
    }
    if (latest)
        latest->latched = true;
}

void jb_unlatch(Engine *engine)
{
    for (int i = 0; i < JB_VOICES; i++) {
        Voice *voice = &engine->voices[i];
        if (voice->active && voice->latched)
            release_voice(voice);
    }
}

void jb_release(Engine *engine, int pad, int key)
{
    for (int i = 0; i < JB_VOICES; i++) {
        Voice *v = &engine->voices[i];
        if (v->active && v->pad == pad && v->key == key && v->gate == UINT32_MAX && !v->latched)
            release_voice(v);
    }
}

static void reset_fx_position(Engine *engine)
{
    engine->fx_origin = engine->frame;
    if (engine->fx_cache)
        memcpy(engine->fx_cursor, engine->fx_cache->first, sizeof engine->fx_cursor);
}

void jb_attach_fx_cache(Engine *engine, const FxCache *cache)
{
    engine->fx_cache = cache;
    if (!cache)
        return;
    memcpy(engine->fx_cursor, cache->first, sizeof engine->fx_cursor);
    if (!engine->playing || !engine->step)
        return;
    const Project *project = &engine->project;
    uint64_t clock = 0;
    for (int scene = 0; engine->song_mode && scene < engine->scene; scene++) {
        int steps = project->patterns[project->song[scene]].steps;
        clock += jb_grid_tick(project, steps * JB_SUBSTEPS, steps);
    }
    int steps = project->patterns[jb_current_pattern(engine)].steps;
    clock += jb_grid_tick(project, engine->step, steps);
    engine->fx_origin = (int64_t)((engine->step_end + 65535) >> 16) -
        (int64_t)((clock + 65535) >> 16);
}

void jb_silence(Engine *engine)
{
    memset(engine->voices, 0, sizeof engine->voices);
    memset(engine->delay, 0, sizeof engine->delay);
    memset(engine->low, 0, sizeof engine->low);
    memset(engine->high, 0, sizeof engine->high);
    engine->ring_phase = 0;
    engine->quiet = true;
}

void jb_start(Engine *engine, int pattern, bool song, bool repeat)
{
    jb_silence(engine);
    engine->playing = true;
    engine->song_mode = song;
    engine->repeat = repeat;
    engine->pattern = pattern;
    engine->step = 0;
    engine->scene = 0;
    engine->time = 0;
    engine->step_end = 0;
    engine->frame = 0;
    reset_fx_position(engine);
}

void jb_stop(Engine *engine)
{
    engine->playing = false;
    jb_silence(engine);
}

int jb_current_pattern(const Engine *engine)
{
    return engine->song_mode ? engine->project.song[engine->scene] : engine->pattern;
}

uint64_t jb_grid_tick(const Project *project, int substep, int steps)
{
    const uint64_t numerator = (uint64_t)JB_RATE * 60 * 65536;
    const unsigned divisor = 400 * project->bpm;
    int step = substep / JB_SUBSTEPS;
    int part = substep % JB_SUBSTEPS;
    int swing = step % 2 && step < steps ? project->swing : 0;
    int next_swing = step % 2 == 0 && step + 1 < steps ? project->swing : 0;
    // Divide each swung sixteenth evenly and keep the last boundary on the tempo grid.
    int phase = (100 * step + swing) * JB_SUBSTEPS + part * (100 + next_swing - swing);
    return numerator * phase / (divisor * JB_SUBSTEPS);
}

uint64_t jb_sequence_frames(const Project *project, int pattern, bool song, bool keep_tails)
{
    uint64_t steps = 0, clock = 0, full_end = 0;
    int scenes = song ? project->song_length : 1;
    for (int scene = 0; scene < scenes; scene++) {
        const Pattern *p = &project->patterns[song ? project->song[scene] : pattern];
        steps += p->steps;
        if (!keep_tails)
            continue;
        for (int i = 0; i < p->count; i++) {
            const Note *note = &p->notes[i];
            if (note->length)
                continue;
            uint64_t start = (clock + jb_grid_tick(project, note->step, p->steps) + 65535) >> 16;
            uint64_t end = start + jb_full_note_frames(&project->pads[note->pad], note->key);
            if (end > full_end)
                full_end = end;
        }
        clock += jb_grid_tick(project, p->steps * JB_SUBSTEPS, p->steps);
    }
    if (!keep_tails) {
        unsigned divisor = 4 * project->bpm;
        return (steps * JB_RATE * 60 + divisor / 2) / divisor;
    }
    uint32_t release_tail = 0;
    for (int i = 0; i < JB_PADS; i++) {
        const Pad *pad = &project->pads[i];
        if (pad->pcm && pad->release * JB_RATE > release_tail)
            release_tail = (uint32_t)(pad->release * JB_RATE);
    }
    uint64_t timeline_end = ((clock + 65535) >> 16) + release_tail;
    return full_end > timeline_end ? full_end : timeline_end;
}

static void tick(Engine *engine)
{
    Project *project = &engine->project;
    Pattern *pattern = &project->patterns[jb_current_pattern(engine)];
    if (engine->step >= pattern->steps * JB_SUBSTEPS) {
        engine->step = 0;
        if (engine->song_mode)
            engine->scene++;
        if (!engine->song_mode || engine->scene >= project->song_length) {
            engine->scene = 0;
            if (!engine->repeat) {
                engine->playing = false;
                return;
            }
            reset_fx_position(engine);
        }
        pattern = &project->patterns[jb_current_pattern(engine)];
    }

    int step = engine->step++;
    uint64_t start = jb_grid_tick(project, step, pattern->steps);
    for (int i = 0; i < pattern->count; i++) {
        Note note = pattern->notes[i];
        if (note.step != step)
            continue;
        uint64_t gate = jb_grid_tick(project, step + note.length, pattern->steps) - start;
        Voice *voice = note.length ? trigger(engine, note.pad, note.key, note.velocity, (uint32_t)(gate >> 16))
                                  : trigger_full(engine, note.pad, note.key, note.velocity);
        if (voice)
            voice->sequenced = true;
    }
    engine->step_end += jb_grid_tick(project, step + 1, pattern->steps) - start;
}

static void mix_voice(Engine *engine, Voice *v, float *mix)
{
    Pad *pad = &engine->project.pads[v->pad];
    uint32_t length = jb_trim_frames(pad);
    if (!pad->pcm || v->position < 0 || v->position >= length) {
        v->active = false;
        return;
    }
    if (!v->latched && !v->one_shot && v->age >= v->gate)
        release_voice(v);
    uint32_t attack = (uint32_t)(pad->attack * JB_RATE);
    uint32_t release = (uint32_t)(pad->release * JB_RATE);
    if (v->release) {
        if (v->released >= release) {
            v->active = false;
            return;
        }
        v->level = v->release_level * (1 - (float)v->released++ / release);
    } else {
        v->level = attack && v->age < attack ? (float)v->age / attack : 1;
    }

    uint32_t offset = (uint32_t)v->position;
    uint32_t index = jb_trim_source_frame(pad, offset);
    uint32_t following = offset + 1 < length ? jb_trim_source_frame(pad, offset + 1) : index;
    float fraction = (float)(v->position - offset);
    float gain = v->level * v->volume * pad->gain / 32768.0f;
    float left = pad->pcm[index * 2];
    float right = pad->pcm[index * 2 + 1];
    mix[0] += (left + (pad->pcm[following * 2] - left) * fraction) * v->left * gain;
    mix[1] += (right + (pad->pcm[following * 2 + 1] - right) * fraction) * v->right * gain;

    v->age++;
    v->position += pad->reverse ? -v->rate : v->rate;
    if (!v->one_shot && (pad->loop || v->latched) && (v->position >= length || v->position < 0)) {
        double wrapped = fmod(v->position, length);
        v->position = wrapped < 0 ? wrapped + length : wrapped;
    }
}

typedef enum { FX_PLAY, FX_CAPTURE_PADS, FX_CAPTURE_GROUPS } FxMix;

static void add_frame(float *dest, const float *source)
{
    for (int channel = 0; channel < JB_CHANNELS; channel++)
        dest[channel] += source[channel];
}

/* Capture the sequenced pads first, then route their wet output into group
 * buses. Live previews always follow the ordinary sampler mixer. */
static void mix_sequence_frame(Engine *engine, float *mix, FxMix mode)
{
    float *regions[JB_FX_TRACKS] = {0}, *group_bus[JB_PADS] = {0};
    const FxCache *cache = engine->fx_cache;
    if (cache && engine->playing) {
        int64_t relative = (int64_t)engine->frame - engine->fx_origin;
        uint64_t frame = relative < 0 ? 0 : (uint64_t)relative;
        for (unsigned i = 0; i < cache->tracks; i++) {
            unsigned track = cache->used[i];
            if (mode == FX_CAPTURE_PADS && track >= JB_PADS)
                break;
            unsigned cursor = engine->fx_cursor[track], end = cache->limit[track];
            while (cursor < end && cache->regions[cursor].end <= frame)
                cursor++;
            engine->fx_cursor[track] = cursor;
            if (cursor < end && cache->regions[cursor].start <= frame) {
                const FxRegion *region = &cache->regions[cursor];
                regions[track] = region->pcm + (frame - region->start) * JB_CHANNELS;
            }
        }
        if (mode != FX_CAPTURE_PADS && cache->tracks && cache->used[cache->tracks - 1] >= JB_PADS) {
            for (unsigned pad = 0; pad < JB_PADS; pad++) {
                unsigned group = cache->pad_group[pad];
                if (group)
                    group_bus[pad] = regions[JB_PADS + group - 1];
            }
        }
        for (unsigned i = 0; mode != FX_CAPTURE_PADS && i < cache->tracks; i++) {
            unsigned track = cache->used[i];
            if (!regions[track])
                continue;
            if (track >= JB_PADS) {
                if (mode == FX_PLAY)
                    add_frame(mix, regions[track]);
            } else if (mode == FX_CAPTURE_GROUPS) {
                if (group_bus[track])
                    add_frame(group_bus[track], regions[track]);
            } else if (!group_bus[track]) {
                add_frame(mix, regions[track]);
            }
        }
    }
    float unused[JB_CHANNELS] = {0};
    for (int i = 0; i < JB_VOICES; i++) {
        Voice *voice = &engine->voices[i];
        if (!voice->active)
            continue;
        float *target = unused;
        if (mode == FX_PLAY) {
            if (!voice->sequenced || (!regions[voice->pad] && !group_bus[voice->pad]))
                target = mix;
        } else if (voice->sequenced && mode == FX_CAPTURE_PADS && regions[voice->pad]) {
            target = regions[voice->pad];
        } else if (voice->sequenced && mode == FX_CAPTURE_GROUPS &&
                   !regions[voice->pad] && group_bus[voice->pad]) {
            target = group_bus[voice->pad];
        }
        mix_voice(engine, voice, target);
    }
}

void jb_render_fx_sources(Engine *engine, size_t frames, bool groups)
{
    for (size_t f = 0; f < frames; f++) {
        if (engine->playing && engine->time >= engine->step_end)
            tick(engine);
        mix_sequence_frame(engine, NULL, groups ? FX_CAPTURE_GROUPS : FX_CAPTURE_PADS);
        engine->time += 65536;
        engine->frame++;
    }
}

void jb_render_sidechain_keys(Engine *engine, float *keys[JB_PADS],
    const uint64_t ends[JB_PADS], uint64_t start, size_t frames)
{
    for (uint64_t frame = start; frame < start + frames; frame++) {
        if (engine->playing && engine->time >= engine->step_end)
            tick(engine);
        float buses[JB_PADS][JB_CHANNELS] = {0};
        for (int i = 0; i < JB_VOICES; i++) {
            Voice *voice = &engine->voices[i];
            if (voice->active)
                mix_voice(engine, voice, buses[voice->pad]);
        }
        for (unsigned pad = 0; pad < JB_PADS; pad++)
            if (frame < ends[pad])
                keys[pad][frame] = SDL_max(SDL_fabsf(buses[pad][0]), SDL_fabsf(buses[pad][1]));
        engine->time += 65536;
        engine->frame++;
    }
}

void jb_render(Engine *engine, float *output, size_t frames)
{
    Project *project = &engine->project;
    if (!engine->playing && project->echo == 0) {
        bool active = false;
        for (int i = 0; i < JB_VOICES; i++)
            active |= engine->voices[i].active;
        if (!active && fabsf(engine->low[0]) + fabsf(engine->low[1]) < .00001f &&
            (project->highpass == 0 || fabsf(engine->high[0]) + fabsf(engine->high[1]) < .00001f)) {
            if (!engine->quiet)
                jb_silence(engine);
            memset(output, 0, frames * JB_CHANNELS * sizeof *output);
            engine->time += (uint64_t)frames * 65536;
            engine->frame += frames;
            return;
        }
    }
    engine->quiet = false;
    float cutoff = .0025f + .9975f * project->filter * project->filter * project->filter;
    float high = .0005f + .25f * project->highpass * project->highpass;
    float resolution = exp2f(15 - 12 * project->crush);
    unsigned interval = (unsigned)(JB_RATE * 30 / project->bpm);
    unsigned delay_length = JB_RATE * JB_CHANNELS;
    for (size_t f = 0; f < frames; f++) {
        if (engine->playing && engine->time >= engine->step_end)
            tick(engine);
        float mix[JB_CHANNELS] = {0};
        if (engine->fx_cache)
            mix_sequence_frame(engine, mix, FX_PLAY);
        else
            for (int i = 0; i < JB_VOICES; i++)
                if (engine->voices[i].active)
                    mix_voice(engine, &engine->voices[i], mix);
        float ring = 1;
        if (project->ring > 0) {
            ring = 1 - project->ring + project->ring * sinf(engine->ring_phase);
            engine->ring_phase += 6.2831853f * 37 / JB_RATE;
            if (engine->ring_phase >= 6.2831853f)
                engine->ring_phase -= 6.2831853f;
        }
        for (unsigned c = 0; c < JB_CHANNELS; c++) {
            engine->low[c] += cutoff * (mix[c] - engine->low[c]);
            engine->high[c] += high * (engine->low[c] - engine->high[c]);
            float sample = (engine->low[c] - (project->highpass > 0 ? engine->high[c] : 0)) * ring;
            if (project->crush > 0)
                sample = roundf(sample * resolution) / resolution;
            unsigned read = (engine->delay_pos + delay_length - interval * JB_CHANNELS + c) % delay_length;
            float tap = engine->delay[read];
            engine->delay[engine->delay_pos + c] = sample + tap * project->echo * .55f;
            output[f * JB_CHANNELS + c] = limit((sample + tap * project->echo * .6f) * project->master);
        }
        engine->delay_pos = (engine->delay_pos + JB_CHANNELS) % delay_length;
        engine->time += 65536;
        engine->frame++;
    }
}
