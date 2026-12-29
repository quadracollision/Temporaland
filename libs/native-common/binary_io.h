#ifndef TEMPORAMAN_BINARY_IO_H
#define TEMPORAMAN_BINARY_IO_H
#include "engine.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    FILE *file;
    char *path;
    bool ok;
} Output;

static inline Output open_output(const char *path)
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

static inline void put_data(Output *output, const void *data, size_t bytes)
{
    if (output->ok)
        output->ok = fwrite(data, 1, bytes, output->file) == bytes;
}

static inline void put_int(Output *output, uint32_t value, int size)
{
    unsigned char bytes[] = {value, value >> 8, value >> 16, value >> 24};
    put_data(output, bytes, size);
}

static inline bool finish_output(Output *output, const char *path)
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

static inline void put_pcm(Output *output, const int16_t *pcm, size_t samples)
{
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
    put_data(output, pcm, samples * sizeof *pcm);
#else
    for (size_t i = 0; i < samples; i++)
        put_int(output, (uint16_t)pcm[i], 2);
#endif
}

static inline void put_fx_curve(Output *out, const StepFx *fx)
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

typedef struct {
    FILE *file;
    bool ok;
} Input;

static inline void get_data(Input *input, void *buffer, size_t size)
{
    if (input->ok)
        input->ok = fread(buffer, 1, size, input->file) == size;
}

static inline uint32_t get_int(Input *input, int size)
{
    unsigned char bytes[4] = {0};
    get_data(input, bytes, size);
    uint32_t result = 0;
    for (int i = 0; i < size; i++)
        result |= (uint32_t)bytes[i] << (8 * i);
    return result;
}

static inline void get_pcm(Input *input, int16_t *pcm, size_t samples)
{
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
    get_data(input, pcm, samples * sizeof *pcm);
#else
    for (size_t i = 0; input->ok && i < samples; i++)
        pcm[i] = (int16_t)get_int(input, 2);
#endif
}

static inline void get_fx_curve(Input *in, StepFx *fx)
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


#endif
