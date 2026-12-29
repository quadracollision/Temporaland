#ifndef TEMPO_FIGLIB_FX_H
#define TEMPO_FIGLIB_FX_H

#include "engine.h"

enum { FX_CATALOG_LIMIT = 256, FX_PARAM_LIMIT = 32, FX_LABEL_SIZE = 64, FX_OPTION_LIMIT = 8 };

typedef struct {
    char name[JB_FX_NAME];
    char label[FX_LABEL_SIZE];
    float low, high, initial;
    int integer, logarithmic, option_count;
    char options[FX_OPTION_LIMIT][FX_OPTION_SIZE];
} FxParameter;

typedef struct {
    char name[JB_FX_NAME];
    char label[FX_LABEL_SIZE];
    int count, controls;
    FxParameter parameters[FX_PARAM_LIMIT];
} FxDefinition;

typedef struct {
    int count;
    FxDefinition effects[FX_CATALOG_LIMIT];
} FxCatalog;

typedef struct FxJob FxJob;

FxJob *fx_start_catalog(void);
FxJob *fx_start_sample_render(const Project *project, int pad, const char *path);
FxJob *fx_start_acid_catalog(void);
bool fx_is_sidechain(const char *effect);
bool fx_process_chain(const StepFx *effects, unsigned count, float *pcm, int frames,
    char *error, size_t error_size);
bool fx_process_overrides(const FxOverrides *effect, float *pcm, const float *key, int frames,
    char *error, size_t error_size);
FxJob *fx_start_tape_render(const Project *project, int pattern, bool song, int pad);
FxJob *fx_start_tape_render_to(const Project *project, int pattern, bool song, int pad, int track);
FxJob *fx_start_render(const Project *project, int pattern, bool song,
    const char *export_path, bool tails, uint64_t signature);
bool fx_job_ready(FxJob *job);
void fx_job_cancel(FxJob *job);
void fx_job_free(FxJob *job);
const char *fx_job_error(const FxJob *job);
uint64_t fx_job_signature(const FxJob *job);
FxCatalog *fx_job_take_catalog(FxJob *job);
FxCache *fx_job_take_cache(FxJob *job);

#endif
