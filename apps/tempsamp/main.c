#define _XOPEN_SOURCE 700
#include "ui.h"
#include "mobile.h"

#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <spawn.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

void app_status(App *a, const char *message)
{
    snprintf(a->status, sizeof a->status, "%s", message);
    a->dirty = true;
}

void app_lock(App *a)
{
    if (a->audio)
        SDL_LockAudioDevice(a->audio);
}

void app_unlock(App *a)
{
    if (a->audio)
        SDL_UnlockAudioDevice(a->audio);
}

void app_show_panel(App *a, bool panel)
{
    a->panel = panel;
    if (a->hold) {
        jb_unlatch(&a->engine);
        a->hold = false;
    }
    a->drag = NO_DRAG;
    int width = panel ? FACE_WIDTH : UI_WIDTH;
    SDL_SetWindowMinimumSize(a->window, panel ? 330 : 660, 450);
    SDL_SetWindowSize(a->window, width, UI_HEIGHT);
    SDL_SetWindowPosition(a->window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_RenderSetLogicalSize(a->renderer, width, UI_HEIGHT);
    a->dirty = true;
}

static SDL_RWops *open_panel_preference(const char *mode)
{
    char *directory = SDL_GetPrefPath("Temporaman", "Sampler");
    if (!directory)
        return NULL;
    char path[UI_PATH];
    int length = snprintf(path, sizeof path, "%spanel", directory);
    SDL_free(directory);
    return length > 0 && length < (int)sizeof path ? SDL_RWFromFile(path, mode) : NULL;
}

void app_choose_panel(App *a, PanelStyle style)
{
    if (style != a->panel_style) {
        a->panel_style = style;
        SDL_RWops *file = open_panel_preference("wb");
        if (file) {
            SDL_WriteU8(file, style == PANEL_303 ? '3' : '2');
            SDL_RWclose(file);
        }
    }
    if (!a->panel)
        app_show_panel(a, true);
    a->dirty = true;
}

static void clear_project_fx(App *a)
{
    app_stop(a);
    jb_free_fx_cache(a->step_fx.cache);
    a->step_fx.cache = NULL;
    a->step_fx.cached = a->step_fx.rejected = 0;
    if (a->fx_editor.open)
        SDL_StopTextInput();
    a->fx_editor.open = a->group_picker = false;
    a->mod_offset = 0;
}

void app_new_project(App *a)
{
    if (a->capture || a->resampling) {
        app_status(a, "STOP RECORDING BEFORE STARTING A NEW PROJECT");
        return;
    }
    uint64_t now = SDL_GetTicks64();
    if (!a->reset_deadline || now > a->reset_deadline) {
        a->reset_deadline = now + 3000;
        app_status(a, "PRESS NEW AGAIN TO CLEAR THE CURRENT SESSION");
        return;
    }
    a->reset_deadline = 0;
    app_cancel_fig_sound(a);
    clear_project_fx(a);
    jb_dispose(&a->engine.project);
    jb_init(&a->engine);
    a->sequence_record = false;
    a->pad = a->pattern = a->scene = 0;
    a->roll_pattern = -1;
    a->roll_page = 0;
    a->peaks_pad = -1;
    app_status(a, "NEW PROJECT");
}

static void audio_callback(void *opaque, Uint8 *stream, int length)
{
    App *a = opaque;
    float *mix = (float *)stream;
    size_t frames = (size_t)length / (JB_CHANNELS * sizeof *mix);
    jb_render(&a->engine, mix, frames);
    if (a->resampling) {
        size_t room = JB_RATE - a->resample_frames;
        size_t count = frames < room ? frames : room;
        int16_t *target = a->resample_pcm + a->resample_frames * JB_CHANNELS;
        for (size_t i = 0; i < count * JB_CHANNELS; i++)
            target[i] = (int16_t)lrintf(mix[i] * 32767);
        a->resample_frames += (uint32_t)count;
        a->capture_error |= count < frames;
    }
}

void app_stop(App *a)
{
    if (a->step_fx.waiting)
        app_status(a, "EFFECT PLAYBACK CANCELLED");
    jb_stop(&a->engine);
    jb_attach_fx_cache(&a->engine, NULL);
    a->step_fx.waiting = false;
    fx_job_cancel(a->step_fx.play_job);
    a->sequence_record = false;
    a->hold = false;
}

void app_trigger(App *a, int pad, int key)
{
    Engine *e = &a->engine;
    if (a->sequence_record && e->playing && e->project.pads[pad].pcm) {
        Pattern *p = &e->project.patterns[jb_current_pattern(e)];
        int limit = p->steps * JB_SUBSTEPS;
        int step = e->step > 0 ? ((e->step - 1) % limit) / a->grid * a->grid : 0;
        int length = a->full_notes ? 0 : SDL_min(a->note_length * a->grid, limit - step);
        jb_add_note(p, (Note){pad, key, step, length, a->velocity});
    }
    Pad *sample = &e->project.pads[pad];
    if (a->hold)
        jb_latch(e, pad, key, a->velocity);
    else if (a->sequence_record && e->playing && a->full_notes)
        jb_trigger_full(e, pad, key, a->velocity);
    else
        jb_trigger(e, pad, key, a->velocity,
            sample->gated || sample->loop ? UINT32_MAX : UINT32_MAX - 1);
}

void app_audition(App *a)
{
    if (a->capture && a->capture_pad == a->pad) {
        app_status(a, "STOP RECORDING TO AUDITION THIS TAKE");
        return;
    }
    for (int i = 0; i < JB_VOICES; i++) {
        const Voice *voice = &a->engine.voices[i];
        if (voice->active && voice->preview && voice->pad == a->pad) {
            jb_stop_preview(&a->engine);
            app_status(a, "AUDITION STOPPED");
            return;
        }
    }
    const Pad *pad = &a->engine.project.pads[a->pad];
    if (!pad->pcm) {
        app_status(a, "THIS PAD IS EMPTY. SELECT A PAD WITH A TAKE OR SAMPLE");
    } else if (!a->audio) {
        app_status(a, "AUDIO OUTPUT UNAVAILABLE. CHECK SETTINGS");
    } else if (pad->gain == 0 || a->engine.project.master == 0) {
        app_status(a, "TURN UP PAD GAIN OR THE PANEL VOLUME");
    } else {
        jb_preview(&a->engine, a->pad);
        app_status(a, SDL_getenv("JOJOBEANS_BROWSER_INPUTS") ?
            "AUDITION STARTED. ENABLE LISTEN TO HEAR STUDIO PLAYBACK" : "AUDITION STARTED");
    }
}

static void write_capture(App *a, const int16_t *pcm, uint32_t frames)
{
    uint32_t room = (uint32_t)(JB_RIFF_FRAMES - a->capture_frames);
    uint32_t count = frames < room ? frames : room;
    size_t written = fwrite(pcm, JB_PCM_FRAME_BYTES, count, a->capture_file);
    a->capture_frames += (uint32_t)written;
    a->capture_error |= written != frames;
}

static void drain_capture(App *a)
{
    int peak = a->input_peak * 4 / 5;
    int16_t pcm[4096 * JB_CHANNELS];
    if (a->capture) {
        while (!a->capture_error) {
            Uint32 read = SDL_DequeueAudio(a->capture, pcm, sizeof pcm);
            if (!read)
                break;
            write_capture(a, pcm, read / JB_PCM_FRAME_BYTES);
            for (Uint32 i = 0; i < read / sizeof *pcm; i++) {
                int value = abs(pcm[i]);
                if (value > peak)
                    peak = value;
                if (value > a->take_peak)
                    a->take_peak = value;
            }
        }
    } else if (a->resampling && a->resample_frames) {
        write_capture(a, a->resample_pcm, a->resample_frames);
        a->resample_frames = 0;
    }
    if (peak / 2048 != a->input_peak / 2048)
        a->dirty = true;
    a->input_peak = peak;
}

static void finish_capture(App *a)
{
    bool resample = a->resampling;
    if (a->capture)
        SDL_PauseAudioDevice(a->capture, 1);
    drain_capture(a);
    a->resampling = false;
    if (a->capture) {
        SDL_CloseAudioDevice(a->capture);
        a->capture = 0;
    }
    Pad pad = {
        .frames = a->capture_frames, .last = a->capture_frames,
        .gain = 1, .release = .08f, .root = JB_C4
    };
    snprintf(pad.name, sizeof pad.name, "%s %02d", resample ? "MIX" : "TAKE", a->capture_pad + 1);
    bool ready = !fflush(a->capture_file) && pad.frames && jb_pcm_map(&pad, a->capture_file, pad.frames);
    fclose(a->capture_file);
    a->capture_file = NULL;
    a->capture_frames = 0;
    a->input_peak = 0;
    jb_silence(&a->engine);
    if (ready && jb_place(&a->engine.project, a->capture_pad, &pad)) {
        a->pad = a->capture_pad;
        a->peaks_pad = -1;
        app_status(a, a->capture_error ? "RECORDING STOPPED EARLY. PARTIAL TAKE SAVED" :
            resample ? "MIX CAPTURED ON PAD" : a->take_peak < 32 ?
            "TAKE SAVED BUT INPUT WAS SILENT. CHECK SOURCE AND TRY AGAIN" : "RECORDING SAVED ON PAD");
    } else {
        app_status(a, pad.frames || a->capture_error ? "COULD NOT SAVE RECORDED AUDIO" : "NO AUDIO CAPTURED");
    }
    jb_clear(&pad);
}

static bool start_capture_buffer(App *a, int pad)
{
    a->capture_file = tmpfile();
    if (!a->capture_file) {
        app_status(a, "COULD NOT OPEN TEMPORARY RECORDING STORAGE");
        return false;
    }
    a->capture_pad = pad;
    a->capture_frames = 0;
    a->resample_frames = 0;
    a->take_peak = 0;
    a->capture_error = false;
    return true;
}

void app_cycle_input(App *a, int direction)
{
    int current = -1;
    int count = SDL_GetNumAudioDevices(1);
    for (int index = 0; index < count; index++) {
        const char *name = SDL_GetAudioDeviceName(index, 1);
        if (name && !strcmp(name, a->capture_name)) {
            current = index;
            break;
        }
    }
    int next = current + direction;
    const char *name = next >= 0 && next < count ? SDL_GetAudioDeviceName(next, 1) : NULL;
    snprintf(a->capture_name, sizeof a->capture_name, "%s", name ? name : "");
    a->dirty = true;
}

void app_record(App *a)
{
    if (a->capture) {
        finish_capture(a);
        return;
    }
    if (a->resampling) {
        app_status(a, "STOP RESAMPLING FIRST");
        return;
    }
    if (!a->capture_name[0] && SDL_getenv("JOJOBEANS_BROWSER_INPUTS")) {
        int count = SDL_GetNumAudioDevices(1);
        if (count == 1) {
            app_cycle_input(a, 1);
        } else {
            app_status(a, count > 0 ? "SELECT YOUR RECORDING DEVICE UNDER SOURCE" :
                "NO INPUT CONNECTED. USE INPUT IN THE BROWSER TOOLBAR FIRST");
            return;
        }
    }
    if (!start_capture_buffer(a, a->pad))
        return;
    const char *name = a->capture_name[0] ? a->capture_name : NULL;
    SDL_AudioSpec request = {.freq = JB_RATE, .format = AUDIO_S16SYS,
        .channels = JB_CHANNELS, .samples = 512};
    a->capture = SDL_OpenAudioDevice(name, 1, &request, NULL, 0);
    if (!a->capture) {
        fprintf(stderr, "%s input: %s\n", JB_APP_NAME, SDL_GetError());
        fclose(a->capture_file);
        a->capture_file = NULL;
        app_status(a, "COULD NOT OPEN INPUT. PICK A DEVICE IN SETTINGS");
        return;
    }
    SDL_PauseAudioDevice(a->capture, 0);
    app_status(a, "RECORDING INPUT TO SELECTED PAD");
}

void app_resample(App *a)
{
    if (a->resampling) {
        finish_capture(a);
        return;
    }
    if (a->capture || !a->audio) {
        app_status(a, "RESAMPLING NEEDS OUTPUT AND AN IDLE RECORDER");
        return;
    }
    int pad = -1;
    for (int i = 0; i < JB_PADS; i++) {
        if (!a->engine.project.pads[i].pcm) {
            pad = i;
            break;
        }
    }
    if (pad < 0) {
        app_status(a, "RESAMPLING NEEDS AN EMPTY PAD");
        return;
    }
    if (start_capture_buffer(a, pad)) {
        a->resampling = true;
        app_status(a, "CAPTURING THE MIX TO THE FIRST EMPTY PAD");
    }
}

static bool has_suffix(const char *name, const char *suffix)
{
    size_t length = strlen(name), tail = strlen(suffix);
    return length >= tail && !strcasecmp(name + length - tail, suffix);
}

static int compare_entry(const void *left, const void *right)
{
    const FileEntry *a = left, *b = right;
    if (a->directory != b->directory)
        return a->directory ? -1 : 1;
    return strcasecmp(a->name, b->name);
}

void app_clear_file_selection(App *a)
{
    for (int i = 0; i < a->file_count; i++)
        a->files[i].selected = false;
    a->file_anchor = -1;
    a->file_selected = 0;
}

void app_set_path(App *a, const char *path)
{
    snprintf(a->path, sizeof a->path, "%s", path);
    a->path_cursor = a->path_anchor = strlen(a->path);
    a->dialog_version = 0;
}

void app_browse(App *a, const char *path)
{
    char resolved[UI_PATH];
    if (!realpath(path, resolved))
        return;
    DIR *directory = opendir(resolved);
    if (!directory)
        return;
    snprintf(a->directory, sizeof a->directory, "%s", resolved);
    app_clear_file_selection(a);
    app_set_path(a, "");
    a->file_count = 0;
    a->file_offset = 0;
    const char *suffix = a->dialog == OPEN_PROJECT || a->dialog == SAVE_PROJECT ? ".jbs" : ".wav";
    struct dirent *entry;
    while (a->file_count < UI_FILES && (entry = readdir(directory))) {
        if (entry->d_name[0] == '.')
            continue;
        char child[UI_PATH];
        struct stat info;
        if (snprintf(child, sizeof child, "%s/%s", resolved, entry->d_name) >= (int)sizeof child ||
            stat(child, &info))
            continue;
        bool dir = S_ISDIR(info.st_mode);
        bool matches = a->dialog == IMPORT_KIT ?
            has_suffix(entry->d_name, ".h2drumkit") || !strcmp(entry->d_name, "drumkit.xml") :
            has_suffix(entry->d_name, suffix);
        if (a->dialog == DEFAULT_IMPORT_DIR || a->dialog == DEFAULT_EXPORT_DIR)
            matches = false;
        if (!dir && (!S_ISREG(info.st_mode) || !matches))
            continue;
        FileEntry *slot = &a->files[a->file_count++];
        slot->directory = dir;
        snprintf(slot->name, sizeof slot->name, "%s", entry->d_name);
    }
    closedir(directory);
    qsort(a->files, a->file_count, sizeof a->files[0], compare_entry);
    if (a->dialog >= EXPORT_PAD)
        app_numbered_export(a);
    a->dirty = true;
}

static const char *folder_hint(FileTask task)
{
    if (task == IMPORT || task == IMPORT_KIT || task == DEFAULT_IMPORT_DIR ||
        task == DEFAULT_EXPORT_DIR || task >= EXPORT_PAD)
        return "JOJOBEANS_AUDIO_DIR";
    return "JOJOBEANS_PROJECT_DIR";
}

bool app_native_picker(App *a, bool primary)
{
    FileTask task = a->dialog;
    if (a->picker_pid > 0 || !task || task == DEFAULT_EXPORT_NAME)
        return false;
    char program[UI_PATH] = "/usr/local/libexec/temporaman-acid-picker";
    const char *picker_override = SDL_getenv("TEMPORAMAN_FILE_PICKER");
    if (picker_override && *picker_override)
        SDL_strlcpy(program, picker_override, sizeof program);
    if (access(program, R_OK)) {
        char *base = SDL_GetBasePath();
        if (base) {
            snprintf(program, sizeof program, "%sacid-picker.py", base);
            SDL_free(base);
        }
        if (access(program, R_OK))
            return false;
    }
    bool folder = task == DEFAULT_IMPORT_DIR || task == DEFAULT_EXPORT_DIR;
    bool project = task == OPEN_PROJECT || task == SAVE_PROJECT;
    static const char *const titles[] = {
        [IMPORT] = "Import samples", [IMPORT_KIT] = "Import drum kit", [OPEN_PROJECT] = "Open project",
        [DEFAULT_IMPORT_DIR] = "Choose import folder", [DEFAULT_EXPORT_DIR] = "Choose export folder",
        [SAVE_PROJECT] = "Save project", [EXPORT_PAD] = "Export pad",
        [EXPORT_PATTERN] = "Export pattern", [EXPORT_SONG] = "Export song",
    };
    const char *name = strrchr(a->path, '/');
    name = name ? name + 1 : a->path;
    char *const args[] = {"/usr/bin/python3", program, "--browse",
        folder ? "folder" : task == IMPORT ? "multi" : "single",
        (char *)titles[task], a->directory, task >= SAVE_PROJECT ? (char *)name : "",
        task == IMPORT_KIT ? "h2drumkit" : project ? "jbs" : "wav",
        task == IMPORT_KIT ? "xml" : NULL, NULL};
    FILE *reply = tmpfile();
    if (!reply)
        return false;
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions) == 0) {
        pid_t child;
        int result = posix_spawn_file_actions_adddup2(&actions, fileno(reply), STDOUT_FILENO);
        if (!result)
            result = posix_spawn(&child, args[0], &actions, NULL, args, environ);
        posix_spawn_file_actions_destroy(&actions);
        if (!result) {
            a->picker_pid = child;
            a->picker_reply = reply;
            a->picker_task = task;
            a->picker_primary = primary;
            return true;
        }
    }
    fclose(reply);
    return false;
}

void app_open_dialog(App *a, FileTask task)
{
    if (a->capture || a->resampling) {
        app_status(a, "STOP RECORDING BEFORE OPENING A FILE");
        return;
    }
    a->roll_field = ROLL_FIELD_NONE;
    a->dialog = task;
    app_clear_file_selection(a);
    if (task == DEFAULT_EXPORT_NAME) {
        app_set_path(a, a->defaults.export_name);
        a->path_anchor = 0;
        a->dirty = true;
        SDL_StartTextInput();
        return;
    }
    if (task == IMPORT_KIT)
        a->kit_part = 1;
    a->export_keep_tails = false;
    const char *hint = SDL_getenv(folder_hint(task));
    const char *home = SDL_getenv("HOME");
    char old[UI_PATH];
    snprintf(old, sizeof old, "%s", a->directory);
    a->directory[0] = 0;
    if ((task == IMPORT || task == DEFAULT_IMPORT_DIR) && a->defaults.imports[0])
        app_browse(a, a->defaults.imports);
    if ((task == DEFAULT_EXPORT_DIR || task >= EXPORT_PAD) && a->defaults.exports[0])
        app_browse(a, a->defaults.exports);
    if (task == IMPORT_KIT && home) {
        char kits[UI_PATH];
        int length = snprintf(kits, sizeof kits, "%s/.hydrogen/data/drumkits", home);
        if (length > 0 && length < (int)sizeof kits)
            app_browse(a, kits);
        if (!a->directory[0])
            app_browse(a, "/usr/share/hydrogen/data/drumkits");
    }
    if (hint && !a->directory[0])
        app_browse(a, hint);
    if (!a->directory[0] && old[0])
        app_browse(a, old);
    if (!a->directory[0] && home)
        app_browse(a, home);
    if (!a->directory[0])
        app_browse(a, ".");

    if (task == SAVE_PROJECT)
        app_set_path(a, "Untitled.jbs");
    if (task != IMPORT_KIT && task < EXPORT_PAD)
        app_native_picker(a, true);
    SDL_StartTextInput();
}

static int find_import_pads(const App *a, int destinations[JB_PADS])
{
    int count = 0;
    for (int offset = 0; offset < JB_PADS; offset++) {
        int pad = (a->pad + offset) % JB_PADS;
        if (!a->engine.project.pads[pad].pcm)
            destinations[count++] = pad;
    }
    return count;
}

static uint32_t file_version(const char *path)
{
    uint32_t hash = 5381;
    for (const unsigned char *c = (const unsigned char *)path; *c; c++)
        hash = hash * 33 ^ *c;
    return hash;
}

static void poll_native_picker(App *a)
{
    if (a->picker_pid <= 0)
        return;
    int status;
    pid_t result = waitpid(a->picker_pid, &status, WNOHANG);
    if (!result || (result < 0 && errno == EINTR))
        return;
    a->picker_pid = 0;
    FILE *reply = a->picker_reply;
    a->picker_reply = NULL;
    char paths[JB_PADS][UI_PATH];
    int count = 0;
    bool valid = result > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    bool too_many = false;
    if (valid) {
        rewind(reply);
        while (valid) {
            char path[UI_PATH];
            size_t length = 0;
            int byte;
            while ((byte = fgetc(reply)) > 0 && length < sizeof path - 1)
                path[length++] = (char)byte;
            if (byte == EOF) {
                valid = !length && !ferror(reply);
                break;
            }
            if (byte != 0 || count == JB_PADS) {
                too_many = count == JB_PADS;
                valid = false;
                break;
            }
            if (!length)
                break;
            path[length] = '\0';
            memcpy(paths[count++], path, length + 1);
        }
    }
    fclose(reply);
    if (a->dialog != a->picker_task)
        return;
    if (!valid) {
        app_status(a, too_many ? "SELECT UP TO 32 SAMPLES" : "COULD NOT READ THE FILE PICKER SELECTION");
        return;
    }
    if (!count) {
        if (a->picker_primary) {
            a->dialog = NO_FILE;
            SDL_StopTextInput();
        }
        a->dirty = true;
        return;
    }
    if (a->dialog == IMPORT) {
        int destinations[JB_PADS];
        if (count > 1 && count > find_import_pads(a, destinations)) {
            app_status(a, "NOT ENOUGH EMPTY PADS FOR ALL SELECTED SAMPLES");
            return;
        }
        for (int i = 0; i < count; i++)
            snprintf(a->batch_paths[i], UI_PATH, "%s", paths[i]);
        a->batch_count = count;
        a->pending = IMPORT;
        a->dialog = NO_FILE;
        a->dirty = true;
        SDL_StopTextInput();
    } else {
        app_set_path(a, paths[0]);
        if (a->dialog >= SAVE_PROJECT)
            a->dialog_version = file_version(paths[0]);
        a->dirty = true;
        app_accept_dialog(a);
    }
}

static bool accept_selected_imports(App *a)
{
    int destinations[JB_PADS];
    if (a->file_selected > 1 && a->file_selected > find_import_pads(a, destinations)) {
        app_status(a, "NOT ENOUGH EMPTY PADS FOR ALL SELECTED SAMPLES");
        return false;
    }

    int count = 0;
    for (int i = 0; i < a->file_count; i++) {
        if (!a->files[i].selected)
            continue;
        int length = snprintf(a->batch_paths[count], UI_PATH, "%s/%s",
            a->directory, a->files[i].name);
        if (length < 0 || length >= UI_PATH) {
            app_status(a, "PATH IS TOO LONG");
            return false;
        }
        count++;
    }
    a->batch_count = count;
    return true;
}

void app_accept_dialog(App *a)
{
    if (a->dialog == DEFAULT_EXPORT_NAME) {
        size_t length = strlen(a->path);
        if (length >= sizeof a->defaults.export_name || strpbrk(a->path, "/\r\n")) {
            app_status(a, "ENTER A FILE NAME PREFIX UNDER 96 CHARACTERS, WITHOUT A SLASH");
            return;
        }
        FileDefaults updated = a->defaults;
        memcpy(updated.export_name, a->path, length + 1);
        if (app_save_file_defaults(&updated)) {
            a->defaults = updated;
            a->dialog = NO_FILE;
            SDL_StopTextInput();
            app_status(a, "EXPORT NAME SAVED");
        } else {
            app_status(a, "COULD NOT SAVE FILE DEFAULTS");
        }
        return;
    }
    if (a->dialog == DEFAULT_IMPORT_DIR || a->dialog == DEFAULT_EXPORT_DIR) {
        char requested[UI_PATH], folder[UI_PATH];
        int length = a->path[0] == '/' ? snprintf(requested, sizeof requested, "%s", a->path) :
            snprintf(requested, sizeof requested, "%s/%s", a->directory, a->path);
        if (length < 0 || length >= (int)sizeof requested || !realpath(requested, folder)) {
            app_status(a, "CHOOSE AN EXISTING FOLDER");
            return;
        }
        DIR *directory = opendir(folder);
        if (!directory) {
            app_status(a, "COULD NOT OPEN FOLDER");
            return;
        }
        closedir(directory);
        bool exporting = a->dialog == DEFAULT_EXPORT_DIR;
        if (exporting && access(folder, W_OK | X_OK)) {
            app_status(a, "THE EXPORT FOLDER MUST BE WRITABLE");
            return;
        }
        FileDefaults updated = a->defaults;
        snprintf(exporting ? updated.exports : updated.imports, UI_PATH, "%s", folder);
        if (app_save_file_defaults(&updated)) {
            a->defaults = updated;
            a->dialog = NO_FILE;
            SDL_StopTextInput();
            app_status(a, exporting ? "DEFAULT EXPORT FOLDER SAVED" : "DEFAULT IMPORT FOLDER SAVED");
        } else {
            app_status(a, "COULD NOT SAVE FILE DEFAULTS");
        }
        return;
    }
    if (a->dialog == IMPORT && a->file_selected) {
        if (accept_selected_imports(a)) {
            a->pending = IMPORT;
            a->dialog = NO_FILE;
            SDL_StopTextInput();
        }
        return;
    }
    if (!a->path[0])
        return;
    char resolved[UI_PATH];
    int written = a->path[0] == '/' ? snprintf(resolved, sizeof resolved, "%s", a->path) :
        snprintf(resolved, sizeof resolved, "%s/%s", a->directory, a->path);
    if (written >= (int)sizeof resolved) {
        app_status(a, "PATH IS TOO LONG");
        return;
    }
    struct stat info;
    if (!stat(resolved, &info) && S_ISDIR(info.st_mode)) {
        app_browse(a, resolved);
        return;
    }
    if (a->dialog == IMPORT_KIT) {
        for (int pad = 0; pad < JB_PADS; pad++) {
            if (a->engine.project.pads[pad].pcm && !a->dialog_version) {
                a->dialog_version = 1;
                app_status(a, "OPEN AGAIN TO LOAD THE KIT OVER THE FIRST PADS");
                return;
            }
        }
    }
    if (a->dialog >= SAVE_PROJECT) {
        const char *suffix = a->dialog == SAVE_PROJECT ? ".jbs" : ".wav";
        if (!has_suffix(resolved, suffix)) {
            if (strlen(resolved) + strlen(suffix) >= sizeof resolved) {
                app_status(a, "PATH IS TOO LONG");
                return;
            }
            strcat(resolved, suffix);
        }
        uint32_t hash = file_version(resolved);
        if (!stat(resolved, &info) && a->dialog_version != hash) {
            a->dialog_version = hash;
            app_status(a, "FILE EXISTS. WRITE AGAIN TO REPLACE IT");
            return;
        }
    }
    snprintf(a->path, sizeof a->path, "%s", resolved);
    a->batch_count = 0;
    a->pending = a->dialog;
    a->dialog = NO_FILE;
    SDL_StopTextInput();
}

static void import_wav(App *a, const char *path)
{
    Pad pad = {0};
    if (!jb_wave_read(path, &pad)) {
        app_status(a, "COULD NOT READ WAV");
        return;
    }
    app_lock(a);
    bool placed = false;
    if (!a->shared_import || !a->engine.project.pads[a->pad].pcm) {
        if (!a->shared_import) jb_silence(&a->engine);
        placed = jb_place(&a->engine.project, a->pad, &pad);
    }
    app_unlock(a);
    jb_clear(&pad);
    a->peaks_pad = -1;
    app_status(a, placed ? "WAV LOADED ON SELECTED PAD" : "COULD NOT LOAD SAMPLE");
}

static void import_batch(App *a, int count)
{
    int destinations[JB_PADS];
    if (find_import_pads(a, destinations) < count) {
        app_status(a, "NOT ENOUGH EMPTY PADS FOR ALL SELECTED SAMPLES");
        return;
    }

    Pad samples[JB_PADS] = {0};
    int loaded = 0;
    while (loaded < count && jb_wave_read(a->batch_paths[loaded], &samples[loaded]))
        loaded++;
    if (loaded == count) {
        app_lock(a);
        jb_silence(&a->engine);
        for (int i = 0; i < count; i++)
            jb_place(&a->engine.project, destinations[i], &samples[i]);
        a->pad = destinations[0];
        a->peaks_pad = -1;
        app_unlock(a);
        char message[80];
        snprintf(message, sizeof message, "LOADED %d WAVS INTO %d EMPTY PADS", count, count);
        app_status(a, message);
    } else {
        const char *name = strrchr(a->batch_paths[loaded], '/');
        char message[120];
        snprintf(message, sizeof message, "COULD NOT READ WAV: %.86s", name ? name + 1 : a->batch_paths[loaded]);
        app_status(a, message);
    }
    for (int i = 0; i < count; i++)
        jb_clear(&samples[i]);
}

static void import_kit(App *a, const char *path)
{
    char directory[] = "/tmp/temporaman-hydrogen-XXXXXX";
    if (!mkdtemp(directory)) {
        app_status(a, "COULD NOT CREATE TEMPORARY KIT FOLDER");
        return;
    }

    char helper[UI_PATH], part[16];
    char *base = SDL_GetBasePath();
    int written = base ? snprintf(helper, sizeof helper, "%shydrogen_kit.py", base) : -1;
    SDL_free(base);
    if (written < 0 || written >= (int)sizeof helper || access(helper, R_OK))
        snprintf(helper, sizeof helper, "/usr/local/libexec/temporaman-hydrogen-kit.py");
    const char *kit_override = SDL_getenv("TEMPORAMAN_HYDROGEN_KIT");
    if (kit_override && *kit_override)
        SDL_strlcpy(helper, kit_override, sizeof helper);
    snprintf(part, sizeof part, "%d", a->kit_part);
    pid_t child;
    char *const argv[] = {"python3", helper, (char *)path, directory, part, NULL};
    int result = -1, count = 0, total = 0, status;
    if (posix_spawnp(&child, argv[0], NULL, NULL, argv, environ) == 0) {
        pid_t waited;
        do {
            waited = waitpid(child, &status, 0);
        } while (waited < 0 && errno == EINTR);
        if (waited == child && WIFEXITED(status))
            result = WEXITSTATUS(status);
    }

    Pad samples[JB_PADS] = {0};
    char filename[128];
    snprintf(filename, sizeof filename, "%s/kit.txt", directory);
    FILE *manifest = result == 0 ? fopen(filename, "r") : NULL;
    bool ok = manifest && fscanf(manifest, "%d %d", &count, &total) == 2 &&
        count > 0 && count <= JB_PADS && total >= count;
    if (manifest)
        fclose(manifest);
    unlink(filename);
    for (int i = 0; i < JB_PADS; i++) {
        snprintf(filename, sizeof filename, "%s/%d.wav", directory, i);
        if (ok && i < count)
            ok = jb_wave_read(filename, &samples[i]);
        unlink(filename);
        snprintf(filename, sizeof filename, "%s/%d.txt", directory, i);
        FILE *label = ok && i < count ? fopen(filename, "r") : NULL;
        if (label) {
            if (!fgets(samples[i].name, sizeof samples[i].name, label))
                samples[i].name[0] = '\0';
            fclose(label);
        }
        unlink(filename);
    }
    rmdir(directory);

    if (ok) {
        app_lock(a);
        jb_silence(&a->engine);
        for (int i = 0; i < count; i++)
            jb_place(&a->engine.project, i, &samples[i]);
        a->pad = 0;
        a->peaks_pad = -1;
        app_unlock(a);
        char message[100];
        snprintf(message, sizeof message, "LOADED %d KIT PADS  /  PART %d OF %d",
            count, a->kit_part, (total + JB_PADS - 1) / JB_PADS);
        app_status(a, message);
    } else {
        app_status(a, result == 3 ? "THERE ARE NO INSTRUMENTS IN THIS KIT PART" : "COULD NOT READ HYDROGEN KIT");
    }
    for (int i = 0; i < count && i < JB_PADS; i++)
        jb_clear(&samples[i]);
}

static void reset_project(App *a, Project *loaded)
{
    app_cancel_fig_sound(a);
    app_lock(a);
    clear_project_fx(a);
    jb_dispose(&a->engine.project);
    a->engine.project = *loaded;
    a->pad = a->pattern = a->scene = 0;
    a->roll_pattern = -1;
    a->roll_page = 0;
    if (a->roll_field != ROLL_FIELD_NONE) {
        a->roll_field = ROLL_FIELD_NONE;
        SDL_StopTextInput();
    }
    a->peaks_pad = -1;
    app_unlock(a);
}

static void file_task(App *a)
{
    FileTask task = a->pending;
    if (!task)
        return;
    a->pending = NO_FILE;
    if (task == IMPORT) {
        int count = a->batch_count;
        a->batch_count = 0;
        if (count > 1)
            import_batch(a, count);
        else
            import_wav(a, count ? a->batch_paths[0] : a->path);
        a->shared_import = false;
    } else if (task == IMPORT_KIT) {
        import_kit(a, a->path);
    } else if (task == SAVE_PROJECT) {
        bool saved = jb_save(a->path, &a->engine.project);
        app_status(a, saved ? "PROJECT SAVED" : "COULD NOT SAVE PROJECT");
    } else if (task == OPEN_PROJECT) {
        Project loaded = {0};
        bool ok = jb_load(a->path, &loaded);
        if (ok)
            reset_project(a, &loaded);
        app_status(a, ok ? "PROJECT LOADED" : "COULD NOT OPEN PROJECT");
    } else if (a->step_fx.export_job) {
        app_status(a, "AN EFFECT EXPORT IS ALREADY RUNNING");
    } else if (task != EXPORT_PAD && jb_has_step_fx(&a->engine.project, a->pattern, task == EXPORT_SONG)) {
        app_export_fx(a, a->path, a->pattern, task == EXPORT_SONG, a->export_keep_tails);
    } else {
        Engine *copy = malloc(sizeof *copy);
        bool ok = false;
        if (copy) {
            jb_init(copy);
            copy->project = a->engine.project;
            ok = jb_wave_write(a->path, copy, a->pattern, task == EXPORT_SONG,
                task == EXPORT_PAD ? a->pad : -1, a->export_keep_tails);
            free(copy);
        }
        app_status(a, ok ? "WAV EXPORTED" : "COULD NOT WRITE WAV. CHECK THE TARGET PATH AND PAD");
    }
}

static void sync_playback(App *a)
{
    app_lock(a);
    int step = a->engine.playing ? a->engine.step - 1 : -1;
    int scene = a->engine.playing && a->engine.song_mode ? a->engine.scene : -1;
    int pattern = a->engine.playing ? jb_current_pattern(&a->engine) : -1;
    uint32_t lit = 0;
    int preview_pad = -1;
    uint32_t preview_frame = 0;
    for (int i = 0; i < JB_VOICES; i++) {
        const Voice *voice = &a->engine.voices[i];
        if (voice->active) {
            lit |= UINT32_C(1) << voice->pad;
            const Pad *pad = &a->engine.project.pads[voice->pad];
            if (voice->preview && voice->position >= 0 && voice->position < jb_trim_frames(pad)) {
                preview_pad = voice->pad;
                preview_frame = jb_trim_source_frame(pad, (uint32_t)voice->position);
            }
        }
    }
    if (preview_pad != a->preview_pad || preview_frame != a->preview_frame) {
        a->preview_pad = preview_pad;
        a->preview_frame = preview_frame;
        if (a->page == SAMPLE && !a->panel)
            a->dirty = true;
    }
    if (lit != a->lit_pads) {
        a->lit_pads = lit;
        if (a->panel || a->page == SAMPLE || a->page == MIX)
            a->dirty = true;
    }
    if (step != a->playing_step || scene != a->playing_scene || pattern != a->playing_pattern ||
        a->is_playing != a->engine.playing) {
        bool boundary = step < 0 || a->playing_step < 0 || pattern != a->playing_pattern || scene != a->playing_scene;
        bool redraw = boundary || (a->page == PIANO && step / a->grid != a->playing_step / a->grid);
        a->playing_step = step;
        a->playing_scene = scene;
        a->playing_pattern = pattern;
        a->is_playing = a->engine.playing;
        if (redraw)
            a->dirty = true;
    }
    if (a->capture || a->resampling) {
        drain_capture(a);
        if (a->capture_error || a->capture_frames == JB_RIFF_FRAMES)
            finish_capture(a);
    }
    app_unlock(a);
}

static void event_locked(App *a, SDL_Event *e)
{
    app_lock(a);
    switch (e->type) {
    case SDL_QUIT: a->running = false; break;
    case SDL_KEYDOWN:
        a->repeat.next = 0;
        ui_key(a, &e->key);
        break;
    case SDL_KEYUP: ui_key(a, &e->key); break;
    case SDL_TEXTINPUT: ui_text(a, e->text.text); break;
    case SDL_MOUSEBUTTONDOWN:
        a->repeat.next = 0;
        ui_down(a, e->button.x, e->button.y, e->button.button);
        break;
    case SDL_MOUSEBUTTONUP: ui_mouse_up(a, e->button.x, e->button.y, e->button.button); break;
    case SDL_MOUSEMOTION:
        hold_repeat_motion(&a->repeat, e->motion.x, e->motion.y);
        ui_move(a, e->motion.x, e->motion.y);
        break;
    case SDL_MOUSEWHEEL:
        if (e->wheel.y)
            ui_wheel(a, e->wheel.y);
        break;
    case SDL_AUDIODEVICEREMOVED:
        if (e->adevice.iscapture && a->capture && e->adevice.which == a->capture) {
            finish_capture(a);
            app_status(a, "INPUT DISCONNECTED. CHECK THE PAD FOR THE RECORDED TAKE");
        }
        a->dirty = true;
        break;
    case SDL_AUDIODEVICEADDED: a->dirty = true; break;
    case SDL_WINDOWEVENT:
        if (e->window.event == SDL_WINDOWEVENT_LEAVE)
            a->repeat.next = 0;
        if (e->window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
            a->roll_menu_open = false;
            ui_up(a);
            for (int i = 0; i < SDL_NUM_SCANCODES; i++) {
                if (a->key_pad[i] >= 0)
                    jb_release(&a->engine, a->key_pad[i], a->key_note[i]);
                a->key_pad[i] = -1;
            }
        }
        if (e->window.event == SDL_WINDOWEVENT_EXPOSED || e->window.event == SDL_WINDOWEVENT_SIZE_CHANGED)
            a->dirty = true;
        break;
    }
    app_unlock(a);
}

static void event(App *a, SDL_Event *e)
{
    if (e->type != SDL_DROPFILE) {
        event_locked(a, e);
        return;
    }
    a->repeat.next = 0;
    a->roll_pressed = a->roll_box = a->roll_menu_open = false;
    a->group_picker = false;
    if (a->fx_editor.open) {
        a->fx_editor.open = false;
        SDL_StopTextInput();
        a->dirty = true;
    }
    if (a->capture || a->resampling) {
        app_status(a, "STOP RECORDING BEFORE OPENING A FILE");
    } else if (e->drop.file) {
        if (has_suffix(e->drop.file, ".jbs")) {
            Project loaded = {0};
            bool ok = jb_load(e->drop.file, &loaded);
            if (ok)
                reset_project(a, &loaded);
            app_status(a, ok ? "PROJECT LOADED" : "COULD NOT OPEN PROJECT");
        } else if (has_suffix(e->drop.file, ".fig")) {
            app_import_fig_sound(a, e->drop.file);
        } else if (has_suffix(e->drop.file, ".h2drumkit") || has_suffix(e->drop.file, "/drumkit.xml")) {
            app_show_panel(a, false);
            a->page = SAMPLE;
            app_open_dialog(a, IMPORT_KIT);
            app_set_path(a, e->drop.file);
        } else {
            import_wav(a, e->drop.file);
        }
    }
    SDL_free(e->drop.file);
}

static bool init(App *a)
{
    jb_init(&a->engine);
    a->running = a->dirty = true;
    a->held_pad = a->peaks_pad = a->playing_step = -1;
    a->playing_pattern = a->playing_scene = a->preview_pad = -1;
    a->roll_pattern = -1;
    a->page = SAMPLE;
    a->octave = 4;
    a->note_length = 1;
    a->grid = JB_SUBSTEPS;
    a->velocity = 105;
    a->slice_count = 4;
    for (int i = 0; i < SDL_NUM_SCANCODES; i++)
        a->key_pad[i] = -1;

    SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) < 0)
        return false;
    a->window = SDL_CreateWindow(JB_APP_NAME, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        UI_WIDTH, UI_HEIGHT, SDL_WINDOW_RESIZABLE);
    if (!a->window)
        return false;
    a->renderer = SDL_CreateRenderer(a->window, -1, SDL_RENDERER_SOFTWARE);
    if (!a->renderer)
        return false;
    SDL_RWops *preference = open_panel_preference("rb");
    if (preference) {
        if (SDL_ReadU8(preference) == '3')
            a->panel_style = PANEL_303;
        SDL_RWclose(preference);
    }
    app_load_file_defaults(a);
    app_show_panel(a, false);
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    SDL_AudioSpec audio = {.freq = JB_RATE, .format = AUDIO_F32SYS, .channels = JB_CHANNELS,
        .samples = 512, .callback = audio_callback, .userdata = a};
    a->audio = SDL_OpenAudioDevice(NULL, 0, &audio, NULL, 0);
    if (a->audio) {
        SDL_PauseAudioDevice(a->audio, 0);
        app_status(a, "DROP A WAV OR RECORD INPUT. RIGHT CLICK A PAD TO SELECT IT QUIETLY.");
    } else {
        fprintf(stderr, "%s output: %s\n", JB_APP_NAME, SDL_GetError());
        app_status(a, "AUDIO OUTPUT UNAVAILABLE. WAV EXPORT STILL WORKS.");
    }
    return true;
}

int main(int argc, char **argv)
{
    static App app;
    if (argc > 2 || (argc == 2 && !strcmp(argv[1], "--help"))) {
        puts("Usage: jojobeans [sample.wav | patch.fig | project.jbs]");
        return argc > 2;
    }
    if (!init(&app)) {
        fprintf(stderr, "%s: %s\n", JB_APP_NAME, SDL_GetError());
        SDL_Quit();
        return 1;
    }
    if (argc == 2) {
        if (has_suffix(argv[1], ".jbs")) {
            Project loaded = {0};
            if (jb_load(argv[1], &loaded)) {
                reset_project(&app, &loaded);
                app_status(&app, "PROJECT LOADED");
            } else {
                app_status(&app, "COULD NOT OPEN PROJECT");
            }
        } else if (has_suffix(argv[1], ".fig")) {
            app_import_fig_sound(&app, argv[1]);
        } else {
            import_wav(&app, argv[1]);
        }
    }

    MobileServer mobile = {0};
    while (app.running) {
        SDL_Event e;
        if (SDL_WaitEventTimeout(&e, 32)) {
            do {
                event(&app, &e);
            } while (SDL_PollEvent(&e));
        }
        mobile_poll(&mobile, "sampler", &app, sampler_mobile_command);
        if (app.running && hold_repeat_due(&app.repeat)) {
            app_lock(&app);
            ui_down(&app, app.repeat.click.x, app.repeat.click.y, SDL_BUTTON_LEFT);
            app_unlock(&app);
        }
        poll_native_picker(&app);
        file_task(&app);
        app_poll_fig_sound(&app);
        app_sync_step_fx(&app);
        sync_playback(&app);
        if (tape_poll_open(&app.tape, SDL_GetTicks64()))
            app.dirty = true;
        if (app.dirty) {
            ui_draw(&app);
            app.dirty = false;
        }
    }

    mobile_close(&mobile);
    if (app.capture)
        SDL_CloseAudioDevice(app.capture);
    if (app.audio)
        SDL_CloseAudioDevice(app.audio);
    if (app.capture_file)
        fclose(app.capture_file);
    if (app.picker_pid > 0) {
        kill(app.picker_pid, SIGTERM);
        while (waitpid(app.picker_pid, NULL, 0) < 0 && errno == EINTR) {}
        fclose(app.picker_reply);
    }
    app_free_step_fx(&app);
    app_close_fig_sound(&app);
    jb_dispose(&app.engine.project);
    SDL_DestroyRenderer(app.renderer);
    SDL_DestroyWindow(app.window);
    SDL_Quit();
    return 0;
}
