#define _POSIX_C_SOURCE 200809L
#include "acid.h"

#include <fcntl.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

enum { BANK_FIRST = ACID_SAMPLE + 1, BANK_COUNT = ACID_WAVES - BANK_FIRST };

typedef struct {
    const int16_t *samples;
    uint32_t frames, loop;
} BankWave;

static const char *const wave_names[] = {
    "Off", "Saw", "Square", "Triangle", "Sine", "Sample",
#define ACID_WAVE(name, label, loop) [ACID_##name] = label,
#include "acid_waves.def"
#undef ACID_WAVE
};
static BankWave waves[BANK_COUNT];
static void *mapping;
static size_t mapping_size;

const char *acid_wave_name(AcidWave wave)
{
    return wave_names[wave];
}

bool acid_wave_available(AcidWave wave)
{
    return wave <= ACID_SAMPLE || mapping != NULL;
}

static uint32_t get32(const unsigned char *p)
{
    uint32_t value;
    memcpy(&value, p, sizeof value);
    return SDL_SwapLE32(value);
}

bool acid_bank_load(const char *path)
{
    if (mapping)
        return true;
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return false;
    struct stat statbuf;
    enum { HEADER = 12, DESCRIPTOR = 8 };
    if (fstat(fd, &statbuf) || statbuf.st_size < HEADER + DESCRIPTOR * BANK_COUNT ||
        statbuf.st_size > 32 * 1024 * 1024) {
        close(fd);
        return false;
    }
    size_t size = (size_t)statbuf.st_size;
    unsigned char *data = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (data == MAP_FAILED)
        return false;
    bool valid = !memcmp(data, "FIG54OSC", 8) && get32(data + 8) == BANK_COUNT;
    size_t pos = HEADER + DESCRIPTOR * BANK_COUNT;
    for (int i = 0; valid && i < BANK_COUNT; i++) {
        const unsigned char *meta = data + HEADER + DESCRIPTOR * i;
        uint32_t frames = get32(meta), loop = get32(meta + 4);
        valid = frames > 1 && frames <= (size - pos) / sizeof(int16_t) && loop < frames - 1;
        if (valid) {
            waves[i] = (BankWave){(const int16_t *)(data + pos), frames, loop};
            pos += frames * sizeof(int16_t);
        }
    }
    if (!valid || pos != size) {
        munmap(data, size);
        return false;
    }
    mapping = data;
    mapping_size = size;
    return true;
}

void acid_bank_close(void)
{
    if (mapping) {
        munmap(mapping, mapping_size);
        mapping = NULL;
    }
}

float acid_bank_sample(AcidWave wave, double *position, float rate)
{
    if (!mapping)
        return 0;
    const BankWave *voice = &waves[wave - BANK_FIRST];
    if (*position >= voice->frames) {
        if (!voice->loop)
            return 0;
        double span = voice->frames - voice->loop;
        do {
            *position -= span;
        } while (*position >= voice->frames);
    }
    uint32_t at = (uint32_t)*position;
    uint32_t next = at + 1 < voice->frames ? at + 1 : voice->loop ? voice->loop : at;
    float first = (int16_t)SDL_SwapLE16((uint16_t)voice->samples[at]);
    float second = (int16_t)SDL_SwapLE16((uint16_t)voice->samples[next]);
    float output = first + (second - first) * (float)(*position - at);
    *position += rate;
    return output * (1.f / 32768.f);
}
