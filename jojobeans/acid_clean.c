#include "acid.h"
#include <math.h>

static float source_value(const Pad *sample, size_t index)
{
    return sample->precise ? sample->precise[index] : sample->pcm[index] / 32768.f;
}

float acid_sample_weight(const AcidPatch *patch)
{
    bool first = patch->oscillators[0] == ACID_SAMPLE, second = patch->oscillators[1] == ACID_SAMPLE;
    if (!first && !second)
        return 0;
    if ((first && second) || patch->oscillators[0] == ACID_OFF || patch->oscillators[1] == ACID_OFF)
        return 1.f;
    return first ? 1.f - patch->mix : patch->mix;
}

void acid_read_clean(const Pad *sample, bool loop_sample, double *position, float pitch, bool sustain, float stereo[2])
{
    stereo[0] = stereo[1] = 0;
    uint32_t length = jb_trim_frames(sample);
    if (!sample->pcm || !length)
        return;
    bool loop = loop_sample || sustain;
    if (loop && *position >= length)
        *position = fmod(*position, length);
    if (*position >= length)
        return;
    uint32_t at = (uint32_t)*position, next = at + 1;
    size_t a = (size_t)jb_trim_source_frame(sample, at) * JB_CHANNELS;
    size_t b = next < length ? (size_t)jb_trim_source_frame(sample, next) * JB_CHANNELS :
        loop ? (size_t)jb_trim_source_frame(sample, 0) * JB_CHANNELS : a;
    for (int channel = 0; channel < JB_CHANNELS; channel++) {
        float first = source_value(sample, a + channel), second = source_value(sample, b + channel);
        stereo[channel] = first + (second-first) * (float)(*position-at);
        if (sustain && !loop_sample && length >= 32) {
            unsigned fade = SDL_min(length/16, 64);
            double remaining = length-*position;
            if (remaining < fade) {
                float head = source_value(sample, (size_t)jb_trim_source_frame(sample, 0)*JB_CHANNELS+channel);
                stereo[channel] += (head-stereo[channel])*(1.f-(float)(remaining/fade));
            }
        }
    }
    *position += exp2f((pitch-sample->root)/12.f);
}

void acid_clean_voices(Acid *acid, float stereo[2])
{
    unsigned used = 0;
    for (unsigned i = 0; i < acid->slice_voice_count; i++) {
        AcidSliceVoice voice = acid->slice_voices[i];
        uint32_t length = voice.last-voice.first;
        if (!length)
            continue;
        if (voice.loop && voice.position >= length)
            voice.position = fmod(voice.position, length);
        uint32_t at = (uint32_t)voice.position;
        if (at >= length)
            continue;
        size_t a = (size_t)(voice.first+at)*JB_CHANNELS;
        size_t b = at+1 < length ? a+JB_CHANNELS : voice.loop ? (size_t)voice.first*JB_CHANNELS : a;
        for (int channel = 0; channel < JB_CHANNELS; channel++) {
            float first = source_value(&acid->patch.sample,a+channel);
            float next = source_value(&acid->patch.sample,b+channel);
            stereo[channel] += (first+(next-first)*(float)(voice.position-at))*voice.gain;
        }
        voice.position += voice.rate;
        voice.age++;
        if (voice.loop || voice.position < length)
            acid->slice_voices[used++] = voice;
    }
    acid->slice_voice_count = used;
}

typedef struct {
    const Pad *sample;
    uint32_t at;
} CleanSource;

static void source_render(void *context, float *stereo, size_t frames)
{
    CleanSource *source = context;
    for (size_t frame = 0; frame < frames; frame++) {
        size_t index = (size_t)jb_trim_source_frame(source->sample, source->at++) * JB_CHANNELS;
        for (int channel = 0; channel < JB_CHANNELS; channel++)
            stereo[frame*JB_CHANNELS+channel] = source_value(source->sample,index+channel);
    }
}

bool acid_export_clean_source(const char *path, const Pad *sample)
{
    CleanSource source = {.sample=sample};
    return sample->pcm && jb_wave_render_float(path,jb_trim_frames(sample),source_render,&source);
}
