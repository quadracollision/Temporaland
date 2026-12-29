#define _POSIX_C_SOURCE 200809L
#include <m_pd.h>

#include <errno.h>
#include <math.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

enum { MAX_FRAMES = 6000000, MAX_CONTROLS = 32, PATH_BUFFER = 4096 };
enum { SOURCE, EFFECT, LEVEL };

typedef struct {
    t_symbol *name;
    t_atom value;
} Control;

typedef struct {
    t_object object;
    t_outlet *done;
    t_symbol *dir, *patch, *left, *right, *effect;
    int operation, index, count;
    t_float note;
    Control controls[MAX_CONTROLS];
} FigObject;

static t_class *source_class, *effect_class, *level_class;

static int read_arrays(FigObject *obj, FILE *file)
{
    t_garray *left = (t_garray *)pd_findbyclass(obj->left, garray_class);
    t_garray *right = (t_garray *)pd_findbyclass(obj->right, garray_class);
    t_word *l, *r;
    int n, m;
    if (!left || !right || !garray_getfloatwords(left, &n, &l) ||
        !garray_getfloatwords(right, &m, &r) || n != m || n <= 0 || n > MAX_FRAMES)
        return 0;
    for (int i = 0; i < n; i++) {
        float pair[2] = {l[i].w_float, r[i].w_float};
        if (fwrite(pair, sizeof pair, 1, file) != 1)
            return 0;
    }
    return 1;
}

static int write_arrays(FigObject *obj, FILE *file)
{
    t_garray *left = (t_garray *)pd_findbyclass(obj->left, garray_class);
    t_garray *right = (t_garray *)pd_findbyclass(obj->right, garray_class);
    if (!left || !right || fseek(file, 0, SEEK_END))
        return 0;
    long bytes = ftell(file), frame_bytes = 2 * (long)sizeof(float);
    if (bytes <= 0 || bytes % frame_bytes || bytes / frame_bytes > MAX_FRAMES || fseek(file, 0, SEEK_SET))
        return 0;
    int frames = (int)(bytes / frame_bytes);
    garray_resize_long(left, frames);
    garray_resize_long(right, frames);
    t_word *l, *r;
    int n, m;
    if (!garray_getfloatwords(left, &n, &l) || !garray_getfloatwords(right, &m, &r) ||
        n != frames || m != frames)
        return 0;
    for (int i = 0; i < frames; i++) {
        float pair[2];
        if (fread(pair, sizeof pair, 1, file) != 1)
            return 0;
        l[i].w_float = pair[0];
        r[i].w_float = pair[1];
    }
    garray_redraw(left);
    garray_redraw(right);
    return 1;
}

static void process(FigObject *obj)
{
    char patch[PATH_BUFFER];
    int size = snprintf(patch, sizeof patch, "%s/%s", obj->dir->s_name, obj->patch->s_name);
    if (size < 0 || size >= (int)sizeof patch) {
        pd_error(obj, "FigLib patch path is too long");
        return;
    }
    char input[] = "/tmp/figlib-pd-in-XXXXXX", output[] = "/tmp/figlib-pd-out-XXXXXX";
    int in = mkstemp(input), out = mkstemp(output), ok = 0;
    if (out >= 0) close(out);
    if (in < 0 || out < 0) {
        if (in >= 0) close(in);
        goto done;
    }
    FILE *file = fdopen(in, "wb");
    if (!file) {
        close(in);
        goto done;
    }
    int input_ok = obj->operation == SOURCE || read_arrays(obj, file);
    if (fclose(file) || !input_ok)
        goto done;

    char rate[24], extra[32], values[MAX_CONTROLS][32], renderer[PATH_BUFFER];
    snprintf(rate, sizeof rate, "%d", sys_getsr() > 0 ? (int)sys_getsr() : 44100);
    if (obj->operation == EFFECT)
        snprintf(extra, sizeof extra, "%d", obj->index);
    else
        snprintf(extra, sizeof extra, "%.7g", (double)obj->note);
    const char *worker = getenv("FIGLIB_PD_RENDERER");
    if (!worker || !*worker) {
        snprintf(renderer, sizeof renderer, "%s/figlib-pd-render", obj->dir->s_name);
        worker = access(renderer, X_OK) == 0 ? renderer : "/usr/local/lib/temporaman/pd/figlib-pd-render";
    }
    const char *mode = obj->operation == EFFECT ? "effect" : obj->operation == LEVEL ? "level" : "source";
    char *argv[10 + MAX_CONTROLS * 2] = {(char *)worker, (char *)mode, patch, rate, input, output, extra};
    int nargs = 7;
    if (obj->operation == EFFECT) {
        argv[nargs++] = (char *)obj->effect->s_name;
        for (int i = 0; i < obj->count; i++) {
            Control *control = &obj->controls[i];
            argv[nargs++] = (char *)control->name->s_name;
            if (control->value.a_type == A_FLOAT) {
                snprintf(values[i], sizeof values[i], "%.9g", (double)atom_getfloat(&control->value));
                argv[nargs++] = values[i];
            } else {
                argv[nargs++] = (char *)atom_getsymbol(&control->value)->s_name;
            }
        }
    }
    argv[nargs] = NULL;
    pid_t child;
    int result = posix_spawnp(&child, worker, NULL, NULL, argv, environ);
    if (result) {
        pd_error(obj, "Cannot start %s: %s", worker, strerror(result));
        goto done;
    }
    int status;
    do {
        result = waitpid(child, &status, 0);
    } while (result < 0 && errno == EINTR);
    if (result != child || !WIFEXITED(status) || WEXITSTATUS(status))
        goto done;
    file = fopen(output, "rb");
    if (file) {
        ok = write_arrays(obj, file);
        fclose(file);
    }

done:
    if (in >= 0) unlink(input);
    if (out >= 0) unlink(output);
    if (ok)
        outlet_bang(obj->done);
    else
        pd_error(obj, "FigLib could not render this stage");
}

static void run_note(FigObject *obj, t_floatarg note)
{
    if (isfinite(note)) {
        obj->note = note;
        process(obj);
    }
}

static void param(FigObject *obj, t_symbol *selector, int argc, t_atom *argv)
{
    (void)selector;
    if (argc != 2 || argv[0].a_type != A_SYMBOL ||
            (argv[1].a_type != A_FLOAT && argv[1].a_type != A_SYMBOL))
        return;
    t_symbol *key = atom_getsymbol(argv);
    int index = 0;
    while (index < obj->count && obj->controls[index].name != key)
        index++;
    if (index == MAX_CONTROLS) {
        pd_error(obj, "Too many FigLib effect parameters");
        return;
    }
    obj->controls[index] = (Control){key, argv[1]};
    if (index == obj->count)
        obj->count++;
}

static FigObject *make(t_class *cls, int operation, int argc, t_atom *argv)
{
    FigObject *obj = (FigObject *)pd_new(cls);
    obj->operation = operation;
    obj->dir = canvas_getcurrentdir();
    obj->left = atom_getsymbolarg(0, argc, argv);
    obj->right = atom_getsymbolarg(1, argc, argv);
    obj->patch = atom_getsymbolarg(2, argc, argv);
    obj->note = argc > 3 ? atom_getfloatarg(3, argc, argv) : 60;
    obj->index = (int)atom_getfloatarg(3, argc, argv);
    obj->effect = atom_getsymbolarg(4, argc, argv);
    obj->count = 0;
    obj->done = outlet_new(&obj->object, &s_bang);
    return obj;
}

static void *new_source(t_symbol *s, int n, t_atom *a) { (void)s; return make(source_class, SOURCE, n, a); }
static void *new_effect(t_symbol *s, int n, t_atom *a) { (void)s; return make(effect_class, EFFECT, n, a); }
static void *new_level(t_symbol *s, int n, t_atom *a) { (void)s; return make(level_class, LEVEL, n, a); }

void figlib_pd_setup(void)
{
    source_class = class_new(gensym("figlib_source"), (t_newmethod)new_source, NULL, sizeof(FigObject), CLASS_DEFAULT, A_GIMME, 0);
    effect_class = class_new(gensym("figlib_fx"), (t_newmethod)new_effect, NULL, sizeof(FigObject), CLASS_DEFAULT, A_GIMME, 0);
    level_class = class_new(gensym("figlib_level"), (t_newmethod)new_level, NULL, sizeof(FigObject), CLASS_DEFAULT, A_GIMME, 0);
    class_addbang(source_class, process);
    class_addfloat(source_class, run_note);
    class_addbang(effect_class, process);
    class_addmethod(effect_class, (t_method)param, gensym("param"), A_GIMME, 0);
    class_addbang(level_class, process);
    class_addfloat(level_class, run_note);
}
