#define _POSIX_C_SOURCE 200809L
#include "acid.h"

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static uint32_t little(const unsigned char *bytes, unsigned size)
{
    uint32_t value = 0;
    for (unsigned i = 0; i < size; i++)
        value |= (uint32_t)bytes[i] << (8 * i);
    return value;
}

static void sample_info(Pad *pad, uint32_t frames, const char *path)
{
    pad->frames = pad->last = frames;
    pad->gain = 1;
    pad->release = .08f;
    pad->root = JB_C4;
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    const char *extension = strrchr(name, '.');
    int shown = extension && extension != name ? (int)(extension - name) : (int)strlen(name);
    snprintf(pad->name, sizeof pad->name, "%.*s", shown, name);
}

/* Stream ordinary PCM WAVs so large imports don't require a second copy in RAM. */
static bool stream_wave(FILE *file, Pad *pad, const char *path, bool *recognized, bool precise)
{
    if (fseeko(file, 0, SEEK_END))
        return false;
    off_t file_end = ftello(file);
    rewind(file);
    unsigned char header[40];
    if (fread(header, 1, 12, file) != 12 || memcmp(header, "RIFF", 4) ||
        memcmp(header + 8, "WAVE", 4))
        return false;
    off_t end = (off_t)little(header + 4, 4) + 8;
    if (end > file_end)
        return false;

    unsigned channels = 0, bits = 0, rate = 0, block = 0, type = 0;
    off_t data = 0;
    uint32_t length = 0;
    while (ftello(file) <= end - 8 && fread(header, 1, 8, file) == 8) {
        uint32_t size = little(header + 4, 4);
        off_t position = ftello(file);
        if ((uint64_t)size > (uint64_t)(end - position))
            return false;
        if (!memcmp(header, "fmt ", 4) && size >= 16) {
            size_t count = size < sizeof header ? size : sizeof header;
            if (fread(header, 1, count, file) != count)
                return false;
            type = little(header, 2);
            channels = little(header + 2, 2);
            rate = little(header + 4, 4);
            block = little(header + 12, 2);
            bits = little(header + 14, 2);
            if (type == 0xfffe && count >= 40)
                type = little(header + 24, 2);
        } else if (!memcmp(header, "data", 4)) {
            data = position;
            length = size;
        }
        if (data && type)
            break;
        if (fseeko(file, position + size + (size % 2), SEEK_SET))
            return false;
    }

    SDL_AudioFormat format = 0;
    if (type == 1 && bits == 8) format = AUDIO_U8;
    if (type == 1 && bits == 16) format = AUDIO_S16LSB;
    if (type == 1 && (bits == 24 || bits == 32)) format = AUDIO_S32LSB;
    if (type == 3 && bits == 32) format = AUDIO_F32LSB;
    if (!format || !data || rate < 8000 || rate > 192000 || channels < 1 || channels > 8 ||
        block != channels * (bits / 8) || length < block || fseeko(file, data, SEEK_SET))
        return false;
    *recognized = true;

    uint64_t frames = ((uint64_t)(length / block) * JB_RATE + rate - 1) / rate;
    if (frames > JB_RIFF_FRAMES || !jb_pcm_allocate(pad, (uint32_t)frames))
        return false;
    if (precise && !jb_precise_allocate(pad, (uint32_t)frames)) {
        jb_clear(pad);
        return false;
    }

#if SDL_BYTEORDER == SDL_LIL_ENDIAN
    if (format == AUDIO_S16LSB && channels == JB_CHANNELS && rate == JB_RATE) {
        if (fread(pad->pcm, JB_PCM_FRAME_BYTES, frames, file) != frames) {
            jb_clear(pad);
            return false;
        }
        if (precise)
            for (size_t i = 0; i < frames * JB_CHANNELS; i++)
                pad->precise[i] = pad->pcm[i] / 32768.f;
        sample_info(pad, (uint32_t)frames, path);
        return true;
    }
    if (precise && format == AUDIO_F32LSB && channels == JB_CHANNELS && rate == JB_RATE) {
        bool ok = fread(pad->precise, JB_CHANNELS * sizeof(float), frames, file) == frames;
        for (size_t i = 0; ok && i < frames * JB_CHANNELS; i++) {
            float value = pad->precise[i];
            ok = isfinite(value);
            pad->pcm[i] = (int16_t)lrintf(SDL_clamp(value, -1.f, 32767.f/32768.f) * 32768.f);
        }
        if (!ok) {
            jb_clear(pad);
            return false;
        }
        sample_info(pad, (uint32_t)frames, path);
        return true;
    }
#endif

    SDL_AudioStream *convert = SDL_NewAudioStream(format, channels, (int)rate,
        precise ? AUDIO_F32SYS : AUDIO_S16SYS, JB_CHANNELS, JB_RATE);
    if (!convert) {
        jb_clear(pad);
        return false;
    }
    uint32_t remaining = length / block;
    uint32_t used = 0;
    bool ok = true;
    while (remaining && ok) {
        unsigned char input[4096 * 32], widened[4096 * 32];
        uint32_t take = remaining < 4096 ? remaining : 4096;
        ok = fread(input, block, take, file) == take;
        if (!ok)
            break;
        const void *chunk = input;
        int bytes = (int)(take * block);
        if (bits == 24) {
            for (uint32_t i = 0; i < take * channels; i++) {
                widened[i * 4] = 0;
                memcpy(widened + i * 4 + 1, input + i * 3, 3);
            }
            chunk = widened;
            bytes = (int)(take * channels * 4);
        }
        ok = SDL_AudioStreamPut(convert, chunk, bytes) == 0;
        remaining -= take;
        if (ok && !remaining)
            ok = SDL_AudioStreamFlush(convert) == 0;
        int available = SDL_AudioStreamAvailable(convert);
        size_t frame_bytes = precise ? JB_CHANNELS * sizeof(float) : JB_PCM_FRAME_BYTES;
        uint64_t room = (frames - used) * frame_bytes;
        if (available < 0)
            ok = false;
        int get = available > 0 && (uint64_t)available > room ? (int)room : available;
        if (ok && get > 0) {
            void *target = precise ? (void *)(pad->precise + (size_t)used * JB_CHANNELS) :
                (void *)(pad->pcm + (size_t)used * JB_CHANNELS);
            int copied = SDL_AudioStreamGet(convert, target, get);
            ok = copied >= 0;
            if (ok)
                used += (uint32_t)(copied / frame_bytes);
        }
    }
    SDL_FreeAudioStream(convert);
    if (!ok || !used) {
        jb_clear(pad);
        return false;
    }
    if (precise)
        for (size_t i = 0; i < (size_t)used * JB_CHANNELS; i++) {
            if (!isfinite(pad->precise[i])) {
                jb_clear(pad);
                return false;
            }
            pad->pcm[i] = (int16_t)lrintf(SDL_clamp(pad->precise[i], -1.f, 32767.f/32768.f) * 32768.f);
        }
    sample_info(pad, used, path);
    return true;
}

bool jb_wave_read_precise(const char *path, Pad *pad)
{
    FILE *file = fopen(path, "rb");
    if (!file)
        return false;
    bool recognized = false;
    bool ok = stream_wave(file, pad, path, &recognized, true);
    fclose(file);
    return recognized ? ok : jb_wave_read(path, pad);
}

bool jb_wave_read(const char *path, Pad *pad)
{
    FILE *file = fopen(path, "rb");
    if (!file)
        return false;
    bool recognized = false;
    bool streamed = stream_wave(file, pad, path, &recognized, false);
    fclose(file);
    if (recognized)
        return streamed;

    SDL_SetHint(SDL_HINT_WAVE_RIFF_CHUNK_SIZE, "force");
    SDL_AudioSpec input;
    Uint8 *data;
    Uint32 bytes;
    if (!SDL_LoadWAV(path, &input, &data, &bytes))
        return false;
    SDL_AudioCVT cvt;
    int result = SDL_BuildAudioCVT(&cvt, input.format, input.channels, input.freq,
        AUDIO_S16SYS, JB_CHANNELS, JB_RATE);
    if (result < 0 || bytes > (unsigned)INT_MAX / cvt.len_mult) {
        SDL_FreeWAV(data);
        return false;
    }
    cvt.len = (int)bytes;
    cvt.buf = malloc((size_t)bytes * cvt.len_mult);
    if (!cvt.buf) {
        SDL_FreeWAV(data);
        return false;
    }
    memcpy(cvt.buf, data, bytes);
    SDL_FreeWAV(data);
    if (SDL_ConvertAudio(&cvt) < 0 || cvt.len_cvt < 4) {
        free(cvt.buf);
        return false;
    }
    uint32_t frames = (uint32_t)cvt.len_cvt / JB_PCM_FRAME_BYTES;
    if (!jb_pcm_adopt(pad, cvt.buf, 0)) {
        free(cvt.buf);
        return false;
    }
    sample_info(pad, frames, path);
    return true;
}

typedef struct {
    FILE *file;
    char *path;
    bool ok;
} Output;

static Output open_output(const char *path)
{
    Output output = {0};
    output.path = malloc(strlen(path) + sizeof ".tmp.XXXXXX");
    if (!output.path)
        return output;
    sprintf(output.path, "%s.tmp.XXXXXX", path);
    int fd = mkstemp(output.path);
    if (fd >= 0) {
        output.file = fdopen(fd, "wb");
        if (!output.file)
            close(fd);
    }
    output.ok = output.file != NULL;
    return output;
}

static void put_data(Output *output, const void *data, size_t bytes)
{
    if (output->ok)
        output->ok = fwrite(data, 1, bytes, output->file) == bytes;
}

static void put_int(Output *output, uint32_t value, int size)
{
    unsigned char bytes[] = {value, value >> 8, value >> 16, value >> 24};
    put_data(output, bytes, size);
}

static bool finish_output(Output *output, const char *path)
{
    if (output->file && fclose(output->file))
        output->ok = false;
    if (output->ok)
        output->ok = rename(output->path, path) == 0;
    if (output->path) {
        if (!output->ok)
            unlink(output->path);
        free(output->path);
    }
    return output->ok;
}

static void put_pcm(Output *output, const int16_t *pcm, size_t samples)
{
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
    put_data(output, pcm, samples * sizeof *pcm);
#else
    for (size_t i = 0; i < samples; i++)
        put_int(output, (uint16_t)pcm[i], 2);
#endif
}

bool jb_wave_render(const char *path, uint64_t duration, JbRender render, void *context)
{
    if (duration > JB_RIFF_FRAMES)
        return false;
    Output out = open_output(path);
    if (!out.ok)
        return finish_output(&out, path);
    uint32_t frames = (uint32_t)duration;
    uint32_t bytes = frames * 4;
    put_data(&out, "RIFF", 4);
    put_int(&out, bytes + 36, 4);
    put_data(&out, "WAVEfmt ", 8);
    put_int(&out, 16, 4);
    put_int(&out, 1, 2);
    put_int(&out, JB_CHANNELS, 2);
    put_int(&out, JB_RATE, 4);
    put_int(&out, JB_RATE * 4, 4);
    put_int(&out, 4, 2);
    put_int(&out, 16, 2);
    put_data(&out, "data", 4);
    put_int(&out, bytes, 4);

    for (uint32_t i = 0; i < frames && out.ok;) {
        float block[512 * JB_CHANNELS];
        int16_t pcm[512 * JB_CHANNELS];
        uint32_t count = frames - i < 512 ? frames - i : 512;
        render(context, block, count);
        for (uint32_t j = 0; j < count * JB_CHANNELS; j++)
            pcm[j] = (int16_t)lrintf(block[j] * 32767);
        put_pcm(&out, pcm, count * JB_CHANNELS);
        i += count;
    }
    return finish_output(&out, path);
}

bool jb_wave_render_float(const char *path, uint64_t duration, JbRender render, void *context)
{
    if (!duration || duration > (UINT32_MAX - 36U) / (JB_CHANNELS * sizeof(float)))
        return false;
    Output out = open_output(path);
    uint32_t frames = (uint32_t)duration, bytes = frames * JB_CHANNELS * sizeof(float);
    put_data(&out, "RIFF", 4); put_int(&out, bytes + 36, 4);
    put_data(&out, "WAVEfmt ", 8); put_int(&out, 16, 4);
    put_int(&out, 3, 2); put_int(&out, JB_CHANNELS, 2);
    put_int(&out, JB_RATE, 4); put_int(&out, JB_RATE * JB_CHANNELS * sizeof(float), 4);
    put_int(&out, JB_CHANNELS * sizeof(float), 2); put_int(&out, 32, 2);
    put_data(&out, "data", 4); put_int(&out, bytes, 4);
    for (uint32_t i = 0; i < frames && out.ok;) {
        float block[512 * JB_CHANNELS];
        uint32_t count = SDL_min(512, frames - i);
        render(context, block, count);
        for (uint32_t sample = 0; sample < count * JB_CHANNELS; sample++)
            if (!isfinite(block[sample]))
                out.ok = false;
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
        put_data(&out, block, count * JB_CHANNELS * sizeof(float));
#else
        for (uint32_t sample = 0; sample < count * JB_CHANNELS; sample++) {
            uint32_t bits;
            memcpy(&bits, &block[sample], sizeof bits);
            put_int(&out, bits, 4);
        }
#endif
        i += count;
    }
    return finish_output(&out, path);
}

static void render_sampler(void *context, float *stereo, size_t frames)
{
    jb_render(context, stereo, frames);
}

bool jb_wave_write(const char *path, Engine *engine, int pattern, bool song, int index, bool keep_tails)
{
    if (index >= 0 && !engine->project.pads[index].pcm)
        return false;
    uint64_t duration;
    const Project *project = &engine->project;
    if (index >= 0) {
        const Pad *pad = &project->pads[index];
        duration = jb_full_note_frames(pad, pad->root);
        jb_stop(engine);
        jb_trigger_full(engine, index, pad->root, 127);
    } else {
        duration = jb_sequence_frames(project, pattern, song, keep_tails);
        jb_start(engine, pattern, song, false);
    }
    if (keep_tails && project->echo > .001f)
        duration += (uint32_t)(JB_RATE * 120 / project->bpm);
    bool ok = jb_wave_render(path, duration, render_sampler, engine);
    jb_stop(engine);
    return ok;
}

static uint32_t quantize(float value)
{
    return (uint32_t)lroundf(value * 10000);
}

static void put_fx_curve(Output *out, const StepFx *fx)
{
    put_int(out, fx->smooth, 1);
    put_int(out, fx->count, 1);
    put_data(out, fx->effect, sizeof fx->effect);
    put_data(out, fx->parameter, sizeof fx->parameter);
    for (int m = 0; m < fx->count; m++) {
        uint32_t bits;
        memcpy(&bits, &fx->points[m].value, sizeof bits);
        put_int(out, fx->points[m].time, 2);
        put_int(out, bits, 4);
    }
}

bool jb_save(const char *path, const Project *project)
{
    Output out = open_output(path);
    bool wrapped_trim = false;
    bool fine_grid = false, step_fx = false, modulation = false;
    for (int i = 0; i < JB_PADS; i++)
        if (project->pads[i].first > project->pads[i].last)
            wrapped_trim = true;
    for (int i = 0; i < JB_PADS; i++)
        modulation |= project->pad_group[i] != 0;
    for (int i = 0; i < JB_PATTERNS; i++) {
        const Pattern *p = &project->patterns[i];
        modulation |= p->lane_count > 0;
        step_fx |= p->fx_count > 0;
        if (p->steps > 32 || p->count > 64)
            fine_grid = true;
        for (int n = 0; n < p->count && !fine_grid; n++)
            if (p->notes[n].step % JB_SUBSTEPS || p->notes[n].length % JB_SUBSTEPS)
                fine_grid = true;
    }
    step_fx |= modulation;
    fine_grid |= step_fx;
    put_data(&out, modulation ? "JBS7" : step_fx ? "JBS6" : fine_grid ? "JBS5" : wrapped_trim ? "JBS4" : "JBS3", 4);
    put_int(&out, project->bpm, 2);
    put_int(&out, project->swing, 1);
    put_int(&out, quantize(project->filter), 2);
    put_int(&out, quantize(project->echo), 2);
    put_int(&out, quantize(project->crush), 2);
    put_int(&out, quantize(project->master), 2);
    put_int(&out, quantize(project->highpass), 2);
    put_int(&out, quantize(project->ring), 2);
    put_int(&out, project->song_length, 1);
    put_data(&out, project->song, project->song_length);
    if (modulation)
        put_data(&out, project->pad_group, sizeof project->pad_group);

    for (int i = 0; i < JB_PATTERNS; i++) {
        const Pattern *p = &project->patterns[i];
        put_int(&out, p->steps, 1);
        put_int(&out, p->count, fine_grid ? 2 : 1);
        for (int n = 0; n < p->count; n++) {
            Note note = p->notes[n];
            put_int(&out, note.pad, 1);
            put_int(&out, note.key, 1);
            put_int(&out, fine_grid ? note.step : note.step / JB_SUBSTEPS, fine_grid ? 2 : 1);
            put_int(&out, fine_grid ? note.length : note.length / JB_SUBSTEPS, fine_grid ? 2 : 1);
            put_int(&out, note.velocity, 1);
        }
        if (step_fx) {
            put_int(&out, p->fx_count, 2);
            for (int i = 0; i < p->fx_count; i++) {
                const StepFx *fx = &p->effects[i];
                put_int(&out, fx->step, 2);
                put_int(&out, fx->pad, 1);
                put_int(&out, fx->span, 1);
                put_fx_curve(&out, fx);
            }
        }
        if (modulation) {
            put_int(&out, p->lane_count, 1);
            for (int i = 0; i < p->lane_count; i++) {
                put_int(&out, p->lanes[i].group, 1);
                put_fx_curve(&out, &p->lanes[i].curve);
            }
        }
    }

    for (int i = 0; i < JB_PADS; i++) {
        const Pad *pad = &project->pads[i];
        put_int(&out, pad->frames, 4);
        if (!pad->frames)
            continue;
        put_int(&out, pad->first, 4);
        put_int(&out, pad->last, 4);
        put_int(&out, quantize(pad->gain), 2);
        put_int(&out, quantize(pad->pan + 1), 2);
        put_int(&out, quantize(pad->attack), 2);
        put_int(&out, quantize(pad->release), 2);
        put_int(&out, pad->root, 1);
        put_int(&out, pad->tune + 24, 1);
        put_int(&out, pad->reverse | (pad->loop << 1) | (pad->gated << 2), 1);
        put_data(&out, pad->name, sizeof pad->name);
        put_pcm(&out, pad->pcm, pad->frames * JB_CHANNELS);
    }
    return finish_output(&out, path);
}

typedef struct {
    FILE *file;
    bool ok;
} Input;

static void get_data(Input *input, void *buffer, size_t size)
{
    if (input->ok)
        input->ok = fread(buffer, 1, size, input->file) == size;
}

static uint32_t get_int(Input *input, int size)
{
    unsigned char bytes[4] = {0};
    get_data(input, bytes, size);
    uint32_t result = 0;
    for (int i = 0; i < size; i++)
        result |= (uint32_t)bytes[i] << (8 * i);
    return result;
}

static void get_pcm(Input *input, int16_t *pcm, size_t samples)
{
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
    get_data(input, pcm, samples * sizeof *pcm);
#else
    for (size_t i = 0; input->ok && i < samples; i++)
        pcm[i] = (int16_t)get_int(input, 2);
#endif
}

static float get_param(Input *input, float maximum)
{
    float value = get_int(input, 2) / 10000.f;
    if (value > maximum)
        input->ok = false;
    return value;
}

static void get_fx_curve(Input *in, StepFx *fx)
{
    unsigned smooth = get_int(in, 1);
    fx->smooth = smooth == 1;
    fx->count = get_int(in, 1);
    get_data(in, fx->effect, sizeof fx->effect);
    get_data(in, fx->parameter, sizeof fx->parameter);
    if (smooth > 1 || fx->count > JB_FX_POINTS) {
        in->ok = false;
        return;
    }
    for (int j = 0; in->ok && j < fx->count; j++) {
        fx->points[j].time = get_int(in, 2);
        uint32_t bits = get_int(in, 4);
        memcpy(&fx->points[j].value, &bits, sizeof bits);
    }
}

static void load_step_fx(Input *in, Pattern *pattern)
{
    unsigned count = get_int(in, 2);
    if (count > JB_STEP_FX)
        in->ok = false;
    for (unsigned i = 0; in->ok && i < count; i++) {
        StepFx fx = {0};
        fx.step = get_int(in, 2);
        fx.pad = get_int(in, 1);
        fx.span = get_int(in, 1);
        get_fx_curve(in, &fx);
        if (in->ok && !jb_set_step_fx(pattern, -1, &fx))
            in->ok = false;
    }
}

static void load_modulation(Input *in, Pattern *pattern)
{
    unsigned count = get_int(in, 1);
    if (count > JB_LANES)
        in->ok = false;
    for (unsigned i = 0; in->ok && i < count; i++) {
        ModLane lane = {.group = get_int(in, 1)};
        get_fx_curve(in, &lane.curve);
        if (in->ok && !jb_set_mod_lane(pattern, -1, &lane))
            in->ok = false;
    }
}

bool jb_load(const char *path, Project *project)
{
    Input in = {.file = fopen(path, "rb"), .ok = true};
    if (!in.file)
        return false;
    Project result = {0};
    char magic[4] = {0};
    get_data(&in, magic, sizeof magic);
    bool legacy = memcmp(magic, "JBS1", 4) == 0;
    bool modulation = memcmp(magic, "JBS7", 4) == 0;
    bool step_fx = modulation || memcmp(magic, "JBS6", 4) == 0;
    bool fine_grid = step_fx || memcmp(magic, "JBS5", 4) == 0;
    bool wrapped_trim = fine_grid || memcmp(magic, "JBS4", 4) == 0;
    bool full_notes = wrapped_trim || memcmp(magic, "JBS3", 4) == 0;
    if (!legacy && !full_notes && memcmp(magic, "JBS2", 4))
        in.ok = false;
    result.bpm = (int)get_int(&in, 2);
    result.swing = (int)get_int(&in, 1);
    result.filter = get_param(&in, 1);
    result.echo = get_param(&in, 1);
    result.crush = get_param(&in, 1);
    result.master = legacy ? 1 : get_param(&in, 1);
    result.highpass = legacy ? 0 : get_param(&in, 1);
    result.ring = legacy ? 0 : get_param(&in, 1);
    result.song_length = (int)get_int(&in, 1);
    if (result.bpm < 40 || result.bpm > 240 || result.swing > 50 ||
        result.song_length < 1 || result.song_length > JB_SONG)
        in.ok = false;
    if (in.ok)
        get_data(&in, result.song, result.song_length);
    if (modulation && in.ok) {
        get_data(&in, result.pad_group, sizeof result.pad_group);
        for (int i = 0; i < JB_PADS; i++)
            if (result.pad_group[i] > JB_GROUPS)
                in.ok = false;
    }
    for (int i = 0; in.ok && i < result.song_length; i++)
        if (result.song[i] >= JB_PATTERNS)
            in.ok = false;

    for (int i = 0; in.ok && i < JB_PATTERNS; i++) {
        Pattern *p = &result.patterns[i];
        p->steps = (int)get_int(&in, 1);
        int count = (int)get_int(&in, fine_grid ? 2 : 1);
        if (p->steps < 1 || p->steps > (fine_grid ? JB_STEPS : 32) || count > (fine_grid ? JB_NOTES : 64))
            in.ok = false;
        for (int n = 0; in.ok && n < count; n++) {
            Note note;
            note.pad = get_int(&in, 1);
            note.key = get_int(&in, 1);
            note.step = get_int(&in, fine_grid ? 2 : 1);
            note.length = get_int(&in, fine_grid ? 2 : 1);
            note.velocity = get_int(&in, 1);
            if (!fine_grid) {
                note.step *= JB_SUBSTEPS;
                note.length *= JB_SUBSTEPS;
            }
            if (note.pad >= JB_PADS || note.key > 127 || (!full_notes && !note.length) ||
                note.velocity < 1 || note.velocity > 127 ||
                !jb_add_note(p, note))
                in.ok = false;
        }
        if (step_fx && in.ok)
            load_step_fx(&in, p);
        if (modulation && in.ok)
            load_modulation(&in, p);
    }

    off_t pcm_start = ftello(in.file);
    if (pcm_start < 0 || fseeko(in.file, 0, SEEK_END))
        in.ok = false;
    off_t pcm_end = ftello(in.file);
    if (pcm_end < pcm_start || fseeko(in.file, pcm_start, SEEK_SET))
        in.ok = false;
    for (int i = 0; in.ok && i < JB_PADS; i++) {
        Pad *pad = &result.pads[i];
        jb_clear(pad);
        if (legacy && i >= 16)
            continue;
        pad->frames = get_int(&in, 4);
        if (!pad->frames)
            continue;
        if (pad->frames > JB_RIFF_FRAMES ||
            (uint64_t)pad->frames * JB_PCM_FRAME_BYTES > (uint64_t)(pcm_end - ftello(in.file))) {
            in.ok = false;
            break;
        }
        pad->first = get_int(&in, 4);
        pad->last = get_int(&in, 4);
        pad->gain = get_param(&in, 2);
        pad->pan = get_param(&in, 2) - 1;
        pad->attack = get_param(&in, 1);
        pad->release = get_param(&in, 2);
        pad->root = (int)get_int(&in, 1);
        pad->tune = (int)get_int(&in, 1) - 24;
        unsigned flags = get_int(&in, 1);
        pad->reverse = flags & 1;
        pad->loop = flags & 2;
        pad->gated = flags & 4;
        get_data(&in, pad->name, sizeof pad->name);
        pad->name[sizeof pad->name - 1] = 0;
        if (!in.ok || pad->first >= pad->frames || pad->last > pad->frames ||
            pad->first == pad->last || (!wrapped_trim && pad->first > pad->last) ||
            pad->root > 127 || pad->tune < -24 || pad->tune > 24 || flags > (legacy ? 3U : 7U)) {
            in.ok = false;
            break;
        }
        if (!jb_pcm_allocate(pad, pad->frames)) {
            in.ok = false;
            break;
        }
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
        get_data(&in, pad->pcm, pad->frames * 4);
#else
        for (uint32_t j = 0; in.ok && j < pad->frames * JB_CHANNELS; j++)
            pad->pcm[j] = (int16_t)get_int(&in, 2);
#endif
    }
    if (in.ok && (getc(in.file) != EOF || ferror(in.file)))
        in.ok = false;
    fclose(in.file);
    if (!in.ok) {
        jb_dispose(&result);
        return false;
    }
    jb_dispose(project);
    *project = result;
    return true;
}

_Static_assert(sizeof(float) == sizeof(uint32_t) && FLT_RADIX == 2 && FLT_MANT_DIG == 24 &&
    FLT_MAX_EXP == 128, "TemporAcid projects use binary32 controls");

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
