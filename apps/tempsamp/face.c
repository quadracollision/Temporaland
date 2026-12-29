#include "face.h"

#include <math.h>
#include <stdio.h>

enum {
    BODY = 0x242528, BLACK = 0x111113, EDGE = 0x101012, STEEL = 0x43454a,
    LEGEND = 0xff6854, FAINT = 0xb2b2b2, HOT = 0xff4734, LCD = 0x190e0d,
    PAD_DARK = 0x232729
};

static const char *fx_labels[] = {"PITCH", "TIME", "DELAY", "FILTER 1", "FILTER 2", "RING MOD"};

void face_color(App *a, int rgb)
{
    SDL_SetRenderDrawColor(a->renderer, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 255);
}

void face_rect(App *a, int x, int y, int w, int h, int color_value)
{
    SDL_Rect r = {x, y, w, h};
    face_color(a, color_value);
    SDL_RenderFillRect(a->renderer, &r);
}

void face_line(App *a, int x, int y, int x2, int y2, int color_value)
{
    face_color(a, color_value);
    SDL_RenderDrawLine(a->renderer, x, y, x2, y2);
}

void face_label(App *a, int x, int y, const char *s, int size, int rgb)
{
    ui_draw_text(a, x, y, s, size, rgb, 128);
}

void face_gradient(App *a, int x, int y, int w, int h, int from, int to)
{
    for (int i = 0; i < h; i++) {
        int red = ((from >> 16) * (h - i) + (to >> 16) * i) / h;
        int green = (((from >> 8) & 255) * (h - i) + ((to >> 8) & 255) * i) / h;
        int blue = ((from & 255) * (h - i) + (to & 255) * i) / h;
        face_line(a, x, y + i, x + w - 1, y + i, (red << 16) | (green << 8) | blue);
    }
}

static void disc(App *a, int x, int y, int radius, int rgb)
{
    for (int i = -radius; i <= radius; i++) {
        int w = (int)sqrtf((float)(radius * radius - i * i));
        face_line(a, x - w, y + i, x + w, y + i, rgb);
    }
}

bool face_hit(int x, int y, int left, int top, int w, int h)
{
    return x >= left && x < left + w && y >= top && y < top + h;
}

void face_keycap(App *a, int x, int y, int w, int h, const char *name, bool pale, bool on)
{
    face_rect(a, x + 1, y + 2, w, h, 0x080809);
    face_rect(a, x, y, w, h, pale ? 0x868a84 : 0x101112);
    face_gradient(a, x + 2, y + 2, w - 4, h - 4,
        on ? (pale ? 0xffa58e : 0x72382d) : (pale ? 0xe0e5df : 0x414245),
        on ? (pale ? 0xe27e67 : 0x4a2220) : (pale ? 0xb9c9c8 : 0x292a2d));
    face_line(a, x + 2, y + 1, x + w - 3, y + 1, pale ? 0xe6e9e3 : 0x555659);
    int n = (int)SDL_strlen(name);
    int scale = n > 6 ? 1 : (n * 12 + 8 <= w ? 2 : 1);
    face_label(a, x + (w - n * 6 * scale) / 2, y + (h - 7 * scale) / 2,
        name, scale, pale ? PAD_DARK : LEGEND);
}

void face_knob(App *a, int x, int y, float value)
{
    const float low = 2.36f, range = 4.71f;
    for (int i = 0; i <= 20; i++) {
        float angle = low + range * i / 20;
        float dx = cosf(angle), dy = sinf(angle);
        int inner = i % 5 == 0 ? 34 : 36;
        face_line(a, x + (int)(dx * inner), y + (int)(dy * inner),
            x + (int)(dx * 38), y + (int)(dy * 38), LEGEND);
    }
    disc(a, x + 1, y + 2, 30, 0x070708);
    disc(a, x, y, 29, 0x34363a);
    disc(a, x, y - 1, 25, 0x111112);
    for (int i = 0; i < 16; i++) {
        float angle = i * 6.2831853f / 16;
        face_line(a, x + (int)(cosf(angle) * 23), y - 1 + (int)(sinf(angle) * 23),
            x + (int)(cosf(angle) * 27), y - 1 + (int)(sinf(angle) * 27), 0x28282b);
    }
    disc(a, x, y - 1, 19, 0x262629);
    disc(a, x - 1, y - 3, 16, 0x2d2c2e);
    float angle = low + range * fmaxf(0, fminf(value, 1));
    int px = x + (int)(cosf(angle) * 18);
    int py = y - 1 + (int)(sinf(angle) * 18);
    disc(a, px, py, 6, 0x692719);
    disc(a, px, py - 1, 5, 0xff865c);
}

void face_digits(App *a, int x, int y, int value)
{
    static const unsigned mask[] = {63, 6, 91, 79, 102, 109, 125, 7, 127, 111};
    static const SDL_Rect segments[] = {
        {6,1,16,4},{23,6,4,13},{23,22,4,13},{6,36,16,4},
        {1,22,4,13},{1,6,4,13},{6,18,16,4}
    };
    for (int order = 100; order; order /= 10, x += 34) {
        int num = value / order % 10;
        unsigned active = value >= order ? mask[num] : 0;
        for (int i = 0; i < 7; i++) {
            const SDL_Rect *s = &segments[i];
            bool on = active & (1U << i);
            if (on)
                face_rect(a, x + s->x - 1, y + s->y - 1, s->w + 2, s->h + 2, 0x4d1b17);
            face_rect(a, x + s->x, y + s->y, s->w, s->h, on ? HOT : 0x2b1210);
        }
    }
}

float face_control_value(const App *a, FaceEffect effect)
{
    const Project *p = &a->engine.project;
    switch (effect) {
    case FX_PITCH: return (p->pads[a->pad].tune + 24) / 48.f;
    case FX_TIME: return (p->bpm - 40) / 200.f;
    case FX_DELAY: return p->echo;
    case FX_LOW: return p->filter;
    case FX_HIGH: return p->highpass;
    case FX_RING: return p->ring;
    default: return p->crush;
    }
}

void face_begin_dial(App *a, int y, bool volume, FaceEffect effect)
{
    a->drag = volume ? FACE_VOLUME : FACE_CONTROL;
    a->dial_fx = effect;
    a->dial_y = y;
    a->dial_value = volume ? a->engine.project.master : face_control_value(a, effect);
}

void face_dial(App *a, int y)
{
    Project *project = &a->engine.project;
    float value = fmaxf(0, fminf(a->dial_value + (a->dial_y - y) / 110.f, 1));
    if (a->drag == FACE_VOLUME) {
        project->master = value;
        return;
    }
    switch (a->dial_fx) {
    case FX_PITCH: project->pads[a->pad].tune = (int)lroundf(value * 48) - 24; break;
    case FX_TIME: project->bpm = (int)lroundf(value * 200) + 40; break;
    case FX_DELAY: project->echo = value; break;
    case FX_LOW: project->filter = value; break;
    case FX_HIGH: project->highpass = value; break;
    case FX_RING: project->ring = value; break;
    case FX_CRUSH: project->crush = value; break;
    }
}

static void chassis(App *a)
{
    face_color(a, 0x111214);
    SDL_RenderClear(a->renderer);
    face_rect(a, 19, 13, 418, 646, 0x0b0b0c);
    face_rect(a, 15, 9, 418, 642, BODY);
    face_rect(a, 20, 9, 408, 2, 0x72757a);
    face_rect(a, 15, 14, 2, 632, 0x57595e);
    face_rect(a, 431, 14, 2, 632, 0x121315);
    face_gradient(a, 19, 631, 410, 23, 0x343639, 0x151516);

    unsigned noise = 0x407F3;
    face_color(a, 0x2c2d30);
    SDL_Point points[2600];
    for (int i = 0; i < 2600; i++) {
        noise = noise * 1664525 + 1013904223;
        points[i].x = 20 + (int)((noise >> 12) % 408);
        noise = noise * 1664525 + 1013904223;
        points[i].y = 15 + (int)((noise >> 12) % 614);
    }
    SDL_RenderDrawPoints(a->renderer, points, 2600);
}

static void top_panel(App *a)
{
    const Pad *p = &a->engine.project.pads[a->pad];
    face_label(a, 42, 19, "LINE IN", 1, LEGEND);
    face_label(a, 124, 19, "LINE OUT", 1, LEGEND);
    face_keycap(a, 208, 13, 84, 21, "SILVER", false, false);
    face_label(a, 311, 19, "AUDIO SETTINGS", 1, LEGEND);
    face_line(a, 42, 31, 88, 31, 0x9d4038);
    face_line(a, 124, 31, 174, 31, 0x9d4038);
    face_line(a, 311, 31, 396, 31, 0x9d4038);
    face_label(a, 36, 46, JB_APP_NAME, 3, LEGEND);
    face_label(a, 245, 51, "SAMPLE UNIT", 2, LEGEND);
    face_rect(a, 35, 72, 88, 124, BLACK);
    face_rect(a, 129, 72, 283, 124, BLACK);
    face_label(a, 42, 80, "VOLUME", 2, LEGEND);
    face_label(a, 157, 80, "EFFECTS", 2, LEGEND);
    face_label(a, 320, 80, "CONTROL", 2, LEGEND);
    face_line(a, 140, 98, 402, 98, 0x954039);
    face_knob(a, 79, 145, a->engine.project.master);
    face_knob(a, 364, 145, face_control_value(a, a->fx));
    face_label(a, 42, 183, "MIN", 1, LEGEND);
    face_label(a, 95, 183, "MAX", 1, LEGEND);
    face_label(a, 323, 183, "-", 1, LEGEND);
    face_label(a, 396, 183, "+", 1, LEGEND);
    if (a->capture)
        for (int i = 0; i < 7; i++)
            face_rect(a, 335 + 8 * i, 184, 6, 5, a->input_peak > i * 4096 ? LEGEND : LCD);
    for (int i = 0; i < 6; i++)
        face_keycap(a, 139 + i % 3 * 59, 108 + i / 3 * 42, 49, 29,
            fx_labels[i], true, a->fx == FX_PITCH + i);

    face_rect(a, 35, 204, 377, 153, 0x0a0a0b);
    face_label(a, 65, 216, "BPM", 2, LEGEND);
    face_rect(a, 52, 235, 123, 53, LCD);
    face_digits(a, 63, 241, a->engine.project.bpm);
    face_keycap(a, 192, 244, 41, 32, "-", false, false);
    face_keycap(a, 237, 244, 41, 32, "+", false, false);
    face_keycap(a, 318, 232, 72, 51, "TAP", false, false);
    face_line(a, 45, 296, 402, 296, 0x924039);
    face_rect(a, 139, 296, 51, 17, LEGEND);
    face_label(a, 145, 301, "BANK", 1, 0x0b0b0b);
    for (int i = 0; i < 4; i++) {
        char id[] = {(char)('A' + i), 0};
        bool on = a->pad / 8 == i;
        if (on)
            face_rect(a, 192 + i * 20, 297, 18, 16, 0x4d201b);
        face_label(a, 197 + i * 20, 298, id, 2, on ? LEGEND : FAINT);
    }
    face_label(a, 60, 325, "STEREO", 1, FAINT);
    face_label(a, 135, 325, p->gated ? "GATE" : "TRIGGER", 1, FAINT);
    face_label(a, 214, 325, p->loop ? "LOOP" : "ONE SHOT", 1, FAINT);
    face_label(a, 297, 325, p->reverse ? "REVERSE" : "NORMAL", 1, FAINT);
    face_label(a, 60, 342, "48 KHZ", 1, FAINT);
    face_label(a, 297, 342, "PAD", 1, LEGEND);
    char selected[8];
    snprintf(selected, sizeof selected, "%d", a->pad % 8 + 1);
    face_label(a, 323, 341, selected, 1, FAINT);
}

static void lower_panel(App *a)
{
    static const char *view_names[] = {"EDIT", "PIANO", "SONG", "MIX", "IMPORT"};
    for (int i = 0; i < 5; i++)
        face_keycap(a, 44 + i * 71, 369, 65, 23, view_names[i], false, false);

    static const char *controls[] = {"DEL", "REC", "MARK", "STOP", "PLAY", "A/B", "C/D"};
    static const char *legends[] = {"DELETE", "SAMPLING", "TRIM", "CANCEL", "PATTERN", "BANK", "BANK"};
    for (int i = 0; i < 7; i++) {
        int x = 34 + 55 * i;
        bool on = (i == 1 && (a->capture || a->resampling)) || (i == 4 && a->is_playing);
        face_label(a, x + 2, 405, legends[i], 1, LEGEND);
        face_keycap(a, x, 418, 48, 33, controls[i], i < 3, on);
    }
    for (int i = 0; i < 8; i++) {
        int x = 32 + (i % 4) * 78, y = 477 + (i / 4) * 74;
        int index = a->pad / 8 * 8 + i;
        bool on = (a->lit_pads & (UINT32_C(1) << index)) != 0;
        const Pad *p = &a->engine.project.pads[index];
        face_keycap(a, x, y, 63, 54, "", true, on);
        char number[] = {(char)('1' + i), 0};
        face_label(a, x + 23, y + 8, number, 4, PAD_DARK);
        if (p->pcm)
            ui_draw_text(a, x + 5, y + 43, p->name, 1, PAD_DARK, 8);
        if (index == a->pad)
            face_rect(a, x + 4, y + 3, 4, 4, 0xc74432);
    }
    face_keycap(a, 344, 477, 64, 54, "HOLD", false, a->hold);
    face_keycap(a, 344, 551, 64, 54, "SOURCE", false, false);
    face_label(a, 162, 618, "PROJECT STORAGE", 1, LEGEND);
    face_rect(a, 171, 634, 105, 8, 0x0a0a0c);
    face_rect(a, 177, 635, 94, 2, 0x393b3e);
    face_label(a, 373, 614, "MIC", 1, LEGEND);
    for (int i = 0; i < 5; i++) {
        face_rect(a, 359 + i * 8, 625, 5, 18, 0x100f10);
        face_rect(a, 360 + i * 8, 625, 2, 16, 0x080808);
    }
    ui_draw_text(a, 19, 666, a->status, 1, FAINT, 70);
}

void face_draw(App *a)
{
    if (a->panel_style == PANEL_303) {
        face303_draw(a);
    } else {
        chassis(a);
        top_panel(a);
        lower_panel(a);
    }
    SDL_RenderPresent(a->renderer);
}

void face_show_editor(App *a, Page page)
{
    a->page = page;
    app_show_panel(a, false);
}

void face_file_action(App *a, FileTask task)
{
    face_show_editor(a, SAMPLE);
    app_open_dialog(a, task);
}

void face_pad(App *a, int slot, bool trigger)
{
    a->pad = a->pad / 8 * 8 + slot;
    if (!trigger)
        return;
    Pad *p = &a->engine.project.pads[a->pad];
    a->held_pad = a->pad;
    a->held_note = p->root;
    app_trigger(a, a->pad, p->root);
}

void face_clear_pad(App *a)
{
    Pad *pad = &a->engine.project.pads[a->pad];
    if (pad->pcm) {
        jb_silence(&a->engine);
        jb_clear(pad);
        a->peaks_pad = -1;
        app_status(a, "PAD CLEARED");
    }
}

void face_select_pattern(App *a, int pattern)
{
    if (a->pattern != pattern) {
        if (a->pattern != pattern)
            a->roll_page = 0;
        a->pattern = pattern;
        if ((a->engine.playing && !a->engine.song_mode) || (a->step_fx.waiting && !a->step_fx.song))
            app_play(a, pattern, false);
    }
    char message[32];
    snprintf(message, sizeof message, "PATTERN %d SELECTED", pattern + 1);
    app_status(a, message);
}

void face_toggle_hold(App *a)
{
    a->hold = !a->hold;
    Pad *pad = &a->engine.project.pads[a->pad];
    if (a->hold && pad->pcm)
        jb_latch(&a->engine, a->pad, pad->root, a->velocity);
    else if (!a->hold)
        jb_unlatch(&a->engine);
    app_status(a, a->hold ? "HOLD ON. TAP A PAD TO LOOP IT" : "HELD PADS RELEASED");
}

void face_change_bpm(Project *project, int change)
{
    int bpm = project->bpm + change;
    if (bpm >= 40 && bpm <= 240)
        project->bpm = bpm;
}

void face_tap(App *a)
{
    uint64_t now = SDL_GetTicks64();
    uint64_t gap = now - a->last_tap;
    if (a->last_tap && gap >= 250 && gap <= 1500)
        a->engine.project.bpm = (int)((60000 + gap / 2) / gap);
    a->last_tap = now;
}

void face_play(App *a)
{
    if (a->engine.playing || a->step_fx.waiting)
        app_stop(a);
    else
        app_play(a, a->pattern, false);
}

static void lower_down(App *a, int x, int y, Uint8 button)
{
    if (button == SDL_BUTTON_LEFT && face_hit(x, y, 44, 369, 355, 23)) {
        int view = (x - 44) / 71;
        if (view < 4)
            face_show_editor(a, (Page)view);
        else
            face_file_action(a, IMPORT);
        return;
    }
    if (button == SDL_BUTTON_LEFT && face_hit(x, y, 34, 418, 385, 33)) {
        int action = (x - 34) / 55;
        switch (action) {
        case 0: face_clear_pad(a); break;
        case 1: app_record(a); break;
        case 2: face_show_editor(a, SAMPLE); break;
        case 3: app_stop(a); break;
        case 4: face_play(a); break;
        case 5: a->pad = (a->pad / 8 == 0 ? 8 : 0) + a->pad % 8; break;
        case 6: a->pad = (a->pad / 8 == 2 ? 24 : 16) + a->pad % 8; break;
        }
        return;
    }
    if (face_hit(x, y, 32, 477, 312, 128)) {
        int slot = (x - 32) / 78 + ((y - 477) / 74) * 4;
        if ((x - 32) % 78 < 63 && (y - 477) % 74 < 54)
            face_pad(a, slot, button == SDL_BUTTON_LEFT);
    } else if (button == SDL_BUTTON_LEFT && face_hit(x, y, 344, 477, 64, 54)) {
        face_toggle_hold(a);
    } else if (button == SDL_BUTTON_LEFT && face_hit(x, y, 344, 551, 64, 54)) {
        face_show_editor(a, SAMPLE);
        a->settings = true;
    }
}

void face_down(App *a, int x, int y, Uint8 button)
{
    if (a->panel_style == PANEL_303) {
        face303_down(a, x, y, button);
        return;
    }
    Pad *pad = &a->engine.project.pads[a->pad];
    if (y >= 366) {
        lower_down(a, x, y, button);
        return;
    }
    if (button != SDL_BUTTON_LEFT)
        return;
    if (face_hit(x, y, 208, 13, 84, 21)) {
        app_choose_panel(a, PANEL_303);
    } else if (face_hit(x, y, 310, 13, 108, 23)) {
        face_show_editor(a, SAMPLE);
        a->settings = true;
    } else if (face_hit(x, y, 40, 103, 81, 80) || face_hit(x, y, 320, 103, 89, 80)) {
        face_begin_dial(a, y, x < 125, a->fx);
    } else if (face_hit(x, y, 139, 108, 177, 72)) {
        int col = (x - 139) / 59, row = (y - 108) / 42;
        if ((x - 139) % 59 < 49 && (y - 108) % 42 < 29)
            a->fx = FX_PITCH + col + row * 3;
    } else if (hold_repeat_hit(&a->repeat, x, y, 192, 244, 43, 32) ||
        hold_repeat_hit(&a->repeat, x, y, 235, 244, 43, 32)) {
        face_change_bpm(&a->engine.project, x < 235 ? -1 : 1);
    } else if (face_hit(x, y, 318, 232, 72, 51)) {
        face_tap(a);
    } else if (face_hit(x, y, 192, 296, 80, 18)) {
        a->pad = (x - 192) / 20 * 8 + a->pad % 8;
    } else if (face_hit(x, y, 130, 322, 75, 14)) {
        pad->gated = !pad->gated;
    } else if (face_hit(x, y, 211, 322, 77, 14)) {
        pad->loop = !pad->loop;
    } else if (face_hit(x, y, 294, 322, 90, 14)) {
        pad->reverse = !pad->reverse;
    }
}

void face_key(App *a, const SDL_KeyboardEvent *key)
{
    SDL_Keycode symbol = key->keysym.sym;
    if (key->keysym.mod & KMOD_CTRL) {
        if (symbol == SDLK_t)
            app_send_to_tape(a, false, a->pad);
        else if (symbol == SDLK_n)
            app_new_project(a);
        else if (symbol == SDLK_i)
            face_file_action(a, IMPORT);
        else if (symbol == SDLK_o)
            face_file_action(a, OPEN_PROJECT);
        else if (symbol == SDLK_s)
            face_file_action(a, SAVE_PROJECT);
        else if (symbol == SDLK_e)
            face_file_action(a, EXPORT_PAD);
        return;
    }
    if (symbol >= SDLK_1 && symbol <= SDLK_8) {
        if (a->panel_style == PANEL_303 && a->face_patterns) {
            face_select_pattern(a, symbol - SDLK_1);
            return;
        }
        int pad = a->pad = a->pad / 8 * 8 + (symbol - SDLK_1);
        int note = a->engine.project.pads[pad].root;
        int sc = key->keysym.scancode;
        a->key_pad[sc] = pad;
        a->key_note[sc] = note;
        app_trigger(a, pad, note);
    } else if (symbol == SDLK_ESCAPE) {
        app_stop(a);
    } else if (symbol == SDLK_SPACE) {
        face_play(a);
    } else if (symbol == SDLK_TAB) {
        face_show_editor(a, SAMPLE);
    } else if (symbol == SDLK_r) {
        app_record(a);
    }
}
