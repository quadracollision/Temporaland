#ifndef TEMPORATAPE_SEND_H
#define TEMPORATAPE_SEND_H
#include <stdbool.h>
#include <stdint.h>

#define TAPE_TEMP_PATH "/tmp/temporatape-send-XXXXXX"

typedef struct {
    uint64_t next_check;
    bool open;
} TapePresence;

bool tape_is_open(void);
bool tape_poll_open(TapePresence *presence, uint64_t now);
bool tape_temp(char path[sizeof TAPE_TEMP_PATH]);
bool tape_send(const char *path, const char *name, int bpm, int sixteenths);
bool tape_send_to(const char *path, const char *name, int bpm, int sixteenths, int track);
bool tape_send_pages(const char *const paths[], const int steps[], int count, int bpm);
bool tape_send_pages_to(const char *const paths[], const int steps[], int count, int bpm, int track);

#endif
