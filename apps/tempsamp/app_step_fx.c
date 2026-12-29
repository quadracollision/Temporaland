#include "ui.h"

#include <stdlib.h>

void app_play(App *a, int pattern, bool song)
{
    StepFxRuntime *fx = &a->step_fx;
    if (!jb_has_step_fx(&a->engine.project, pattern, song)) {
        fx->waiting = false;
        fx_job_cancel(fx->play_job);
        jb_attach_fx_cache(&a->engine, NULL);
        jb_start(&a->engine, pattern, song, true);
        return;
    }
    uint64_t signature = jb_step_fx_signature(&a->engine.project, pattern, song);
    if (fx->cache && signature == fx->cached) {
        fx->waiting = false;
        jb_attach_fx_cache(&a->engine, fx->cache);
        jb_start(&a->engine, pattern, song, true);
        return;
    }
    bool record = a->sequence_record;
    app_stop(a);
    a->sequence_record = record;
    fx->pattern = pattern;
    fx->song = song;
    fx->waiting = true;
    fx->rejected = 0;
    app_status(a, "PREPARING EFFECTS. PRESS PLAY AGAIN TO CANCEL.");
}

void app_load_fx_catalog(App *a)
{
    if (a->step_fx.catalog || a->step_fx.catalog_job)
        return;
    a->step_fx.catalog_job = fx_start_catalog();
    app_status(a, a->step_fx.catalog_job ? "LOADING FIGLIB EFFECTS" : "COULD NOT START FIGLIB");
}

void app_export_fx(App *a, const char *path, int pattern, bool song, bool tails)
{
    StepFxRuntime *fx = &a->step_fx;
    if (fx->export_job) {
        app_status(a, "AN EFFECT EXPORT IS ALREADY RUNNING");
        return;
    }
    fx->export_job = fx_start_render(&a->engine.project, pattern, song, path, tails, 0);
    app_status(a, fx->export_job ? "EXPORTING WAV WITH EFFECTS" : "COULD NOT START EFFECT EXPORT");
}

void app_send_to_tape(App *a, bool song, int pad)
{
    if (!tape_is_open())
        return;
    StepFxRuntime *fx = &a->step_fx;
    if (fx->export_job) {
        app_status(a, "AN EXPORT IS ALREADY RUNNING");
        return;
    }
    if (pad >= 0 && !a->engine.project.pads[pad].pcm) {
        app_status(a, "THAT PAD IS EMPTY");
        return;
    }
    fx->export_job = fx_start_tape_render(&a->engine.project, a->pattern, song, pad);
    fx->send_to_tape = fx->export_job != NULL;
    app_status(a, fx->export_job ? "SENDING TO TAPE" : "COULD NOT START TAPE SEND");
}

static void collect_other_jobs(App *a)
{
    StepFxRuntime *fx = &a->step_fx;
    if (fx_job_ready(fx->catalog_job)) {
        const char *error = fx_job_error(fx->catalog_job);
        if (*error) {
            app_status(a, error);
        } else {
            fx->catalog = fx_job_take_catalog(fx->catalog_job);
            app_status(a, "FIGLIB EFFECTS READY");
        }
        fx_job_free(fx->catalog_job);
        fx->catalog_job = NULL;
    }
    if (fx_job_ready(fx->export_job)) {
        const char *error = fx_job_error(fx->export_job);
        app_status(a, *error ? error : fx->send_to_tape ? "SENT TO TAPE" : "WAV EXPORTED");
        fx->send_to_tape = false;
        fx_job_free(fx->export_job);
        fx->export_job = NULL;
    }
}

void app_sync_step_fx(App *a)
{
    StepFxRuntime *fx = &a->step_fx;
    collect_other_jobs(a);

    app_lock(a);
    bool playing = a->engine.playing;
    bool song = fx->waiting ? fx->song : a->engine.song_mode;
    int pattern = fx->waiting ? fx->pattern : a->engine.pattern;
    app_unlock(a);

    const Project *project = &a->engine.project;
    bool needed = (playing || fx->waiting) && jb_has_step_fx(project, pattern, song);
    uint64_t signature = needed ? jb_step_fx_signature(project, pattern, song) : 0;
    if (signature != fx->desired) {
        fx->desired = signature;
        fx->due = SDL_GetTicks64() + (playing ? 160 : 0);
        if (fx->play_job && fx_job_signature(fx->play_job) != signature)
            fx_job_cancel(fx->play_job);
    }

    FxCache *previous = NULL;
    if (fx_job_ready(fx->play_job)) {
        if (needed && fx_job_signature(fx->play_job) == signature) {
            const char *error = fx_job_error(fx->play_job);
            FxCache *prepared = *error ? NULL : fx_job_take_cache(fx->play_job);
            if (prepared) {
                previous = fx->cache;
                fx->cache = prepared;
                fx->cached = signature;
                app_status(a, "EFFECTS READY");
            } else if (*error) {
                fx->rejected = signature;
                fx->waiting = false;
                app_status(a, error);
            }
        }
        fx_job_free(fx->play_job);
        fx->play_job = NULL;
    }

    const FxCache *next = needed && fx->cached == signature ? fx->cache : NULL;
    app_lock(a);
    if (a->engine.fx_cache != next)
        jb_attach_fx_cache(&a->engine, next);
    if (fx->waiting && (next || !needed)) {
        jb_start(&a->engine, pattern, song, true);
        fx->waiting = false;
    }
    app_unlock(a);
    jb_free_fx_cache(previous);

    if (needed && !next && !fx->play_job && signature != fx->rejected && SDL_GetTicks64() >= fx->due) {
        fx->play_job = fx_start_render(project, pattern, song, NULL, false, signature);
        if (!fx->play_job) {
            fx->waiting = false;
            fx->rejected = signature;
            app_status(a, "COULD NOT PREPARE EFFECTS");
        }
    }
}

void app_free_step_fx(App *a)
{
    StepFxRuntime *fx = &a->step_fx;
    fx_job_cancel(fx->play_job);
    fx_job_cancel(fx->catalog_job);
    fx_job_free(fx->play_job);
    fx_job_free(fx->catalog_job);
    fx_job_free(fx->export_job);
    free(fx->catalog);
    jb_free_fx_cache(fx->cache);
}
