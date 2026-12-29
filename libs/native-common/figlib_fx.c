#define _POSIX_C_SOURCE 200809L
#include <Python.h>

#include "figlib_fx.h"
#include "tape_send.h"
#include "figlib_bridge.h"

#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

struct FxJob {
    SDL_Thread *thread;
    SDL_atomic_t done, canceled;
    Engine *engine;
    FxCatalog *catalog;
    FxCache *cache;
    float *sidechain_keys[JB_PADS];
    uint64_t sidechain_ends[JB_PADS];
    void *key_storage;
    size_t key_storage_bytes;
    int pattern, export_pad, tape_track;
    bool song, tails, acid_catalog, to_tape;
    uint64_t signature;
    char *path;
    char error[140];
};

static pthread_mutex_t python_lock = PTHREAD_MUTEX_INITIALIZER;
static bool ready;
static char python_error[140];

static void describe_python_error(char *error, size_t size, const char *context)
{
    PyObject *type = NULL, *value = NULL, *trace = NULL;
    PyErr_Fetch(&type, &value, &trace);
    PyObject *message = value ? PyObject_Str(value) : NULL;
    const char *detail = message ? PyUnicode_AsUTF8(message) : NULL;
    SDL_snprintf(error, size, "%s: %s", context, detail ? detail : "FigLib could not run");
    Py_XDECREF(message);
    Py_XDECREF(type);
    Py_XDECREF(value);
    Py_XDECREF(trace);
    PyErr_Clear();
}

static bool add_python_path(const char *path)
{
    PyObject *sys_path = PySys_GetObject("path");
    PyObject *value = PyUnicode_DecodeFSDefault(path);
    bool ok = sys_path && value && PyList_Insert(sys_path, 0, value) == 0;
    Py_XDECREF(value);
    return ok;
}

static bool add_library_paths(const char *root)
{
    if (!add_python_path(LOCAL_FIGLIB_ROOT) ||
        !add_python_path("/usr/local/share/temporaman/figlib-sampler/figlib54") ||
        !add_python_path(root))
        return false;
    PyObject *module = PyImport_ImportModule("figlib_runtime");
    if (!module)
        return false;
    PyObject *directory = PyObject_CallMethod(module, "figlib_source", "s", root);
    const char *source = directory ? PyUnicode_AsUTF8(directory) : NULL;
    bool ok = source && add_python_path(source);
    Py_XDECREF(directory);
    Py_DECREF(module);
    return ok;
}

static bool initialize_figlib(void)
{
    if (ready || python_error[0])
        return ready;
    if (PyImport_AppendInittab("figlib_bridge", PyInit_figlib_bridge) < 0) {
        SDL_strlcpy(python_error, "Could not register FigLib", sizeof python_error);
        return false;
    }
    /* Keep a single interpreter. NumPy and SciPy share its process state. */
    Py_InitializeEx(0);
    const char *root = SDL_getenv("TEMPORAMAN_FIGLIB_ROOT");
    if (!root || !*root) root = SDL_getenv("JOJOBEANS_FIGLIB_ROOT");
    if (!root || !*root) {
        const char *installed = "/usr/local/share/temporaman/figlib-sampler/figlib54";
        root = access(LOCAL_FIGLIB_ROOT "/src/pySynth/routing.py", R_OK) == 0
            ? LOCAL_FIGLIB_ROOT : installed;
    }
    SDL_setenv("OPENBLAS_NUM_THREADS", "1", 0);
    if (add_library_paths(root)) {
        PyObject *module = PyImport_ImportModule("figlib_bridge");
        ready = module != NULL;
        Py_XDECREF(module);
    }
    if (!ready)
        describe_python_error(python_error, sizeof python_error, "Could not load FigLib");
    PyEval_SaveThread();
    return ready;
}

static bool canceled(FxJob *job)
{
    return SDL_AtomicGet(&job->canceled) != 0;
}

bool fx_is_sidechain(const char *effect)
{
    return strcmp(effect, "keyed_sidechain") == 0;
}

static bool process_effect(const StepFx *fx, const double *timeline, float *pcm, int frames,
    unsigned seed, char *error, size_t error_size)
{
    pthread_mutex_lock(&python_lock);
    PyGILState_STATE gil = PyGILState_Ensure();
    bool ok = figlib_process(fx->effect, fx->parameter, fx->points, timeline, fx->count, fx->smooth,
        pcm, frames, JB_RATE, seed) == 0;
    if (!ok)
        describe_python_error(error, error_size, fx->effect);
    PyGILState_Release(gil);
    pthread_mutex_unlock(&python_lock);
    return ok;
}

bool fx_process_chain(const StepFx *effects, unsigned count, float *pcm, int frames,
    char *error, size_t error_size)
{
    pthread_mutex_lock(&python_lock);
    bool initialized = initialize_figlib();
    if (!initialized)
        SDL_strlcpy(error, python_error, error_size);
    pthread_mutex_unlock(&python_lock);
    if (!initialized)
        return false;
    const double start = 0;
    for (unsigned i = 0; i < count; i++) {
        if (fx_is_sidechain(effects[i].effect))
            continue; /* Applied to the destination channel before mixing. */
        if (effects[i].count != 1) {
            SDL_strlcpy(error, "FX RACK REQUIRES A SINGLE VALUE PER EFFECT", error_size);
            return false;
        }
        if (!process_effect(&effects[i], &start, pcm, frames, i, error, error_size))
            return false;
    }
    return true;
}

bool fx_process_overrides(const FxOverrides *effect, float *pcm, const float *key, int frames,
    char *error, size_t error_size)
{
    if (effect->count > FX_OVERRIDE_LIMIT)
        return false;
    pthread_mutex_lock(&python_lock);
    bool ok = initialize_figlib();
    if (!ok) {
        SDL_strlcpy(error, python_error, error_size);
    } else {
        PyGILState_STATE gil = PyGILState_Ensure();
        ok = figlib_process_overrides(effect, pcm, key, frames, JB_RATE) == 0;
        if (!ok)
            describe_python_error(error, error_size, effect->name);
        PyGILState_Release(gil);
    }
    pthread_mutex_unlock(&python_lock);
    return ok;
}

static int sidechain_pad(const FxCache *cache, const FxRegion *region, float value)
{
    int pad = (int)lroundf(SDL_clamp(value, 1, JB_PADS)) - 1;
    unsigned track = region->track;
    if (track == (unsigned)pad ||
        (track >= JB_PADS && cache->pad_group[pad] == track - JB_PADS + 1))
        return -1;
    return pad;
}

static void apply_region_sidechain(FxJob *job, FxRegion *region, const StepFx *fx, const double *timeline)
{
    uint64_t frames = region->end - region->start;
    uint64_t start = 0;
    for (unsigned i = 0; i < fx->count; i++) {
        uint64_t end = frames;
        if (i + 1 < fx->count) {
            double frame = timeline ? timeline[i + 1] : fx->points[i + 1].time * (frames - 1.0) / JB_FX_TIME;
            end = (uint64_t)ceil(frame);
        }
        int pad = sidechain_pad(job->cache, region, fx->points[i].value);
        if (pad >= 0) {
            const float *gain = job->sidechain_keys[pad] + region->start;
            for (uint64_t frame = start; frame < end; frame++)
                for (unsigned channel = 0; channel < JB_CHANNELS; channel++)
                    region->pcm[frame * JB_CHANNELS + channel] *= gain[frame];
        }
        start = end;
    }
}

static bool render_region(FxJob *job, FxRegion *region, const StepFx *fx, const double *timeline)
{
    if (fx_is_sidechain(fx->effect)) {
        apply_region_sidechain(job, region, fx, timeline);
        return true;
    }
    return process_effect(fx, timeline, region->pcm, (int)(region->end - region->start),
        (unsigned)(fx->step * JB_FX_TRACKS + region->track), job->error, sizeof job->error);
}

static void track_sidechain_key(FxJob *job, const FxRegion *region, const StepFx *fx)
{
    if (!fx_is_sidechain(fx->effect))
        return;
    for (unsigned i = 0; i < fx->count; i++) {
        int pad = sidechain_pad(job->cache, region, fx->points[i].value);
        if (pad >= 0)
            job->sidechain_ends[pad] = SDL_max(job->sidechain_ends[pad], region->end);
    }
}

static bool capture_sidechain_keys(FxJob *job, unsigned group_start)
{
    for (unsigned i = 0; i < job->cache->count; i++) {
        const FxRegion *region = &job->cache->regions[i];
        const Pattern *pattern = region->automation;
        if (i < group_start) {
            for (const StepFx *fx = region->settings; fx < pattern->effects + pattern->fx_count; fx++)
                if (jb_same_fx_cell(fx, region->settings))
                    track_sidechain_key(job, region, fx);
        } else {
            unsigned group = region->track - JB_PADS + 1;
            for (int lane = 0; lane < pattern->lane_count; lane++)
                if (pattern->lanes[lane].group == group)
                    track_sidechain_key(job, region, &pattern->lanes[lane].curve);
        }
    }
    uint64_t last = 0, total = 0;
    for (unsigned pad = 0; pad < JB_PADS; pad++) {
        uint64_t frames = job->sidechain_ends[pad];
        last = SDL_max(last, frames);
        total += frames;
    }
    if (!total)
        return true;
    if (total <= SIZE_MAX / sizeof(float)) {
        size_t bytes = (size_t)total * sizeof(float);
        if (bytes <= 32 * 1024 * 1024) {
            job->key_storage = malloc(bytes);
        } else {
            FILE *file = tmpfile();
            if (file) {
                if (!posix_fallocate(fileno(file), 0, (off_t)bytes)) {
                    void *mapped = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fileno(file), 0);
                    if (mapped != MAP_FAILED) {
                        job->key_storage = mapped;
                        job->key_storage_bytes = bytes;
                    }
                }
                fclose(file);
            }
        }
    }
    if (!job->key_storage) {
        SDL_strlcpy(job->error, "COULD NOT ALLOCATE SIDECHAIN TRIGGER AUDIO", sizeof job->error);
        return false;
    }
    float *key = job->key_storage;
    for (unsigned pad = 0; pad < JB_PADS; pad++) {
        job->sidechain_keys[pad] = key;
        key += job->sidechain_ends[pad];
    }
    jb_start(job->engine, job->pattern, job->song, false);
    for (uint64_t frame = 0; frame < last && !canceled(job); frame += 2048)
        jb_render_sidechain_keys(job->engine, job->sidechain_keys, job->sidechain_ends,
            frame, SDL_min(last - frame, 2048));
    bool ok = true;
    for (unsigned pad = 0; pad < JB_PADS && ok && !canceled(job); pad++) {
        if (!job->sidechain_ends[pad])
            continue;
        pthread_mutex_lock(&python_lock);
        PyGILState_STATE gil = PyGILState_Ensure();
        ok = figlib_make_sidechain_gain(job->sidechain_keys[pad], job->sidechain_ends[pad], JB_RATE) == 0;
        if (!ok)
            describe_python_error(job->error, sizeof job->error, "Sidechain");
        PyGILState_Release(gil);
        pthread_mutex_unlock(&python_lock);
    }
    return ok && !canceled(job);
}

static void capture_regions(FxJob *job, uint64_t last, bool groups)
{
    jb_start(job->engine, job->pattern, job->song, false);
    for (uint64_t frame = 0; frame < last && !canceled(job); frame += 2048)
        jb_render_fx_sources(job->engine, last - frame < 2048 ? last - frame : 2048, groups);
}

static bool render_group(FxJob *job, FxRegion *region)
{
    const Project *project = &job->engine->project;
    const Pattern *pattern = region->automation;
    unsigned group = region->track - JB_PADS + 1;
    for (int lane = 0; lane < pattern->lane_count && !canceled(job); lane++) {
        const ModLane *mod = &pattern->lanes[lane];
        if (mod->group != group)
            continue;
        double timeline[JB_FX_POINTS];
        timeline[0] = 0;
        for (int i = 1; i < mod->curve.count; i++) {
            unsigned time = mod->curve.points[i].time;
            unsigned step = time / JB_GROUP_RES;
            double phase = (time % JB_GROUP_RES) / (double)JB_GROUP_RES;
            uint64_t tick = jb_grid_tick(project, step, pattern->steps);
            double substep = phase ? (jb_grid_tick(project, step + 1, pattern->steps) - tick) * phase : 0;
            double frame = (region->clock + tick + substep) / 65536.0 - region->start;
            double end = (double)(region->end - region->start - 1);
            timeline[i] = frame < end ? frame : end;
        }
        if (!render_region(job, region, &mod->curve, timeline))
            return false;
    }
    region->automation = NULL;
    return !canceled(job);
}

static bool prepare_cache(FxJob *job)
{
    Engine *engine = job->engine;
    job->cache = jb_allocate_fx_cache(&engine->project, job->pattern, job->song);
    if (!job->cache) {
        SDL_strlcpy(job->error, "COULD NOT ALLOCATE THE FX AUDIO CACHE", sizeof job->error);
        return false;
    }
    uint64_t pad_end = 0, group_end = 0;
    unsigned group_start = job->cache->count;
    for (unsigned i = 0; i < job->cache->count; i++) {
        const FxRegion *r = &job->cache->regions[i];
        if (r->track < JB_PADS)
            pad_end = SDL_max(pad_end, r->end);
        else {
            group_start = SDL_min(group_start, i);
            group_end = SDL_max(group_end, r->end);
        }
    }
    if (!capture_sidechain_keys(job, group_start))
        return false;
    jb_attach_fx_cache(engine, job->cache);
    capture_regions(job, pad_end, false);
    for (unsigned i = 0; i < group_start && !canceled(job); i++) {
        FxRegion *region = &job->cache->regions[i];
        const Pattern *pattern = region->automation;
        for (const StepFx *fx = region->settings;
             fx < pattern->effects + pattern->fx_count && !canceled(job); fx++) {
            if (jb_same_fx_cell(fx, region->settings) && !render_region(job, region, fx, NULL))
                return false;
        }
        region->settings = NULL;
        region->automation = NULL;
    }
    capture_regions(job, group_end, true);
    for (unsigned i = group_start; i < job->cache->count && !canceled(job); i++)
        if (!render_group(job, &job->cache->regions[i]))
            return false;
    return !canceled(job);
}

static int run_job(void *input)
{
    FxJob *job = input;
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
    bool use_figlib = job->catalog || (job->engine && job->export_pad < 0 &&
        (!job->to_tape || jb_has_step_fx(&job->engine->project, job->pattern, job->song)));
    bool ok = true;
    if (use_figlib) {
        pthread_mutex_lock(&python_lock);
        ok = initialize_figlib();
        if (!ok)
            SDL_strlcpy(job->error, python_error, sizeof job->error);
        if (ok && job->catalog && !canceled(job)) {
            PyGILState_STATE gil = PyGILState_Ensure();
            if (figlib_catalog(job->catalog, job->acid_catalog) != 0)
                describe_python_error(job->error, sizeof job->error, "Could not read FigLib effects");
            PyGILState_Release(gil);
        }
        pthread_mutex_unlock(&python_lock);
    }

    if (ok && job->engine && !canceled(job)) {
        bool prepared = !use_figlib || prepare_cache(job);
        if (!prepared) {
            jb_free_fx_cache(job->cache);
            job->cache = NULL;
        } else if (job->path && !jb_wave_write(job->path, job->engine, job->pattern,
                   job->song, job->export_pad, job->tails)) {
            SDL_strlcpy(job->error, "COULD NOT WRITE WAV. CHECK THE TARGET PATH AND STORAGE", sizeof job->error);
        } else if (job->to_tape) {
            const Project *project = &job->engine->project;
            int steps = 0;
            char label[64];
            if (job->export_pad >= 0) {
                const Pad *pad = &project->pads[job->export_pad];
                snprintf(label, sizeof label, "Pad %02d %.32s", job->export_pad + 1, pad->name);
            } else if (job->song) {
                for (int scene = 0; scene < project->song_length; scene++)
                    steps += project->patterns[project->song[scene]].steps;
                SDL_strlcpy(label, "TempSamp song", sizeof label);
            } else {
                steps = project->patterns[job->pattern].steps;
                snprintf(label, sizeof label, "TempSamp pattern %d", job->pattern + 1);
            }
            if (!tape_send_to(job->path, label, project->bpm, steps, job->tape_track))
                SDL_strlcpy(job->error, "COULD NOT SEND TO TAPE", sizeof job->error);
        }
    }

    if (job->engine) {
        jb_dispose(&job->engine->project);
        free(job->engine);
        job->engine = NULL;
    }
    if (job->key_storage_bytes)
        munmap(job->key_storage, job->key_storage_bytes);
    else
        free(job->key_storage);
    SDL_AtomicSet(&job->done, 1);
    return 0;
}

static FxJob *start_job(FxJob *job)
{
    job->thread = SDL_CreateThread(run_job, "FigLib Step FX", job);
    if (!job->thread) {
        fx_job_free(job);
        return NULL;
    }
    return job;
}

static FxJob *start_catalog(bool acid)
{
    FxJob *job = calloc(1, sizeof *job);
    if (!job)
        return NULL;
    job->acid_catalog = acid;
    job->catalog = calloc(1, sizeof *job->catalog);
    if (!job->catalog) {
        free(job);
        return NULL;
    }
    return start_job(job);
}

FxJob *fx_start_catalog(void)
{
    return start_catalog(false);
}

FxJob *fx_start_acid_catalog(void)
{
    return start_catalog(true);
}

static FxJob *start_render(const Project *project, int pattern, bool song,
    const char *export_path, bool tails, uint64_t signature, bool to_tape, int pad, int tape_track)
{
    FxJob *job = calloc(1, sizeof *job);
    Engine *engine = malloc(sizeof *engine);
    if (!job || !engine) {
        free(job);
        free(engine);
        return NULL;
    }
    jb_init(engine);
    if (!jb_project_snapshot(&engine->project, project)) {
        free(engine);
        free(job);
        return NULL;
    }
    job->engine = engine;
    job->to_tape = to_tape;
    job->tape_track = tape_track;
    job->export_pad = pad;
    if (export_path) {
        job->path = SDL_strdup(export_path);
        if (!job->path) {
            fx_job_free(job);
            return NULL;
        }
    }
    job->pattern = pattern;
    job->song = song;
    job->tails = tails;
    job->signature = signature;
    return start_job(job);
}

FxJob *fx_start_render(const Project *project, int pattern, bool song,
    const char *path, bool tails, uint64_t signature)
{
    return start_render(project, pattern, song, path, tails, signature, false, -1, 0);
}

FxJob *fx_start_sample_render(const Project *project, int pad, const char *path)
{
    return start_render(project,0,false,path,false,0,false,pad,0);
}

FxJob *fx_start_tape_render(const Project *project, int pattern, bool song, int pad)
{
    return fx_start_tape_render_to(project, pattern, song, pad, 0);
}

FxJob *fx_start_tape_render_to(const Project *project, int pattern, bool song, int pad, int track)
{
    char path[sizeof TAPE_TEMP_PATH];
    if (!tape_temp(path))
        return NULL;
    FxJob *job = start_render(project, pattern, song, path, false, 0, true, pad, track);
    if (!job)
        unlink(path);
    return job;
}

bool fx_job_ready(FxJob *job)
{
    return job && SDL_AtomicGet(&job->done) != 0;
}

void fx_job_cancel(FxJob *job)
{
    if (job)
        SDL_AtomicSet(&job->canceled, 1);
}

void fx_job_free(FxJob *job)
{
    if (!job)
        return;
    if (job->thread)
        SDL_WaitThread(job->thread, NULL);
    if (job->engine) {
        jb_dispose(&job->engine->project);
        free(job->engine);
    }
    if (job->to_tape && job->path)
        unlink(job->path);
    SDL_free(job->path);
    free(job->catalog);
    jb_free_fx_cache(job->cache);
    free(job);
}

const char *fx_job_error(const FxJob *job)
{
    return job->error;
}

uint64_t fx_job_signature(const FxJob *job)
{
    return job->signature;
}

FxCatalog *fx_job_take_catalog(FxJob *job)
{
    FxCatalog *catalog = job->catalog;
    job->catalog = NULL;
    return catalog;
}

FxCache *fx_job_take_cache(FxJob *job)
{
    FxCache *cache = job->cache;
    job->cache = NULL;
    return cache;
}
