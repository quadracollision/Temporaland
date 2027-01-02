#define _POSIX_C_SOURCE 200809L
#include "acid_app.h"
#include "tape_send.h"

#include <errno.h>
#include <math.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

void acid_status(AcidApp *a, const char *message)
{
    SDL_strlcpy(a->status, message, sizeof a->status);
}

void acid_lock(AcidApp *a)
{
    if (a->output)
        SDL_LockAudioDevice(a->output);
}

void acid_unlock(AcidApp *a)
{
    if (a->output)
        SDL_UnlockAudioDevice(a->output);
}

uint32_t acid_wave_frame(const AcidApp *a, int pixel)
{
    return a->wave_start + (uint64_t)SDL_clamp(pixel, 0, WAVE_W) * a->wave_span / WAVE_W;
}

int64_t acid_wave_pixel(const AcidApp *a, double frame)
{
    return a->wave_span ? (int64_t)floor((frame - a->wave_start) * WAVE_W / a->wave_span) : 0;
}

static void refresh_peaks(AcidApp *a, const Pad *sample)
{
    if (!sample->pcm)
        return;
    for (int x = 0; x < WAVE_W; x++) {
        uint32_t left = acid_wave_frame(a, x);
        uint32_t right = acid_wave_frame(a, x + 1);
        uint32_t hop = (right - left) / 24 + 1;
        int low = 0, high = 0;
        for (uint32_t frame = left; frame < SDL_max(left + 1, right); frame += hop) {
            int value = (sample->pcm[frame * 2] + sample->pcm[frame * 2 + 1]) / 2;
            low = SDL_min(low, value);
            high = SDL_max(high, value);
        }
        a->peaks[x][0] = low;
        a->peaks[x][1] = high;
    }
}

static void reset_wave(AcidApp *a, const Pad *sample)
{
    a->wave_start = 0;
    a->wave_span = sample->frames;
    refresh_peaks(a, sample);
}

void acid_refresh_wave(AcidApp *a)
{
    reset_wave(a, &acid_current(a)->patch.sample);
}

void acid_wave_zoom(AcidApp *a, int pixel, int amount)
{
    const Pad *sample = &acid_current(a)->patch.sample;
    if (!sample->pcm || !a->wave_span || !amount)
        return;
    double fraction = SDL_clamp(pixel, 0, WAVE_W) / (double)WAVE_W;
    double anchor = a->wave_start + a->wave_span * fraction;
    double scaled = a->wave_span * pow(1.5, -SDL_clamp(amount, -24, 24));
    uint32_t span = (uint32_t)llround(SDL_clamp(scaled, SDL_min(sample->frames, 64u), sample->frames));
    if (span == a->wave_span)
        return;
    int64_t start = llround(anchor - span * fraction);
    a->wave_start = (uint32_t)SDL_clamp(start, 0, (int64_t)(sample->frames - span));
    a->wave_span = span;
    refresh_peaks(a, sample);
}

void acid_select_channel(AcidApp *a, int channel)
{
    if (channel == a->channel)
        return;
    acid_lock(a);
    acid_end_touch(acid_current(a));
    a->channel_step[a->channel] = a->selected;
    a->channel = channel;
    Acid *synth = acid_current(a);
    a->selected = acid_clamp_step(&synth->patch, a->channel_step[channel]);
    a->drag = -1;
    acid_unlock(a);
    reset_wave(a, &synth->patch.sample);
}

static void reset_sample_playback(Acid *synth)
{
    synth->sample_pos = 0;
    synth->slice_voice_count = 0;
    synth->slice_filter[0] = synth->slice_filter[1] = 0;
    synth->audition = false;
}

static void replace_sample(AcidApp *a, Pad *sample, int channel)
{
    sample->root = ACID_ROOT;
    if (channel == a->channel) {
        reset_wave(a, sample);
        a->slice_preview = 0;
    }
    acid_lock(a);
    Acid *synth = &a->synth.channels[channel];
    AcidPatch *patch = &synth->patch;
    Pad replaced = patch->sample;
    patch->sample = *sample;
    patch->marker_count = 0;
    memset(patch->markers, 0, sizeof patch->markers);
    for (int i = 0; i < ACID_STEPS; i++) {
        patch->steps[i].slice = 0;
        patch->steps[i].full_slice = false;
    }
    if (patch->oscillators[1] != ACID_SAMPLE)
        patch->oscillators[0] = ACID_SAMPLE;
    reset_sample_playback(synth);
    acid_unlock(a);
    jb_clear(&replaced);
}

static bool reading(AcidFileTask task)
{
    return task == ACID_SAMPLE_IMPORT || task == ACID_PROJECT_OPEN;
}

static bool read_mp3(const char *path, Pad *sample)
{
    FILE *decoded = tmpfile();
    if (!decoded)
        return false;
    posix_spawn_file_actions_t actions;
    bool ok = false;
    char maximum[32];
    snprintf(maximum, sizeof maximum, "%llu", (unsigned long long)JB_RIFF_FRAMES * JB_PCM_FRAME_BYTES);
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
    char format[] = "s16le";
#else
    char format[] = "s16be";
#endif
    char *const args[] = {"ffmpeg", "-nostdin", "-loglevel", "error",
        "-protocol_whitelist", "file,pipe", "-f", "mp3", "-i", (char *)path,
        "-map", "0:a:0", "-ac", "2", "-ar", "48000", "-f", format,
        "-fs", maximum, "pipe:1", NULL};
    if (posix_spawn_file_actions_init(&actions) == 0) {
        pid_t child;
        int result = posix_spawn_file_actions_adddup2(&actions, fileno(decoded), STDOUT_FILENO);
        if (!result)
            result = posix_spawnp(&child, args[0], &actions, NULL, args, environ);
        posix_spawn_file_actions_destroy(&actions);
        if (!result) {
            int status;
            pid_t waited;
            do {
                waited = waitpid(child, &status, 0);
            } while (waited < 0 && errno == EINTR);
            struct stat file;
            if (waited == child && WIFEXITED(status) && !WEXITSTATUS(status) &&
                fstat(fileno(decoded), &file) == 0 && file.st_size > 0 &&
                file.st_size % JB_PCM_FRAME_BYTES == 0 &&
                (uint64_t)file.st_size / JB_PCM_FRAME_BYTES < JB_RIFF_FRAMES) {
                uint32_t frames = (uint32_t)(file.st_size / JB_PCM_FRAME_BYTES);
                if (jb_pcm_map(sample, decoded, frames)) {
                    sample->frames = sample->last = frames;
                    sample->gain = 1;
                    const char *base = strrchr(path, '/');
                    base = base ? base + 1 : path;
                    snprintf(sample->name, sizeof sample->name, "%.*s", (int)strlen(base) - 4, base);
                    ok = true;
                }
            }
        }
    }
    fclose(decoded);
    return ok;
}

static bool read_sample_file(const char *path, Pad *sample)
{
    const char *extension = strrchr(path, '.');
    return extension && !strcasecmp(extension, ".mp3") ? read_mp3(path, sample) : jb_wave_read_precise(path, sample);
}

static bool render_crop(AcidApp *a)
{
    const Pad *source = &a->media_project.channels[a->media_channel].sample;
    uint32_t frames = source->last - source->first;
    Pad crop = *source;
    if (!jb_pcm_allocate(&crop, frames))
        return false;
    memcpy(crop.pcm, source->pcm + (size_t)source->first * JB_CHANNELS,
        (size_t)frames * JB_PCM_FRAME_BYTES);
    if (source->precise) {
        if (!jb_precise_allocate(&crop, frames)) {
            jb_clear(&crop);
            return false;
        }
        memcpy(crop.precise,source->precise+(size_t)source->first*JB_CHANNELS,
            (size_t)frames*JB_CHANNELS*sizeof(float));
    }
    crop.first = 0;
    crop.frames = crop.last = frames;
    a->media_sample = crop;
    return true;
}

static bool send_pages(AcidApp *a)
{
    char directory[] = "/tmp/temporacid-pages-XXXXXX";
    if (!mkdtemp(directory))
        return false;
    char paths[ACID_PAGES][128];
    const char *files[ACID_PAGES];
    int steps[ACID_PAGES], count = 0;
    bool ok = true;
    const AcidPatch *patch = &a->media_project.channels[0];
    for (int page = 0; page < ACID_PAGES; page++) {
        int length = acid_page_length(patch, page);
        if (!length)
            continue;
        snprintf(paths[count], sizeof paths[count], "%s/TemporAcid page %d.wav", directory, page + 1);
        files[count] = paths[count];
        steps[count] = length;
        count++;
        if (!acid_export_page_precise(files[count - 1], &a->media_project, page + 1,
                              a->media_error, sizeof a->media_error)) {
            ok = false;
            break;
        }
    }
    if (ok)
        ok = tape_send_pages_to(files, steps, count, patch->bpm, a->media_tape_track);
    for (int i = 0; i < count; i++)
        unlink(files[i]);
    rmdir(directory);
    return ok;
}

static int file_worker(void *context)
{
    AcidApp *a = context;
    AcidFileTask task = a->media_task;
    bool ok = false;
    if (reading(task)) {
        struct stat file;
        if (stat(a->media_path, &file) == 0 && S_ISREG(file.st_mode))
            ok = task == ACID_SAMPLE_IMPORT ? read_sample_file(a->media_path, &a->media_sample) :
                acid_pair_load(a->media_path, &a->media_project);
    } else if (task == ACID_PROJECT_SAVE) {
        ok = acid_pair_save(a->media_path, &a->media_project);
    } else if (task == ACID_SHARE_SAMPLE) {
        ok=acid_export_clean_source(a->media_path,&a->media_project.channels[a->media_channel].sample);
    } else if (task == ACID_SHARE_PAGE) {
        ok=acid_export_page_precise(a->media_path,&a->media_project,a->media_page,a->media_error,sizeof a->media_error);
    } else if (task == ACID_SAMPLE_CROP) {
        ok = render_crop(a);
    } else if (task == ACID_TAPE_SEND && !a->media_page) {
        ok = send_pages(a);
    } else if (task == ACID_TAPE_SEND) {
        const AcidPatch *patch = &a->media_project.channels[0];
        int steps = a->media_page ? acid_page_length(patch, a->media_page - 1) : patch->step_count;
        char name[32] = "TemporAcid sequence";
        if (a->media_page)
            snprintf(name, sizeof name, "TemporAcid page %d", a->media_page);
        char path[sizeof TAPE_TEMP_PATH];
        if (tape_temp(path)) {
            ok = acid_export_page_precise(path, &a->media_project, a->media_page, a->media_error,
                sizeof a->media_error) && tape_send(path, name, patch->bpm, steps);
            unlink(path);
        }
    } else {
        ok = acid_export_loop(a->media_path, &a->media_project, a->media_error, sizeof a->media_error);
    }
    SDL_AtomicSet(&a->media_done, 1);
    return ok;
}

static bool media_ready(AcidApp *a)
{
    if (a->input)
        acid_status(a, "STOP RECORDING FIRST");
    else if (a->media_thread)
        acid_status(a, "WAIT FOR THE FILE OPERATION");
    else if (a->picker_pid > 0)
        acid_status(a, "A FILE PICKER IS ALREADY OPEN");
    else
        return true;
    return false;
}

static void begin_file(AcidApp *a, const char *path, AcidFileTask task, int channel)
{
    static const char *const progress[] = {
        "LOADING AUDIO", "EXPORTING LOOP", "OPENING PROJECT", "SAVING PROJECT", "CROPPING SAMPLE", "SENDING TO TAPE", "EXPORTING SAMPLE", "EXPORTING PAGE"
    };
    if (!media_ready(a))
        return;
    if (strlen(path) >= sizeof a->media_path) {
        acid_status(a, "FILE PATH IS TOO LONG");
        return;
    }
    strcpy(a->media_path, path);
    a->media_task = task;
    a->media_error[0] = '\0';
    a->media_channel = channel;
    a->media_sample = (Pad){0};
    a->media_project = (AcidProject){0};
    if (task == ACID_SAMPLE_CROP) {
        // Other sample replacements wait until this file operation finishes.
        a->media_project.channels[channel].sample = a->synth.channels[channel].patch.sample;
    } else if (!reading(task)) {
        // Sample storage stays valid until the worker has finished.
        acid_lock(a);
        acid_pair_snapshot(&a->synth, &a->media_project);
        acid_unlock(a);
    }
    if (task==ACID_SHARE_SAMPLE) {
        AcidPatch *patch=&a->media_project.channels[channel];
        unsigned slice=a->slice_preview ? a->slice_preview : patch->steps[a->selected].slice;
        patch->sample=acid_slice_sample(patch,slice);
    }
    if (task==ACID_SHARE_PAGE) a->media_page=a->channel_step[channel]/16+1;
    SDL_AtomicSet(&a->media_done, 0);
    a->media_thread = SDL_CreateThread(file_worker, "acid-file", a);
    acid_status(a, a->media_thread ? progress[task] : "COULD NOT START THE FILE OPERATION");
}

void acid_crop_sample(AcidApp *a)
{
    const Pad *sample = &acid_current(a)->patch.sample;
    if (sample->pcm && (sample->first || sample->last != sample->frames))
        begin_file(a, "", ACID_SAMPLE_CROP, a->channel);
    else
        acid_status(a, "MOVE THE START OR END POINT FIRST");
}

void acid_import(AcidApp *a, const char *path)
{
    const char *extension = strrchr(path, '.');
    begin_file(a, path, extension && !strcasecmp(extension, ".tacid") ?
        ACID_PROJECT_OPEN : ACID_SAMPLE_IMPORT, a->channel);
}

bool acid_import_empty(AcidApp *a, const char *path)
{
    if (!media_ready(a)) return false;
    int channel=-1;
    for (int i=0;i<2;i++) {
        AcidPatch *patch=&a->synth.channels[i].patch;
        if (!patch->sample.pcm && patch->oscillators[0]==ACID_OFF && patch->oscillators[1]==ACID_OFF) {channel=i;break;}
    }
    if (channel<0) {acid_status(a,"NO EMPTY CHANNEL. TURN OFF AN UNUSED CHANNEL FIRST.");return false;}
    acid_select_channel(a,channel);
    a->shared_import=true;begin_file(a,path,ACID_SAMPLE_IMPORT,channel);
    a->shared_import=a->media_thread!=NULL;return a->shared_import;
}

static void choose_file(AcidApp *a, AcidFileTask task)
{
    if (!media_ready(a))
        return;
    char program[4096] = "/usr/local/libexec/temporaman-acid-picker";
    const char *picker_override = SDL_getenv("TEMPORAMAN_FILE_PICKER");
    if (picker_override && *picker_override)
        SDL_strlcpy(program, picker_override, sizeof program);
    if (access(program, R_OK) != 0) {
        char *base = SDL_GetBasePath();
        if (base) {
            snprintf(program, sizeof program, "%sacid-picker.py", base);
            SDL_free(base);
        }
    }
    int stream[2];
    if (!pipe(stream)) {
        static char modes[][7] = {"import", "export", "open", "save"};
        char *const args[] = {"/usr/bin/python3", program, modes[task], a->project_path, NULL};
        posix_spawn_file_actions_t actions;
        if (posix_spawn_file_actions_init(&actions) == 0) {
            pid_t child;
            int result = posix_spawn_file_actions_adddup2(&actions, stream[1], STDOUT_FILENO);
            if (!result)
                result = posix_spawn_file_actions_addclose(&actions, stream[1]);
            if (!result)
                result = posix_spawn_file_actions_addclose(&actions, stream[0]);
            if (!result)
                result = posix_spawn(&child, args[0], &actions, NULL, args, environ);
            posix_spawn_file_actions_destroy(&actions);
            if (!result) {
                close(stream[1]);
                a->picker_pid = child;
                a->picker_fd = stream[0];
                a->picker_task = task;
                a->picker_channel = a->channel;
                acid_status(a, reading(task) ? "CHOOSE A FILE TO OPEN" : "CHOOSE WHERE TO SAVE");
                return;
            }
        }
        close(stream[0]);
        close(stream[1]);
    }
    acid_status(a, "COULD NOT OPEN THE FILE PICKER");
}

void acid_open(AcidApp *a)
{
    choose_file(a, ACID_SAMPLE_IMPORT);
}

void acid_export(AcidApp *a)
{
    choose_file(a, ACID_WAV_EXPORT);
}

void acid_send_to_tape(AcidApp *a, bool current_page)
{
    if (!tape_is_open())
        return;
    if (media_ready(a)) {
        a->media_tape_track = 0;
        a->media_page = current_page ? a->selected / ACID_PAGE_STEPS + 1 : 0;
        begin_file(a, "", ACID_TAPE_SEND, a->channel);
    }
}

void acid_send_to_track(AcidApp *a, int track)
{
    if (track < 1 || track > 4096 || !tape_is_open() || !media_ready(a))
        return;
    a->media_tape_track = track;
    a->media_page = 0;
    begin_file(a, "", ACID_TAPE_SEND, a->channel);
}

void acid_mobile_file(AcidApp *a, const char *path, AcidFileTask task)
{
    begin_file(a, path, task, a->channel);
}

void acid_open_project(AcidApp *a)
{
    choose_file(a, ACID_PROJECT_OPEN);
}

void acid_save_project(AcidApp *a)
{
    choose_file(a, ACID_PROJECT_SAVE);
}

static void replace_project(AcidApp *a)
{
    reset_wave(a, &a->media_project.channels[0].sample);
    a->slice_preview = 0;
    acid_lock(a);
    AcidProject replaced;
    acid_pair_snapshot(&a->synth, &replaced);
    acid_pair_init(&a->synth);
    for (int channel = 0; channel < 2; channel++) {
        a->synth.channels[channel].patch = a->media_project.channels[channel];
        a->media_project.channels[channel].sample = (Pad){0};
        a->channel_step[channel] = 0;
    }
    a->channel = 0;
    a->selected = 0;
    a->last_note_key = SDLK_UNKNOWN;
    a->page_edit = false;
    a->drag = -1;
    acid_unlock(a);
    acid_project_clear(&replaced);
}

static bool apply_crop(AcidApp *a)
{
    Acid *synth = &a->synth.channels[a->media_channel];
    AcidPatch *patch = &synth->patch;
    const Pad *source = &a->media_project.channels[a->media_channel].sample;
    Pad previous = patch->sample;
    if (previous.first != source->first || previous.last != source->last) {
        SDL_strlcpy(a->media_error, "TRIM POINTS CHANGED. CROP AGAIN.", sizeof a->media_error);
        return false;
    }
    a->media_sample.root = previous.root;
    acid_lock(a);
    patch->sample = a->media_sample;
    a->media_sample = (Pad){0};
    for (unsigned i = 0; i < patch->marker_count; i++)
        patch->markers[i] -= previous.first;
    reset_sample_playback(synth);
    acid_unlock(a);
    if (a->media_channel == a->channel)
        reset_wave(a, &patch->sample);
    jb_clear(&previous);
    return true;
}

bool acid_media_poll(AcidApp *a)
{
    bool redraw = false;
    if (a->media_thread && SDL_AtomicGet(&a->media_done)) {
        static const char *const success[] = {
            "SAMPLE LOADED. CLICK WAVEFORM TO ADD SLICE MARKERS.", "LOOP EXPORTED",
            "PROJECT OPENED", "PROJECT SAVED", "SAMPLE CROPPED TO START/END", "SENT TO TAPE", "SAMPLE EXPORTED", "PAGE EXPORTED"
        };
        static const char *const failure[] = {
            "COULD NOT READ THAT AUDIO FILE", "COULD NOT WRITE THE WAV FILE",
            "COULD NOT OPEN THAT PROJECT", "COULD NOT SAVE THE PROJECT", "COULD NOT CROP THE SAMPLE", "COULD NOT SEND TO TAPE", "COULD NOT EXPORT SAMPLE", "COULD NOT EXPORT PAGE"
        };
        int ok;
        SDL_WaitThread(a->media_thread, &ok);
        a->media_thread = NULL;
        AcidFileTask task = a->media_task;
        if (ok && task == ACID_SAMPLE_IMPORT) {
            AcidPatch *patch=&a->synth.channels[a->media_channel].patch;
            if (a->shared_import && (patch->sample.pcm || patch->oscillators[0]!=ACID_OFF || patch->oscillators[1]!=ACID_OFF)) {
                ok=false;SDL_strlcpy(a->media_error,"CHANNEL IS NO LONGER EMPTY. EXISTING SOUND KEPT.",sizeof a->media_error);
            } else {
                replace_sample(a, &a->media_sample, a->media_channel);
                a->media_sample = (Pad){0};
            }
        }
        a->shared_import=false;
        if (ok && task == ACID_PROJECT_OPEN)
            replace_project(a);
        if (task == ACID_SAMPLE_CROP) {
            if (ok)
                ok = apply_crop(a);
            jb_clear(&a->media_sample);
        }
        if (ok && (task == ACID_PROJECT_OPEN || task == ACID_PROJECT_SAVE))
            strcpy(a->project_path, a->media_path);
        if (reading(task)) {
            jb_clear(&a->media_sample);
            acid_project_clear(&a->media_project);
        }
        acid_status(a, ok ? success[task] : a->media_error[0] ? a->media_error : failure[task]);
        redraw = true;
    }
    if (a->picker_pid <= 0)
        return redraw;

    int code;
    pid_t result = waitpid(a->picker_pid, &code, WNOHANG);
    if (!result || (result < 0 && errno == EINTR))
        return redraw;
    char path[4096];
    FILE *reply = fdopen(a->picker_fd, "rb");
    size_t got = reply ? fread(path, 1, sizeof path, reply) : 0;
    if (reply)
        fclose(reply);
    else
        close(a->picker_fd);
    a->picker_pid = 0;
    if (result < 0 || !WIFEXITED(code) || WEXITSTATUS(code) || !got || path[got - 1] != '\0' || strlen(path) != got - 1)
        acid_status(a, "FILE PICKER FAILED");
    else if (!path[0])
        acid_status(a, "FILE PICKER CANCELED");
    else
        begin_file(a, path, a->picker_task, a->picker_channel);
    return true;
}

void acid_media_close(AcidApp *a)
{
    if (a->picker_pid > 0) {
        kill(a->picker_pid, SIGTERM);
        while (waitpid(a->picker_pid, NULL, 0) < 0 && errno == EINTR) {}
        close(a->picker_fd);
    }
    if (a->media_thread) {
        SDL_WaitThread(a->media_thread, NULL);
        if (reading(a->media_task) || a->media_task == ACID_SAMPLE_CROP)
            jb_clear(&a->media_sample);
        if (reading(a->media_task))
            acid_project_clear(&a->media_project);
    }
}

void acid_source_next(AcidApp *a)
{
    if (a->input)
        return;
    int count = SDL_GetNumAudioDevices(1);
    a->source = a->source + 1 < count ? a->source + 1 : -1;
    const char *name = a->source < 0 ? NULL : SDL_GetAudioDeviceName(a->source, 1);
    snprintf(a->source_name, sizeof a->source_name, "%s", name ? name : "");
    acid_status(a, name ? name : "DEFAULT AUDIO INPUT");
}

void acid_drain(AcidApp *a)
{
    int16_t buffer[1024 * JB_CHANNELS];
    a->peak = a->peak * 4 / 5;
    while (!a->capture_error) {
        Uint32 bytes = SDL_DequeueAudio(a->input, buffer, sizeof buffer);
        if (!bytes)
            break;
        uint32_t frames = bytes / JB_PCM_FRAME_BYTES;
        uint32_t room = (uint32_t)(JB_RIFF_FRAMES - a->taken);
        size_t wrote = fwrite(buffer, JB_PCM_FRAME_BYTES, SDL_min(room, frames), a->take);
        a->taken += (uint32_t)wrote;
        a->capture_error = wrote != frames;
        for (Uint32 i = 0; i < bytes / sizeof *buffer; i++) {
            int value = abs(buffer[i]);
            a->peak = SDL_max(a->peak, value);
        }
    }
}

void acid_capture_finish(AcidApp *a)
{
    SDL_PauseAudioDevice(a->input, 1);
    acid_drain(a);
    SDL_CloseAudioDevice(a->input);
    a->input = 0;
    Pad sample = {.frames = a->taken, .last = a->taken, .gain = 1, .name = "RECORDED TAKE"};
    bool mapped = a->taken && !fflush(a->take) && jb_pcm_map(&sample, a->take, a->taken);
    fclose(a->take);
    a->take = NULL;
    if (mapped) {
        replace_sample(a, &sample, a->record_channel);
        acid_status(a, a->capture_error ? "PARTIAL TAKE LOADED" : "TAKE LOADED. DRAG THE TRIM MARKERS.");
    } else {
        acid_status(a, "NO TAKE COULD BE LOADED");
    }
}

void acid_record(AcidApp *a)
{
    if (a->input) {
        acid_capture_finish(a);
        return;
    }
    if (a->picker_pid > 0 || a->media_thread) {
        acid_status(a, "WAIT FOR THE FILE OPERATION BEFORE RECORDING");
        return;
    }
    if (!a->source_name[0] && SDL_getenv("ACID_BROWSER_INPUT")) {
        acid_status(a, "CONNECT INPUT IN THE BROWSER THEN PICK SOURCE");
        return;
    }
    FILE *file = tmpfile();
    if (!file) {
        acid_status(a, "COULD NOT OPEN RECORDING STORAGE");
        return;
    }
    SDL_AudioSpec spec = {.freq = JB_RATE, .format = AUDIO_S16SYS, .channels = JB_CHANNELS, .samples = 512};
    a->input = SDL_OpenAudioDevice(a->source_name[0] ? a->source_name : NULL, 1, &spec, NULL, 0);
    if (!a->input) {
        fclose(file);
        acid_status(a, "COULD NOT OPEN THAT INPUT");
        return;
    }
    a->take = file;
    a->record_channel = a->channel;
    a->taken = 0;
    a->peak = 0;
    a->capture_error = false;
    SDL_PauseAudioDevice(a->input, 0);
    acid_status(a, "RECORDING. CLICK STOP REC TO LOAD THE TAKE.");
}
