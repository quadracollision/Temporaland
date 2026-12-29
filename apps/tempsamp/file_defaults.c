#define _POSIX_C_SOURCE 200809L
#include "ui.h"

#include <ctype.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

static bool preference_path(char *path, size_t size, const char *suffix)
{
    char *directory = SDL_GetPrefPath("Temporaman", "Sampler");
    if (!directory)
        return false;
    int length = snprintf(path, size, "%sfile-defaults%s", directory, suffix);
    SDL_free(directory);
    return length > 0 && (size_t)length < size;
}

void app_load_file_defaults(App *a)
{
    char path[UI_PATH];
    if (!preference_path(path, sizeof path, ""))
        return;
    FILE *file = fopen(path, "rb");
    if (!file)
        return;
    const char magic[] = "JBF1";
    char tag[sizeof magic];
    FileDefaults values;
    if (fread(tag, sizeof tag, 1, file) == 1 && !memcmp(tag, magic, sizeof tag) &&
        fread(&values, sizeof values, 1, file) == 1 &&
        memchr(values.imports, 0, sizeof values.imports) &&
        memchr(values.exports, 0, sizeof values.exports) &&
        memchr(values.export_name, 0, sizeof values.export_name) &&
        !strchr(values.export_name, '/'))
        a->defaults = values;
    fclose(file);
}

bool app_save_file_defaults(const FileDefaults *values)
{
    char path[UI_PATH], temp[UI_PATH];
    if (!preference_path(path, sizeof path, "") || !preference_path(temp, sizeof temp, ".XXXXXX"))
        return false;
    int fd = mkstemp(temp);
    if (fd < 0)
        return false;
    FILE *file = fdopen(fd, "wb");
    bool ok = false;
    if (file) {
        const char magic[] = "JBF1";
        ok = fwrite(magic, sizeof magic, 1, file) == 1 && fwrite(values, sizeof *values, 1, file) == 1;
        if (fclose(file))
            ok = false;
    } else {
        close(fd);
    }
    if (ok)
        ok = rename(temp, path) == 0;
    if (!ok)
        unlink(temp);
    return ok;
}

void app_numbered_export(App *a)
{
    const char *name = a->defaults.export_name;
    if (!name[0])
        name = a->dialog == EXPORT_PAD ? "Pad" : a->dialog == EXPORT_PATTERN ? "Pattern" : "Song";
    size_t length = strlen(name);
    unsigned next = 1;
    DIR *folder = opendir(a->directory);
    if (folder) {
        struct dirent *entry;
        while ((entry = readdir(folder))) {
            const char *file = entry->d_name;
            if (strncasecmp(file, name, length) || file[length] != '-' || !isdigit((unsigned char)file[length + 1]))
                continue;
            char *end;
            unsigned long number = strtoul(file + length + 1, &end, 10);
            if (!strcasecmp(end, ".wav") && number >= next && number < UINT_MAX)
                next = (unsigned)number + 1;
        }
        closedir(folder);
    }
    char filename[EXPORT_NAME_SIZE + 16];
    snprintf(filename, sizeof filename, "%s-%03u.wav", name, next);
    app_set_path(a, filename);
}
