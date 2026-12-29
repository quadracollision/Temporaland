#ifndef TEMPORAMAN_MOBILE_H
#define TEMPORAMAN_MOBILE_H
#include <stdbool.h>
#include <stdio.h>

typedef struct {
    int server, client;
    bool initialized;
    unsigned long long deadline;
    size_t used;
    char *response;
    size_t response_size, response_sent;
    char buffer[8192], path[108];
} MobileServer;

typedef void (*MobileHandler)(void *context, char *command, FILE *reply);
bool mobile_poll(MobileServer *server, const char *name, void *context, MobileHandler handler);
void mobile_close(MobileServer *server);
void mobile_string(FILE *out, const char *value);
int mobile_integer(const char *value);
double mobile_number(const char *value);
#endif
