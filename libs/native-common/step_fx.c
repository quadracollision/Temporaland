#define _POSIX_C_SOURCE 200809L
#include "engine.h"

#include <fcntl.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

int jb_step_fx_at(const Pattern *pattern, int pad, int step)
{
    for (int i = 0; i < pattern->fx_count; i++) {
        const StepFx *effect = &pattern->effects[i];
        if (effect->pad == pad && step >= effect->step && step < effect->step + effect->span)
            return i;
    }
    return -1;
}

static bool valid_curve(const StepFx *effect, unsigned end)
{
    if (!effect->effect[0] || !memchr(effect->effect, 0, sizeof effect->effect) ||
        !memchr(effect->parameter, 0, sizeof effect->parameter) ||
        !effect->count || effect->count > JB_FX_POINTS || effect->points[0].time ||
        (!effect->parameter[0] && effect->count != 1))
        return false;
    for (int i = 0; i < effect->count; i++) {
        const FxPoint *point = &effect->points[i];
        if (!isfinite(point->value) || fabsf(point->value) > 1e9f || point->time > end ||
            (i && effect->points[i - 1].time >= point->time))
            return false;
    }
    return true;
}

bool jb_set_step_fx(Pattern *pattern, int replace, const StepFx *effect)
{
    if (replace < -1 || replace >= pattern->fx_count ||
        (replace < 0 && pattern->fx_count >= JB_STEP_FX) ||
        effect->pad >= JB_PADS || !effect->span || effect->span > JB_SUBSTEPS ||
        (effect->span & (effect->span - 1)) || effect->step % effect->span ||
        effect->step + effect->span > pattern->steps * JB_SUBSTEPS ||
        !valid_curve(effect, JB_FX_TIME))
        return false;
    for (int i = 0; i < pattern->fx_count; i++) {
        const StepFx *other = &pattern->effects[i];
        if (i != replace && !jb_same_fx_cell(other, effect) &&
            other->pad == effect->pad && other->step < effect->step + effect->span &&
            effect->step < other->step + other->span)
            return false;
    }
    pattern->effects[replace >= 0 ? replace : pattern->fx_count++] = *effect;
    return true;
}

void jb_remove_step_fx(Pattern *pattern, int index)
{
    if (index < 0 || index >= pattern->fx_count)
        return;
    pattern->fx_count--;
    memmove(&pattern->effects[index], &pattern->effects[index + 1],
        (size_t)(pattern->fx_count - index) * sizeof(StepFx));
}

bool jb_set_mod_lane(Pattern *pattern, int replace, const ModLane *lane)
{
    if (replace < -1 || replace >= pattern->lane_count ||
        (replace < 0 && pattern->lane_count == JB_LANES) ||
        !lane->group || lane->group > JB_GROUPS ||
        !valid_curve(&lane->curve, pattern->steps * JB_SUBSTEPS * JB_GROUP_RES))
        return false;
    pattern->lanes[replace >= 0 ? replace : pattern->lane_count++] = *lane;
    return true;
}

void jb_remove_mod_lane(Pattern *pattern, int index)
{
    if (index < 0 || index >= pattern->lane_count)
        return;
    pattern->lane_count--;
    memmove(pattern->lanes + index, pattern->lanes + index + 1,
        (pattern->lane_count - index) * sizeof pattern->lanes[0]);
}

void jb_trim_mod_lanes(Pattern *pattern)
{
    int end = pattern->steps * JB_SUBSTEPS * JB_GROUP_RES;
    for (int i = 0; i < pattern->lane_count; i++) {
        StepFx *curve = &pattern->lanes[i].curve;
        for (int m = 1; m < curve->count; m++) {
            if (curve->points[m].time <= end)
                continue;
            if (curve->smooth && curve->points[m - 1].time < end) {
                FxPoint from = curve->points[m - 1], to = curve->points[m];
                float fraction = (float)(end - from.time) / (to.time - from.time);
                curve->points[m] = (FxPoint){end, from.value + fraction * (to.value - from.value)};
                curve->count = m + 1;
            } else {
                curve->count = m;
            }
            break;
        }
    }
}

static unsigned mod_groups(const Pattern *pattern)
{
    unsigned mask = 0;
    for (int i = 0; i < pattern->lane_count; i++)
        mask |= 1u << pattern->lanes[i].group;
    return mask;
}

static unsigned occupied_groups(const Project *project)
{
    unsigned mask = 0;
    for (int pad = 0; pad < JB_PADS; pad++)
        if (project->pads[pad].pcm)
            mask |= 1u << project->pad_group[pad];
    return mask;
}

bool jb_has_step_fx(const Project *project, int pattern, bool song)
{
    unsigned occupied = occupied_groups(project);
    int scenes = song ? project->song_length : 1;
    for (int i = 0; i < scenes; i++) {
        const Pattern *p = &project->patterns[song ? project->song[i] : pattern];
        if (p->fx_count || (mod_groups(p) & occupied))
            return true;
    }
    return false;
}

static uint64_t hash_bytes(uint64_t hash, const void *data, size_t length)
{
    const unsigned char *bytes = data;
    for (size_t i = 0; i < length; i++)
        hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
    return hash;
}

uint64_t jb_step_fx_signature(const Project *project, int pattern, bool song)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    hash = hash_bytes(hash, &project->bpm, sizeof project->bpm);
    hash = hash_bytes(hash, &project->swing, sizeof project->swing);
    hash = hash_bytes(hash, project->pads, sizeof project->pads);
    hash = hash_bytes(hash, project->pad_group, sizeof project->pad_group);
    bool seen[JB_PATTERNS] = {0};
    int scenes = song ? project->song_length : 1;
    for (int scene = 0; scene < scenes; scene++) {
        int index = song ? project->song[scene] : pattern;
        hash = hash_bytes(hash, &index, sizeof index);
        if (seen[index])
            continue;
        seen[index] = true;
        const Pattern *p = &project->patterns[index];
        hash = hash_bytes(hash, &p->steps, sizeof p->steps);
        hash = hash_bytes(hash, &p->count, sizeof p->count);
        hash = hash_bytes(hash, p->notes, p->count * sizeof p->notes[0]);
        hash = hash_bytes(hash, &p->fx_count, sizeof p->fx_count);
        hash = hash_bytes(hash, p->effects, p->fx_count * sizeof p->effects[0]);
        hash = hash_bytes(hash, &p->lane_count, sizeof p->lane_count);
        hash = hash_bytes(hash, p->lanes, p->lane_count * sizeof p->lanes[0]);
    }
    return hash;
}

static int order_regions(const void *left, const void *right)
{
    const FxRegion *a = left, *b = right;
    if (a->track != b->track)
        return (int)a->track - (int)b->track;
    return (a->start > b->start) - (a->start < b->start);
}

FxCache *jb_allocate_fx_cache(const Project *project, int pattern, bool song)
{
    FxCache *cache = calloc(1, sizeof *cache);
    if (!cache)
        return NULL;
    int scenes = song ? project->song_length : 1;
    unsigned occupied = occupied_groups(project);
    memcpy(cache->pad_group, project->pad_group, sizeof cache->pad_group);
    for (int scene = 0; scene < scenes; scene++) {
        const Pattern *p = &project->patterns[song ? project->song[scene] : pattern];
        unsigned groups = mod_groups(p) & occupied;
        for (int i = 0; i < p->fx_count; i++)
            cache->count += jb_step_fx_at(p, p->effects[i].pad, p->effects[i].step) == i;
        for (unsigned group = 1; group <= JB_GROUPS; group++)
            cache->count += (groups >> group) & 1;
    }
    if (!cache->count)
        return cache;
    cache->regions = calloc(cache->count, sizeof *cache->regions);
    if (!cache->regions)
        goto fail;

    unsigned index = 0;
    uint64_t clock = 0, frames = 0;
    for (int scene = 0; scene < scenes; scene++) {
        const Pattern *p = &project->patterns[song ? project->song[scene] : pattern];
        for (int i = 0; i < p->fx_count; i++) {
            const StepFx *fx = &p->effects[i];
            if (jb_step_fx_at(p, fx->pad, fx->step) != i)
                continue;
            uint64_t start = (clock + jb_grid_tick(project, fx->step, p->steps) + 65535) >> 16;
            uint64_t end = (clock + jb_grid_tick(project, fx->step + fx->span, p->steps) + 65535) >> 16;
            cache->regions[index++] = (FxRegion){
                .track = fx->pad, .start = start, .end = end, .settings = fx, .automation = p};
            frames += end - start;
        }
        uint64_t next = clock + jb_grid_tick(project, p->steps * JB_SUBSTEPS, p->steps);
        unsigned groups = mod_groups(p) & occupied;
        for (unsigned group = 1; group <= JB_GROUPS; group++) {
            if (!(groups & (1u << group)))
                continue;
            uint64_t start = (clock + 65535) >> 16, end = (next + 65535) >> 16;
            cache->regions[index++] = (FxRegion){.track = JB_PADS + group - 1,
                .start = start, .end = end, .clock = clock, .automation = p};
            frames += end - start;
        }
        clock = next;
    }
    if (frames > SIZE_MAX / (JB_CHANNELS * sizeof(float)))
        goto fail;
    size_t bytes = (size_t)frames * JB_CHANNELS * sizeof(float);
    if (bytes <= 32 * 1024 * 1024) {
        cache->pcm = calloc(1, bytes);
    } else {
        /* Long arrangements use anonymous temporary storage, like large samples. */
        FILE *file = tmpfile();
        if (!file)
            goto fail;
        if (!posix_fallocate(fileno(file), 0, (off_t)bytes)) {
            void *mapped = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fileno(file), 0);
            if (mapped != MAP_FAILED) {
                cache->pcm = mapped;
                cache->mapped_bytes = bytes;
            }
        }
        fclose(file);
    }
    if (!cache->pcm)
        goto fail;
    qsort(cache->regions, cache->count, sizeof *cache->regions, order_regions);

    float *pcm = cache->pcm;
    for (unsigned i = 0; i < cache->count; i++) {
        FxRegion *region = &cache->regions[i];
        if (!i || region->track != cache->regions[i - 1].track) {
            cache->first[region->track] = i;
            cache->used[cache->tracks++] = region->track;
        }
        cache->limit[region->track] = i + 1;
        region->pcm = pcm;
        pcm += (region->end - region->start) * JB_CHANNELS;
    }
    return cache;

fail:
    jb_free_fx_cache(cache);
    return NULL;
}

void jb_free_fx_cache(FxCache *cache)
{
    if (!cache)
        return;
    if (cache->mapped_bytes)
        munmap(cache->pcm, cache->mapped_bytes);
    else
        free(cache->pcm);
    free(cache->regions);
    free(cache);
}
