#ifndef JOJOBEANS_FACE_H
#define JOJOBEANS_FACE_H

#include "ui.h"

typedef enum {
    FX_PITCH, FX_TIME, FX_DELAY, FX_LOW, FX_HIGH, FX_RING, FX_CRUSH
} FaceEffect;

void face_color(App *app, int rgb);
void face_rect(App *app, int x, int y, int w, int h, int rgb);
void face_line(App *app, int x, int y, int x2, int y2, int rgb);
void face_label(App *app, int x, int y, const char *str, int size, int rgb);
void face_gradient(App *app, int x, int y, int w, int h, int from, int to);
bool face_hit(int x, int y, int left, int top, int w, int h);
void face_keycap(App *app, int x, int y, int w, int h, const char *name, bool pale, bool on);
void face_knob(App *app, int x, int y, float value);
void face_digits(App *app, int x, int y, int value);
float face_control_value(const App *app, FaceEffect effect);
void face_begin_dial(App *app, int y, bool volume, FaceEffect effect);
void face_show_editor(App *app, Page page);
void face_file_action(App *app, FileTask task);
void face_pad(App *app, int slot, bool trigger);
void face_toggle_hold(App *app);
void face_clear_pad(App *app);
void face_select_pattern(App *app, int pattern);
void face_change_bpm(Project *project, int change);
void face_tap(App *app);
void face_play(App *app);

void face303_draw(App *app);
void face303_down(App *app, int x, int y, Uint8 button);

#endif
