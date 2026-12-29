#include "acid.h"

#include <math.h>
#include <string.h>

static const double pi = 3.14159265358979323846;

void acid_init(Acid *acid)
{
    *acid = (Acid){.step = -1, .last_note = -1, .automation_tick = -1, .touched_control = -1, .patch = {
        .oscillators = {ACID_SAW, ACID_OFF}, .bpm = 126, .step_count = ACID_PAGE_STEPS,
        .mix = .5f, .volume = 1.f, .controls = {
            [ACID_CUTOFF] = .48f, [ACID_RESONANCE] = .44f, [ACID_ENV] = .56f,
            [ACID_DECAY] = .34f, [ACID_GLIDE] = .37f, [ACID_ACCENT] = .58f}}};
    const int notes[] = {0, -1, 0, 12, -1, 7, 0, -1, 0, -1, 3, -1, 0, 10, 7, -1};
    for (int i = 0; i < ACID_PAGE_STEPS; i++)
        acid->patch.steps[i] = (AcidStep){
            .key = ACID_ROOT + SDL_max(0, notes[i]), .enabled = notes[i] >= 0,
            .slide = i == 2 || i == 13, .accent = i == 0 || i == 5 || i == 10};
    for (int i = ACID_PAGE_STEPS; i < ACID_STEPS; i++)
        acid->patch.steps[i].key = ACID_ROOT;
}

void acid_stop(Acid *acid)
{
    acid->playing = acid->active = false;
    acid->audition = false;
    acid->step = acid->last_note = -1;
    acid->automation_tick = acid->touched_control = -1;
    acid->amp = acid->env = acid->accent_env = 0;
    acid->filter[0] = acid->filter[1] = 0;
    acid->slice_voice_count = 0;
    acid->slice_filter[0] = acid->slice_filter[1] = 0;
}

void acid_start(Acid *acid)
{
    acid_stop(acid);
    acid->playing = true;
    acid->page_loop = 0;
    acid->frame = acid->boundary = 0;
    acid->control_phase = 0;
}

static uint64_t step_time(int bpm)
{
    return ((uint64_t)JB_RATE * 60 << 32) / (4 * bpm);
}

uint32_t acid_frames(const AcidPatch *patch)
{
    return acid_playback_frames(patch, 0);
}

uint32_t acid_playback_frames(const AcidPatch *patch, int page_loop)
{
    int steps = page_loop ? acid_page_length(patch, page_loop - 1) : patch->step_count;
    return (uint32_t)((step_time(patch->bpm) * steps + (UINT64_C(1) << 31)) >> 32);
}

uint32_t acid_step_frame(const AcidPatch *patch, unsigned elapsed_steps)
{
    return (uint32_t)((step_time(patch->bpm) * elapsed_steps + UINT32_MAX) >> 32);
}

int acid_page_length(const AcidPatch *patch, int page)
{
    if (page < 0 || page >= ACID_PAGES)
        return 0;
    if (patch->page_lengths[0])
        return patch->page_lengths[page];
    return SDL_clamp(patch->step_count - page * ACID_PAGE_STEPS, 0, ACID_PAGE_STEPS);
}

int acid_page_offset(const AcidPatch *patch, int page)
{
    int offset = 0;
    for (int i = 0; i < page; i++)
        offset += acid_page_length(patch, i);
    return offset;
}

static bool step_available(const AcidPatch *patch, int step)
{
    return step >= 0 && step % ACID_PAGE_STEPS < acid_page_length(patch, step / ACID_PAGE_STEPS);
}

int acid_transpose_notes(AcidPatch *patch, int semitones)
{
    if (!semitones)
        return 0;
    int count = 0;
    for (int i = 0; i < ACID_STEPS; i++) {
        if (!step_available(patch, i) || !patch->steps[i].enabled)
            continue;
        if (semitones < 12 - patch->steps[i].key || semitones > 95 - patch->steps[i].key)
            return -1;
        count++;
    }
    for (int i = 0; i < ACID_STEPS; i++)
        if (step_available(patch, i) && patch->steps[i].enabled)
            patch->steps[i].key += semitones;
    return count;
}

int acid_clamp_step(const AcidPatch *patch, int step)
{
    int page = SDL_clamp(step / ACID_PAGE_STEPS, 0, ACID_PAGES - 1);
    while (page && !acid_page_length(patch, page))
        page--;
    return SDL_clamp(step, page * ACID_PAGE_STEPS,
        page * ACID_PAGE_STEPS + acid_page_length(patch, page) - 1);
}

int acid_next_step(const AcidPatch *patch, int step)
{
    if (step < 0)
        return 0;
    int page = step / ACID_PAGE_STEPS;
    if (step % ACID_PAGE_STEPS + 1 < acid_page_length(patch, page))
        return step + 1;
    return acid_page_length(patch, page + 1) ? (page + 1) * ACID_PAGE_STEPS : 0;
}

static void set_page_lengths(AcidPair *pair, const uint8_t lengths[ACID_PAGES])
{
    int total = 0;
    for (int i = 0; i < ACID_PAGES; i++)
        total += lengths[i];
    for (int channel = 0; channel < 2; channel++) {
        AcidPatch *patch = &pair->channels[channel].patch;
        memcpy(patch->page_lengths, lengths, sizeof patch->page_lengths);
        patch->step_count = total;
    }
}

bool acid_set_page_length(AcidPair *pair, int page, int length)
{
    const AcidPatch *master = &pair->channels[0].patch;
    if (page < 0 || page >= ACID_PAGES || length < 0 || length > ACID_PAGE_STEPS ||
        (page && !acid_page_length(master, page - 1)) ||
        (!length && (!page || acid_page_length(master, page + 1))))
        return false;
    uint8_t lengths[ACID_PAGES];
    for (int i = 0; i < ACID_PAGES; i++)
        lengths[i] = i == page ? length : acid_page_length(master, i);
    set_page_lengths(pair, lengths);
    return true;
}

static void record_control(Acid *acid, int control, int tick, float value)
{
    AcidPatch *patch = &acid->patch;
    if (tick < 0 || !step_available(patch, tick / ACID_AUTOMATION_SUBSTEPS))
        return;
    unsigned bit = 1u << control;
    uint16_t *lane = patch->automation[control];
    if (!(patch->automated & bit))
        lane[0] = (uint16_t)(1 + lroundf(patch->controls[control] * 65534));
    lane[tick] = (uint16_t)(1 + lroundf(value * 65534));
    patch->automated |= bit;
}

void acid_set_control(Acid *acid, AcidControl control, float value)
{
    if (acid->playing && acid->automation_record)
        record_control(acid, control, acid->automation_tick, value);
    acid->patch.controls[control] = value;
    acid->automation_target[control] = value;
    acid->touched_control = control;
}

void acid_end_touch(Acid *acid)
{
    acid->touched_control = -1;
}

void acid_clear_automation(Acid *acid)
{
    memset(acid->patch.automation, 0, sizeof acid->patch.automation);
    acid->patch.automated = 0;
    memcpy(acid->automation_target, acid->patch.controls, sizeof acid->automation_target);
}

static float automation_value(const AcidPatch *patch, int control, int tick)
{
    if (patch->automated & (1u << control)) {
        const uint16_t *lane = patch->automation[control];
        for (int point = tick; point >= 0; point--)
            if (lane[point] && step_available(patch, point / ACID_AUTOMATION_SUBSTEPS))
                return (lane[point] - 1) / 65534.f;
    }
    return patch->controls[control];
}

static void copy_pages(AcidPatch *patch, int to, const AcidPatch *source, int from, int count)
{
    if (!count)
        return;
    memmove(patch->steps + to * ACID_PAGE_STEPS, source->steps + from * ACID_PAGE_STEPS,
        count * ACID_PAGE_STEPS * sizeof patch->steps[0]);
    int ticks = ACID_PAGE_STEPS * ACID_AUTOMATION_SUBSTEPS;
    for (int control = 0; control < ACID_CONTROLS; control++)
        memmove(patch->automation[control] + to * ticks, source->automation[control] + from * ticks,
            count * ticks * sizeof patch->automation[0][0]);
}

bool acid_copy_page(AcidPair *pair, int page)
{
    const AcidPatch *master = &pair->channels[0].patch;
    if (!acid_page_length(master, page) || acid_page_length(master, ACID_PAGES - 1))
        return false;
    int pages = acid_clamp_step(master, ACID_STEPS - 1) / ACID_PAGE_STEPS + 1;
    uint8_t lengths[ACID_PAGES] = {0};
    for (int i = 0; i <= pages; i++)
        lengths[i] = acid_page_length(master, i <= page ? i : i - 1);
    int ticks = ACID_PAGE_STEPS * ACID_AUTOMATION_SUBSTEPS;
    for (int channel = 0; channel < 2; channel++) {
        AcidPatch *patch = &pair->channels[channel].patch;
        copy_pages(patch, page + 2, patch, page + 1, pages - page - 1);
        copy_pages(patch, page + 1, patch, page, 1);
        for (int control = 0; control < ACID_CONTROLS; control++) {
            uint16_t *first = &patch->automation[control][(page + 1) * ticks];
            if ((patch->automated & (1u << control)) && !*first)
                *first = 1 + lroundf(automation_value(patch, control, page * ticks) * 65534);
        }
    }
    set_page_lengths(pair, lengths);
    if (pair->channels[0].playing) {
        int playing_page = pair->channels[0].page_loop - 1;
        acid_pair_start_page(pair, playing_page > page ? playing_page + 1 : playing_page);
    }
    return true;
}

bool acid_delete_page(AcidPair *pair, int page)
{
    const AcidPatch *master = &pair->channels[0].patch;
    if (!acid_page_length(master, page) || !acid_page_length(master, 1))
        return false;
    int last = acid_clamp_step(master, ACID_STEPS - 1) / ACID_PAGE_STEPS;
    uint8_t lengths[ACID_PAGES] = {0};
    for (int i = 0; i < last; i++)
        lengths[i] = acid_page_length(master, i < page ? i : i + 1);
    int ticks = ACID_PAGE_STEPS * ACID_AUTOMATION_SUBSTEPS;
    for (int channel = 0; channel < 2; channel++) {
        AcidPatch *patch = &pair->channels[channel].patch;
        copy_pages(patch, page, patch, page + 1, last - page);
        for (int i = 0; i < ACID_PAGE_STEPS; i++)
            patch->steps[last * ACID_PAGE_STEPS + i] = (AcidStep){.key = ACID_ROOT};
        patch->automated = 0;
        for (int control = 0; control < ACID_CONTROLS; control++) {
            uint16_t *lane = patch->automation[control];
            memset(lane + last * ticks, 0, ticks * sizeof *lane);
            for (int tick = 0; tick < ACID_STEPS * ACID_AUTOMATION_SUBSTEPS; tick++) {
                if (lane[tick]) {
                    patch->automated |= 1u << control;
                    break;
                }
            }
        }
    }
    set_page_lengths(pair, lengths);
    if (pair->channels[0].playing) {
        int playing_page = pair->channels[0].page_loop - 1;
        if (playing_page > page)
            playing_page--;
        acid_pair_start_page(pair, SDL_min(playing_page, last - 1));
    }
    return true;
}

int acid_page_after_move(int page, int from, int to)
{
    if (page == from)
        return to;
    if (from < page && page <= to)
        return page - 1;
    if (to <= page && page < from)
        return page + 1;
    return page;
}

bool acid_reorder_page(AcidPair *pair, int from, int to)
{
    const AcidPatch *master = &pair->channels[0].patch;
    if (from == to || !acid_page_length(master, from) || !acid_page_length(master, to))
        return false;

    uint8_t lengths[ACID_PAGES] = {0};
    for (int page = 0; page < ACID_PAGES; page++)
        lengths[page] = acid_page_length(master, acid_page_after_move(page, to, from));

    int ticks = ACID_PAGE_STEPS * ACID_AUTOMATION_SUBSTEPS;
    for (int channel = 0; channel < 2; channel++) {
        AcidPatch *patch = &pair->channels[channel].patch;
        AcidPatch before = *patch;
        int previous = -1;
        for (int page = 0; page < ACID_PAGES && lengths[page]; page++) {
            int source = acid_page_after_move(page, to, from);
            if (page != source)
                copy_pages(patch, page, &before, source, 1);
            // Keep inherited automation when a page has a different predecessor.
            if (previous != source - 1) {
                for (int control = 0; control < ACID_CONTROLS; control++) {
                    uint16_t *first = &patch->automation[control][page * ticks];
                    if ((before.automated & (1u << control)) && !*first)
                        *first = 1 + lroundf(automation_value(&before, control, source * ticks) * 65534);
                }
            }
            previous = source;
        }
    }
    set_page_lengths(pair, lengths);
    if (pair->channels[0].playing) {
        int playing_page = pair->channels[0].page_loop - 1;
        acid_pair_start_page(pair, acid_page_after_move(playing_page, from, to));
    }
    return true;
}

static void automation_clock(Acid *acid, uint64_t clock)
{
    int subdivision = (int)((clock - acid->step_start) * ACID_AUTOMATION_SUBSTEPS /
        (acid->boundary - acid->step_start));
    int tick = acid->step * ACID_AUTOMATION_SUBSTEPS + subdivision;
    if (tick == acid->automation_tick)
        return;
    int touched = acid->touched_control;
    if (touched >= 0 && acid->automation_record)
        record_control(acid, touched, tick, acid->patch.controls[touched]);
    for (int i = 0; i < ACID_CONTROLS; i++) {
        acid->automation_target[i] = touched == i ? acid->patch.controls[i] :
            automation_value(&acid->patch, i, tick);
        if (acid->automation_tick < 0)
            acid->live[i] = acid->automation_target[i];
    }
    acid->automation_tick = tick;
}

static int playback_next_step(const AcidPatch *patch, int step, int page_loop)
{
    if (!page_loop)
        return acid_next_step(patch, step);
    int page = page_loop - 1;
    int first = page * ACID_PAGE_STEPS;
    return step >= first && step + 1 < first + acid_page_length(patch, page) ? step + 1 : first;
}

static int slide_destination(const AcidPatch *patch, int source, int page_loop)
{
    if (!step_available(patch, source) ||
        (page_loop && source / ACID_PAGE_STEPS != page_loop - 1) ||
        !patch->steps[source].enabled || !patch->steps[source].slide)
        return -1;
    for (int destination = playback_next_step(patch, source, page_loop); destination != source;
         destination = playback_next_step(patch, destination, page_loop)) {
        if (patch->steps[destination].enabled)
            return destination;
    }
    return -1;
}

int acid_slide_destination(const AcidPatch *patch, int source)
{
    return slide_destination(patch, source, 0);
}

Pad acid_slice_sample(const AcidPatch *patch, unsigned slice)
{
    Pad sample = patch->sample;
    if (slice && slice <= patch->marker_count + 1) {
        if (slice > 1)
            sample.first = patch->markers[slice - 2];
        if (slice <= patch->marker_count)
            sample.last = patch->markers[slice - 1];
    }
    return sample;
}

AcidSampleEnd acid_sample_end(const AcidPatch *patch, unsigned override)
{
    return override ? (AcidSampleEnd)(override - 1) : patch->sample_end;
}

Pad acid_playback_sample(const AcidPatch *patch, unsigned slice, AcidSampleEnd end)
{
    Pad sample = acid_slice_sample(patch, slice);
    if (end == ACID_END_CONTINUE)
        sample.last = patch->sample.last;
    return sample;
}

bool acid_step_can_play_full(const AcidPatch *patch, const AcidStep *step)
{
    return patch->sample.pcm &&
        (patch->oscillators[0] == ACID_SAMPLE || patch->oscillators[1] == ACID_SAMPLE) &&
        (!step->slice || (patch->marker_count && step->slice <= patch->marker_count + 1));
}

unsigned acid_slice_at(const AcidPatch *patch, uint32_t frame)
{
    unsigned index = 0;
    while (index < patch->marker_count && patch->markers[index] <= frame)
        index++;
    return index + 1;
}

bool acid_add_marker(AcidPatch *patch, uint32_t frame)
{
    if (patch->marker_count >= ACID_SLICE_MARKERS ||
        frame <= patch->sample.first || frame >= patch->sample.last)
        return false;
    unsigned slice = acid_slice_at(patch, frame);
    unsigned index = slice - 1;
    if (index && patch->markers[index - 1] == frame)
        return false;
    memmove(&patch->markers[index + 1], &patch->markers[index],
        (patch->marker_count - index) * sizeof patch->markers[0]);
    patch->markers[index] = frame;
    patch->marker_count++;
    for (int i = 0; i < ACID_STEPS; i++)
        if (patch->steps[i].slice > slice)
            patch->steps[i].slice++;
    return true;
}

void acid_remove_marker(AcidPatch *patch, unsigned index)
{
    if (index >= patch->marker_count)
        return;
    patch->marker_count--;
    memmove(&patch->markers[index], &patch->markers[index + 1],
        (patch->marker_count - index) * sizeof patch->markers[0]);
    patch->markers[patch->marker_count] = 0;
    for (int i = 0; i < ACID_STEPS; i++) {
        if (!patch->marker_count) {
            if (patch->steps[i].slice)
                patch->steps[i].full_slice = false;
            patch->steps[i].slice = 0;
        } else if (patch->steps[i].slice >= index + 2)
            patch->steps[i].slice--;
    }
}

static void trigger_full_slice(Acid *acid, const AcidStep *note)
{
    const AcidPatch *patch = &acid->patch;
    bool a = patch->oscillators[0] == ACID_SAMPLE, b = patch->oscillators[1] == ACID_SAMPLE;
    if ((!a && !b) || !patch->sample.pcm)
        return;
    float mix = patch->oscillators[0] == ACID_OFF || patch->oscillators[1] == ACID_OFF || (a && b)
        ? 1.f : a ? 1.f - patch->mix : patch->mix;
    AcidSampleEnd end = acid_sample_end(patch, note->end_override);
    Pad sample = acid_playback_sample(patch, note->slice, end);
    if (sample.first >= sample.last)
        return;
    if (acid->slice_voice_count == JB_VOICES) {
        memmove(acid->slice_voices, acid->slice_voices + 1,
            (JB_VOICES - 1) * sizeof acid->slice_voices[0]);
        acid->slice_voice_count--;
    }
    acid->slice_voices[acid->slice_voice_count++] = (AcidSliceVoice){
        .first = sample.first, .last = sample.last,
        .loop = end == ACID_END_LOOP,
        .rate = exp2f((note->key - sample.root) / 12.f),
        .gain = mix * (patch->clean_sample ? (1.f + (note->accent ? .52f/.43f * patch->controls[ACID_ACCENT] : 0.f)) :
                      (.43f + (note->accent ? .52f * patch->controls[ACID_ACCENT] : 0.f)))};
}

static void advance(Acid *acid, uint64_t length)
{
    AcidPatch *patch = &acid->patch;
    int i = playback_next_step(patch, acid->step, acid->page_loop);
    AcidStep note = patch->steps[i];
    // A FULL loop belongs to its triggering step. Let its final pass finish
    // after the next boundary, without leaving an immortal looping voice.
    for (unsigned voice = 0; voice < acid->slice_voice_count; voice++)
        acid->slice_voices[voice].loop = false;
    int destination = slide_destination(patch, i, acid->page_loop);
    bool slide = note.enabled && slide_destination(patch, acid->last_note, acid->page_loop) == i;
    bool legato = slide && acid->active;
    bool same_slice = acid->last_note >= 0 && patch->steps[acid->last_note].slice == note.slice &&
        patch->steps[acid->last_note].full_slice == note.full_slice;
    bool slide_out = destination == playback_next_step(patch, i, acid->page_loop);
    acid->sample_link = note.enabled && ((slide && acid->target != (float)note.key) ||
        (destination >= 0 && note.key != patch->steps[destination].key));
    acid->step = i;
    acid->active = note.enabled;
    acid->accent_env = note.enabled && note.accent ? 1.f : 0.f;
    if (note.enabled) {
        if (note.full_slice && acid_step_can_play_full(patch, &note))
            trigger_full_slice(acid, &note);
        acid->last_note = i;
        acid->target = (float)note.key;
        if (slide) {
            acid->slide_from = acid->pitch;
            acid->slide_progress = acid->pitch == acid->target ? 1.f : 0.f;
        } else {
            acid->pitch = acid->target;
            acid->slide_progress = 1;
        }
        if (!legato || !same_slice || note.full_slice)
            acid->sample_pos = 0;
        if (!legato) {
            acid->phase[0] = acid->phase[1] = 0;
            acid->bank_pos[0] = acid->bank_pos[1] = 0;
            acid->env = 1;
        }
    }
    acid->step_start = acid->boundary;
    acid->gate = acid->boundary + (slide_out ? length : length * 3 / 4);
    acid->boundary += length;
}

static float blep(float t, float delta)
{
    if (t < delta) {
        t /= delta;
        return t + t - t * t - 1;
    }
    if (t > 1 - delta) {
        t = (t - 1) / delta;
        return t * t + t + t + 1;
    }
    return 0;
}

static float oscillator(AcidWave wave, float t, float delta, float sampled)
{
    switch (wave) {
    case ACID_SAW: return 2 * t - 1 - blep(t, delta);
    case ACID_SQUARE: return (t < .5f ? 1 : -1) + blep(t, delta) -
        blep(t < .5f ? t + .5f : t - .5f, delta);
    case ACID_TRIANGLE: return 1 - 4 * fabsf(t - .5f);
    case ACID_SINE: return sinf((float)(2 * pi) * t);
    case ACID_SAMPLE: return sampled;
    default: return 0;
    }
}

static float read_sample(const Pad *sample, bool loop_sample, double *position, float pitch, bool slide_sustain)
{
    uint32_t length = jb_trim_frames(sample);
    if (!sample->pcm || !length)
        return 0;
    bool loop = loop_sample || slide_sustain;
    if (loop && *position >= length)
        *position = fmod(*position, length);
    if (*position >= length)
        return 0;
    uint32_t at = (uint32_t)*position, next = at + 1;
    uint32_t a = jb_trim_source_frame(sample, at) * JB_CHANNELS;
    uint32_t b = next < length ? jb_trim_source_frame(sample, next) * JB_CHANNELS :
        loop ? jb_trim_source_frame(sample, 0) * JB_CHANNELS : a;
    float first = (sample->pcm[a] + sample->pcm[a + 1]) / 65536.f;
    float second = (sample->pcm[b] + sample->pcm[b + 1]) / 65536.f;
    float value = first + (second - first) * (float)(*position - at);
    if (slide_sustain && !loop_sample && length >= 32) {
        unsigned fade = SDL_min(length / 16, 64);
        double to_wrap = length - *position;
        if (to_wrap < fade) {
            uint32_t start = jb_trim_source_frame(sample, 0) * JB_CHANNELS;
            float head = (sample->pcm[start] + sample->pcm[start + 1]) / 65536.f;
            value += (head - value) * (1.f - (float)(to_wrap / fade));
        }
    }
    *position += exp2f((pitch - sample->root) / 12.f);
    return value;
}

static float lowpass(float state[2], float sample, float g, float damping)
{
    float band = (state[0] + g * (sample - state[1])) / (1 + g * (g + damping));
    float low = state[1] + g * band;
    state[0] = 2 * band - state[0];
    state[1] = 2 * low - state[1];
    return low;
}

static float render_full_slices(Acid *acid, float g, float damping)
{
    const int16_t *pcm = acid->patch.sample.pcm;
    float mix = 0;
    unsigned used = 0;
    for (unsigned i = 0; i < acid->slice_voice_count; i++) {
        AcidSliceVoice voice = acid->slice_voices[i];
        uint32_t length = voice.last - voice.first;
        if (!length)
            continue;
        if (voice.loop && voice.position >= length)
            voice.position = fmod(voice.position, length);
        uint32_t at = (uint32_t)voice.position;
        if (at >= length)
            continue;
        size_t a = (size_t)(voice.first + at) * JB_CHANNELS;
        size_t b = at + 1 < length ? a + JB_CHANNELS :
            voice.loop ? (size_t)voice.first * JB_CHANNELS : a;
        float first = (pcm[a] + pcm[a + 1]) / 65536.f;
        float second = (pcm[b] + pcm[b + 1]) / 65536.f;
        float level = first + (second - first) * (float)(voice.position - at);
        double edge = SDL_max(1.0, SDL_min(24.0, length / (4.0 * voice.rate)));
        double fade = SDL_min(1.0, SDL_min((voice.age + 1) / edge,
            voice.loop ? 1.0 : (length - voice.position) / (voice.rate * edge)));
        mix += level * voice.gain * (float)fade;
        voice.age++;
        voice.position += voice.rate;
        if (voice.loop || voice.position < length)
            acid->slice_voices[used++] = voice;
    }
    acid->slice_voice_count = used;
    return lowpass(acid->slice_filter, mix, g, damping);
}

void acid_render(void *context, float *stereo, size_t frames)
{
    Acid *acid = context;
    const AcidPatch *patch = &acid->patch;
    uint64_t length = step_time(patch->bpm);
    float decay = 0, glide = 0, damping = 0;
    bool sample_on = patch->oscillators[0] == ACID_SAMPLE || patch->oscillators[1] == ACID_SAMPLE;
    const AcidStep *last = acid->last_note < 0 ? NULL : &patch->steps[acid->last_note];
    AcidSampleEnd sequence_end = acid_sample_end(patch, last ? last->end_override : 0);
    Pad sequence_sample = acid_playback_sample(patch, last ? last->slice : 0, sequence_end);
    AcidSampleEnd audition_end = acid_sample_end(patch, acid->audition_end_override);
    Pad audition_sample = acid_playback_sample(patch, acid->audition_slice, audition_end);
    uint32_t audition_length = jb_trim_frames(&audition_sample);
    for (size_t i = 0; i < frames; i++) {
        float output = 0;
        float clean[2] = {0};
        if (acid->playing) {
            uint64_t clock = acid->frame << 32;
            bool next_note = clock >= acid->boundary;
            if (next_note) {
                // Keep the fixed-point clock bounded across long live sessions.
                int first = acid->page_loop ? (acid->page_loop - 1) * ACID_PAGE_STEPS : 0;
                if (acid->step >= 0 && playback_next_step(patch, acid->step, acid->page_loop) == first) {
                    uint64_t origin = (acid->boundary >> 32) << 32;
                    acid->frame -= origin >> 32;
                    acid->boundary -= origin;
                    clock -= origin;
                }
                advance(acid, length);
                if (acid->last_note >= 0) {
                    last = &patch->steps[acid->last_note];
                    sequence_end = acid_sample_end(patch, last->end_override);
                    if (sample_on)
                        sequence_sample = acid_playback_sample(patch, last->slice, sequence_end);
                }
            }
            if (!acid->control_phase) {
                automation_clock(acid, clock);
                for (int control = 0; control < ACID_CONTROLS; control++)
                    acid->live[control] += (acid->automation_target[control] - acid->live[control]) * .06f;
            }
            if (i == 0 || !acid->control_phase || next_note) {
                decay = expf(-1.f / (JB_RATE * (.035f + acid->live[ACID_DECAY] * .68f)));
                float gate_seconds = (float)(acid->gate - acid->step_start) / (4294967296.f * JB_RATE);
                float longest_glide = SDL_min(.109f, gate_seconds * .9f);
                glide = 1.f / (JB_RATE * (.004f + acid->live[ACID_GLIDE] * (longest_glide - .004f)));
                damping = 1.7f - 1.54f * acid->live[ACID_RESONANCE];
            }
            acid->control_phase = (acid->control_phase + 1) % 16;
            bool full_slice = last && last->full_slice && acid_step_can_play_full(patch, last);
            bool gated = acid->active && clock < acid->gate;
            bool accent = patch->steps[acid->step].accent;
            float accent_amount = acid->live[ACID_ACCENT];
            float accent_filter = acid->accent_env * accent_amount * 2.65f;
            float note_level = .43f + (accent ? .52f * accent_amount : 0.f);
            float goal = gated ? note_level : 0;
            acid->amp += (goal - acid->amp) * (goal > acid->amp ? .03f : .008f);
            acid->env *= decay;
            acid->accent_env *= .99965f;
            if (acid->slide_progress < 1.f) {
                acid->slide_progress = SDL_min(1.f, acid->slide_progress + glide);
                acid->pitch = acid->slide_from + (acid->target - acid->slide_from) * acid->slide_progress;
            }
            float delta = 440 * exp2f((acid->pitch - 69) / 12.f) / JB_RATE;
            float sampled = sample_on && !full_slice && !patch->clean_sample ? read_sample(&sequence_sample, sequence_end == ACID_END_LOOP,
                &acid->sample_pos, acid->pitch, sequence_end != ACID_END_CONTINUE &&
                (!last || last->end_override != ACID_END_STOP + 1) &&
                acid->sample_link && clock < acid->gate) : 0;
            float voices[2];
            for (int osc = 0; osc < 2; osc++) {
                AcidWave wave = patch->oscillators[osc];
                float increment = delta * (osc ? 1.004f : 1);
                // FigLib sources are recorded at the sequencer's base note (C2).
                voices[osc] = wave > ACID_SAMPLE ?
                    acid_bank_sample(wave, &acid->bank_pos[osc], increment * (JB_RATE / 65.40639f)) :
                    oscillator(wave, acid->phase[osc], delta, sampled);
                acid->phase[osc] += increment;
                acid->phase[osc] -= floorf(acid->phase[osc]);
            }
            float a = voices[0], b = voices[1];
            float signal = patch->oscillators[1] == ACID_OFF ? a :
                patch->oscillators[0] == ACID_OFF ? b : a + (b - a) * patch->mix;
            float cutoff = 60 * exp2f(SDL_min(7.4f, acid->live[ACID_CUTOFF] * 6.8f +
                acid->env * acid->live[ACID_ENV] * 3.4f + accent_filter));
            float g = tanf((float)pi * cutoff / JB_RATE);
            float value = lowpass(acid->filter, signal, g, damping) * acid->amp;
            if (!patch->clean_sample && (acid->slice_voice_count || fabsf(acid->slice_filter[0]) + fabsf(acid->slice_filter[1]) > .00001f))
                value += render_full_slices(acid, g, damping);
            value *= 1.45f;
            output = value / (1 + fabsf(value));
            if (patch->clean_sample && sample_on) {
                if (!full_slice) {
                    float raw[2];
                    acid_read_clean(&sequence_sample, sequence_end == ACID_END_LOOP, &acid->sample_pos, acid->pitch,
                        sequence_end != ACID_END_CONTINUE && (!last || last->end_override != ACID_END_STOP + 1) &&
                        acid->sample_link && clock < acid->gate, raw);
                    float level = gated ? acid_sample_weight(patch) * (1.f + (accent ? .52f/.43f * accent_amount : 0.f)) : 0.f;
                    clean[0] += raw[0] * level;
                    clean[1] += raw[1] * level;
                }
                acid_clean_voices(acid, clean);
            }
            acid->frame++;
        }
        if (acid->audition) {
            bool loop_sample = audition_end == ACID_END_LOOP;
            if (!audition_length || (!loop_sample && acid->audition_pos >= audition_length)) {
                acid->audition = false;
            } else {
                if (patch->clean_sample) {
                    output = 0;
                    acid_read_clean(&audition_sample, loop_sample, &acid->audition_pos,
                        (float)audition_sample.root, false, clean);
                } else
                    output = read_sample(&audition_sample, loop_sample, &acid->audition_pos,
                        (float)audition_sample.root, false) * .55f;
            }
        }
        stereo[i * 2] = output + clean[0];
        stereo[i * 2 + 1] = output + clean[1];
    }
}

void acid_pair_init(AcidPair *pair)
{
    for (int channel = 0; channel < 2; channel++)
        acid_init(&pair->channels[channel]);
    AcidPatch *b = &pair->channels[1].patch;
    b->oscillators[0] = ACID_OFF;
    for (int i = 0; i < ACID_STEPS; i++)
        b->steps[i] = (AcidStep){.key = ACID_ROOT};
}

void acid_pair_clear(AcidPair *pair)
{
    for (int channel = 0; channel < 2; channel++)
        jb_clear(&pair->channels[channel].patch.sample);
    acid_pair_init(pair);
    for (int i = 0; i < ACID_STEPS; i++)
        pair->channels[0].patch.steps[i] = (AcidStep){.key = ACID_ROOT};
}

void acid_pair_start(AcidPair *pair)
{
    for (int channel = 0; channel < 2; channel++)
        acid_start(&pair->channels[channel]);
}

void acid_pair_start_page(AcidPair *pair, int page)
{
    acid_pair_start(pair);
    if (acid_page_length(&pair->channels[0].patch, page))
        for (int channel = 0; channel < 2; channel++)
            pair->channels[channel].page_loop = page + 1;
}

void acid_pair_stop(AcidPair *pair)
{
    for (int channel = 0; channel < 2; channel++)
        acid_stop(&pair->channels[channel]);
}

void acid_pair_snapshot(const AcidPair *pair, AcidProject *project)
{
    for (int channel = 0; channel < 2; channel++)
        project->channels[channel] = pair->channels[channel].patch;
}

void acid_mix_channels(const AcidPair *pair, float *left, const float *right, size_t frames)
{
    float left_volume = pair->channels[0].patch.volume;
    float right_volume = pair->channels[1].patch.volume;
    for (size_t i = 0; i < frames * JB_CHANNELS; i++) {
        float sample = left[i] * left_volume + right[i] * right_volume;
        left[i] = pair->channels[0].patch.clean_sample || pair->channels[1].patch.clean_sample ? sample : SDL_clamp(sample, -1.f, 1.f);
    }
}

void acid_pair_render(void *context, float *stereo, size_t frames)
{
    AcidPair *pair = context;
    Acid *a = &pair->channels[0], *b = &pair->channels[1];
    bool playing = a->playing || b->playing;
    bool audition_b = b->audition;
    for (size_t start = 0; start < frames;) {
        float other[512 * JB_CHANNELS];
        size_t count = SDL_min(frames - start, 512);
        float *out = stereo + start * JB_CHANNELS;
        acid_render(a, out, count);
        acid_render(b, other, count);
        if (playing) {
            acid_mix_channels(pair, out, other, count);
        } else {
            const float *preview = audition_b ? other : out;
            float level = audition_b ? b->patch.volume : a->patch.volume;
            for (size_t i = 0; i < count * JB_CHANNELS; i++)
                out[i] = preview[i] * level;
        }
        start += count;
    }
}
