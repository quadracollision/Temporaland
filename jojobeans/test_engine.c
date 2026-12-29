#define _POSIX_C_SOURCE 200809L
#include "engine.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static Pad tone(void)
{
    Pad pad = {.frames = 4800, .first = 480, .last = 4320,
        .gain = .5f, .root = JB_C4, .attack = .002f, .release = .01f, .loop = true};
    pad.pcm = malloc(pad.frames * JB_CHANNELS * sizeof(int16_t));
    assert(pad.pcm);
    for (uint32_t i = 0; i < pad.frames; i++) {
        int16_t sample = (int16_t)(sin(6.283185307 * i * 440 / JB_RATE) * 16000);
        pad.pcm[i * 2] = sample;
        pad.pcm[i * 2 + 1] = -sample;
    }
    memcpy(pad.name, "Test", 5);
    return pad;
}

static void assert_audible(const Pad *pad)
{
    bool heard = false;
    for (uint32_t i = 0; i < pad->frames * JB_CHANNELS; i++)
        if (abs(pad->pcm[i]) > 500)
            heard = true;
    assert(heard);
}

int main(void)
{
    assert(SDL_Init(0) == 0);
    char dir[] = "/tmp/jojobeans-test-XXXXXX";
    assert(mkdtemp(dir));
    char project_path[128], wave_path[128];
    snprintf(project_path, sizeof project_path, "%s/session.jbs", dir);
    snprintf(wave_path, sizeof wave_path, "%s/sequence.wav", dir);
    static Engine source, saved;
    jb_init(&source);
    jb_init(&saved);

    Pad pad = tone();
    assert(jb_place(&source.project, 31, &pad));
    assert(!pad.pcm);
    assert(jb_slice(&source.project, 31, 4, false));
    assert(source.project.pads[0].frames == 960);
    assert(source.project.pads[3].first == 0);
    assert(source.project.pads[3].last == 960);
    assert(jb_slice(&source.project, 31, 4, true));
    uint32_t sliced = 0;
    for (int i = 4; i < 8; i++) sliced += source.project.pads[i].frames;
    assert(sliced == 3840);
    assert(jb_copy_trim(&source.project, 31) == 8);
    assert(source.project.pads[8].frames == 3840 && source.project.pads[8].first == 0);
    assert(source.project.pads[9].pcm == NULL);
    assert(source.project.pads[8].pcm[0] == source.project.pads[31].pcm[480 * JB_CHANNELS]);
    assert(source.project.pads[31].first == 480 && source.project.pads[31].last == 4320);

    Pattern *pattern = &source.project.patterns[0];
    assert(jb_add_note(pattern, (Note){31, 60, 0, JB_SUBSTEPS, 105}));
    assert(jb_add_note(pattern, (Note){31, 67, 0, 2 * JB_SUBSTEPS, 84}));
    assert(!jb_add_note(pattern, (Note){31, 67, 0, 1, 84}));
    source.project.bpm = 120;
    source.project.swing = 24;
    source.project.master = .65f;
    source.project.ring = .25f;
    source.project.highpass = .29f;
    source.project.pads[31].gated = true;

    assert(jb_save(project_path, &source.project));
    FILE *legacy = fopen(project_path, "r+b");
    assert(legacy && fwrite("JBS2", 1, 4, legacy) == 4 && !fclose(legacy));
    assert(jb_load(project_path, &saved.project));
    assert(saved.project.patterns[0].count == 2);
    assert(saved.project.patterns[0].notes[1].length == 2 * JB_SUBSTEPS);
    assert(saved.project.pads[31].gated);
    assert(saved.project.pads[31].loop);
    assert(saved.project.pads[31].first == 480);
    assert(saved.project.master == source.project.master);
    assert(saved.project.highpass == source.project.highpass);
    assert(saved.project.ring == source.project.ring);
    assert(jb_wave_write(wave_path, &saved, 0, false, -1, true));
    assert(jb_wave_read(wave_path, &pad));
    assert(pad.frames == 2 * JB_RATE + 480);
    assert_audible(&pad);
    jb_clear(&pad);

    assert(jb_wave_write(wave_path, &source, 0, false, 31, false));
    assert(jb_wave_read(wave_path, &pad));
    assert(pad.frames == 3840);
    assert_audible(&pad);
    jb_clear(&pad);

    saved.project.pads[31].loop = false;
    jb_trigger(&saved, 31, JB_C4, 127, UINT32_MAX);
    jb_latch(&saved, 31, JB_C4, 127);
    jb_release(&saved, 31, JB_C4);
    float rendered[512 * JB_CHANNELS];
    for (int block = 0; block < 12; block++)
        jb_render(&saved, rendered, 512);
    assert(saved.voices[0].active && saved.voices[0].latched);
    jb_unlatch(&saved);
    jb_render(&saved, rendered, 512);
    assert(!saved.voices[0].active);

    saved.project.pads[31].loop = true;
    jb_preview(&saved, 31);
    jb_release(&saved, 31, JB_C4);
    jb_render(&saved, rendered, 512);
    assert(saved.voices[0].active && saved.voices[0].preview && !saved.voices[0].release);
    for (int block = 0; block < 8; block++)
        jb_render(&saved, rendered, 512);
    assert(!saved.voices[0].active);

    Pad long_pad = {.frames = 45 * JB_RATE, .last = 45 * JB_RATE, .gain = 1, .root = JB_C4};
    assert(jb_pcm_allocate(&long_pad, long_pad.frames));
    assert(long_pad.mapped_bytes);
    long_pad.pcm[40 * JB_RATE * JB_CHANNELS] = 12000;
    assert(jb_place(&source.project, 30, &long_pad));
    assert(jb_wave_write(wave_path, &source, 0, false, 30, false));
    assert(jb_wave_read(wave_path, &pad));
    assert(pad.frames == 45 * JB_RATE && pad.mapped_bytes);
    assert(pad.pcm[40 * JB_RATE * JB_CHANNELS] > 500);
    jb_clear(&pad);
    assert(jb_save(project_path, &source.project));
    assert(jb_load(project_path, &saved.project));
    assert(saved.project.pads[30].frames == 45 * JB_RATE);
    assert(saved.project.pads[30].pcm[40 * JB_RATE * JB_CHANNELS] == 12000);

    Pad *full = &source.project.pads[30];
    full->last = JB_RATE;
    full->pcm[(JB_RATE - 64) * JB_CHANNELS] = 12000;
    full->loop = true;
    Pattern *one_step = &source.project.patterns[1];
    one_step->steps = 1;
    assert(jb_add_note(one_step, (Note){30, JB_C4, 0, 0, 127}));
    assert(jb_wave_write(wave_path, &source, 1, false, -1, true));
    assert(jb_wave_read(wave_path, &pad));
    assert(pad.frames == JB_RATE && pad.pcm[(JB_RATE - 64) * JB_CHANNELS] > 500);
    jb_clear(&pad);
    source.project.song[1] = 1;
    source.project.song_length = 2;
    assert(jb_wave_write(wave_path, &source, 0, true, -1, true));
    assert(jb_wave_read(wave_path, &pad));
    assert(pad.frames == JB_RATE * 3 && pad.pcm[(JB_RATE * 3 - 64) * JB_CHANNELS] > 500);
    jb_clear(&pad);
    assert(jb_save(project_path, &source.project));
    assert(jb_load(project_path, &saved.project));
    assert(saved.project.patterns[1].count == 1 && saved.project.patterns[1].notes[0].length == 0);

    source.project.echo = .3f;
    assert(jb_wave_write(wave_path, &source, 0, false, -1, false));
    assert(jb_wave_read(wave_path, &pad) && pad.frames == 96000);
    jb_clear(&pad);
    assert(jb_wave_write(wave_path, &source, 1, false, -1, false));
    assert(jb_wave_read(wave_path, &pad) && pad.frames == 6000);
    jb_clear(&pad);
    assert(jb_wave_write(wave_path, &source, 1, false, 30, false));
    assert(jb_wave_read(wave_path, &pad) && pad.frames == JB_RATE);
    jb_clear(&pad);
    assert(jb_wave_write(wave_path, &source, 1, false, 30, true));
    assert(jb_wave_read(wave_path, &pad) && pad.frames == 2 * JB_RATE);
    jb_clear(&pad);

    source.project.bpm = 123;
    source.project.song[0] = source.project.song[1] = 1;
    uint64_t grid_tick = (uint64_t)JB_RATE * 60 * 65536 / (4 * 123);
    assert(jb_grid_tick(&source.project, JB_SUBSTEPS, 1) == grid_tick);
    assert(jb_grid_tick(&source.project, JB_SUBSTEPS, 3) > grid_tick);
    assert(jb_grid_tick(&source.project, 2 * JB_SUBSTEPS, 3) ==
        (uint64_t)JB_RATE * 60 * 65536 * 2 / (4 * 123));
    assert(jb_wave_write(wave_path, &source, 1, false, -1, false));
    assert(jb_wave_read(wave_path, &pad) && pad.frames == 5854);
    jb_clear(&pad);
    assert(jb_wave_write(wave_path, &source, 0, true, -1, false));
    assert(jb_wave_read(wave_path, &pad) && pad.frames == 11707);
    jb_clear(&pad);
    source.project.echo = 0;

    Pad wrapped = {.frames = 8, .first = 6, .last = 2, .gain = 1, .root = JB_C4};
    assert(jb_pcm_allocate(&wrapped, wrapped.frames));
    for (uint32_t i = 0; i < wrapped.frames; i++) {
        wrapped.pcm[i * 2] = (int16_t)((i + 1) * 1000);
        wrapped.pcm[i * 2 + 1] = wrapped.pcm[i * 2];
    }
    assert(jb_trim_frames(&wrapped) == 4);
    assert(jb_trim_source_frame(&wrapped, 0) == 6 && jb_trim_source_frame(&wrapped, 2) == 0);
    assert(jb_place(&source.project, 25, &wrapped));
    source.project.master = source.project.filter = 1;
    source.project.highpass = source.project.ring = 0;
    int trimmed = jb_copy_trim(&source.project, 25);
    assert(trimmed >= 0 && source.project.pads[trimmed].frames == 4);
    const int expected[] = {7000, 8000, 1000, 2000};
    for (int i = 0; i < 4; i++)
        assert(source.project.pads[trimmed].pcm[i * 2] == expected[i]);
    assert(jb_wave_write(wave_path, &source, 0, false, 25, false));
    assert(jb_wave_read(wave_path, &pad) && pad.frames == 4);
    for (int i = 0; i < 4; i++)
        assert(abs(pad.pcm[i * 2] - expected[i]) <= 1);
    jb_clear(&pad);
    source.project.pads[25].reverse = true;
    assert(jb_wave_write(wave_path, &source, 0, false, 25, false));
    assert(jb_wave_read(wave_path, &pad) && pad.frames == 4);
    for (int i = 0; i < 4; i++)
        assert(abs(pad.pcm[i * 2] - expected[3 - i]) <= 1);
    jb_clear(&pad);
    assert(jb_save(project_path, &source.project));
    assert(jb_load(project_path, &saved.project));
    assert(saved.project.pads[25].first == 6 && saved.project.pads[25].last == 2);

    Pattern *fine = &source.project.patterns[2];
    fine->steps = JB_STEPS;
    int last = JB_STEPS * JB_SUBSTEPS - 1;
    for (int step = 0; step < JB_STEPS; step++)
        assert(jb_add_note(fine, (Note){25, JB_C4, step * JB_SUBSTEPS + 1, 1, 96}));
    assert(jb_add_note(fine, (Note){25, JB_C4, last, 1, 127}));
    assert(!jb_add_note(fine, (Note){25, JB_C4, last, 2, 127}));
    assert(jb_save(project_path, &source.project));
    assert(jb_load(project_path, &saved.project));
    assert(saved.project.patterns[2].steps == 128 && saved.project.patterns[2].count == 129);
    assert(jb_find_note(&saved.project.patterns[2], 25, JB_C4, last) >= 0);
    assert(jb_wave_write(wave_path, &saved, 2, false, -1, false));
    assert(jb_wave_read(wave_path, &pad));
    uint64_t onset = (jb_grid_tick(&saved.project, last, JB_STEPS) + 65535) >> 16;
    assert(pad.frames == 749268 && abs(pad.pcm[onset * JB_CHANNELS]) > 500);
    jb_clear(&pad);

    assert(!truncate(project_path, 42));
    assert(!jb_load(project_path, &saved.project));
    assert(saved.project.pads[31].frames == 4800);
    assert(saved.project.patterns[0].count == 2);
    jb_dispose(&source.project);
    jb_dispose(&saved.project);
    unlink(project_path);
    unlink(wave_path);
    rmdir(dir);
    SDL_Quit();
    puts("JoJoBeans engine checks passed");
    return 0;
}
