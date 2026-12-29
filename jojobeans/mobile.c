#define _GNU_SOURCE
#include "mobile.h"
#include <SDL.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static bool initialize(MobileServer *server, const char *name)
{
    server->server = server->client = -1;
    server->initialized = true;
    const char *runtime = getenv("TEMPORAMAN_MOBILE_RUNTIME");
    char directory[108];
    if (!runtime) {
        const char *base = getenv("XDG_RUNTIME_DIR");
        if (!base)
            return false;
        int size = snprintf(directory, sizeof directory, "%s/temporaman-mobile", base);
        if (size < 0 || (size_t)size >= sizeof directory)
            return false;
        runtime = directory;
    }
    if (mkdir(runtime, 0700) && errno != EEXIST)
        return false;
    int size = snprintf(server->path, sizeof server->path, "%s/%s.sock", runtime, name);
    if (size < 0 || (size_t)size >= sizeof server->path)
        return false;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return false;
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    strcpy(address.sun_path, server->path);
    unlink(server->path);
    if (bind(fd, (struct sockaddr *)&address, sizeof address) || chmod(server->path, 0600) || listen(fd, 16)) {
        close(fd);
        return false;
    }
    server->server = fd;
    return true;
}

static void finish_response(MobileServer *server)
{
    ssize_t written = send(server->client, server->response + server->response_sent,
                           server->response_size - server->response_sent,
                           MSG_NOSIGNAL | MSG_DONTWAIT);
    if (written > 0)
        server->response_sent += (size_t)written;
    if (server->response_sent < server->response_size && SDL_GetTicks64() < server->deadline &&
            (written > 0 || errno == EAGAIN || errno == EWOULDBLOCK))
        return;
    free(server->response);
    server->response = NULL;
    close(server->client);
    server->client = -1;
}

bool mobile_poll(MobileServer *server, const char *name, void *context, MobileHandler handler)
{
    if (!server->initialized)
        initialize(server, name);
    if (server->server < 0)
        return false;
    if (server->response) {
        finish_response(server);
        return false;
    }
    if (server->client < 0) {
        server->client = accept4(server->server, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
        server->used = 0;
        server->deadline = SDL_GetTicks64() + 1000;
    }
    if (server->client < 0)
        return false;
    ssize_t length = recv(server->client, server->buffer + server->used,
                          sizeof server->buffer - server->used - 1, 0);
    if (length > 0)
        server->used += (size_t)length;
    server->buffer[server->used] = '\0';
    char *newline = strchr(server->buffer, '\n');
    bool changed = false;
    if (newline) {
        *newline = '\0';
        char *payload = NULL;
        size_t bytes = 0;
        FILE *out = open_memstream(&payload, &bytes);
        if (out) {
            handler(context, server->buffer, out);
            fputc('\n', out);
            fclose(out);
            server->response = payload;
            server->response_size = bytes;
            server->response_sent = 0;
            changed = strcmp(server->buffer, "state") != 0 && strcmp(server->buffer, "layout") != 0;
            finish_response(server);
            return changed;
        }
    } else if (length != 0 && server->used < sizeof server->buffer - 1 &&
               SDL_GetTicks64() < server->deadline) {
        return false;
    }
    close(server->client);
    server->client = -1;
    return changed;
}

void mobile_close(MobileServer *server)
{
    if (!server->initialized)
        return;
    free(server->response);
    server->response = NULL;
    if (server->client >= 0)
        close(server->client);
    if (server->server >= 0) {
        close(server->server);
        unlink(server->path);
    }
}

void mobile_string(FILE *out, const char *value)
{
    fputc('"', out);
    for (const unsigned char *c = (const unsigned char *)value; *c; c++) {
        if (*c == '"' || *c == '\\')
            fprintf(out, "\\%c", *c);
        else if (*c < 32)
            fprintf(out, "\\u%04x", *c);
        else
            fputc(*c, out);
    }
    fputc('"', out);
}

int mobile_integer(const char *value)
{
    char *end;
    errno = 0;
    long number = strtol(value, &end, 10);
    if (errno || end == value || *end || number < INT_MIN + 1L || number > INT_MAX)
        return INT_MIN;
    return (int)number;
}

double mobile_number(const char *value)
{
    char *end;
    errno = 0;
    double number = strtod(value, &end);
    return errno || end == value || *end || !isfinite(number) ? NAN : number;
}
