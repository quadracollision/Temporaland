#define _POSIX_C_SOURCE 200809L
#include "acid_app.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void test_sequence_transpose(void)
{
    AcidPair pair;
    acid_pair_init(&pair);
    assert(acid_set_page_length(&pair, 0, 3));
    assert(acid_set_page_length(&pair, 1, 2));
    AcidPatch *patch = &pair.channels[0].patch;
    for (int i = 0; i < ACID_STEPS; i++)
        patch->steps[i] = (AcidStep){.key = 36};
    patch->steps[0] = (AcidStep){.key = 36, .enabled = true, .slide = true, .accent = true, .slice = 2, .full_slice = true};
    patch->steps[2] = (AcidStep){.key = 43, .enabled = true};
    patch->steps[16] = (AcidStep){.key = 48, .enabled = true};
    patch->steps[17] = (AcidStep){.key = 52, .enabled = true};
    patch->steps[3] = (AcidStep){.key = 95, .enabled = true}; /* Outside the three-step first page. */
    patch->steps[32] = (AcidStep){.key = 12, .enabled = true}; /* Outside the song. */
    static AcidPatch before, other;
    before = *patch;
    other = pair.channels[1].patch;
    for (int pass = 1; pass <= 2; pass++) {
        assert(acid_transpose_notes(patch, 12) == 4);
        assert(patch->steps[0].key == 36 + 12 * pass);
        assert(patch->steps[16].key == 48 + 12 * pass);
        assert(patch->steps[1].key == 36 && !patch->steps[1].enabled);
        assert(patch->steps[3].key == 95 && patch->steps[32].key == 12);
        assert(patch->steps[0].slide && patch->steps[0].accent && patch->steps[0].slice == 2 && patch->steps[0].full_slice);
    }
    assert(acid_transpose_notes(patch, -12) == 4);
    assert(acid_transpose_notes(patch, -12) == 4);
    assert(!memcmp(patch, &before, sizeof before));
    assert(!memcmp(&pair.channels[1].patch, &other, sizeof other));
    assert(acid_transpose_notes(patch, 1) == 4 && patch->steps[0].key == 37);
    assert(acid_transpose_notes(patch, 2) == 4 && patch->steps[0].key == 39);
    assert(acid_transpose_notes(patch, -2) == 4 && patch->steps[0].key == 37);
    assert(acid_transpose_notes(patch, -1) == 4);
    patch->steps[17].key = 95;
    before = *patch;
    assert(acid_transpose_notes(patch, 1) == -1);
    assert(!memcmp(patch, &before, sizeof before));
    patch->steps[17].key = 12;
    before = *patch;
    assert(acid_transpose_notes(patch, -12) == -1);
    assert(!memcmp(patch, &before, sizeof before));
    for (int i = 0; i < ACID_STEPS; i++)
        patch->steps[i].enabled = false;
    before = *patch;
    assert(acid_transpose_notes(patch, 12) == 0);
    assert(!memcmp(patch, &before, sizeof before));
}

static void test_automation(void)
{
    Acid acid;
    acid_init(&acid);
    acid.patch.bpm = 120;
    const float original_cutoff = acid.patch.controls[ACID_CUTOFF];
    static float first[2000 * JB_CHANNELS], second[2000 * JB_CHANNELS];

    acid_start(&acid);
    acid_render(&acid, first, 1200);
    acid_set_control(&acid, ACID_CUTOFF, .75f);
    acid_render(&acid, first, 1200);
    assert(acid.live[ACID_CUTOFF] > .70f && !acid.patch.automated);
    acid_end_touch(&acid);
    acid_stop(&acid);

    acid.patch.controls[ACID_CUTOFF] = original_cutoff;
    acid.automation_record = true;
    acid_start(&acid);
    acid_render(&acid, first, 1200);
    assert(!acid.patch.automated);
    for (int control = 0; control < ACID_CONTROLS; control++) {
        int tick = acid.automation_tick;
        acid_set_control(&acid, (AcidControl)control, .12f + .1f * control);
        acid_render(&acid, first, 1200);
        assert(acid.patch.automation[control][tick] && acid.automation_tick > tick);
        assert(acid.patch.automation[control][acid.automation_tick]);
        assert(fabsf(acid.live[control] - (.12f + .1f * control)) < .015f);
        acid_end_touch(&acid);
    }
    assert(acid.patch.automated == (1u << ACID_CONTROLS) - 1);

    Acid playback = {.patch = acid.patch};
    Acid exported = {.patch = acid.patch};
    acid_start(&playback);
    acid_start(&exported);
    acid_render(&playback, first, 1);
    assert(fabsf(playback.live[ACID_CUTOFF] - original_cutoff) < .0001f);
    acid_render(&playback, first + JB_CHANNELS, 1999);
    assert(playback.live[ACID_CUTOFF] < .14f);
    acid_render(&exported, second, 2000);
    assert(!memcmp(first, second, sizeof first));

    acid_clear_automation(&playback);
    assert(!playback.patch.automated && !playback.patch.automation[ACID_CUTOFF][0]);
}

static void test_oscillator_slide(void)
{
    Acid acid;
    acid_init(&acid);
    acid.patch.bpm = 120;
    acid.patch.oscillators[0] = ACID_SINE;
    acid.patch.controls[ACID_GLIDE] = 1;
    acid.patch.steps[0] = (AcidStep){.key = 48, .enabled = true, .slide = true};
    acid.patch.steps[1] = (AcidStep){.key = 60, .enabled = true};
    static float output[6000 * JB_CHANNELS];
    acid_start(&acid);
    acid_render(&acid, output, 6000);
    assert(acid.pitch == 48);
    acid_render(&acid, output, 300);
    assert(acid.step == 1 && acid.pitch > 48 && acid.pitch < 50);
    acid_render(&acid, output, 1500);
    assert(acid.pitch > 52 && acid.pitch < 56);
    acid_render(&acid, output, 2400);
    assert(acid.pitch == 60 && acid.slide_progress == 1);

    acid.patch.steps[0].slide = false;
    acid_start(&acid);
    acid_render(&acid, output, 6000);
    acid_render(&acid, output, 1);
    assert(acid.step == 1 && acid.pitch == 60);

    memset(acid.patch.steps, 0, sizeof acid.patch.steps);
    acid.patch.steps[0] = (AcidStep){.key = 48, .enabled = true, .slide = true};
    acid.patch.steps[3] = (AcidStep){.key = 60, .enabled = true};
    assert(acid_slide_destination(&acid.patch, 0) == 3);
    acid_start(&acid);
    for (int step = 0; step < 3; step++)
        acid_render(&acid, output, 6000);
    assert(acid.step == 2 && !acid.active && fabsf(output[11998]) < .0001f);
    acid_render(&acid, output, 150);
    assert(acid.step == 3 && acid.pitch > 48 && acid.pitch < 50);
}

static double band_level(const float *stereo, double frequency)
{
    double sine = 0, cosine = 0;
    for (int frame = 256; frame < 1600; frame++) {
        double phase = 6.283185307179586 * frequency * frame / JB_RATE;
        sine += stereo[frame * JB_CHANNELS] * sin(phase);
        cosine += stereo[frame * JB_CHANNELS] * cos(phase);
    }
    return hypot(sine, cosine);
}

static void test_sample_accent(void)
{
    Acid acid;
    acid_init(&acid);
    acid.patch.oscillators[0] = ACID_SAMPLE;
    acid.patch.controls[ACID_CUTOFF] = .32f;
    acid.patch.controls[ACID_ENV] = 0;
    acid.patch.controls[ACID_ACCENT] = 0;
    Pad *sample = &acid.patch.sample;
    assert(jb_pcm_allocate(sample, 2400));
    sample->frames = sample->last = 2400;
    sample->root = ACID_ROOT;
    for (int i = 0; i < 2400; i++) {
        int16_t mixed = (int16_t)(9000 * (sin(6.283185307179586 * 110 * i / JB_RATE) +
            sin(6.283185307179586 * 1760 * i / JB_RATE)));
        sample->pcm[i * JB_CHANNELS] = sample->pcm[i * JB_CHANNELS + 1] = mixed;
    }

    float plain[1800 * JB_CHANNELS], accented[1800 * JB_CHANNELS];
    acid.patch.steps[0].accent = false;
    acid_start(&acid);
    acid_render(&acid, plain, 1800);
    acid.patch.steps[0].accent = true;
    acid_start(&acid);
    acid_render(&acid, accented, 1800);
    assert(!memcmp(plain, accented, sizeof plain));

    acid.patch.controls[ACID_ACCENT] = 1;
    acid_start(&acid);
    acid_render(&acid, accented, 1800);
    double plain_low = band_level(plain, 110), accent_low = band_level(accented, 110);
    assert(accent_low > plain_low * 1.5);
    assert(band_level(accented, 1760) / accent_low > 2 * band_level(plain, 1760) / plain_low);
    jb_clear(sample);
}

static void test_project(void)
{
    char directory[] = "/tmp/temporacid-test.XXXXXX";
    assert(mkdtemp(directory));
    char path[128];
    snprintf(path, sizeof path, "%s/loop.tacid", directory);

    Acid before, after;
    acid_init(&before);
    acid_init(&after);
    AcidPatch *original = &before.patch;
    original->bpm = 147;
    original->step_count = 32;
    original->oscillators[0] = ACID_SAMPLE;
    original->oscillators[1] = ACID_TRIANGLE;
    original->sample_end = ACID_END_LOOP;
    original->mix = .61427f;
    original->controls[ACID_DECAY] = .102345f;
    original->steps[29] = (AcidStep){.key = 51, .enabled = true};
    original->steps[127] = (AcidStep){.key = 72, .enabled = true, .slide = true, .accent = true};
    original->automation[ACID_CUTOFF][0] = 15000;
    original->automation[ACID_CUTOFF][21] = 65000;
    original->automation[ACID_CUTOFF][1023] = 1;
    original->automated = 1u << ACID_CUTOFF;
    Pad *sample = &original->sample;
    *sample = (Pad){.frames = 1024, .first = 51, .last = 971, .root = 48, .gain = 1, .name = "break.wav"};
    assert(jb_pcm_allocate(sample, sample->frames));
    for (int i = 0; i < 1024; i++) {
        sample->pcm[i * JB_CHANNELS] = (i % 64 - 32) * 500;
        sample->pcm[i * JB_CHANNELS + 1] = (i % 95 - 47) * 300;
    }

    assert(acid_project_save(path, original));
    assert(acid_project_load(path, &after.patch));
    AcidPatch *loaded = &after.patch;
    assert(original->bpm == loaded->bpm && original->step_count == loaded->step_count);
    assert(original->mix == loaded->mix && loaded->sample_end == ACID_END_LOOP);
    assert(!memcmp(original->oscillators, loaded->oscillators, sizeof loaded->oscillators));
    assert(!memcmp(original->controls, loaded->controls, sizeof loaded->controls));
    assert(original->automated == loaded->automated);
    assert(!memcmp(original->automation, loaded->automation, sizeof loaded->automation));
    for (int i = 0; i < ACID_STEPS; i++) {
        AcidStep a = original->steps[i], b = loaded->steps[i];
        assert(a.key == b.key && a.enabled == b.enabled && a.slide == b.slide && a.accent == b.accent);
    }
    Pad *read = &loaded->sample;
    assert(read->frames == sample->frames && read->first == sample->first && read->last == sample->last);
    assert(read->root == sample->root && !strcmp(read->name, sample->name));
    assert(!memcmp(read->pcm, sample->pcm, sample->frames * JB_PCM_FRAME_BYTES));

    acid_start(&before);
    acid_start(&after);
    uint32_t frames = acid_frames(original);
    for (uint32_t i = 0; i < frames;) {
        float a[512 * JB_CHANNELS], b[512 * JB_CHANNELS];
        uint32_t block = SDL_min(512u, frames - i);
        acid_render(&before, a, block);
        acid_render(&after, b, block);
        assert(!memcmp(a, b, block * JB_CHANNELS * sizeof *a));
        i += block;
    }

    FILE *file = fopen(path, "ab");
    assert(file && fputc(0, file) == 0 && !fclose(file));
    assert(!acid_project_load(path, loaded));
    assert(read->pcm && read->frames == 1024 && loaded->step_count == 32);

    jb_clear(sample);
    assert(acid_project_save(path, original));
    assert(acid_project_load(path, loaded) && !read->pcm && read->frames == 0);
    assert(!unlink(path) && !rmdir(directory));
}

static void test_effect_rack(void)
{
    AcidApp app = {0};
    acid_pair_init(&app.synth);
    AcidPatch *patch = &app.synth.channels[0].patch;
    patch->bpm = app.synth.channels[1].patch.bpm = 120;
    patch->fx_count = 2;
    patch->effects[0] = (StepFx){.effect = "keiko_gain", .parameter = "gain",
        .count = 1, .points = {{0, -6}}};
    patch->effects[1] = (StepFx){.effect = "keiko_gain", .parameter = "gain",
        .count = 1, .points = {{0, -3}}};

    char directory[] = "/tmp/temporaman-acid-effects-XXXXXX";
    assert(mkdtemp(directory));
    char project[128], wav[128], error[140] = {0};
    snprintf(project, sizeof project, "%s/rack.tacid", directory);
    snprintf(wav, sizeof wav, "%s/loop.wav", directory);
    AcidPatch restored = {0};
    assert(acid_project_save(project, patch) && acid_project_load(project, &restored));
    assert(restored.fx_count == 2 && restored.effects[1].points[0].value == -3);

    acid_pair_start(&app.synth);
    for (int attempt = 0; attempt < 500 && !app.fx_pcm; attempt++) {
        acid_fx_poll(&app);
        SDL_Delay(10);
    }
    assert(app.fx_pcm);
    Acid dry = {.patch = restored};
    acid_start(&dry);
    float expected[512 * JB_CHANNELS], actual[512 * JB_CHANNELS];
    acid_render(&dry, expected, 512);
    acid_output(&app, (Uint8 *)actual, sizeof actual);
    float gain = powf(10.f, -9.f / 20);
    for (int i = 0; i < 512 * JB_CHANNELS; i++)
        assert(fabsf(expected[i] * gain - actual[i]) < .00001f);
    AcidProject project_audio;
    acid_pair_snapshot(&app.synth, &project_audio);
    project_audio.channels[0] = restored;
    assert(acid_export_loop(wav, &project_audio, error, sizeof error));
    Pad exported = {0};
    assert(jb_wave_read(wav, &exported) && exported.frames == acid_frames(&restored));
    for (int i = 0; i < 512 * JB_CHANNELS; i++)
        assert(abs(exported.pcm[i] - (int16_t)lrintf(actual[i] * 32767)) <= 1);
    jb_clear(&exported);
    acid_fx_close(&app);
    assert(!unlink(wav) && !unlink(project) && !rmdir(directory));
}

static void test_slices(void)
{
    Acid acid;
    acid_init(&acid);
    AcidPatch *patch = &acid.patch;
    patch->bpm = 120;
    patch->oscillators[0] = ACID_SAMPLE;
    patch->sample.frames = patch->sample.last = 4000;
    patch->sample.root = ACID_ROOT;
    assert(jb_pcm_allocate(&patch->sample, patch->sample.frames));
    for (unsigned i = 0; i < patch->sample.frames; i++)
        for (int channel = 0; channel < JB_CHANNELS; channel++)
            patch->sample.pcm[i * JB_CHANNELS + channel] = i < 2000 ? 12000 : -12000;
    assert(acid_add_marker(patch, 2000) && !acid_add_marker(patch, 2000));
    patch->steps[0] = (AcidStep){.key = ACID_ROOT, .enabled = true, .slice = 1, .slide = true};
    patch->steps[1] = (AcidStep){.key = ACID_ROOT + 12, .enabled = true, .slice = 2};
    assert(acid_add_marker(patch, 1000));
    assert(patch->steps[0].slice == 1 && patch->steps[1].slice == 3);
    acid_remove_marker(patch, 0);
    assert(patch->steps[1].slice == 2 && acid_slice_at(patch, 2000) == 2);
    Pad selected = acid_slice_sample(patch, 2);
    assert(selected.first == 2000 && selected.last == 4000);

    static float audio[6000 * JB_CHANNELS];
    acid.audition = true;
    acid.audition_slice = 2;
    acid_render(&acid, audio, 2001);
    assert(audio[0] < 0 && audio[3998] < 0 && audio[4000] == 0);
    acid_start(&acid);
    acid_render(&acid, audio, 6000);
    assert(audio[800] > .02f && audio[11998] > .02f);
    acid_render(&acid, audio, 512);
    assert(acid.step == 1 && acid.sample_pos < 1024);
    assert(acid.pitch > ACID_ROOT && acid.pitch < ACID_ROOT + 12);
    assert(audio[800] < -.02f);

    char directory[] = "/tmp/temporaman-acid-slices-XXXXXX";
    assert(mkdtemp(directory));
    char project[128], wav[128], error[140] = {0};
    snprintf(project, sizeof project, "%s/slices.tacid", directory);
    snprintf(wav, sizeof wav, "%s/slices.wav", directory);
    patch->fx_count = 1;
    patch->effects[0] = (StepFx){.effect = "keiko_gain", .parameter = "gain",
        .count = 1, .points = {{0, -3}}};
    AcidPatch restored = {0};
    assert(acid_project_save(project, patch) && acid_project_load(project, &restored));
    assert(restored.fx_count == 1 && restored.marker_count == 1 && restored.markers[0] == 2000);
    assert(restored.steps[0].slice == 1 && restored.steps[1].slice == 2);
    AcidProject project_audio = {.channels = {restored, {
        .bpm = restored.bpm, .step_count = restored.step_count}}};
    assert(acid_export_loop(wav, &project_audio, error, sizeof error));
    Pad exported = {0};
    assert(jb_wave_read(wav, &exported) && exported.frames == acid_frames(&restored));
    assert(exported.pcm[800] > 0 && exported.pcm[12800] < 0);
    jb_clear(&exported);
    jb_clear(&restored.sample);
    jb_clear(&patch->sample);
    assert(!unlink(wav) && !unlink(project) && !rmdir(directory));
}

static void test_wave_zoom(void)
{
    AcidApp app = {.wave_span = 9600};
    Pad *sample = &app.synth.channels[0].patch.sample;
    assert(jb_pcm_allocate(sample, app.wave_span));
    sample->frames = sample->last = app.wave_span;
    int pixel = 3 * WAVE_W / 4;
    uint32_t anchor = acid_wave_frame(&app, pixel);
    for (int i = 0; i < 4; i++)
        acid_wave_zoom(&app, pixel, 1);
    assert(app.wave_start > 0 && app.wave_span < 3000);
    assert(abs((int)acid_wave_frame(&app, pixel) - (int)anchor) <= 2);
    assert(llabs(acid_wave_pixel(&app, anchor) - pixel) <= 1);
    assert(acid_wave_pixel(&app, 0) < 0 && acid_wave_pixel(&app, sample->frames) > WAVE_W);
    acid_wave_zoom(&app, WAVE_W - 1, -24);
    assert(app.wave_start == 0 && app.wave_span == sample->frames);
    acid_wave_zoom(&app, 0, 24);
    assert(app.wave_start == 0 && app.wave_span == 64);
    jb_clear(sample);
}

static void test_monitor_spectrum(void)
{
    float audio[ACID_MONITOR_FRAMES] = {0};
    uint8_t bands[ACID_MONITOR_BANDS];
    acid_monitor_spectrum(audio, bands);
    for (int i = 0; i < ACID_MONITOR_BANDS; i++)
        assert(bands[i] == 0);
    const int bin = 32;
    for (int i = 0; i < ACID_MONITOR_FRAMES; i++)
        audio[i] = .8f * sinf(6.28318530718f * bin * i / ACID_MONITOR_FRAMES);
    acid_monitor_spectrum(audio, bands);
    int peak = 0;
    for (int i = 1; i < ACID_MONITOR_BANDS; i++)
        if (bands[i] > bands[peak])
            peak = i;
    assert(peak >= 16 && peak <= 18 && bands[peak] >= 230);
    assert(bands[0] < 20 && bands[ACID_MONITOR_BANDS - 1] < 20);
}

static void test_sample_end_modes(void)
{
    Acid synth;
    acid_init(&synth);
    AcidPatch *patch = &synth.patch;
    patch->oscillators[0] = ACID_SAMPLE;
    patch->sample.frames = 4000;
    patch->sample.first = 200;
    patch->sample.last = 3600;
    patch->sample.root = ACID_ROOT;
    assert(jb_pcm_allocate(&patch->sample, patch->sample.frames));
    for (unsigned frame = 0; frame < patch->sample.frames; frame++)
        for (int channel = 0; channel < JB_CHANNELS; channel++)
            patch->sample.pcm[frame * JB_CHANNELS + channel] = frame < 1200 ? 16000 : -16000;
    assert(acid_add_marker(patch, 1200));
    assert(acid_add_marker(patch, 2400));
    memset(patch->steps, 0, sizeof patch->steps);
    patch->steps[0] = (AcidStep){.key = ACID_ROOT, .enabled = true, .slice = 1};
    float audio[3900 * JB_CHANNELS];
    const int beyond_marker = 1600 * JB_CHANNELS;
    for (AcidSampleEnd mode = ACID_END_STOP; mode <= ACID_END_CONTINUE; mode++) {
        patch->sample_end = mode;
        acid_start(&synth);
        acid_render(&synth, audio, 3900);
        if (mode == ACID_END_STOP)
            assert(fabsf(audio[beyond_marker]) < .0001f);
        else if (mode == ACID_END_LOOP)
            assert(audio[beyond_marker] > .02f);
        else
            assert(audio[beyond_marker] < -.02f && fabsf(audio[3800 * JB_CHANNELS]) < .0001f);

        acid_stop(&synth);
        synth.audition = true;
        synth.audition_slice = 1;
        synth.audition_pos = 0;
        acid_render(&synth, audio, 3900);
        if (mode == ACID_END_STOP)
            assert(audio[beyond_marker] == 0 && !synth.audition);
        else if (mode == ACID_END_LOOP)
            assert(audio[beyond_marker] > .02f && synth.audition);
        else
            assert(audio[beyond_marker] < -.02f && audio[3500 * JB_CHANNELS] == 0);
    }
    patch->steps[0].full_slice = true;
    for (AcidSampleEnd mode = ACID_END_STOP; mode <= ACID_END_CONTINUE; mode++) {
        // FULL must honor the selected step mode rather than always stopping.
        patch->sample_end = ACID_END_STOP;
        patch->steps[0].end_override = mode + 1;
        acid_start(&synth);
        acid_render(&synth, audio, 3900);
        assert(audio[500 * JB_CHANNELS] > .02f);
        if (mode == ACID_END_STOP)
            assert(fabsf(audio[beyond_marker]) < .0001f);
        else if (mode == ACID_END_LOOP)
            assert(audio[beyond_marker] > .02f);
        else
            assert(audio[beyond_marker] < -.02f && fabsf(audio[3800 * JB_CHANNELS]) < .0001f);
    }
    // An inherited mode must behave like the same explicit per-step mode.
    patch->sample_end = ACID_END_CONTINUE;
    patch->steps[0].end_override = 0;
    acid_start(&synth);
    acid_render(&synth, audio, 3900);
    assert(audio[beyond_marker] < -.02f);

    patch->bpm = 120;
    patch->steps[0].full_slice = false;
    patch->steps[0].slide = true;
    patch->steps[1] = (AcidStep){.key = ACID_ROOT + 12, .enabled = true, .slice = 1};
    for (AcidSampleEnd mode = ACID_END_STOP; mode <= ACID_END_CONTINUE; mode++) {
        patch->steps[0].end_override = mode + 1;
        acid_start(&synth);
        acid_render(&synth, audio, 3900);
        if (mode == ACID_END_STOP)
            assert(fabsf(audio[beyond_marker]) < .0001f);
        else if (mode == ACID_END_LOOP)
            assert(audio[beyond_marker] > .02f);
        else
            assert(audio[beyond_marker] < -.02f);
    }
    patch->steps[0].slide = false;
    patch->steps[0].end_override = ACID_END_LOOP + 1;
    patch->steps[1] = (AcidStep){.key = ACID_ROOT, .enabled = true, .slice = 1,
        .end_override = ACID_END_CONTINUE + 1};
    acid_start(&synth);
    acid_render(&synth, audio, 3900);
    assert(audio[beyond_marker] > .02f);
    acid_render(&synth, audio, 2100);
    acid_render(&synth, audio, 1601);
    assert(audio[beyond_marker] < -.02f);

    char directory[] = "/tmp/temporaman-acid-boundary-XXXXXX", path[128];
    assert(mkdtemp(directory));
    snprintf(path, sizeof path, "%s/boundary.tacid", directory);
    AcidPatch restored = {0};
    assert(acid_project_save(path, patch) && acid_project_load(path, &restored));
    assert(restored.sample_end == ACID_END_CONTINUE);
    assert(acid_sample_end(&restored, restored.steps[0].end_override) == ACID_END_LOOP);
    assert(acid_sample_end(&restored, restored.steps[1].end_override) == ACID_END_CONTINUE);
    assert(acid_sample_end(&restored, restored.steps[2].end_override) == ACID_END_CONTINUE);
    jb_clear(&restored.sample);
    jb_clear(&patch->sample);
    assert(!unlink(path) && !rmdir(directory));
}

static void test_full_step_modes(void)
{
    Acid synth;
    acid_init(&synth);
    AcidPatch *patch = &synth.patch;
    patch->bpm = 120;
    patch->oscillators[0] = ACID_SAMPLE;
    patch->sample.frames = patch->sample.last = 4000;
    patch->sample.root = ACID_ROOT;
    assert(jb_pcm_allocate(&patch->sample, patch->sample.frames));
    for (unsigned frame = 0; frame < patch->sample.frames; frame++)
        for (int c = 0; c < JB_CHANNELS; c++)
            patch->sample.pcm[frame * JB_CHANNELS + c] = frame < 1000 ? 14000 : -14000;
    assert(acid_add_marker(patch, 1000));
    memset(patch->steps, 0, sizeof patch->steps);
    patch->steps[0] = (AcidStep){.key = ACID_ROOT, .enabled = true, .slice = 1,
        .full_slice = true, .end_override = ACID_END_LOOP + 1};
    patch->steps[1] = (AcidStep){.key = ACID_ROOT, .enabled = true, .slice = 1,
        .full_slice = true, .end_override = ACID_END_CONTINUE + 1};
    patch->steps[2] = (AcidStep){.key = ACID_ROOT, .enabled = true, .slice = 1,
        .full_slice = true, .end_override = ACID_END_STOP + 1};
    static float audio[18000 * JB_CHANNELS];
    acid_start(&synth);
    acid_render(&synth, audio, 18000);
    assert(audio[2000 * JB_CHANNELS] > .02f);
    assert(audio[8000 * JB_CHANNELS] < -.02f);
    assert(fabsf(audio[14000 * JB_CHANNELS]) < .0001f);
    assert(!synth.slice_voice_count);
    // A FULL loop stops repeating on the next step, including a rest.
    patch->steps[1].enabled = patch->steps[2].enabled = false;
    acid_start(&synth);
    acid_render(&synth, audio, 9000);
    assert(fabsf(audio[8500 * JB_CHANNELS]) < .0001f);
    assert(!synth.slice_voice_count);
    // Revisiting the same step on a one-step page cannot accumulate loops.
    patch->step_count = 1;
    acid_start(&synth);
    for (int repeat = 0; repeat < 40; repeat++) {
        acid_render(&synth, audio, 6000);
        assert(synth.slice_voice_count <= 2);
        assert(audio[2000 * JB_CHANNELS] > .02f);
    }
    jb_clear(&patch->sample);
}

static void test_full_slice(void)
{
    Acid acid;
    acid_init(&acid);
    AcidPatch *patch = &acid.patch;
    patch->bpm = 120;
    patch->oscillators[0] = ACID_SAMPLE;
    patch->sample.frames = patch->sample.last = 17000;
    patch->sample.root = ACID_ROOT;
    assert(jb_pcm_allocate(&patch->sample, patch->sample.frames));
    for (unsigned i = 0; i < patch->sample.frames * JB_CHANNELS; i++)
        patch->sample.pcm[i] = 12000;
    assert(acid_add_marker(patch, 1000));
    memset(patch->steps, 0, sizeof patch->steps);
    patch->steps[0] = (AcidStep){.key = ACID_ROOT, .enabled = true, .slice = 2};
    static float audio[20000 * JB_CHANNELS];
    acid_start(&acid);
    acid_render(&acid, audio, 20000);
    assert(fabsf(audio[2 * 7000]) < .0001f);
    patch->steps[0].full_slice = true;
    patch->sample_end = ACID_END_STOP;
    acid_start(&acid);
    acid_render(&acid, audio, 20000);
    assert(audio[2 * 7000] > .02f && audio[2 * 14000] > .02f);
    assert(fabsf(audio[2 * 18000]) < .0001f);
    float first_alone = audio[2 * 6500];
    patch->steps[1] = (AcidStep){.key = ACID_ROOT, .enabled = true, .slice = 1, .full_slice = true};
    acid_start(&acid);
    acid_render(&acid, audio, 6501);
    assert(acid.slice_voice_count == 2);
    assert(acid.slice_voices[0].position == 6501 && acid.slice_voices[1].position == 501);
    assert(audio[2 * 6500] > first_alone * 1.5f);
    acid_render(&acid, audio, 500);
    assert(acid.slice_voice_count == 1 && acid.slice_voices[0].first == 1000);

    char directory[] = "/tmp/temporaman-acid-full-XXXXXX";
    assert(mkdtemp(directory));
    char project[128];
    snprintf(project, sizeof project, "%s/full.tacid", directory);
    AcidPatch restored = {0};
    assert(acid_project_save(project, patch) && acid_project_load(project, &restored));
    assert(restored.steps[0].full_slice && restored.steps[0].slice == 2);
    jb_clear(&restored.sample);
    patch->steps[0].slice = 0;
    patch->steps[1].enabled = false;
    acid_start(&acid);
    acid_render(&acid, audio, 7000);
    assert(acid.slice_voice_count == 1 && acid.slice_voices[0].first == 0 && audio[2 * 6999] > .02f);
    assert(acid_project_save(project, patch) && acid_project_load(project, &restored));
    assert(restored.marker_count == 1 && restored.steps[0].full_slice && !restored.steps[0].slice);
    jb_clear(&restored.sample);
    patch->steps[0].slice = 3;  /* Only two valid slices in this sample. */
    acid_start(&acid);
    acid_render(&acid, audio, 7000);
    assert(acid.slice_voice_count == 0 && fabsf(audio[2 * 6999]) < .0001f);

    AcidPair pair;
    acid_pair_init(&pair);
    pair.channels[0].patch.bpm = patch->bpm;
    pair.channels[0].patch.volume = 0;
    pair.channels[1].patch = *patch;
    memset(&patch->sample, 0, sizeof patch->sample);
    AcidPatch *b = &pair.channels[1].patch;
    acid_remove_marker(b, 0);
    b->sample.first = 2000;
    b->sample.last = 12000;
    b->steps[0].full_slice = true;
    assert(!b->marker_count && !b->steps[0].slice && acid_step_can_play_full(b, &b->steps[0]));
    AcidProject dual, loaded = {0};
    acid_pair_snapshot(&pair, &dual);
    assert(acid_pair_save(project, &dual) && acid_pair_load(project, &loaded));
    assert(loaded.channels[1].steps[0].full_slice && !loaded.channels[1].marker_count);
    acid_project_clear(&dual);
    pair.channels[1].patch = loaded.channels[1];
    acid_pair_start(&pair);
    acid_pair_render(&pair, audio, 20000);
    assert(audio[2 * 7000] > .02f && fabsf(audio[2 * 11000]) < .0001f);
    acid_project_clear(&loaded);
    assert(!unlink(project) && !rmdir(directory));
}

static void test_clear_all(void)
{
    AcidPair pair;
    acid_pair_init(&pair);
    for (int index = 0; index < 2; index++) {
        AcidPatch *patch = &pair.channels[index].patch;
        assert(jb_pcm_allocate(&patch->sample, 128));
        patch->sample.last = patch->sample.frames = 128;
        assert(acid_add_marker(patch, 64));
        patch->steps[0].enabled = true;
        patch->fx_count = 1;
        patch->automated = 1;
        pair.channels[index].playing = true;
    }
    acid_pair_clear(&pair);
    for (int index = 0; index < 2; index++) {
        const Acid *channel = &pair.channels[index];
        assert(!channel->playing && !channel->patch.sample.pcm);
        assert(!channel->patch.marker_count && !channel->patch.fx_count && !channel->patch.automated);
        assert(channel->patch.step_count == ACID_PAGE_STEPS);
        for (int i = 0; i < ACID_STEPS; i++)
            assert(!channel->patch.steps[i].enabled && !channel->patch.steps[i].slice);
    }
}

static void test_sample_crop(void)
{
    AcidApp app = {0};
    acid_pair_init(&app.synth);
    AcidPatch *patch = &app.synth.channels[0].patch;
    Pad *sample = &patch->sample;
    assert(jb_pcm_allocate(sample, 400));
    sample->frames = 400;
    sample->first = 70;
    sample->last = 310;
    sample->root = 58;
    for (unsigned i = 0; i < sample->frames * JB_CHANNELS; i++)
        sample->pcm[i] = (int16_t)i;
    assert(acid_add_marker(patch, 160));
    patch->steps[1].slice = 2;
    patch->steps[1].full_slice = true;
    acid_crop_sample(&app);
    assert(app.media_thread);
    for (int attempt = 0; app.media_thread && attempt < 500; attempt++) {
        acid_media_poll(&app);
        SDL_Delay(10);
    }
    assert(!app.media_thread && sample->frames == 240 && sample->first == 0 && sample->last == 240);
    assert(sample->pcm[0] == 140 && sample->pcm[479] == 619 && sample->root == 58);
    assert(patch->markers[0] == 90 && patch->marker_count == 1);
    assert(patch->steps[1].slice == 2 && patch->steps[1].full_slice);
    assert(app.wave_start == 0 && app.wave_span == 240);
    jb_clear(sample);
}

static void test_step_effect(void)
{
    AcidPair pair;
    acid_pair_init(&pair);
    assert(acid_set_page_length(&pair, 0, 2) && acid_set_page_length(&pair, 1, 2));
    for (int channel = 0; channel < 2; channel++) {
        AcidPatch *patch = &pair.channels[channel].patch;
        patch->bpm = 137;
        patch->oscillators[0] = ACID_SINE;
        for (int i = 0; i < ACID_STEPS; i++)
            patch->steps[i] = (AcidStep){.key = ACID_ROOT + channel * 7, .enabled = true};
    }
    AcidPatch *patch = &pair.channels[0].patch;
    patch->volume = .4f;
    pair.channels[1].patch.volume = .75f;
    const unsigned step = ACID_PAGE_STEPS;
    patch->steps[step].fx.effect_count = 2;
    patch->steps[step].fx.effects[0] = (FxOverrides){.name = "distortion", .count = 2, .values = {
        {.parameter = "drive", .enabled = true, .value.number = .2f},
        {.parameter = "dist_type", .enabled = true, .choice = true, .value.option = "hard_clip"}}};
    patch->steps[step].fx.effects[1] = (FxOverrides){.name = "keiko_gain", .count = 1, .values = {
        {.parameter = "gain", .enabled = true, .value.number = -6.f}}};
    AcidProject project, loaded = {0};
    acid_pair_snapshot(&pair, &project);
    char directory[] = "/tmp/temporacid-step-fx-XXXXXX", path[128], wav[128], error[128] = {0};
    assert(mkdtemp(directory));
    snprintf(path, sizeof path, "%s/project.tacid", directory);
    snprintf(wav, sizeof wav, "%s/project.wav", directory);
    assert(acid_pair_save(path, &project) && acid_pair_load(path, &loaded));
    assert(!loaded.channels[1].steps[step].fx.effect_count);
    AcidStep *restored = &loaded.channels[0].steps[step];
    assert(restored->fx.effect_count == 2 && !strcmp(restored->fx.effects[1].name, "keiko_gain"));
    FxOverrides *effect = &restored->fx.effects[0];
    assert(!strcmp(effect->name, "distortion") && effect->count == 2);
    assert(effect->values[0].enabled && effect->values[0].value.number == .2f);
    assert(effect->values[1].enabled && effect->values[1].choice &&
        !strcmp(effect->values[1].value.option, "hard_clip"));
    Pad exported = {0};

    static float chops[24000 * JB_CHANNELS], bass[24000 * JB_CHANNELS];
    unsigned frames = acid_frames(patch);
    assert(frames <= 24000);
    acid_pair_start(&pair);
    acid_render(&pair.channels[0], chops, frames);
    acid_render(&pair.channels[1], bass, frames);
    unsigned first = acid_step_frame(patch, 2), end = acid_step_frame(patch, 3);
    float last_gain = powf(10.f, -6.f / 20);
    for (int pass = 0; pass < 2; pass++) {
        effect->values[0].enabled = pass == 0;
        float drive = effect->values[0].enabled ? .2f : .5f;
        assert(acid_export_loop(wav, &loaded, error, sizeof error));
        assert(jb_wave_read(wav, &exported) && frames == exported.frames);
        for (unsigned i = 0; i < frames; i++) {
            if ((i >= first && i < first + 32) || (i >= end - 32 && i < end))
                continue;
            unsigned index = i * JB_CHANNELS;
            float chop = chops[index];
            if (i >= first && i < end) {
                float driven = chop * (1 + drive * 20);
                chop = SDL_clamp(driven, -1.f, 1.f) / (1 + drive * 2) * last_gain;
            }
            float expected = SDL_clamp(chop * .4f + bass[index] * .75f, -1.f, 1.f);
            assert(abs(exported.pcm[index] - (int16_t)lrintf(expected * 32767)) <= 1);
        }
        jb_clear(&exported);
    }
    acid_project_clear(&loaded);
    assert(!unlink(wav) && !unlink(path) && !rmdir(directory));
}

static void test_channels(void)
{
    AcidPair pair;
    acid_pair_init(&pair);
    for (int channel = 0; channel < 2; channel++) {
        AcidPatch *patch = &pair.channels[channel].patch;
        patch->bpm = 120;
        patch->oscillators[0] = ACID_SAMPLE;
        memset(patch->steps, 0, sizeof patch->steps);
        unsigned frames = 1024 * (channel + 1);
        patch->sample.frames = patch->sample.last = frames;
        patch->sample.root = ACID_ROOT;
        assert(jb_pcm_allocate(&patch->sample, frames));
        for (unsigned i = 0; i < frames * JB_CHANNELS; i++)
            patch->sample.pcm[i] = channel ? -16000 : 12000;
        assert(acid_add_marker(patch, frames / 2));
        patch->steps[channel] = (AcidStep){.key = ACID_ROOT, .enabled = true,
            .slice = channel + 1, .full_slice = true};
    }
    AcidProject project, loaded = {0};
    acid_pair_snapshot(&pair, &project);
    char directory[] = "/tmp/temporaman-dual-acid-XXXXXX";
    assert(mkdtemp(directory));
    char path[128], wav[128], error[140] = {0};
    snprintf(path, sizeof path, "%s/channels.tacid", directory);
    snprintf(wav, sizeof wav, "%s/channels.wav", directory);
    assert(acid_pair_save(path, &project) && acid_pair_load(path, &loaded));
    assert(loaded.channels[0].sample.frames == 1024 && loaded.channels[1].sample.frames == 2048);
    assert(loaded.channels[0].volume == 1.f && loaded.channels[1].volume == 1.f);
    assert(loaded.channels[0].sample.pcm[0] == 12000 && loaded.channels[1].sample.pcm[0] == -16000);
    assert(!loaded.channels[0].steps[1].enabled && !loaded.channels[1].steps[0].enabled);
    assert(loaded.channels[0].steps[0].slice == 1 && loaded.channels[1].steps[1].slice == 2);
    static float audio[7000 * JB_CHANNELS];
    acid_pair_start(&pair);
    acid_pair_render(&pair, audio, 7000);
    assert(audio[2 * 300] > .02f && audio[2 * 6300] < -.02f);
    assert(acid_export_loop(wav, &loaded, error, sizeof error));
    Pad exported = {0};
    assert(jb_wave_read(wav, &exported) && exported.frames == acid_frames(&project.channels[0]));
    for (int i = 0; i < 7000 * JB_CHANNELS; i++)
        assert(abs(exported.pcm[i] - (int16_t)lrintf(audio[i] * 32767)) <= 1);
    jb_clear(&exported);

    Acid *breakbeat = &pair.channels[0], *bass = &pair.channels[1];
    static float chops[7000 * JB_CHANNELS], synth[7000 * JB_CHANNELS];
    bass->patch.oscillators[0] = ACID_SAW;
    acid_start(breakbeat);
    acid_render(breakbeat, chops, 7000);
    acid_pair_start(&pair);
    acid_pair_render(&pair, audio, 7000);
    // B's first step is a rest. Enabling its oscillator must leave A at unity.
    assert(fabsf(audio[2 * 300] - chops[2 * 300]) < .00001f);
    bass->patch.steps[0] = (AcidStep){.key = ACID_ROOT - 5, .enabled = true};
    acid_start(bass);
    acid_render(bass, synth, 7000);
    acid_pair_start(&pair);
    acid_pair_render(&pair, audio, 7000);
    assert(fabsf(synth[2 * 300]) > .005f);
    for (int i = 0; i < 7000 * JB_CHANNELS; i++)
        assert(fabsf(audio[i] - SDL_clamp(chops[i] + synth[i], -1.f, 1.f)) < .00001f);

    breakbeat->patch.volume = .25f;
    bass->patch.volume = .75f;
    acid_pair_start(&pair);
    acid_pair_render(&pair, audio, 7000);
    for (int i = 0; i < 7000 * JB_CHANNELS; i++)
        assert(fabsf(audio[i] - SDL_clamp(chops[i] * .25f + synth[i] * .75f, -1.f, 1.f)) < .00001f);
    acid_pair_snapshot(&pair, &project);
    assert(acid_pair_save(path, &project) && acid_pair_load(path, &loaded));
    assert(loaded.channels[0].volume == .25f && loaded.channels[1].volume == .75f);
    assert(loaded.channels[0].mix == breakbeat->patch.mix && loaded.channels[1].mix == bass->patch.mix);
    assert(acid_export_loop(wav, &loaded, error, sizeof error));
    assert(jb_wave_read(wav, &exported));
    for (int i = 0; i < 7000 * JB_CHANNELS; i++)
        assert(abs(exported.pcm[i] - (int16_t)lrintf(audio[i] * 32767)) <= 1);
    jb_clear(&exported);

    loaded.channels[0].fx_count = 1;
    loaded.channels[0].effects[0] = (StepFx){.count = 1,
        .effect = "keyed_sidechain", .parameter = "source", .points = {{0, 1}}};
    assert(acid_export_loop(wav, &loaded, error, sizeof error));
    assert(jb_wave_read(wav, &exported));
    unsigned overlap = 300 * JB_CHANNELS;
    float kick = chops[overlap] * .25f;
    float bass_dry = synth[overlap] * .75f;
    assert(fabsf(exported.pcm[overlap] / 32767.f - kick) < .8f * fabsf(bass_dry));
    jb_clear(&exported);
    loaded.channels[0].volume = 0;
    assert(acid_export_loop(wav, &loaded, error, sizeof error));
    assert(jb_wave_read(wav, &exported));
    assert(fabsf(exported.pcm[overlap] / 32767.f - bass_dry) < .0001f);
    jb_clear(&exported);

    loaded.channels[0].volume = .25f;
    loaded.channels[0].fx_count = 0;
    loaded.channels[1].sequence_fx = (AcidFxRack){.effect_count = 1, .effects = {
        {.name = "keiko_gain", .count = 1, .values = {
            {.parameter = "gain", .value.number = -6.f, .enabled = true}}}}};
    assert(acid_pair_save(path, &loaded) && acid_pair_load(path, &loaded));
    assert(!loaded.channels[0].sequence_fx.effect_count && loaded.channels[1].sequence_fx.effect_count == 1);
    assert(acid_export_loop(wav, &loaded, error, sizeof error));
    assert(jb_wave_read(wav, &exported));
    const float sequence_gain = powf(10.f, -.3f);
    for (int i = 0; i < 7000 * JB_CHANNELS; i++) {
        float mixed = chops[i] * .25f + synth[i] * .75f * sequence_gain;
        assert(abs(exported.pcm[i] - (int16_t)lrintf(mixed * 32767)) <= 1);
    }
    jb_clear(&exported);

    acid_pair_stop(&pair);
    breakbeat->audition = true;
    acid_pair_render(&pair, audio, 1);
    assert(fabsf(audio[0] - 12000.f / 32768.f * .55f * .25f) < .00001f);

    project.channels[0].oscillators[1] = ACID_SAMPLE;
    assert(acid_project_save(path, &project.channels[0]) && acid_pair_load(path, &loaded));
    assert(loaded.channels[1].steps[0].enabled && loaded.channels[1].oscillators[0] == ACID_SAMPLE);
    assert(loaded.channels[0].sample.pcm == loaded.channels[1].sample.pcm);
    acid_project_clear(&loaded);
    acid_project_clear(&project);
    assert(!unlink(wav) && !unlink(path) && !rmdir(directory));
}

static void test_custom_pages(void)
{
    AcidPair pair;
    acid_pair_init(&pair);
    AcidPatch *a = &pair.channels[0].patch, *b = &pair.channels[1].patch;
    a->bpm = b->bpm = 120;
    assert(acid_set_page_length(&pair, 0, 11));
    assert(acid_set_page_length(&pair, 1, 16));
    assert(!acid_set_page_length(&pair, 0, 0));
    assert(a->step_count == 27 && b->step_count == 27);
    assert(acid_page_offset(a, 1) == 11 && acid_next_step(a, 10) == 16 && acid_next_step(a, 31) == 0);
    assert(acid_clamp_step(a, 15) == 10 && acid_clamp_step(a, 127) == 31);
    a->steps[10] = (AcidStep){.key = ACID_ROOT, .enabled = true, .slide = true};
    a->steps[11] = (AcidStep){.key = ACID_ROOT + 2, .enabled = true};
    a->steps[16] = (AcidStep){.key = ACID_ROOT + 7, .enabled = true};
    assert(acid_slide_destination(a, 10) == 16);
    a->automated = 1u << ACID_CUTOFF;
    a->automation[ACID_CUTOFF][0] = 60000;
    a->automation[ACID_CUTOFF][11 * ACID_AUTOMATION_SUBSTEPS] = 1;
    static float audio[6000 * JB_CHANNELS];
    acid_pair_start(&pair);
    for (int i = 0; i < 11; i++)
        acid_pair_render(&pair, audio, 6000);
    acid_pair_render(&pair, audio, 1);
    assert(pair.channels[0].step == 16 && pair.channels[1].step == 16);
    assert(pair.channels[0].automation_target[ACID_CUTOFF] > .9f);

    char directory[] = "/tmp/temporaman-acid-pages-XXXXXX";
    assert(mkdtemp(directory));
    char path[128], wav[128], error[140] = {0};
    snprintf(path, sizeof path, "%s/pages.tacid", directory);
    snprintf(wav, sizeof wav, "%s/pages.wav", directory);
    AcidProject project, loaded = {0};
    acid_pair_snapshot(&pair, &project);
    assert(acid_pair_save(path, &project) && acid_pair_load(path, &loaded));
    assert(loaded.channels[0].step_count == 27 && loaded.channels[1].page_lengths[0] == 11);
    assert(loaded.channels[0].steps[11].enabled && loaded.channels[0].steps[16].key == ACID_ROOT + 7);
    assert(acid_export_loop(wav, &loaded, error, sizeof error));
    Pad exported = {0};
    assert(jb_wave_read(wav, &exported) && exported.frames == 162000);
    jb_clear(&exported);

    assert(acid_set_page_length(&pair, 1, 3));
    acid_pair_start_page(&pair, 1);
    assert(acid_playback_frames(a, 2) == 18000);
    for (int i = 0; i < 3; i++) {
        acid_pair_render(&pair, audio, 6000);
        assert(pair.channels[0].step == 16 + i && pair.channels[1].step == 16 + i);
    }
    acid_pair_render(&pair, audio, 1);
    assert(pair.channels[0].step == 16 && pair.channels[0].frame == 1);
    acid_pair_start(&pair);
    acid_pair_render(&pair, audio, 1);
    assert(pair.channels[0].step == 0);

    for (int page = 0; page < 6; page++)
        assert(acid_set_page_length(&pair, page, page == 5 ? 4 : 16));
    assert(a->step_count == 84 && b->step_count == 84 && acid_frames(a) == 504000);
    assert(acid_next_step(a, 83) == 0);
    acid_pair_snapshot(&pair, &project);
    assert(acid_pair_save(path, &project) && acid_pair_load(path, &loaded));
    assert(loaded.channels[0].step_count == 84 && loaded.channels[1].page_lengths[5] == 4);
    acid_project_clear(&loaded);
    assert(!unlink(path) && !unlink(wav) && !rmdir(directory));
}

static void test_page_copy_delete(void)
{
    AcidPair pair;
    acid_pair_init(&pair);
    assert(!acid_delete_page(&pair, 0));
    assert(acid_set_page_length(&pair, 0, 4));
    assert(acid_set_page_length(&pair, 1, 3));
    assert(acid_set_page_length(&pair, 2, 8));
    const int page = ACID_PAGE_STEPS, ticks = page * ACID_AUTOMATION_SUBSTEPS;
    for (int channel = 0; channel < 2; channel++) {
        AcidPatch *patch = &pair.channels[channel].patch;
        patch->steps[page] = (AcidStep){.key = 48 + channel, .enabled = true, .accent = true};
        patch->steps[2 * page] = (AcidStep){.key = 60 + channel, .enabled = true};
        patch->automated = 1u << ACID_CUTOFF;
        patch->automation[ACID_CUTOFF][0] = 12000 + channel;
        patch->automation[ACID_CUTOFF][ticks + 3] = 23000 + channel;
        patch->automation[ACID_CUTOFF][2 * ticks + 1] = 34000 + channel;
    }
    acid_pair_start(&pair);
    pair.channels[0].step = pair.channels[1].step = 2;
    assert(acid_copy_page(&pair, 1));
    assert(pair.channels[0].playing && pair.channels[0].step == -1 && pair.channels[1].step == -1);
    for (int channel = 0; channel < 2; channel++) {
        AcidPatch *patch = &pair.channels[channel].patch;
        assert(patch->step_count == 18 && patch->page_lengths[2] == 3 && patch->page_lengths[3] == 8);
        assert(patch->steps[2 * page].key == 48 + channel && patch->steps[2 * page].accent);
        assert(patch->steps[3 * page].key == 60 + channel);
        assert(patch->automation[ACID_CUTOFF][2 * ticks] == 12000 + channel);
        assert(patch->automation[ACID_CUTOFF][2 * ticks + 3] == 23000 + channel);
        assert(patch->automation[ACID_CUTOFF][3 * ticks + 1] == 34000 + channel);
    }
    assert(acid_delete_page(&pair, 2));
    for (int channel = 0; channel < 2; channel++) {
        AcidPatch *patch = &pair.channels[channel].patch;
        assert(patch->step_count == 15 && patch->page_lengths[2] == 8 && patch->page_lengths[3] == 0);
        assert(patch->steps[2 * page].key == 60 + channel && !patch->steps[3 * page].enabled);
        assert(patch->automation[ACID_CUTOFF][2 * ticks + 1] == 34000 + channel);
        assert(!patch->automation[ACID_CUTOFF][3 * ticks + 1]);
    }
    for (int i = 3; i < ACID_PAGES; i++)
        assert(acid_set_page_length(&pair, i, 1));
    assert(!acid_copy_page(&pair, 0));
}

static void test_page_reorder(void)
{
    AcidPair pair;
    acid_pair_init(&pair);
    const int steps = ACID_PAGE_STEPS, ticks = steps * ACID_AUTOMATION_SUBSTEPS;
    for (int page = 0; page < 4; page++)
        assert(acid_set_page_length(&pair, page, page + 2));
    for (int channel = 0; channel < 2; channel++) {
        AcidPatch *patch = &pair.channels[channel].patch;
        for (int page = 0; page < 4; page++) {
            patch->steps[page * steps] = (AcidStep){.key = 48 + page * 2 + channel,
                .enabled = true, .accent = page == 1, .slide = page == 2};
            patch->automation[ACID_CUTOFF][page * ticks + 1] = 20000 + page * 1000 + channel;
        }
        patch->automation[ACID_CUTOFF][0] = 19000 + channel;
        patch->automated = 1u << ACID_CUTOFF;
    }
    assert(!acid_reorder_page(&pair, 0, -1));
    assert(!acid_reorder_page(&pair, 4, 0));
    assert(!acid_reorder_page(&pair, 1, 1));
    acid_pair_start_page(&pair, 1);
    assert(acid_reorder_page(&pair, 1, 3));
    assert(pair.channels[0].page_loop == 4 && pair.channels[1].page_loop == 4);
    const int forward[] = {0, 2, 3, 1};
    for (int channel = 0; channel < 2; channel++) {
        AcidPatch *patch = &pair.channels[channel].patch;
        for (int page = 0; page < 4; page++) {
            int source = forward[page];
            assert(acid_page_length(patch, page) == source + 2);
            assert(patch->steps[page * steps].key == 48 + source * 2 + channel);
            assert(patch->steps[page * steps].accent == (source == 1));
            assert(patch->steps[page * steps].slide == (source == 2));
            assert(patch->automation[ACID_CUTOFF][page * ticks + 1] == 20000 + source * 1000 + channel);
        }
        assert(patch->step_count == 14 && patch->automation[ACID_CUTOFF][ticks] == 21000 + channel);
        assert(patch->automation[ACID_CUTOFF][3 * ticks] == 20000 + channel);
    }
    assert(acid_reorder_page(&pair, 3, 0));
    assert(pair.channels[0].page_loop == 1 && pair.channels[1].page_loop == 1);
    assert(pair.channels[0].patch.steps[0].key == 50);
    assert(pair.channels[1].patch.steps[steps].key == 49);
    assert(acid_page_length(&pair.channels[0].patch, 0) == 3);
}

static void test_figlib_oscillators(void)
{
    assert(acid_bank_load("acid-oscillators.bin"));
    for (AcidWave wave = ACID_SAMPLE + 1; wave < ACID_WAVES; wave++) {
        assert(acid_wave_available(wave));
        Acid synth;
        acid_init(&synth);
        synth.patch.oscillators[0] = wave;
        acid_start(&synth);
        float audio[4096 * JB_CHANNELS];
        acid_render(&synth, audio, 4096);
        float peak = 0;
        for (size_t i = 0; i < sizeof audio / sizeof *audio; i++) {
            assert(isfinite(audio[i]));
            peak = SDL_max(peak, fabsf(audio[i]));
        }
        assert(peak > .0001f);
    }
    double position = 96000;
    assert(acid_bank_sample(ACID_kick_808, &position, 1) == 0);
    acid_bank_sample(ACID_supersaw, &position, 1);
    assert(position < 96000);

    AcidPair pair;
    AcidProject saved, loaded = {0};
    acid_pair_init(&pair);
    pair.channels[0].patch.oscillators[1] = ACID_fm_op;
    pair.channels[1].patch.oscillators[0] = ACID_kick_808;
    acid_pair_snapshot(&pair, &saved);
    char directory[] = "/tmp/temporacid-oscillators.XXXXXX", path[128];
    assert(mkdtemp(directory));
    snprintf(path, sizeof path, "%s/oscillators.tacid", directory);
    assert(acid_pair_save(path, &saved) && acid_pair_load(path, &loaded));
    assert(loaded.channels[0].oscillators[1] == ACID_fm_op);
    assert(loaded.channels[1].oscillators[0] == ACID_kick_808);
    acid_project_clear(&loaded);
    assert(!unlink(path) && !rmdir(directory));
    acid_bank_close();
}

static void test_clean_float_roundtrips(void)
{
    char directory[] = "/tmp/acid-clean-roundtrip-XXXXXX";
    assert(mkdtemp(directory));
    char path[256], project_path[256], error[140] = {0};
    snprintf(path,sizeof path,"%s/loop.wav",directory);
    snprintf(project_path,sizeof project_path,"%s/project.tacid",directory);
    AcidPair *pair = calloc(1,sizeof *pair);
    assert(pair);
    acid_pair_clear(pair);
    assert(acid_set_page_length(pair,0,1));
    AcidPatch *patch = &pair->channels[0].patch;
    patch->clean_sample = true;
    patch->oscillators[0] = ACID_SAMPLE;
    patch->steps[0] = (AcidStep){.key=ACID_ROOT,.enabled=true,.full_slice=true};
    uint32_t frames = acid_playback_frames(patch,0);
    Pad *sample = &patch->sample;
    assert(jb_pcm_allocate(sample,frames) && jb_precise_allocate(sample,frames));
    sample->frames = sample->last = frames;
    sample->root = ACID_ROOT;
    float *original = malloc((size_t)frames*JB_CHANNELS*sizeof(float));
    assert(original);
    for (uint32_t i=0;i<frames;i++) {
        original[2*i] = .2f*sinf(i*.071f)+.00000017f;
        original[2*i+1] = .13f*cosf(i*.113f)-.00000023f;
        for (int channel=0;channel<JB_CHANNELS;channel++) {
            float value=original[2*i+channel];
            sample->precise[2*i+channel]=value;
            sample->pcm[2*i+channel]=(int16_t)lrintf(value*32768.f);
        }
    }
    AcidProject project,restored={0};
    acid_pair_snapshot(pair,&project);
    assert(acid_pair_save(project_path,&project) && acid_pair_load(project_path,&restored));
    assert(restored.channels[0].clean_sample && restored.channels[0].sample.precise);
    assert(!memcmp(restored.channels[0].sample.precise,original,(size_t)frames*JB_CHANNELS*sizeof(float)));
    acid_project_clear(&restored);
    for (int pass=0;pass<5;pass++) {
        acid_pair_snapshot(pair,&project);
        assert(acid_export_page_precise(path,&project,0,error,sizeof error));
        Pad loaded={0};
        assert(jb_wave_read_precise(path,&loaded) && loaded.frames==frames && loaded.precise);
        assert(!memcmp(loaded.precise,original,(size_t)frames*JB_CHANNELS*sizeof(float)));
        jb_clear(sample);
        *sample=loaded;
        sample->root=ACID_ROOT;
    }
    /* Clean source does not bypass explicit FigLib processing. */
    patch->fx_count=1;
    patch->effects[0]=(StepFx){.effect="keiko_gain",.parameter="gain",.count=1,.points={{0,-6}}};
    acid_pair_snapshot(pair,&project);
    assert(acid_export_page_precise(path,&project,0,error,sizeof error));
    Pad processed={0};
    assert(jb_wave_read_precise(path,&processed) && processed.precise);
    for (uint32_t i=0;i<frames*JB_CHANNELS;i++)
        assert(fabsf(processed.precise[i]-original[i]*powf(10.f,-6.f/20.f))<.000002f);
    jb_clear(&processed);
    patch->fx_count=0;patch->clean_sample=false;
    float colored[512*JB_CHANNELS];
    acid_pair_start(pair);acid_pair_render(pair,colored,512);
    assert(colored[200]==colored[201] && fabsf(colored[200]-original[200])>.001f);
    jb_clear(sample);free(original);free(pair);
    assert(!unlink(path) && !unlink(project_path) && !rmdir(directory));
}

static void test_mixed_channel_page_versions(void)
{
    char directory[] = "/tmp/acid-mixed-pages-XXXXXX";
    assert(mkdtemp(directory));
    char path[256];
    snprintf(path, sizeof path, "%s/project.acid", directory);
    AcidPair pair;
    acid_pair_init(&pair);
    AcidProject project, loaded = {0};
    /* A stays in the original format; only B needs explicit page metadata. */
    pair.channels[1].patch.volume = .5f;
    acid_pair_snapshot(&pair, &project);
    assert(acid_pair_save(path, &project) && acid_pair_load(path, &loaded));
    assert(loaded.channels[1].volume == .5f);
    assert(acid_page_length(&loaded.channels[0], 0) == acid_page_length(&loaded.channels[1], 0));
    acid_project_clear(&loaded);
    project.channels[1].volume = 1.f;
    project.channels[1].steps[0].full_slice = true;
    assert(acid_pair_save(path, &project) && acid_pair_load(path, &loaded));
    assert(loaded.channels[1].steps[0].full_slice);
    acid_project_clear(&loaded);
    /* Equal totals with genuinely different page layouts are still rejected. */
    project.channels[1].page_lengths[0] = project.channels[1].page_lengths[1] = 8;
    assert(acid_pair_save(path, &project) && !acid_pair_load(path, &loaded));
    assert(!unlink(path) && !rmdir(directory));
}

static void test_session_recovery(void)
{
    char directory[] = "/tmp/temporacid-session-test-XXXXXX";
    assert(mkdtemp(directory));
    const char *data = getenv("XDG_DATA_HOME");
    char *previous = data ? strdup(data) : NULL;
    assert(!setenv("XDG_DATA_HOME", directory, 1));
    AcidApp *app = calloc(1, sizeof *app);
    assert(app);
    acid_pair_clear(&app->synth);
    acid_session_restore(app);
    assert(app->session);
    for (int i = 0; i < ACID_STEPS; i++)
        assert(!app->synth.channels[0].patch.steps[i].enabled);
    assert(acid_set_page_length(&app->synth, 1, 7));
    AcidPatch *patch = &app->synth.channels[1].patch;
    patch->oscillators[0] = ACID_SAMPLE;
    patch->steps[18] = (AcidStep){.key = 53, .enabled = true, .slide = true, .accent = true};
    patch->controls[ACID_CUTOFF] = .83f;
    patch->automation[ACID_GLIDE][22] = 19000;
    patch->automated = 1u << ACID_GLIDE;
    patch->fx_count = 1;
    strcpy(patch->effects[0].effect, "distortion");
    strcpy(patch->effects[0].parameter, "drive");
    patch->effects[0].count = 1;
    patch->effects[0].points[0].value = .4f;
    assert(jb_pcm_allocate(&patch->sample, 256));
    patch->sample.frames = patch->sample.last = 256;
    patch->sample.root = 36;
    patch->sample.pcm[42] = 1234;
    patch->marker_count = 1;
    patch->markers[0] = 128;
    app->channel = 1;
    app->selected = 18;
    app->channel_step[0] = 3;
    strcpy(app->project_path, "/tmp/my-original.acid");
    acid_session_poll(app); /* Worker keeps the old sample alive when it is replaced. */
    jb_clear(&patch->sample);
    assert(jb_pcm_allocate(&patch->sample, 128));
    patch->sample.frames = patch->sample.last = 128;
    patch->sample.root = 36;
    patch->sample.pcm[42] = 5678;
    patch->markers[0] = 64;
    patch->steps[18].key = 55;
    acid_pair_start(&app->synth);
    acid_session_close(app); /* Flush the final edit, even if a prior save was running. */
    acid_pair_clear(&app->synth);
    app->channel = app->selected = 0;
    app->project_path[0] = 0;
    acid_session_restore(app);
    patch = &app->synth.channels[1].patch;
    assert(app->channel == 1 && app->selected == 18 && app->channel_step[0] == 3);
    assert(!strcmp(app->project_path, "/tmp/my-original.acid"));
    assert(!app->synth.channels[0].playing && !app->synth.channels[1].playing);
    assert(acid_page_length(patch, 1) == 7);
    assert(patch->steps[18].key == 55 && patch->steps[18].slide && patch->steps[18].accent);
    assert(patch->sample.frames == 128 && patch->sample.pcm[42] == 5678);
    assert(app->wave_span == 128);
    assert(patch->marker_count == 1 && patch->markers[0] == 64);
    assert(patch->automation[ACID_GLIDE][22] == 19000);
    assert(fabsf(patch->controls[ACID_CUTOFF] - .83f) < .0001f);
    assert(patch->fx_count == 1 && !strcmp(patch->effects[0].effect, "distortion"));
    acid_session_close(app);
    acid_pair_clear(&app->synth);
    free(app);
    char path[4096];
    snprintf(path, sizeof path, "%s/Temporaman/TemporAcid/last-session.acid", directory);
    assert(!unlink(path));
    snprintf(path, sizeof path, "%s/Temporaman/TemporAcid/last-session.view", directory);
    assert(!unlink(path));
    snprintf(path, sizeof path, "%s/Temporaman/TemporAcid", directory);
    assert(!rmdir(path));
    snprintf(path, sizeof path, "%s/Temporaman", directory);
    assert(!rmdir(path) && !rmdir(directory));
    if (previous) {
        assert(!setenv("XDG_DATA_HOME", previous, 1));
        free(previous);
    } else
        assert(!unsetenv("XDG_DATA_HOME"));
}

int main(void)
{
    assert(SDL_Init(0) == 0);
    Acid acid;
    acid_init(&acid);
    acid.patch.bpm = 120;
    assert(acid_frames(&acid.patch) == 96000);
    assert(jb_pcm_allocate(&acid.patch.sample, 18000));
    acid.patch.sample.frames = acid.patch.sample.last = 18000;
    acid.patch.sample.root = ACID_ROOT;
    for (int i = 0; i < 18000; i++)
        for (int channel = 0; channel < JB_CHANNELS; channel++)
            acid.patch.sample.pcm[i * JB_CHANNELS + channel] = (int16_t)(14000 * sinf(i * .026f));

    acid.patch.oscillators[0] = ACID_SAMPLE;
    acid.patch.oscillators[1] = ACID_TRIANGLE;
    for (int i = 0; i < ACID_STEPS; i++)
        acid.patch.steps[i] = (AcidStep){.key = ACID_ROOT};
    acid.patch.steps[0] = (AcidStep){.key = ACID_ROOT, .enabled = true, .slide = true};
    acid.patch.steps[1] = (AcidStep){.key = ACID_ROOT + 12, .enabled = true, .accent = true};
    acid.patch.steps[2] = (AcidStep){.key = ACID_ROOT + 7, .enabled = true};
    static float output[6000 * JB_CHANNELS];
    acid_start(&acid);
    acid_render(&acid, output, 6000);
    assert(acid.step == 0 && acid.sample_pos == 6000);
    assert(fabsf(output[998]) > .01f);
    for (size_t n = 0; n < sizeof output / sizeof *output; n++)
        assert(isfinite(output[n]) && fabsf(output[n]) < 1);
    acid_render(&acid, output, 100);
    assert(acid.step == 1 && acid.sample_pos > 6100);
    assert(acid.pitch > ACID_ROOT && acid.pitch < ACID_ROOT + 12);
    acid_render(&acid, output, 5900);
    acid_render(&acid, output, 100);
    assert(acid.step == 2 && acid.sample_pos < 200);

    acid.patch.oscillators[1] = ACID_OFF;
    acid.patch.sample.last = 1024;
    acid_start(&acid);
    acid_render(&acid, output, 6000);
    assert(acid.step == 0 && acid.sample_pos == 6000 % 1024);
    acid_render(&acid, output, 300);
    assert(acid.step == 1 && acid.sample_pos > 140 && acid.sample_pos < 280);
    assert(acid.pitch > ACID_ROOT && acid.pitch < ACID_ROOT + 12);
    assert(fabsf(output[340]) > .01f);
    acid_render(&acid, output, 3000);
    assert(fabsf(output[2800]) > .01f);
    acid_render(&acid, output, 2500);
    assert(fabsf(output[4900]) < .0001f);

    acid.patch.sample.last = 6100;
    acid_start(&acid);
    acid_render(&acid, output, 6000);
    assert(acid.sample_pos == 6000);
    acid_render(&acid, output, 2000);
    assert(acid.step == 1 && acid.sample_pos > 1900 && acid.sample_pos < 3900);
    assert(fabsf(output[2200]) > .01f);

    acid.patch.steps[0].slide = false;
    acid.patch.sample.last = 1024;
    acid_start(&acid);
    acid_render(&acid, output, 4000);
    assert(acid.sample_pos == 1024 && fabsf(output[7000]) < .0001f);
    acid.patch.steps[0].slide = true;

    acid.patch.sample_end = ACID_END_LOOP;
    acid_start(&acid);
    acid_render(&acid, output, 6000);
    assert(acid.sample_pos == 6000 % 1024);
    acid_render(&acid, output, 40);
    assert(acid.step == 1 && acid.sample_pos > 6000 % 1024 + 40);
    acid.patch.sample_end = ACID_END_STOP;
    acid.patch.sample.last = 18000;
    acid_stop(&acid);
    acid_render(&acid, output, 1);
    assert(output[0] == 0);
    acid.patch.step_count = ACID_STEPS;
    acid.patch.oscillators[0] = ACID_SAW;
    acid.patch.steps[127] = (AcidStep){.key = ACID_ROOT, .enabled = true};
    assert(acid_frames(&acid.patch) == 768000);
    acid_start(&acid);
    for (int i = 0; i < ACID_STEPS - 1; i++)
        acid_render(&acid, output, 6000);
    acid_render(&acid, output, 6000);
    assert(acid.step == 127 && acid.active);
    acid_render(&acid, output, 1);
    assert(acid.step == 0);
    acid_stop(&acid);
    acid.patch.sample.first = 10;
    acid.patch.sample.last = 16;
    acid.audition = true;
    acid.audition_pos = 0;
    acid_render(&acid, output, 15);
    assert(output[0] != 0 && output[6 * JB_CHANNELS] == 0 && !acid.audition);
    acid.patch.sample_end = ACID_END_LOOP;
    acid.audition = true;
    acid.audition_pos = 0;
    acid_render(&acid, output, 15);
    assert(acid.audition && output[0] != 0 && output[0] == output[6 * JB_CHANNELS]);
    assert(output[JB_CHANNELS] == output[7 * JB_CHANNELS]);
    jb_clear(&acid.patch.sample);
    void (*const tests[])(void) = {
        test_oscillator_slide, test_automation, test_sample_accent, test_project,
        test_effect_rack, test_slices, test_wave_zoom, test_full_slice,
        test_sample_end_modes, test_full_step_modes, test_monitor_spectrum, test_clear_all, test_channels,
        test_step_effect, test_sample_crop, test_custom_pages, test_page_copy_delete,
        test_page_reorder, test_figlib_oscillators, test_sequence_transpose, test_mixed_channel_page_versions, test_session_recovery, test_clean_float_roundtrips,
    };
    for (size_t i = 0; i < SDL_arraysize(tests); i++)
        tests[i]();
    SDL_Quit();
    puts("TemporAcid channel, page length, slice, automation, project, and FigLib playback/export checks passed");
    return 0;
}
