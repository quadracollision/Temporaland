#define _POSIX_C_SOURCE 200809L
#include "ui.h"

#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static void sound_path(const FigSoundJob *job, char path[96], const char *name)
{
    snprintf(path, 96, "%s/%s", job->directory, name);
}

static void sound_cleanup(FigSoundJob *job)
{
    const char *const names[] = {"sound.wav", "name.txt", "error.txt"};
    char path[96];
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        sound_path(job, path, names[i]);
        unlink(path);
    }
    rmdir(job->directory);
    *job = (FigSoundJob){0};
}

void app_import_fig_sound(App *a, const char *patch)
{
    FigSoundJob *job = &a->fig_sound;
    if (job->pid > 0 || a->capture || a->resampling) {
        app_status(a, job->pid ? "A FIGLIB SOUND IS ALREADY OPEN" : "STOP RECORDING BEFORE LOADING A FIGLIB SOUND");
        return;
    }
    const char *root = SDL_getenv("TEMPORAMAN_FIGSYNTH_ROOT");
    if (!root || !*root) root = SDL_getenv("JOJOBEANS_FIGLIB_ROOT");
    char helper[UI_PATH];
    if (root) {
        snprintf(helper, sizeof helper, "%s/pad-sound.py", root);
    } else {
        SDL_strlcpy(helper, "/usr/local/share/temporaman/figlib-sampler/pad-sound.py", sizeof helper);
        if (access(helper, R_OK)) {
            char *base = SDL_GetBasePath();
            if (base)
                snprintf(helper, sizeof helper, "%s../../apps/figsynth2/pad-sound.py", base);
            SDL_free(base);
        }
    }
    if (access(helper, R_OK)) {
        app_status(a, "FIGLIB SOUND PICKER IS UNAVAILABLE");
        return;
    }
    SDL_strlcpy(job->directory, "/tmp/temporaman-figsound-XXXXXX", sizeof job->directory);
    if (!mkdtemp(job->directory)) {
        app_status(a, "COULD NOT CREATE FIGLIB RENDER STORAGE");
        return;
    }
    char pad_label[12];
    snprintf(pad_label, sizeof pad_label, "%d", a->pad + 1);
    char *const args[] = {"/usr/bin/python3", helper, job->directory, pad_label, (char *)patch, NULL};
    posix_spawnattr_t attributes;
    int result = posix_spawnattr_init(&attributes);
    if (!result) {
        result = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
        if (!result)
            result = posix_spawnattr_setpgroup(&attributes, 0);
        if (!result)
            result = posix_spawn(&job->pid, args[0], NULL, &attributes, args, environ);
        posix_spawnattr_destroy(&attributes);
    }
    if (result) {
        sound_cleanup(job);
        app_status(a, "COULD NOT START FIGLIB");
        return;
    }
    Pad *target = &a->engine.project.pads[a->pad];
    job->pad = a->pad;
    job->occupied = target->pcm != NULL;
    job->generation = target->pcm_generation;
    app_status(a, patch ? "RENDERING FIGLIB PATCH" : "CHOOSE A FIGLIB SOUND OR OPEN A .FIG PATCH");
}

void app_poll_fig_sound(App *a)
{
    FigSoundJob *job = &a->fig_sound;
    if (job->pid <= 0)
        return;
    int status;
    pid_t result = waitpid(job->pid, &status, WNOHANG);
    if (!result || (result < 0 && errno == EINTR))
        return;
    int exit_code = result > 0 && WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    if (job->pad < 0 || exit_code == 2) {
        sound_cleanup(job);
        if (exit_code == 2)
            app_status(a, "FIGLIB PICKER CLOSED");
        return;
    }

    char path[96], message[140];
    Pad sample = {0};
    sound_path(job, path, "sound.wav");
    if (!exit_code && jb_wave_read(path, &sample)) {
        sound_path(job, path, "name.txt");
        FILE *name = fopen(path, "r");
        if (name) {
            if (!fgets(sample.name, sizeof sample.name, name))
                SDL_strlcpy(sample.name, "FigLib", sizeof sample.name);
            fclose(name);
        }
        app_lock(a);
        Pad *target = &a->engine.project.pads[job->pad];
        bool changed = (target->pcm != NULL) != job->occupied || target->pcm_generation != job->generation;
        bool recording = (a->capture || a->resampling) && a->capture_pad == job->pad;
        if (!changed && !recording) {
            snprintf(message, sizeof message, "LOADED %.31s ON PAD %02d", sample.name, job->pad + 1);
            for (int i = 0; i < JB_VOICES; i++)
                if (a->engine.voices[i].pad == job->pad)
                    a->engine.voices[i].active = false;
            jb_place(&a->engine.project, job->pad, &sample);
            a->peaks_pad = -1;
        } else {
            SDL_strlcpy(message, "PAD CHANGED WHILE FIGLIB WAS RENDERING", sizeof message);
        }
        app_unlock(a);
    } else {
        SDL_strlcpy(message, "COULD NOT RENDER FIGLIB SOUND", sizeof message);
        sound_path(job, path, "error.txt");
        FILE *error = fopen(path, "r");
        if (error) {
            if (!fgets(message, sizeof message, error))
                SDL_strlcpy(message, "COULD NOT RENDER FIGLIB SOUND", sizeof message);
            fclose(error);
        }
    }
    jb_clear(&sample);
    sound_cleanup(job);
    app_status(a, message);
}

void app_cancel_fig_sound(App *a)
{
    if (a->fig_sound.pid > 0) {
        a->fig_sound.pad = -1;
        kill(-a->fig_sound.pid, SIGTERM);
    }
}

void app_close_fig_sound(App *a)
{
    app_cancel_fig_sound(a);
    if (a->fig_sound.pid > 0) {
        while (waitpid(a->fig_sound.pid, NULL, 0) < 0 && errno == EINTR) {}
        sound_cleanup(&a->fig_sound);
    }
}
