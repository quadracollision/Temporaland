#define _POSIX_C_SOURCE 200809L

#include "figlib_fx.h"

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { STEP_FRAMES = 6000, TOTAL_FRAMES = 4 * STEP_FRAMES };
static Engine engine;
static Project restored;
static float output[TOTAL_FRAMES * JB_CHANNELS];

static void wait_for(FxJob *job)
{
    assert(job);
    for (int attempt = 0; attempt < 400 && !fx_job_ready(job); attempt++)
        SDL_Delay(25);
    assert(fx_job_ready(job));
    const char *error = fx_job_error(job);
    if (*error)
        fprintf(stderr, "Step FX job: %s\n", error);
    assert(!*error);
}

static void fill_pad(int index, int16_t left, int16_t right)
{
    Pad *pad = &engine.project.pads[index];
    pad->frames = pad->last = 160;
    pad->loop = true;
    pad->release = 0;
    assert(jb_pcm_allocate(pad, pad->frames));
    for (uint32_t i = 0; i < pad->frames; i++) {
        pad->pcm[2 * i] = left;
        pad->pcm[2 * i + 1] = right;
    }
}

static float distort(float sample, float drive)
{
    return tanhf(sample * (1 + drive * 20)) / (1 + drive * 2);
}

static void check_frame(int frame, float left, float right)
{
    if (fabsf(output[2 * frame] - left) >= .0001f || fabsf(output[2 * frame + 1] - right) >= .0001f)
        fprintf(stderr, "Frame %d expected %.6f %.6f, got %.6f %.6f\n", frame,
            left, right, output[2 * frame], output[2 * frame + 1]);
    assert(fabsf(output[2 * frame] - left) < .0001f);
    assert(fabsf(output[2 * frame + 1] - right) < .0001f);
}

int main(void)
{
    assert(SDL_Init(0) == 0);
    FxJob *job = fx_start_catalog();
    wait_for(job);
    FxCatalog *catalog = fx_job_take_catalog(job);
    assert(catalog && catalog->count >= 160);
    const FxDefinition *gain = NULL;
    for (int i = 0; i < catalog->count; i++)
        if (!strcmp(catalog->effects[i].name, "keiko_gain"))
            gain = &catalog->effects[i];
    assert(gain && !strcmp(gain->label, "Gain / polarity"));
    assert(gain->count && !strcmp(gain->parameters[0].name, "gain"));
    assert(gain->parameters[0].low == -36 && gain->parameters[0].high == 24);
    free(catalog);
    fx_job_free(job);

    jb_init(&engine);
    Project *p = &engine.project;
    p->bpm = 120;
    Pattern *pattern = &p->patterns[0];
    pattern->steps = 4;
    fill_pad(0, 6554, 8192);
    fill_pad(1, 0, 4096);
    assert(jb_add_note(pattern, (Note){0, JB_C4, 0, 3 * JB_SUBSTEPS, 127}));
    assert(jb_add_note(pattern, (Note){1, JB_C4, 0, 3 * JB_SUBSTEPS, 127}));
    StepFx fx = {.pad = 0, .step = JB_SUBSTEPS, .span = JB_SUBSTEPS, .count = 3, .smooth = true,
        .effect = "distortion", .parameter = "drive", .points = {{0, 0}, {5000, .8f}, {10000, .25f}}};
    assert(jb_set_step_fx(pattern, -1, &fx));
    assert(jb_step_fx_at(pattern, 0, JB_SUBSTEPS + 2) == 0);
    assert(jb_step_fx_at(pattern, 1, JB_SUBSTEPS + 2) < 0);
    StepFx partial = fx;
    partial.span /= 2;
    assert(!jb_set_step_fx(pattern, -1, &partial));

    char dir[] = "/tmp/temporaman-step-fx-check-XXXXXX";
    assert(mkdtemp(dir));
    char project_path[160], wav_path[160];
    snprintf(project_path, sizeof project_path, "%s/project.jbs", dir);
    snprintf(wav_path, sizeof wav_path, "%s/step-fx.wav", dir);
    assert(jb_save(project_path, p));
    assert(jb_load(project_path, &restored));
    const Pattern *loaded = &restored.patterns[0];
    assert(loaded->fx_count == 1 && loaded->count == 2 && loaded->effects[0].smooth);
    assert(!strcmp(loaded->effects[0].effect, "distortion"));
    assert(!strcmp(loaded->effects[0].parameter, "drive"));
    assert(loaded->effects[0].points[1].time == 5000 && loaded->effects[0].points[1].value == .8f);

    uint64_t signature = jb_step_fx_signature(p, 0, false);
    job = fx_start_render(p, 0, false, NULL, false, signature);
    wait_for(job);
    FxCache *cache = fx_job_take_cache(job);
    assert(cache && cache->count == 1 && fx_job_signature(job) == signature);
    fx_job_free(job);

    jb_attach_fx_cache(&engine, cache);
    jb_start(&engine, 0, false, true);
    jb_render(&engine, output, TOTAL_FRAMES);
    float a = 6554.f / 32768, b = .25f, other = .125f;
    check_frame(STEP_FRAMES - 1, a, b + other);
    check_frame(STEP_FRAMES, distort(a, 0), distort(b, 0) + other);
    check_frame(STEP_FRAMES + 1500, distort(a, .4f), distort(b, .4f) + other);
    check_frame(STEP_FRAMES + 3000, distort(a, .8f), distort(b, .8f) + other);
    check_frame(STEP_FRAMES + 5999, distort(a, .25f), distort(b, .25f) + other);
    check_frame(STEP_FRAMES * 2, a, b + other);

    job = fx_start_render(&restored, 0, false, wav_path, false, signature);
    wait_for(job);
    fx_job_free(job);
    Pad exported = {0};
    assert(jb_wave_read(wav_path, &exported) && exported.frames == TOTAL_FRAMES);
    for (unsigned i = 0; i < exported.frames * JB_CHANNELS; i++)
        assert(abs(exported.pcm[i] - (int16_t)lrintf(output[i] * 32767)) <= 1);
    jb_clear(&exported);

    jb_render(&engine, output, TOTAL_FRAMES);
    check_frame(STEP_FRAMES + 1500, distort(a, .4f), distort(b, .4f) + other);
    jb_attach_fx_cache(&engine, NULL);
    jb_free_fx_cache(cache);

    fx.smooth = false;
    assert(jb_set_step_fx(pattern, 0, &fx));
    assert(jb_step_fx_signature(p, 0, false) != signature);
    job = fx_start_render(p, 0, false, NULL, false, signature);
    wait_for(job);
    cache = fx_job_take_cache(job);
    fx_job_free(job);
    assert(cache && cache->count == 1);
    jb_attach_fx_cache(&engine, cache);
    jb_start(&engine, 0, false, false);
    jb_render(&engine, output, TOTAL_FRAMES);
    check_frame(STEP_FRAMES + 2999, distort(a, 0), distort(b, 0) + other);
    check_frame(STEP_FRAMES + 3000, distort(a, .8f), distort(b, .8f) + other);
    check_frame(STEP_FRAMES + 5999, distort(a, .25f), distort(b, .25f) + other);
    jb_attach_fx_cache(&engine, NULL);
    jb_free_fx_cache(cache);

    /* Two pads feed the same nonlinear bus, while the other pads feed a
       second group and the dry mixer. Processing the group as a sum matters. */
    fill_pad(2, 3277, 0);
    fill_pad(3, 0, 300);
    assert(jb_add_note(pattern, (Note){2, JB_C4, 0, 3 * JB_SUBSTEPS, 127}));
    assert(jb_add_note(pattern, (Note){3, JB_C4, 0, 3 * JB_SUBSTEPS, 127}));
    p->pad_group[0] = p->pad_group[2] = 1;
    p->pad_group[3] = 2;
    ModLane group_one = {.group = 1, .curve = {.count = 2, .smooth = true,
        .effect = "distortion", .parameter = "drive",
        .points = {{0, .1f}, {2 * JB_SUBSTEPS * JB_GROUP_RES, .7f}}}};
    ModLane group_two = {.group = 2, .curve = {.count = 1,
        .effect = "distortion", .parameter = "drive", .points = {{0, .4f}}}};
    ModLane later = {.group = 1, .curve = {.count = 1,
        .effect = "distortion", .parameter = "drive", .points = {{0, .32f}}}};
    assert(jb_set_mod_lane(pattern, -1, &group_one));
    assert(jb_set_mod_lane(pattern, -1, &group_two));
    assert(jb_set_mod_lane(pattern, -1, &later));
    p->song_length = 2;
    p->song[0] = 1;
    p->song[1] = 0;
    p->patterns[1].steps = 2;
    assert(jb_has_step_fx(p, 0, true));
    uint64_t before_change = jb_step_fx_signature(p, 0, true);
    p->pad_group[2] = 0;
    assert(jb_step_fx_signature(p, 0, true) != before_change);
    p->pad_group[2] = 1;

    jb_dispose(&restored);
    assert(jb_save(project_path, p) && jb_load(project_path, &restored));
    assert(restored.pad_group[2] == 1 && restored.pad_group[1] == 0 && restored.pad_group[3] == 2);
    assert(restored.patterns[0].lane_count == 3 && restored.patterns[0].fx_count == 1);
    assert(restored.patterns[0].lanes[0].curve.points[1].time == 2 * JB_SUBSTEPS * JB_GROUP_RES);
    assert(restored.patterns[0].lanes[2].curve.points[0].value == .32f);

    job = fx_start_render(p, 0, true, NULL, false, 0);
    wait_for(job);
    cache = fx_job_take_cache(job);
    fx_job_free(job);
    assert(cache && cache->count == 3);
    jb_attach_fx_cache(&engine, cache);
    jb_start(&engine, 0, true, true);
    jb_render(&engine, output, 2 * STEP_FRAMES);
    check_frame(STEP_FRAMES, 0, 0);
    jb_render(&engine, output, TOTAL_FRAMES);

    float grouped_left = .1f + a;
    float extra_group = distort(300.f / 32768, .4f);
    check_frame(3000, distort(distort(grouped_left, .25f), .32f),
        distort(distort(b, .25f), .32f) + extra_group + other);
    check_frame(STEP_FRAMES + 3000, distort(distort(.1f + distort(a, .8f), .55f), .32f),
        distort(distort(distort(b, .8f), .55f), .32f) + extra_group + other);
    check_frame(2 * STEP_FRAMES, distort(distort(grouped_left, .7f), .32f),
        distort(distort(b, .7f), .32f) + extra_group + other);
    check_frame(3 * STEP_FRAMES + 20, 0, 0);

    job = fx_start_render(&restored, 0, true, wav_path, false, 0);
    wait_for(job);
    fx_job_free(job);
    assert(jb_wave_read(wav_path, &exported) && exported.frames == TOTAL_FRAMES + 2 * STEP_FRAMES);
    for (int i = 0; i < TOTAL_FRAMES * JB_CHANNELS; i++)
        assert(abs(exported.pcm[2 * STEP_FRAMES * JB_CHANNELS + i] -
            (int16_t)lrintf(output[i] * 32767)) <= 1);
    jb_clear(&exported);
    jb_attach_fx_cache(&engine, NULL);
    jb_free_fx_cache(cache);

    restored.patterns[0].steps = 1;
    jb_trim_mod_lanes(&restored.patterns[0]);
    const FxPoint end = restored.patterns[0].lanes[0].curve.points[1];
    assert(end.time == JB_SUBSTEPS * JB_GROUP_RES && fabsf(end.value - .4f) < .0001f);
    pattern->lane_count = 0;
    StepFx imported = {.pad = 0, .step = JB_SUBSTEPS, .span = JB_SUBSTEPS, .count = 1,
        .effect = "keiko_gain", .parameter = "gain", .points = {{0, -6.f}}};
    assert(jb_set_step_fx(pattern, 0, &imported));
    job = fx_start_render(p, 0, false, NULL, false, 0);
    wait_for(job);
    cache = fx_job_take_cache(job);
    fx_job_free(job);
    assert(cache && cache->count == 1);
    jb_attach_fx_cache(&engine, cache);
    jb_start(&engine, 0, false, false);
    jb_render(&engine, output, TOTAL_FRAMES);
    const float attenuation = powf(10.f, -.3f);
    check_frame(STEP_FRAMES - 1, a + .1f, b + other + 300.f / 32768);
    check_frame(STEP_FRAMES + 500, a * attenuation + .1f, b * attenuation + other + 300.f / 32768);
    check_frame(STEP_FRAMES * 2, a + .1f, b + other + 300.f / 32768);
    jb_attach_fx_cache(&engine, NULL);
    jb_free_fx_cache(cache);

    imported.smooth = true;
    imported.count = 2;
    imported.points[1] = (FxPoint){JB_FX_TIME, 0};
    assert(jb_set_step_fx(pattern, 0, &imported));
    fx.smooth = true;
    assert(jb_set_step_fx(pattern, -1, &fx));
    jb_dispose(&restored);
    assert(jb_save(project_path, p) && jb_load(project_path, &restored));
    assert(restored.patterns[0].fx_count == 2);
    job = fx_start_render(&restored, 0, false, wav_path, false, 0);
    wait_for(job);
    cache = fx_job_take_cache(job);
    fx_job_free(job);
    assert(cache && cache->count == 1);
    jb_attach_fx_cache(&engine, cache);
    jb_start(&engine, 0, false, false);
    jb_render(&engine, output, TOTAL_FRAMES);
    float gain_at_marker = powf(10.f, -.15f);
    check_frame(STEP_FRAMES + 3000, distort(a * gain_at_marker, .8f) + .1f,
        distort(b * gain_at_marker, .8f) + other + 300.f / 32768);
    assert(jb_wave_read(wav_path, &exported) && exported.frames == TOTAL_FRAMES);
    for (unsigned i = 0; i < exported.frames * JB_CHANNELS; i++)
        assert(abs(exported.pcm[i] - (int16_t)lrintf(output[i] * 32767)) <= 1);
    jb_clear(&exported);
    jb_attach_fx_cache(&engine, NULL);
    jb_free_fx_cache(cache);

    pattern->count = pattern->fx_count = pattern->lane_count = 0;
    memset(p->pad_group, 0, sizeof p->pad_group);
    p->pad_group[0] = 1;
    assert(jb_add_note(pattern, (Note){0, JB_C4, 0, 3 * JB_SUBSTEPS, 127}));
    assert(jb_add_note(pattern, (Note){1, JB_C4, JB_SUBSTEPS, JB_SUBSTEPS, 127}));
    ModLane sidechain = {.group = 1, .curve = {
        .count = 1, .effect = "keyed_sidechain", .parameter = "source", .points = {{0, 2}}}};
    assert(jb_set_mod_lane(pattern, -1, &sidechain));
    job = fx_start_render(p, 0, false, wav_path, false, 0);
    wait_for(job);
    cache = fx_job_take_cache(job);
    fx_job_free(job);
    assert(cache && cache->count == 1);
    jb_attach_fx_cache(&engine, cache);
    jb_start(&engine, 0, false, false);
    jb_render(&engine, output, TOTAL_FRAMES);
    check_frame(100, a, b);
    check_frame(STEP_FRAMES + 3000, a * .15f, b * .15f + other);
    assert(output[2 * (2 * STEP_FRAMES + 100)] < output[2 * (2 * STEP_FRAMES + 5000)]);
    assert(jb_wave_read(wav_path, &exported) && exported.frames == TOTAL_FRAMES);
    for (unsigned i = 0; i < exported.frames * JB_CHANNELS; i++)
        assert(abs(exported.pcm[i] - (int16_t)lrintf(output[i] * 32767)) <= 1);
    jb_clear(&exported);
    jb_attach_fx_cache(&engine, NULL);
    jb_free_fx_cache(cache);
    jb_dispose(&restored);
    jb_dispose(p);
    assert(unlink(project_path) == 0 && unlink(wav_path) == 0 && rmdir(dir) == 0);
    SDL_Quit();
    puts("FigLib step FX and pad-group modulation checks passed, including song and WAV parity");
    return 0;
}
