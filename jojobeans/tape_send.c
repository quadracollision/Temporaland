#define _POSIX_C_SOURCE 200809L
#include "tape_send.h"

#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

bool tape_is_open(void)
{
    const char *root = getenv("TEMPORATAPE_HOME");
    const char *home = getenv("HOME");
    char path[4096];
    int size;
    if (root)
        size = snprintf(path, sizeof path, "%s/editor.lock", *root ? root : ".");
    else if (home && *home)
        size = snprintf(path, sizeof path, "%s/.local/share/temporatape/editor.lock", home);
    else
        return false;
    if (size < 0 || (size_t)size >= sizeof path)
        return false;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    bool busy = flock(fd, LOCK_SH | LOCK_NB) < 0 && errno == EWOULDBLOCK;
    close(fd);
    return busy;
}

bool tape_poll_open(TapePresence *presence, uint64_t now)
{
    if (now < presence->next_check)
        return false;
    presence->next_check = now + 250;
    bool open = tape_is_open();
    bool changed = open != presence->open;
    presence->open = open;
    return changed;
}

bool tape_temp(char path[sizeof TAPE_TEMP_PATH])
{
    memcpy(path, TAPE_TEMP_PATH, sizeof TAPE_TEMP_PATH);
    int fd = mkstemp(path);
    if (fd < 0)
        return false;
    close(fd);
    return true;
}

static bool run_sender(char *const args[])
{
    pid_t pid;
    if (posix_spawn(&pid, args[0], NULL, NULL, args, environ))
        return false;
    int status;
    pid_t waited;
    do {
        waited = waitpid(pid, &status, 0);
    } while (waited < 0 && errno == EINTR);
    return waited == pid && WIFEXITED(status) && !WEXITSTATUS(status);
}

bool tape_send(const char *path, const char *name, int bpm, int sixteenths)
{
    return tape_send_to(path, name, bpm, sixteenths, 0);
}

bool tape_send_to(const char *path, const char *name, int bpm, int sixteenths, int track)
{
    const char *helper = getenv("TEMPORATAPE_SEND");
    if (!helper || !*helper)
        helper = "/usr/local/bin/temporatape-send";
    char tempo[16], beats[24];
    snprintf(tempo, sizeof tempo, "%d", bpm);
    snprintf(beats, sizeof beats, "%d/4", sixteenths);
    char destination[16];
    snprintf(destination, sizeof destination, "%d", track);
    char *args[14] = {(char *)helper, (char *)path, "--name", (char *)name, "--focus-if-open"};
    int count = 5;
    if (sixteenths > 0) {
        args[count++] = "--bpm"; args[count++] = tempo;
        args[count++] = "--beats"; args[count++] = beats;
    }
    if (track > 0) {
        args[count++] = "--track"; args[count++] = destination;
    }
    args[count] = NULL;
    return run_sender(args);
}

bool tape_send_pages(const char *const paths[], const int steps[], int count, int bpm)
{
    return tape_send_pages_to(paths, steps, count, bpm, 0);
}

bool tape_send_pages_to(const char *const paths[], const int steps[], int count, int bpm, int track)
{
    if (count < 1 || count > 32)
        return false;
    const char *helper = getenv("TEMPORATAPE_SEND");
    if (!helper || !*helper)
        helper = "/usr/local/bin/temporatape-send";
    char tempo[16], beats[512];
    snprintf(tempo, sizeof tempo, "%d", bpm);
    size_t used = 0;
    for (int i = 0; i < count; i++) {
        int written = snprintf(beats + used, sizeof beats - used, "%s%d/4", i ? "," : "", steps[i]);
        if (written < 0 || (size_t)written >= sizeof beats - used)
            return false;
        used += (size_t)written;
    }
    char destination[16];
    snprintf(destination, sizeof destination, "%d", track);
    char *args[46] = {(char *)helper, "--name", "TemporAcid pages", "--focus-if-open",
        "--bpm", tempo, "--page-beats", beats, "--sequence"};
    for (int i = 0; i < count; i++)
        args[9 + i] = (char *)paths[i];
    args[9 + count] = NULL;
    if (track > 0) {
        args[9 + count] = "--track";
        args[10 + count] = destination;
        args[11 + count] = NULL;
    }
    return run_sender(args);
}
