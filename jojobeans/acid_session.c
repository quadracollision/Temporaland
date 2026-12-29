#define _POSIX_C_SOURCE 200809L
#include "acid_app.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    int channel, selected[2];
    char project_path[4096];
} SessionView;

struct AcidSession {
    char project[4096], view[4096];
    AcidProject snapshot, saved;
    SessionView pending_view, saved_view;
    SDL_Thread *thread;
    SDL_atomic_t done;
    uint64_t next_check;
    bool have_saved;
};

static SessionView current_view(const AcidApp *a)
{
    SessionView view = {.channel = a->channel,
        .selected = {a->channel_step[0], a->channel_step[1]}};
    view.selected[a->channel] = a->selected;
    SDL_strlcpy(view.project_path, a->project_path, sizeof view.project_path);
    return view;
}

static void retain_samples(AcidProject *project)
{
    for (int channel = 0; channel < 2; channel++) {
        SDL_atomic_t *refs = project->channels[channel].sample.pcm_refs;
        if (refs)
            SDL_AtomicIncRef(refs);
    }
}

static bool save_view(const AcidSession *session)
{
    char temporary[4112];
    snprintf(temporary, sizeof temporary, "%s.XXXXXX", session->view);
    int fd = mkstemp(temporary);
    if (fd < 0)
        return false;
    FILE *file = fdopen(fd, "wb");
    if (!file) {
        close(fd);
        unlink(temporary);
        return false;
    }
    bool ok = fwrite("TAS1", 1, 4, file) == 4 &&
        fwrite(&session->pending_view, sizeof session->pending_view, 1, file) == 1;
    if (fclose(file))
        ok = false;
    if (ok && rename(temporary, session->view) == 0)
        return true;
    unlink(temporary);
    return false;
}

static int save_session(void *context)
{
    AcidSession *session = context;
    bool ok = acid_pair_save(session->project, &session->snapshot) && save_view(session);
    SDL_AtomicSet(&session->done, 1);
    return ok;
}

static void finish_save(AcidSession *session)
{
    int ok;
    SDL_WaitThread(session->thread, &ok);
    session->thread = NULL;
    if (ok) {
        acid_project_clear(&session->saved);
        session->saved = session->snapshot;
        session->snapshot = (AcidProject){0};
        session->saved_view = session->pending_view;
        session->have_saved = true;
    } else {
        fprintf(stderr, "TemporAcid: could not save the recovery session\n");
        acid_project_clear(&session->snapshot);
    }
}

void acid_session_restore(AcidApp *a)
{
    char *folder = SDL_GetPrefPath("Temporaman", "TemporAcid");
    if (!folder)
        return;
    AcidSession *session = calloc(1, sizeof *session);
    if (!session) {
        SDL_free(folder);
        return;
    }
    int size = snprintf(session->project, sizeof session->project, "%slast-session.acid", folder);
    int view_size = snprintf(session->view, sizeof session->view, "%slast-session.view", folder);
    SDL_free(folder);
    if (size < 0 || size >= (int)sizeof session->project || view_size < 0 || view_size >= (int)sizeof session->view) {
        free(session);
        return;
    }
    a->session = session;
    if (access(session->project, F_OK) == 0) {
        if (acid_pair_load(session->project, &session->snapshot)) {
            for (int channel = 0; channel < 2; channel++) {
                jb_clear(&a->synth.channels[channel].patch.sample);
                a->synth.channels[channel].patch = session->snapshot.channels[channel];
                session->snapshot.channels[channel].sample = (Pad){0};
            }
            acid_project_clear(&session->snapshot);
            SessionView view = {0};
            char magic[4];
            FILE *file = fopen(session->view, "rb");
            bool valid = file && fread(magic, 1, 4, file) == 4 && !memcmp(magic, "TAS1", 4) &&
                fread(&view, sizeof view, 1, file) == 1;
            if (file)
                fclose(file);
            if (valid) {
                a->channel = view.channel == 1 ? 1 : 0;
                for (int channel = 0; channel < 2; channel++)
                    a->channel_step[channel] = acid_clamp_step(&a->synth.channels[channel].patch, view.selected[channel]);
                a->selected = a->channel_step[a->channel];
                view.project_path[sizeof view.project_path - 1] = 0;
                SDL_strlcpy(a->project_path, view.project_path, sizeof a->project_path);
            }
            acid_refresh_wave(a);
        } else {
            /* Keep a failed recovery file for manual rescue rather than replacing it. */
            char backup[4120];
            snprintf(backup, sizeof backup, "%s.unreadable", session->project);
            if (access(backup, F_OK) != 0)
                rename(session->project, backup);
            fprintf(stderr, "TemporAcid: could not restore the recovery session\n");
        }
    }
}

void acid_session_poll(AcidApp *a)
{
    AcidSession *session = a->session;
    if (!session)
        return;
    if (session->thread && SDL_AtomicGet(&session->done))
        finish_save(session);
    uint64_t now = SDL_GetTicks64();
    if (session->thread || now < session->next_check || a->input || a->media_thread)
        return;
    session->next_check = now + 2000;
    acid_lock(a);
    acid_pair_snapshot(&a->synth, &session->snapshot);
    retain_samples(&session->snapshot);
    acid_unlock(a);
    session->pending_view = current_view(a);
    if (session->have_saved && !memcmp(&session->snapshot, &session->saved, sizeof session->saved) &&
        !memcmp(&session->pending_view, &session->saved_view, sizeof session->saved_view)) {
        acid_project_clear(&session->snapshot);
        return;
    }
    SDL_AtomicSet(&session->done, 0);
    session->thread = SDL_CreateThread(save_session, "acid-session", session);
    if (!session->thread)
        acid_project_clear(&session->snapshot);
}

void acid_session_close(AcidApp *a)
{
    AcidSession *session = a->session;
    if (!session)
        return;
    if (session->thread)
        finish_save(session);
    session->next_check = 0;
    acid_session_poll(a);
    if (session->thread)
        finish_save(session);
    acid_project_clear(&session->saved);
    free(session);
    a->session = NULL;
}
