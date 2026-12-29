#include "ui.h"
#include "bitmap.h"
#include "sample_share.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum Palette {
    INK = 0x171719, GRAY = 0xb5b7b7, PAPER = 0x2a2b2f, WHITE = 0xd9e2dd,
    PEACH = 0xff806a, LILAC = 0xb4bec9, PLUM = 0x6f3630, LINE = 0x73757a,
    DARK = 0x151518, GRID = 0x48494e, MINT = 0xc9dcbf, RED = 0xff6e58
};

static void color(App *a, int rgb)
{
    SDL_SetRenderDrawColor(a->renderer, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 255);
}

static void fill(App *a, int x, int y, int w, int h, int rgb)
{
    SDL_Rect box = {x, y, w, h};
    color(a, rgb);
    SDL_RenderFillRect(a->renderer, &box);
}

static void stroke(App *a, int x, int y, int w, int h, int rgb)
{
    SDL_Rect box = {x, y, w, h};
    color(a, rgb);
    SDL_RenderDrawRect(a->renderer, &box);
}

static bool hit(int x, int y, int left, int top, int width, int height)
{
    return x >= left && x < left + width && y >= top && y < top + height;
}

void ui_draw_text(App *a, int x, int y, const char *str, int scale, int rgb, int limit)
{
    jb_text(a->renderer, x, y, str, scale, rgb, limit);
}

#define textn ui_draw_text

static void text(App *a, int x, int y, const char *str, int scale, int rgb)
{
    textn(a, x, y, str, scale, rgb, 128);
}

static void button(App *a, int x, int y, int w, int h, const char *label, int tint)
{
    fill(a, x, y, w, h, tint);
    stroke(a, x, y, w, h, INK);
    int n = (int)strlen(label);
    int scale = n * 12 + 12 <= w ? 2 : 1;
    textn(a, x + (w - n * 6 * scale) / 2, y + (h - 7 * scale) / 2,
        label, scale, INK, w / (6 * scale));
}

static void label_int(App *a, int x, int y, const char *label, int value)
{
    char str[32];
    snprintf(str, sizeof str, "%s%d", label, value);
    text(a, x, y, str, 2, RED);
}

static const char *pages[] = {"SAMPLE", "PIANO ROLL", "ARRANGE", "PERFORM"};
static const char *pad_keys = "1234QWERASDFZXCV";
static const SDL_Scancode chromatic_keys[] = {
    SDL_SCANCODE_Z, SDL_SCANCODE_S, SDL_SCANCODE_X, SDL_SCANCODE_D,
    SDL_SCANCODE_C, SDL_SCANCODE_V, SDL_SCANCODE_G, SDL_SCANCODE_B,
    SDL_SCANCODE_H, SDL_SCANCODE_N, SDL_SCANCODE_J, SDL_SCANCODE_M, SDL_SCANCODE_COMMA
};
static const char *notes[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

static void note_label(int midi, char *str, size_t size)
{
    snprintf(str, size, "%s%d", notes[midi % 12], midi / 12 - 1);
}

static int octave_root(const App *a)
{
    return (a->octave + 1) * 12;
}

enum { NEW_X = 205, NEW_W = 29, DARK_PANEL_X = 237, DARK_PANEL_W = 33, SILVER_PANEL_X = 273, SILVER_PANEL_W = 45 };

static void header(App *a)
{
    fill(a, 0, 0, UI_WIDTH, 114, PAPER);
    text(a, 24, 23, JB_APP_NAME, 3, RED);
    button(a, NEW_X, 18, NEW_W, 34, "NEW", WHITE);
    button(a, DARK_PANEL_X, 18, DARK_PANEL_W, 34, "DARK", a->panel_style == PANEL_202 ? LILAC : WHITE);
    button(a, SILVER_PANEL_X, 18, SILVER_PANEL_W, 34, "SILVER", a->panel_style == PANEL_303 ? LILAC : WHITE);
    button(a, 322, 18, 78, 34, "OPEN", WHITE);
    button(a, 408, 18, 78, 34, "SAVE", WHITE);
    button(a, 494, 18, 78, 34, "WAV", LILAC);
    button(a, 580, 18, 106, 34, "SETTINGS", WHITE);
    button(a, 716, 18, 102, 34, a->step_fx.waiting ? "CANCEL" : a->is_playing ? "STOP" : "PLAY", MINT);
    button(a, 826, 18, 150, 34, "LIVE NOTES", a->sequence_record ? PEACH : WHITE);
    for (int i = 0; i < 4; i++)
        button(a, 24 + 160 * i, 68, 150, 34, pages[i], (int)a->page == i ? PEACH : WHITE);
    if (a->tape.open)
        button(a, 668, 68, 45, 34, "TAPE", MINT);
    button(a, 720, 68, 30, 34, "-", WHITE);
    button(a, 848, 68, 30, 34, "+", WHITE);
    label_int(a, 757, 78, "BPM ", a->engine.project.bpm);
    button(a, 890, 68, 86, 34, a->chromatic ? "KEYS" : "PADS", a->chromatic ? LILAC : WHITE);
    fill(a, 0, 112, UI_WIDTH, 2, INK);
}

static void slider(App *a, int x, int y, int w, const char *label, float value, const char *val)
{
    text(a, x, y, label, 2, WHITE);
    text(a, x + w - (int)strlen(val) * 6, y + 4, val, 1, GRAY);
    fill(a, x, y + 25, w, 9, LINE);
    fill(a, x, y + 25, (int)(w * value), 9, PLUM);
    int marker = (int)((w - 8) * value);
    fill(a, x + marker, y + 20, 8, 19, RED);
}

static void pads(App *a, int left, int top, int width, int height)
{
    int w = width / 4, h = height / 4;
    for (int i = 0; i < JB_PADS; i++) {
        int index = a->pad / 16 * 16 + i;
        const Pad *p = &a->engine.project.pads[index];
        int x = left + (i % 4) * w, y = top + (i / 4) * h;
        int shade = a->pad == index ? PEACH : (p->pcm ? LILAC : WHITE);
        fill(a, x, y, w - 6, h - 6, shade);
        stroke(a, x, y, w - 6, h - 6, INK);
        char number[20];
        snprintf(number, sizeof number, "%02d  %c", index + 1, pad_keys[i]);
        text(a, x + 8, y + 8, number, 1, INK);
        textn(a, x + 8, y + h / 2, p->pcm ? p->name : "EMPTY", 1, INK, (w - 22) / 6);
        if (a->lit_pads & (UINT32_C(1) << index))
            fill(a, x + 1, y + h - 11, w - 8, 4, PLUM);
    }
}

static void rescan_peak(App *a, const Pad *p)
{
    if (a->peaks_pad == a->pad && a->peaks_last == p->frames)
        return;
    a->peaks_pad = a->pad;
    a->peaks_last = p->frames;
    for (int x = 0; x < 674; x++) {
        uint32_t start = (uint32_t)((uint64_t)p->frames * x / 674);
        uint32_t end = (uint32_t)((uint64_t)p->frames * (x + 1) / 674);
        if (end <= start)
            end = start + 1;
        int16_t low = 0, high = 0;
        uint32_t stride = (end - start + 511) / 512;
        for (uint32_t f = start; f < end && f < p->frames; f += stride) {
            for (int channel = 0; channel < JB_CHANNELS; channel++) {
                int16_t value = p->pcm[f * JB_CHANNELS + channel];
                if (value < low)
                    low = value;
                if (value > high)
                    high = value;
            }
        }
        a->peaks[x][0] = low;
        a->peaks[x][1] = high;
    }
}

enum {
    SAMPLE_ACTION_Y = 576, SAMPLE_ACTION_H = 39,
    BANK_X = 814, BANK_Y = 134, BANK_W = 162, BANK_H = 30,
    KIT_X = 634, KIT_Y = 530, KIT_W = 166, KIT_H = 28,
    FIG_X = 286, FIG_Y = 530, FIG_W = 166, FIG_H = 28,
    IMPORT_X = 286, IMPORT_W = 114, RECORD_X = 409, RECORD_W = 110,
    RESAMPLE_X = 528, RESAMPLE_W = 150, EXPORT_X = 687, EXPORT_W = 130,
    CLEAR_X = 826, CLEAR_W = 150
};

static void sample_page(App *a)
{
    Pad *p = &a->engine.project.pads[a->pad];
    pads(a, 24, 142, 240, 420);
    label_int(a, 286, 144, "PAD ", a->pad + 1);
    if (p->pcm)
        textn(a, 392, 144, p->name, 2, GRAY, 34);
    button(a, BANK_X, BANK_Y, BANK_W, BANK_H,
        a->pad < 16 ? "PADS 01-16" : "PADS 17-32", LILAC);
    fill(a, 286, 177, 690, 157, DARK);
    fill(a, 294, 255, 674, 1, GRID);
    if (p->pcm) {
        rescan_peak(a, p);
        int first = (int)(UINT64_C(674) * p->first / p->frames);
        int last = (int)(UINT64_C(674) * p->last / p->frames);
        bool wraps = p->first > p->last;
        for (int x = 0; x < 674; x++) {
            bool selected = wraps ? x >= first || x < last : x >= first && x < last;
            color(a, selected ? MINT : GRID);
            SDL_RenderDrawLine(a->renderer, 294 + x, 255 - a->peaks[x][1] * 69 / 32768,
                294 + x, 255 - a->peaks[x][0] * 69 / 32768);
        }
        fill(a, 293 + first, 177, 3, 157, PEACH);
        fill(a, 293 + last, 177, 3, 157, LILAC);
        if (a->preview_pad == a->pad) {
            int playhead = (int)(UINT64_C(674) * a->preview_frame / p->frames);
            fill(a, 294 + playhead, 177, 2, 157, WHITE);
        }
    } else {
        text(a, 502, 247, "NO SAMPLE ON THIS PAD", 2, GRAY);
    }
    char value[24];
    snprintf(value, sizeof value, "%.2fX", p->gain);
    slider(a, 286, 359, 207, "GAIN", p->gain / 2, value);
    snprintf(value, sizeof value, "%.2f", p->pan);
    slider(a, 526, 359, 207, "PAN", (p->pan + 1) / 2, value);
    snprintf(value, sizeof value, "%+d ST", p->tune);
    slider(a, 769, 359, 207, "TUNE", (p->tune + 24) / 48.f, value);
    snprintf(value, sizeof value, "%.2f S", p->attack);
    slider(a, 286, 421, 207, "ATTACK", p->attack, value);
    snprintf(value, sizeof value, "%.2f S", p->release);
    slider(a, 526, 421, 207, "RELEASE", p->release / 2, value);
    note_label(p->root, value, sizeof value);
    slider(a, 769, 421, 207, "ROOT", (p->root - 24) / 72.f, value);
    button(a, 286, 487, 110, 36, a->preview_pad == a->pad ? "STOP" : "AUDITION", MINT);
    button(a, 403, 487, 111, 36, "REVERSE", p->reverse ? LILAC : WHITE);
    button(a, 521, 487, 99, 36, "LOOP", p->loop ? LILAC : WHITE);
    button(a, 634, 487, 92, 36, "RESET TRIM", WHITE);
    button(a, 735, 487, 32, 36, "-", WHITE);
    button(a, 772, 487, 32, 36, "+", WHITE);
    snprintf(value, sizeof value, "CHOP %d", a->slice_count);
    button(a, 810, 487, 166, 36, value, LILAC);
    button(a, 810, 530, 166, 28, a->transient_chop ? "CUT: TRANSIENT" : "CUT: EQUAL", WHITE);
    button(a, KIT_X, KIT_Y, KIT_W, KIT_H, "IMPORT KIT", WHITE);
    button(a, FIG_X, FIG_Y, FIG_W, FIG_H, a->fig_sound.pid ? "FIGLIB BUSY" : "FIGLIB SOUNDS", LILAC);
    button(a, IMPORT_X, SAMPLE_ACTION_Y, IMPORT_W, SAMPLE_ACTION_H, "IMPORT WAV", WHITE);
    button(a, RECORD_X, SAMPLE_ACTION_Y, RECORD_W, SAMPLE_ACTION_H,
        a->capture ? "STOP REC" : "RECORD IN", a->capture ? PEACH : WHITE);
    button(a, RESAMPLE_X, SAMPLE_ACTION_Y, RESAMPLE_W, SAMPLE_ACTION_H,
        a->resampling ? "STOP RESAMPLE" : "RESAMPLE MIX", a->resampling ? PEACH : WHITE);
    button(a, EXPORT_X, SAMPLE_ACTION_Y, EXPORT_W, SAMPLE_ACTION_H, "EXPORT PAD", WHITE);
    button(a, CLEAR_X, SAMPLE_ACTION_Y, CLEAR_W, SAMPLE_ACTION_H, "CLEAR PAD", WHITE);
}

enum { ROLL_X = 89, ROLL_Y = 213, ROLL_W = 887, ROLL_H = 372, ROW = 31,
    ROLL_PAGE_STEPS = 16, ROLL_PAGE_TICKS = ROLL_PAGE_STEPS * JB_SUBSTEPS };

static int last_roll_page(const Pattern *pattern)
{
    return (pattern->steps - 1) / ROLL_PAGE_STEPS;
}

static int visible_roll_ticks(const App *a, const Pattern *pattern)
{
    return SDL_min(ROLL_PAGE_TICKS, pattern->steps * JB_SUBSTEPS - a->roll_page * ROLL_PAGE_TICKS);
}

static int note_end_step(const Project *project, const Pattern *pattern, const Note *note)
{
    if (note->length)
        return note->step + note->length;
    uint64_t ticks = jb_full_note_frames(&project->pads[note->pad], note->key) * 65536;
    uint64_t end = jb_grid_tick(project, note->step, pattern->steps) + ticks;
    int low = note->step + 1, high = pattern->steps * JB_SUBSTEPS;
    while (low < high) {
        int mid = (low + high) / 2;
        if (jb_grid_tick(project, mid, pattern->steps) < end)
            low = mid + 1;
        else
            high = mid;
    }
    return low;
}

static bool roll_note_selected(const App *a, const Note *note)
{
    if (a->roll_pattern != a->pattern || a->roll_pad != a->pad || note->pad != a->pad)
        return false;
    if (!a->roll_group)
        return note->key == a->roll_key && note->step == a->roll_step;
    return a->roll_selection[note->key][note->step / 32] & (UINT32_C(1) << (note->step % 32));
}

static void mark_roll_note(App *a, const Note *note)
{
    a->roll_selection[note->key][note->step / 32] |= UINT32_C(1) << (note->step % 32);
}

static void begin_roll_group(App *a)
{
    a->roll_pattern = a->pattern;
    a->roll_pad = a->pad;
    a->roll_group = true;
    memset(a->roll_selection, 0, sizeof a->roll_selection);
}

static int selected_roll_note(const App *a, const Pattern *p)
{
    int root = octave_root(a);
    if (a->roll_group || a->roll_pattern != a->pattern || a->roll_pad != a->pad ||
        a->roll_key < root || a->roll_key >= root + 12)
        return -1;
    return jb_find_note(p, a->roll_pad, a->roll_key, a->roll_step);
}

static void select_roll_note(App *a, const Note *note)
{
    a->roll_group = false;
    a->roll_pattern = a->pattern;
    a->roll_pad = note->pad;
    a->roll_key = note->key;
    a->roll_step = note->step;
    a->velocity = note->velocity;
}

static const struct {
    int x, width, inset;
    const char *label;
} roll_fields[] = {
    [ROLL_FIELD_LEN] = {359, 91, 27, "LEN"},
    [ROLL_FIELD_VEL] = {607, 83, 27, "VEL"},
    [ROLL_FIELD_STEPS] = {772, 109, 39, "STEPS"},
};

static int roll_field_value(const App *a, const Pattern *p, RollField field)
{
    if (field == ROLL_FIELD_LEN)
        return a->note_length;
    if (field == ROLL_FIELD_STEPS)
        return p->steps;
    int selected = selected_roll_note(a, p);
    return selected >= 0 ? p->notes[selected].velocity : a->velocity;
}

static void draw_roll_field(App *a, const Pattern *p, RollField field)
{
    int x = roll_fields[field].x, width = roll_fields[field].width;
    int value_x = x + roll_fields[field].inset;
    bool editing = a->roll_field == field;
    char value[16];
    if (editing)
        snprintf(value, sizeof value, "%s", a->roll_input);
    else
        snprintf(value, sizeof value, "%d", roll_field_value(a, p, field));
    fill(a, x, 174, width, 29, DARK);
    stroke(a, x, 174, width, 29, editing ? PEACH : LINE);
    text(a, x + 5, 185, roll_fields[field].label, 1, GRAY);
    int value_width = (int)strlen(value) * 12;
    if (editing && a->roll_replace)
        fill(a, value_x - 2, 178, value_width + 2, 21, PLUM);
    text(a, value_x, 181, value, 2, WHITE);
    if (editing && !a->roll_replace)
        fill(a, value_x + value_width, 180, 1, 17, PEACH);
}

static void pattern_row(App *a)
{
    for (int i = 0; i < JB_PATTERNS; i++) {
        char label[12];
        snprintf(label, sizeof label, "P%d", i + 1);
        button(a, 24 + i * 64, 132, 56, 34, label, i == a->pattern ? PEACH : WHITE);
    }
    button(a, 614, 132, 110, 34, "COPY NEXT", WHITE);
    button(a, 730, 132, 110, 34, "CLEAR NOTES", WHITE);
    button(a, 846, 132, 130, 34, "EXPORT LOOP", LILAC);
}

static void draw_modulation(App *a, const Pattern *pattern);
static void draw_pad_groups(App *a);

static void piano_page(App *a)
{
    pattern_row(a);
    const Pattern *p = &a->engine.project.patterns[a->pattern];
    if (a->mod_view) {
        draw_modulation(a, p);
        return;
    }
    const Pad *pad = &a->engine.project.pads[a->pad];
    char label[28];
    char pad_label[16];
    if (!pad->pcm || !pad->name[0])
        snprintf(pad_label, sizeof pad_label, "PAD %02d", a->pad + 1);
    else if (strlen(pad->name) >= sizeof pad_label)
        snprintf(pad_label, sizeof pad_label, "%.12s...", pad->name);
    else
        snprintf(pad_label, sizeof pad_label, "%s", pad->name);
    button(a, 24, 174, 103, 29, pad_label, LILAC);
    button(a, 133, 174, 28, 29, "<", WHITE);
    button(a, 167, 174, 28, 29, ">", WHITE);
    label_int(a, 221, 180, "OCT ", a->octave);
    button(a, 290, 174, 28, 29, "-", WHITE);
    button(a, 323, 174, 28, 29, "+", WHITE);
    draw_roll_field(a, p, ROLL_FIELD_LEN);
    button(a, 455, 174, 28, 29, "-", WHITE);
    button(a, 490, 174, 28, 29, "+", WHITE);
    button(a, 525, 174, 69, 29, "FULL", a->full_notes ? MINT : WHITE);
    draw_roll_field(a, p, ROLL_FIELD_VEL);
    button(a, 696, 174, 28, 29, "-", WHITE);
    button(a, 730, 174, 28, 29, "+", WHITE);
    draw_roll_field(a, p, ROLL_FIELD_STEPS);
    button(a, 887, 174, 28, 29, "-", WHITE);
    button(a, 920, 174, 28, 29, "+", WHITE);
    int first = a->roll_page * ROLL_PAGE_TICKS;
    int span = visible_roll_ticks(a, p);
    fill(a, ROLL_X, ROLL_Y, ROLL_W, ROLL_H, DARK);
    if (a->is_playing && a->playing_pattern == a->pattern &&
        a->playing_step >= first && a->playing_step < first + span) {
        int playhead = (a->playing_step - first) / a->grid * a->grid;
        int left = playhead * ROLL_W / span;
        int right = (playhead + a->grid) * ROLL_W / span;
        fill(a, ROLL_X + left, ROLL_Y, right - left, ROLL_H, PLUM);
    }
    for (int tick = 0; tick < span; tick += a->grid) {
        int left = ROLL_X + tick * ROLL_W / span;
        int shade = tick % (4 * JB_SUBSTEPS) == 0 ? WHITE : tick % JB_SUBSTEPS == 0 ? LINE : GRID;
        fill(a, left, ROLL_Y, 1, ROLL_H, shade);
    }
    for (int r = 0; r < 12; r++) {
        int key = octave_root(a) + 11 - r;
        int y = ROLL_Y + r * ROW;
        bool black = notes[key % 12][1] == '#';
        note_label(key, label, sizeof label);
        fill(a, 24, y, 65, ROW - 1, black ? GRAY : WHITE);
        text(a, 36, y + 8, label, 2, black ? WHITE : INK);
        fill(a, ROLL_X, y, ROLL_W, 1, GRID);
    }
    for (int i = 0; i < p->count; i++) {
        const Note *note = &p->notes[i];
        int row = 11 - (note->key - octave_root(a));
        if (row < 0 || row >= 12 || note->step >= first + span)
            continue;
        int last = note_end_step(&a->engine.project, p, note);
        if (last <= first)
            continue;
        bool begins_here = note->step >= first;
        int start = SDL_max(note->step - first, 0) * ROLL_W / span;
        int end = SDL_min(last - first, span) * ROLL_W / span;
        int onset = SDL_min(note->step - first + a->grid, span) * ROLL_W / span;
        int y = ROLL_Y + row * ROW;
        if (!note->length) {
            int tint = note->pad == a->pad ? MINT : GRAY;
            fill(a, ROLL_X + start + 1, y + ROW / 2 - 1, end - start - 2, 3, tint);
            if (begins_here)
                fill(a, ROLL_X + start + 1, y + 3, onset - start - 2, ROW - 6, tint);
        } else {
            fill(a, ROLL_X + start + 1, y + 3, end - start - 2,
                ROW - 6, note->pad == a->pad ? PEACH : GRID);
        }
        if (begins_here && note->pad == a->pad) {
            int width = onset - start - 2;
            fill(a, ROLL_X + start + 1, y + ROW - 8, (note->velocity * width + 126) / 127, 3, INK);
        }
        if (roll_note_selected(a, note) && (note->length || begins_here))
            stroke(a, ROLL_X + start + 1, y + 2, (note->length ? end : onset) - start - 2, ROW - 4, WHITE);
    }
    for (int i = 0; i < p->fx_count; i++) {
        const StepFx *fx = &p->effects[i];
        int left = SDL_max(fx->step, first), right = SDL_min(fx->step + fx->span, first + span);
        if (fx->pad == a->pad && right > left) {
            int x = (left - first) * ROLL_W / span, end = (right - first) * ROLL_W / span;
            fill(a, ROLL_X + x + 1, ROLL_Y + 1, end - x - 1, 4, LILAC);
        }
    }
    if (a->roll_box) {
        int left = SDL_min(a->roll_start.x, a->roll_end.x);
        int top = SDL_min(a->roll_start.y, a->roll_end.y);
        stroke(a, left, top, abs(a->roll_start.x - a->roll_end.x) + 1,
            abs(a->roll_start.y - a->roll_end.y) + 1, MINT);
    }
    text(a, 24, 605, "GRID", 2, WHITE);
    for (int i = 0; i < 4; i++) {
        snprintf(label, sizeof label, "1/%d", 16 << i);
        button(a, 85 + i * 64, 596, 58, 30, label, a->grid == (JB_SUBSTEPS >> i) ? PEACH : WHITE);
    }
    button(a, 362, 596, 114, 30, "-16 STEPS", WHITE);
    button(a, 483, 596, 114, 30, "+16 STEPS", WHITE);
    button(a, 602, 596, 105, 30, "MODULATION", p->lane_count ? MINT : LILAC);
    button(a, 714, 596, 35, 30, "<", WHITE);
    snprintf(label, sizeof label, "STEPS %d-%d", first / JB_SUBSTEPS + 1, (first + span) / JB_SUBSTEPS);
    text(a, 758, 605, label, 2, WHITE);
    button(a, 941, 596, 35, 30, ">", WHITE);
}

static void arrange_page(App *a)
{
    Project *p = &a->engine.project;
    text(a, 24, 140, "SONG ORDER", 2, RED);
    button(a, 846, 130, 130, 36, "EXPORT SONG", LILAC);
    for (int i = 0; i < p->song_length; i++) {
        char str[20];
        snprintf(str, sizeof str, "%02d   P%d", i + 1, p->song[i] + 1);
        int shade = a->scene == i ? PEACH : WHITE;
        if (a->is_playing && a->playing_scene == i)
            shade = MINT;
        button(a, 24 + i % 8 * 120, 180 + i / 8 * 67, 110, 54, str, shade);
    }
    text(a, 24, 468, "APPEND PATTERN", 2, WHITE);
    for (int i = 0; i < JB_PATTERNS; i++) {
        char str[12];
        snprintf(str, sizeof str, "P%d", i + 1);
        button(a, 24 + i * 64, 502, 56, 38, str, LILAC);
    }
    button(a, 24, 566, 170, 40, "MOVE LEFT", WHITE);
    button(a, 207, 566, 170, 40, "MOVE RIGHT", WHITE);
    button(a, 390, 566, 170, 40, "REMOVE", WHITE);
}

static void mix_page(App *a)
{
    pads(a, 24, 144, 600, 469);
    Project *p = &a->engine.project;
    char value[16];
    snprintf(value, sizeof value, "%d PCT", (int)(p->filter * 100));
    slider(a, 663, 187, 313, "LOW PASS", p->filter, value);
    snprintf(value, sizeof value, "%d PCT", (int)(p->echo * 100));
    slider(a, 663, 290, 313, "ECHO", p->echo, value);
    snprintf(value, sizeof value, "%d PCT", (int)(p->crush * 100));
    slider(a, 663, 393, 313, "CRUSH", p->crush, value);
    label_int(a, 663, 496, "SWING ", p->swing);
    button(a, 794, 486, 36, 36, "-", WHITE);
    button(a, 839, 486, 36, 36, "+", WHITE);
    button(a, 882, 486, 94, 36, "RESET FX", WHITE);
    button(a, 663, 562, 313, 46, a->resampling ? "STOP RESAMPLE" : "RESAMPLE MIX", a->resampling ? PEACH : LILAC);
}

static const char *file_caption(FileTask task)
{
    switch (task) {
    case IMPORT: return "IMPORT WAV";
    case IMPORT_KIT: return "IMPORT HYDROGEN KIT";
    case DEFAULT_IMPORT_DIR: return "DEFAULT IMPORT FOLDER";
    case DEFAULT_EXPORT_DIR: return "DEFAULT EXPORT FOLDER";
    case OPEN_PROJECT: return "OPEN PROJECT";
    case SAVE_PROJECT: return "SAVE PROJECT";
    case EXPORT_PAD: return "EXPORT PAD";
    case EXPORT_PATTERN: return "EXPORT PATTERN";
    case EXPORT_SONG: return "EXPORT SONG";
    default: return "";
    }
}

static void overlay(App *a)
{
    SDL_SetRenderDrawBlendMode(a->renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(a->renderer, 24, 17, 26, 152);
    SDL_RenderFillRect(a->renderer, NULL);
    SDL_SetRenderDrawBlendMode(a->renderer, SDL_BLENDMODE_NONE);
}

enum {
    PICKER_WIDTH = 700, PICKER_HEIGHT = 500, PICKER_TOP = 120,
    PATH_LEFT = 24, PATH_TOP = 406, PATH_WIDTH = 651, PATH_HEIGHT = 30,
    PATH_TEXT_X = 35, PATH_CHAR_WIDTH = 6, PATH_CELLS = 103,
    TAILS_LEFT = 24, TAILS_TOP = 449, TAILS_WIDTH = 190, TAILS_HEIGHT = 34
};

static int picker_left(const App *a)
{
    return a->page == SAMPLE ? 276 : (UI_WIDTH - PICKER_WIDTH) / 2;
}

static size_t path_next(const char *path, size_t position)
{
    if (path[position]) {
        do {
            position++;
        } while (((unsigned char)path[position] & 0xc0) == 0x80);
    }
    return position;
}

static size_t path_previous(const char *path, size_t position)
{
    if (position) {
        do {
            position--;
        } while (position && ((unsigned char)path[position] & 0xc0) == 0x80);
    }
    return position;
}

static size_t path_view_start(const App *a)
{
    size_t start = a->path_cursor;
    for (int i = 0; i < PATH_CELLS && start; i++)
        start = path_previous(a->path, start);
    return start;
}

static void path_selection(const App *a, size_t *first, size_t *last)
{
    bool forward = a->path_anchor <= a->path_cursor;
    *first = forward ? a->path_anchor : a->path_cursor;
    *last = forward ? a->path_cursor : a->path_anchor;
}

static void path_field(App *a, int left, int top)
{
    fill(a, left + PATH_LEFT, top + PATH_TOP, PATH_WIDTH, PATH_HEIGHT, WHITE);
    stroke(a, left + PATH_LEFT, top + PATH_TOP, PATH_WIDTH, PATH_HEIGHT, INK);
    size_t first, last;
    path_selection(a, &first, &last);
    size_t position = path_view_start(a);
    int x = left + PATH_TEXT_X, baseline = top + PATH_TOP + 11;
    int caret = x;
    char visible[PATH_CELLS + 1];
    int cells = 0;
    for (; cells < PATH_CELLS && a->path[position]; cells++) {
        if (position == a->path_cursor)
            caret = x + cells * PATH_CHAR_WIDTH;
        if (position >= first && position < last)
            fill(a, x + cells * PATH_CHAR_WIDTH, baseline - 3, PATH_CHAR_WIDTH, 13, LILAC);
        unsigned char ch = (unsigned char)a->path[position];
        visible[cells] = ch < 0x80 ? (char)ch : '?';
        position = path_next(a->path, position);
    }
    if (position == a->path_cursor)
        caret = x + cells * PATH_CHAR_WIDTH;
    visible[cells] = '\0';
    text(a, x, baseline, visible, 1, INK);
    fill(a, caret - 1, baseline - 4, 2, 15, PLUM);
}

static void file_dialog(App *a)
{
    const int left = picker_left(a), top = PICKER_TOP;
    if (a->dialog == DEFAULT_EXPORT_NAME) {
        fill(a, left + 4, top + 338, PICKER_WIDTH, 161, DARK);
        fill(a, left, top + 334, PICKER_WIDTH, 161, PAPER);
        stroke(a, left, top + 334, PICKER_WIDTH, 161, LINE);
        text(a, left + 24, top + 350, "DEFAULT EXPORT NAME", 2, RED);
        text(a, left + 24, top + 379, "ENTER A PREFIX. WAV EXPORTS ADD -001, -002, AND SO ON.", 1, WHITE);
        text(a, left + 24, top + 392, "LEAVE BLANK TO USE PAD, PATTERN, OR SONG.", 1, GRAY);
        path_field(a, left, top);
        button(a, left + 411, top + 449, 103, 34, "CANCEL", WHITE);
        button(a, left + 522, top + 449, 153, 34, "SAVE NAME", LILAC);
        return;
    }
    fill(a, left + 4, top + 4, PICKER_WIDTH, PICKER_HEIGHT, DARK);
    fill(a, left, top, PICKER_WIDTH, PICKER_HEIGHT, PAPER);
    stroke(a, left, top, PICKER_WIDTH, PICKER_HEIGHT, LINE);
    text(a, left + 24, top + 22, file_caption(a->dialog), 2, RED);
    button(a, left + 455, top + 13, 106, 33, "BROWSE", LILAC);
    button(a, left + 572, top + 13, 103, 33, "CANCEL", WHITE);
    button(a, left + 24, top + 60, 55, 28, "UP", WHITE);
    size_t len = strlen(a->directory);
    textn(a, left + 94, top + 69, a->directory + (len > 83 ? len - 83 : 0), 1, WHITE, 90);
    for (int i = 0; i < 11 && i + a->file_offset < a->file_count; i++) {
        FileEntry *entry = &a->files[i + a->file_offset];
        int y = top + 95 + i * 26;
        fill(a, left + 24, y, 651, 24, entry->selected ? PLUM : i % 2 ? GRID : DARK);
        if (entry->selected)
            stroke(a, left + 24, y, 651, 24, PEACH);
        text(a, left + 35, y + 8, entry->directory ? "DIR" : "FILE", 1, RED);
        textn(a, left + 83, y + 8, entry->name, 1, WHITE, 84);
    }
    path_field(a, left, top);
    if (a->dialog >= EXPORT_PAD)
        button(a, left + TAILS_LEFT, top + TAILS_TOP, TAILS_WIDTH, TAILS_HEIGHT,
            a->export_keep_tails ? "TAILS ON" : "TAILS OFF", a->export_keep_tails ? MINT : WHITE);
    if (a->dialog == IMPORT_KIT) {
        label_int(a, left + 24, top + 459, "PART ", a->kit_part);
        button(a, left + 162, top + 449, 29, 34, "-", WHITE);
        button(a, left + 197, top + 449, 29, 34, "+", WHITE);
        button(a, left + 249, top + 449, 110, 34, "IMPORTS", WHITE);
        button(a, left + 367, top + 449, 125, 34, "SYSTEM KITS", WHITE);
    }
    char import_action[32];
    const char *action = a->dialog >= SAVE_PROJECT ? "WRITE FILE" : "OPEN FILE";
    if (a->dialog == IMPORT) {
        text(a, left + 24, top + 455, "CTRL+CLICK TO TOGGLE   SHIFT+CLICK FOR A RANGE", 1, GRAY);
        text(a, left + 24, top + 470, "MULTIPLE SAMPLES GO TO EMPTY PADS", 1, GRAY);
        if (a->file_selected > 1) {
            snprintf(import_action, sizeof import_action, "IMPORT %d WAVS", a->file_selected);
            action = import_action;
        }
    }
    if (a->dialog == DEFAULT_IMPORT_DIR || a->dialog == DEFAULT_EXPORT_DIR)
        action = "USE FOLDER";
    else if (a->dialog == IMPORT_KIT)
        action = "LOAD KIT";
    button(a, left + 522, top + 449, 153, 34, action, LILAC);
}

static void settings_value(App *a, int x, const char *value)
{
    size_t length = strlen(value);
    textn(a, x, 472, value + (length > 24 ? length - 24 : 0), 1, GRAY, 24);
}

static void settings_panel(App *a)
{
    overlay(a);
    fill(a, 229, 230, 541, 320, PAPER);
    stroke(a, 229, 230, 541, 320, INK);
    text(a, 253, 252, "AUDIO SETTINGS", 2, RED);
    text(a, 253, 296, a->audio ? SDL_GetCurrentAudioDriver() : "OUTPUT UNAVAILABLE", 2, GRAY);
    text(a, 253, 333, "RECORD FROM", 1, GRAY);
    const char *device = a->capture_name[0] ? a->capture_name : "DEFAULT INPUT";
    button(a, 253, 350, 33, 34, "<", WHITE);
    textn(a, 302, 361, device ? device : "DEFAULT INPUT", 1, WHITE, 62);
    button(a, 712, 350, 33, 34, ">", WHITE);
    text(a, 253, 401, "FILE DEFAULTS", 2, RED);
    button(a, 253, 426, 155, 34, "IMPORT FOLDER", WHITE);
    button(a, 421, 426, 155, 34, "EXPORT FOLDER", WHITE);
    button(a, 589, 426, 155, 34, "EXPORT NAME", WHITE);
    settings_value(a, 253, a->defaults.imports[0] ? a->defaults.imports : "STUDIO DEFAULT");
    settings_value(a, 421, a->defaults.exports[0] ? a->defaults.exports : "STUDIO DEFAULT");
    settings_value(a, 589, a->defaults.export_name[0] ? a->defaults.export_name : "PAD / PATTERN / SONG");
    button(a, 631, 500, 113, 34, "DONE", LILAC);
}

enum { WAVEFORM_MENU_W = 264, WAVEFORM_MENU_H = 64,
    ROLL_MENU_W = 138, ROLL_MENU_ROW = 29, ROLL_MENU_ROWS = 4 };

static int roll_selection_count(const App *a, const Pattern *pattern)
{
    int count = 0;
    for (int i = 0; i < pattern->count; i++)
        count += roll_note_selected(a, &pattern->notes[i]);
    return count;
}

static void draw_roll_menu(App *a)
{
    const Pattern *pattern = &a->engine.project.patterns[a->pattern];
    bool selected = roll_selection_count(a, pattern) > 0;
    int x = a->roll_menu.x, y = a->roll_menu.y;
    fill(a, x + 3, y + 3, ROLL_MENU_W, ROLL_MENU_ROW * ROLL_MENU_ROWS, DARK);
    button(a, x, y, ROLL_MENU_W, ROLL_MENU_ROW, "COPY", selected ? MINT : GRAY);
    button(a, x, y + ROLL_MENU_ROW, ROLL_MENU_W, ROLL_MENU_ROW, "PASTE",
        a->roll_clip_count ? MINT : GRAY);
    button(a, x, y + 2 * ROLL_MENU_ROW, ROLL_MENU_W, ROLL_MENU_ROW, "DELETE",
        selected ? WHITE : GRAY);
    button(a, x, y + 3 * ROLL_MENU_ROW, ROLL_MENU_W, ROLL_MENU_ROW, "STEP FX", LILAC);
}

static void waveform_menu(App *a)
{
    fill(a, a->waveform_menu_x + 3, a->waveform_menu_y + 3, WAVEFORM_MENU_W, WAVEFORM_MENU_H, DARK);
    button(a, a->waveform_menu_x, a->waveform_menu_y,
        WAVEFORM_MENU_W, 32, "COPY TRIM TO NEW PAD", MINT);
    button(a, a->waveform_menu_x, a->waveform_menu_y+32,
        WAVEFORM_MENU_W, 32, "SEND SAMPLE...", LILAC);
}

static void draw_step_fx(App *a);

void ui_draw(App *a)
{
    if (a->panel) {
        face_draw(a);
        return;
    }
    color(a, PAPER);
    SDL_RenderClear(a->renderer);
    header(a);
    switch (a->page) {
    case SAMPLE: sample_page(a); break;
    case PIANO: piano_page(a); break;
    case ARRANGE: arrange_page(a); break;
    case MIX: mix_page(a); break;
    }
    fill(a, 0, 638, UI_WIDTH, 42, INK);
    textn(a, 24, 655, a->status, 1, WHITE, 125);
    if (a->capture || a->resampling)
        text(a, 855, 655, "RECORDING", 1, PEACH);
    if (a->capture) {
        fill(a, 715, 655, 112, 8, GRID);
        fill(a, 715, 655, a->input_peak * 112 / 32768, 8, MINT);
    }
    if (a->settings)
        settings_panel(a);
    if (a->dialog)
        file_dialog(a);
    if (a->waveform_menu_open)
        waveform_menu(a);
    if (a->roll_menu_open && a->page == PIANO && !a->settings && !a->dialog)
        draw_roll_menu(a);
    if (a->fx_editor.open)
        draw_step_fx(a);
    if (a->group_picker)
        draw_pad_groups(a);
    SDL_RenderPresent(a->renderer);
}

static int clamp_int(int value, int low, int high)
{
    return value < low ? low : (value > high ? high : value);
}

static void transport(App *a)
{
    if (a->engine.playing || a->step_fx.waiting)
        app_stop(a);
    else
        app_play(a, a->pattern, a->page == ARRANGE);
}

enum { FX_LEFT = 108, FX_SEARCH_Y = 161, FX_LIST_Y = 198, FX_ROW = 28, FX_ROWS = 11,
    FX_LIST_W = 235, FX_GRAPH_X = 375, FX_GRAPH_Y = 268, FX_GRAPH_W = 500, FX_GRAPH_H = 174 };

static const FxDefinition *find_fx_definition(const App *a, const char *name)
{
    const FxCatalog *catalog = a->step_fx.catalog;
    if (catalog)
        for (int i = 0; i < catalog->count; i++)
            if (!strcmp(catalog->effects[i].name, name))
                return &catalog->effects[i];
    return NULL;
}

static const FxDefinition *fx_definition(const App *a)
{
    return find_fx_definition(a, a->fx_editor.draft.effect);
}

static bool fx_label_matches(const char *label, const char *query)
{
    size_t length = strlen(query);
    if (!length)
        return true;
    for (; *label; label++)
        if (SDL_strncasecmp(label, query, length) == 0)
            return true;
    return false;
}

static const FxParameter *fx_parameter(const App *a)
{
    const FxDefinition *definition = fx_definition(a);
    if (definition)
        for (int i = 0; i < definition->count; i++)
            if (!strcmp(definition->parameters[i].name, a->fx_editor.draft.parameter))
                return &definition->parameters[i];
    return NULL;
}

static int fx_matches(const App *a, const FxDefinition **matches)
{
    if (!a->step_fx.catalog)
        return 0;
    int count = 0;
    const FxCatalog *catalog = a->step_fx.catalog;
    for (int i = 0; i < catalog->count; i++)
        if (strstr(catalog->effects[i].name, a->fx_editor.search) ||
            fx_label_matches(catalog->effects[i].label, a->fx_editor.search))
            matches[count++] = &catalog->effects[i];
    return count;
}

static int fx_duration(const App *a)
{
    return a->fx_editor.modulation
        ? a->engine.project.patterns[a->pattern].steps * JB_SUBSTEPS * JB_GROUP_RES
        : JB_FX_TIME;
}

static int marker_x(const App *a, const FxPoint *marker)
{
    int duration = fx_duration(a);
    return FX_GRAPH_X + (marker->time * FX_GRAPH_W + duration / 2) / duration;
}

static int marker_time(const App *a, int x)
{
    int time = clamp_int(x - FX_GRAPH_X, 0, FX_GRAPH_W) * fx_duration(a) / FX_GRAPH_W;
    if (a->fx_editor.modulation && (SDL_GetModState() & KMOD_SHIFT)) {
        int grid = a->grid * JB_GROUP_RES;
        return clamp_int((time + grid / 2) / grid * grid, 0, fx_duration(a));
    }
    return time;
}

static int marker_y(const FxParameter *p, const FxPoint *marker)
{
    float ratio = (marker->value - p->low) / (p->high - p->low);
    return FX_GRAPH_Y + FX_GRAPH_H - lroundf(fmaxf(0, fminf(1, ratio)) * FX_GRAPH_H);
}

static void fx_focus(App *a, int focus)
{
    a->fx_editor.focus = focus;
    if (focus == FX_FOCUS_NONE)
        SDL_StopTextInput();
    else
        SDL_StartTextInput();
}

static void fx_load_value(App *a)
{
    StepFxEditor *editor = &a->fx_editor;
    const FxPoint *p = &editor->draft.points[editor->marker];
    snprintf(editor->value, sizeof editor->value, "%.6g", p->value);
    snprintf(editor->time_value, sizeof editor->time_value, "%.6g", 1.0 + p->time / (double)(JB_SUBSTEPS * JB_GROUP_RES));
}

static bool fx_commit_value(App *a)
{
    StepFxEditor *editor = &a->fx_editor;
    if (editor->focus == FX_FOCUS_TIME) {
        StepFx *curve = &editor->draft;
        int marker = editor->marker;
        char *end;
        double step = strtod(editor->time_value, &end);
        double time = (step - 1.0) * JB_SUBSTEPS * JB_GROUP_RES;
        if (end == editor->time_value || *end || !isfinite(time) || time < 0 || time > fx_duration(a)) {
            app_status(a, "ENTER A STEP WITHIN THE PATTERN");
            return false;
        }
        int index = (int)lround(time);
        int upper = marker + 1 < curve->count ? curve->points[marker + 1].time - 1 : fx_duration(a);
        if (index <= curve->points[marker - 1].time || index > upper) {
            app_status(a, "ENTER A STEP BETWEEN THE ADJACENT MARKERS");
            return false;
        }
        curve->points[marker].time = index;
        fx_load_value(a);
        fx_focus(a, FX_FOCUS_NONE);
        return true;
    }
    if (editor->focus != FX_FOCUS_VALUE)
        return true;
    const FxParameter *parameter = fx_parameter(a);
    char *end;
    float value = strtof(editor->value, &end);
    if (!parameter || end == editor->value || *end || !isfinite(value) ||
        value < parameter->low || value > parameter->high) {
        app_status(a, "ENTER A VALUE WITHIN THE RANGE SHOWN ON THE GRAPH");
        return false;
    }
    editor->draft.points[editor->marker].value = parameter->integer ? roundf(value) : value;
    fx_load_value(a);
    fx_focus(a, FX_FOCUS_NONE);
    return true;
}

static void fx_select_parameter(App *a, const FxParameter *parameter)
{
    StepFxEditor *editor = &a->fx_editor;
    SDL_strlcpy(editor->draft.parameter, parameter ? parameter->name : "", JB_FX_NAME);
    editor->draft.count = 1;
    editor->draft.points[0] = (FxPoint){.value = parameter ? parameter->initial : 0};
    editor->marker = 0;
    fx_load_value(a);
}

static void draw_step_fx(App *a)
{
    const StepFxEditor *editor = &a->fx_editor;
    const StepFx *effect = &editor->draft;
    const FxDefinition *active = fx_definition(a);
    const FxParameter *parameter = fx_parameter(a);
    const FxDefinition *matches[FX_CATALOG_LIMIT];
    int count = fx_matches(a, matches);
    fill(a, 88, 109, 826, 476, INK);
    stroke(a, 88, 109, 826, 476, LILAC);
    char label[96];
    if (editor->modulation) {
        snprintf(label, sizeof label, "PATTERN %d MODULATION", a->pattern + 1);
        text(a, FX_LEFT, 128, label, 2, WHITE);
        button(a, 706, 120, 32, 28, "<", WHITE);
        snprintf(label, sizeof label, "GROUP %d", editor->group);
        button(a, 743, 120, 96, 28, label, MINT);
        button(a, 844, 120, 31, 28, ">", WHITE);
    } else {
        snprintf(label, sizeof label, "STEP FX  P%d / PAD %02d / STEP %d.%d",
            a->pattern + 1, effect->pad + 1, effect->step / JB_SUBSTEPS + 1, effect->step % JB_SUBSTEPS + 1);
        text(a, FX_LEFT, 128, label, 2, WHITE);
        const Pattern *pattern = &a->engine.project.patterns[a->pattern];
        int count = 0, position = 0;
        for (int i = 0; i < pattern->fx_count; i++) {
            if (jb_same_fx_cell(&pattern->effects[i], effect)) {
                count++;
                if (i == editor->slot)
                    position = count;
            }
        }
        if (count) {
            button(a, 126, 552, 30, 24, "<", position > 1 || !position ? WHITE : GRAY);
            snprintf(label, sizeof label, "%d/%d", position ? position : count + 1, count + !position);
            text(a, 169, 560, label, 1, WHITE);
            button(a, 220, 552, 30, 24, ">", position && position < count ? WHITE : GRAY);
            button(a, 268, 552, 106, 24, "ADD EFFECT", position && pattern->fx_count < JB_STEP_FX ? MINT : GRAY);
        }
    }
    fill(a, FX_LEFT, FX_SEARCH_Y, FX_LIST_W, 28, DARK);
    stroke(a, FX_LEFT, FX_SEARCH_Y, FX_LIST_W, 28, editor->focus == FX_FOCUS_SEARCH ? PEACH : LINE);
    text(a, FX_LEFT + 9, FX_SEARCH_Y + 10, editor->search[0] ? editor->search : "SEARCH FIGLIB EFFECTS", 1,
        editor->search[0] ? WHITE : GRAY);
    for (int i = 0; i < FX_ROWS && i + editor->offset < count; i++) {
        const FxDefinition *definition = matches[i + editor->offset];
        bool selected = !strcmp(definition->name, effect->effect);
        int y = FX_LIST_Y + FX_ROW * i;
        fill(a, FX_LEFT, y, FX_LIST_W, FX_ROW - 2, selected ? PLUM : PAPER);
        int scale = strlen(definition->label) <= (FX_LIST_W - 18) / 12 ? 2 : 1;
        textn(a, FX_LEFT + 9, y + (scale == 2 ? 7 : 11), definition->label, scale,
            selected ? PEACH : WHITE, (FX_LIST_W - 18) / (6 * scale));
    }
    if (!count)
        text(a, FX_LEFT + 9, FX_LIST_Y + 8,
            a->step_fx.catalog_job ? "LOADING..." : a->step_fx.catalog ? "NO MATCHES" : "FIGLIB UNAVAILABLE", 1, GRAY);
    button(a, FX_LEFT, 520, 54, 28, "UP", editor->offset > 0 ? WHITE : GRAY);
    button(a, FX_LEFT + 61, 520, 54, 28, "DOWN", editor->offset + FX_ROWS < count ? WHITE : GRAY);

    textn(a, FX_GRAPH_X, 169, active ? active->label : effect->effect[0] ? effect->effect : "SELECT AN EFFECT",
        2, PEACH, FX_GRAPH_W / 12);
    if (parameter) {
        button(a, FX_GRAPH_X, 196, 30, 30, "<", WHITE);
        button(a, FX_GRAPH_X + 34, 196, 228, 30, parameter->label, MINT);
        button(a, FX_GRAPH_X + 266, 196, 30, 30, ">", WHITE);
        button(a, FX_GRAPH_X + 310, 196, 93, 30, "SMOOTH", effect->smooth ? PEACH : WHITE);
        button(a, FX_GRAPH_X + 407, 196, 93, 30, "INSTANT", effect->smooth ? WHITE : PEACH);

        fill(a, FX_GRAPH_X, FX_GRAPH_Y, FX_GRAPH_W + 1, FX_GRAPH_H + 1, DARK);
        int steps = editor->modulation ? a->engine.project.patterns[a->pattern].steps : 4;
        for (int i = 0; i <= steps; i++) {
            if (steps > 16 && i % 4)
                continue;
            fill(a, FX_GRAPH_X + FX_GRAPH_W * i / steps, FX_GRAPH_Y, 1, FX_GRAPH_H + 1, GRID);
        }
        if (editor->modulation && a->playing_pattern == a->pattern && a->playing_step >= 0) {
            int playhead = a->playing_step * FX_GRAPH_W / (steps * JB_SUBSTEPS);
            fill(a, FX_GRAPH_X + playhead, FX_GRAPH_Y, 1, FX_GRAPH_H, PEACH);
        }
        stroke(a, FX_GRAPH_X, FX_GRAPH_Y, FX_GRAPH_W + 1, FX_GRAPH_H + 1, LINE);
        snprintf(label, sizeof label, "%.6g", parameter->high);
        text(a, FX_GRAPH_X, FX_GRAPH_Y - 17, label, 1, WHITE);
        snprintf(label, sizeof label, "%.6g", parameter->low);
        text(a, FX_GRAPH_X, FX_GRAPH_Y + FX_GRAPH_H + 7, label, 1, WHITE);

        color(a, MINT);
        for (int i = 1; i < effect->count; i++) {
            int x = marker_x(a, &effect->points[i - 1]), y = marker_y(parameter, &effect->points[i - 1]);
            int next_x = marker_x(a, &effect->points[i]), next_y = marker_y(parameter, &effect->points[i]);
            if (effect->smooth) {
                SDL_RenderDrawLine(a->renderer, x, y, next_x, next_y);
            } else {
                SDL_RenderDrawLine(a->renderer, x, y, next_x, y);
                SDL_RenderDrawLine(a->renderer, next_x, y, next_x, next_y);
            }
        }
        const FxPoint *last = &effect->points[effect->count - 1];
        SDL_RenderDrawLine(a->renderer, marker_x(a, last), marker_y(parameter, last),
            FX_GRAPH_X + FX_GRAPH_W, marker_y(parameter, last));
        for (int i = 0; i < effect->count; i++)
            fill(a, marker_x(a, &effect->points[i]) - 4, marker_y(parameter, &effect->points[i]) - 4,
                9, 9, i == editor->marker ? PEACH : MINT);
        text(a, FX_GRAPH_X, 470, "CLICK OR DRAG MARKERS / RIGHT CLICK TO REMOVE", 1, LILAC);
        const FxPoint *selected = &effect->points[editor->marker];
        if (editor->modulation) {
            text(a, FX_GRAPH_X, 488, "SHIFT SNAPS TO GRID", 1, LILAC);
            text(a, 643, 491, "STEP", 1, WHITE);
            fill(a, 677, 481, 72, 26, DARK);
            stroke(a, 677, 481, 72, 26, editor->focus == FX_FOCUS_TIME ? PEACH : LINE);
            textn(a, 684, 491, editor->time_value, 1, editor->marker ? WHITE : GRAY, 10);
            text(a, 753, 491, "VALUE", 1, WHITE);
        } else {
            snprintf(label, sizeof label, "MARKER %d / %.2f%%", editor->marker + 1, selected->time / 100.0);
            text(a, 681, 491, label, 1, WHITE);
        }
        fill(a, 789, 481, 86, 26, DARK);
        stroke(a, 789, 481, 86, 26, editor->focus == FX_FOCUS_VALUE ? PEACH : LINE);
        textn(a, 795, 491, editor->value, 1, WHITE, 12);
    } else if (effect->effect[0]) {
        text(a, FX_GRAPH_X, 215, a->step_fx.catalog_job ? "LOADING EFFECT CONTROLS" :
            "PLAYS WITH THE EFFECT'S DEFAULT SETTINGS", 1, WHITE);
    }

    button(a, 540, 532, 108, 32, "REMOVE", editor->slot >= 0 ? WHITE : GRAY);
    button(a, 655, 532, 104, 32, "CANCEL", WHITE);
    button(a, 766, 532, 109, 32, "APPLY", effect->effect[0] ? MINT : GRAY);
}

static void edit_step_effect(App *a, const Pattern *pattern, StepFx cell, int slot)
{
    a->fx_editor = (StepFxEditor){.open = true, .slot = slot,
        .draft = slot >= 0 ? pattern->effects[slot] : (StepFx){
            .step = cell.step, .pad = cell.pad, .span = cell.span, .count = 1, .smooth = true}};
    if (slot >= 0)
        fx_load_value(a);
    fx_focus(a, slot >= 0 ? FX_FOCUS_NONE : FX_FOCUS_SEARCH);
}

static void fx_scroll(App *a, int delta)
{
    const FxDefinition *matches[FX_CATALOG_LIMIT];
    int max = SDL_max(0, fx_matches(a, matches) - FX_ROWS);
    a->fx_editor.offset = clamp_int(a->fx_editor.offset + delta, 0, max);
}

static void fx_move_marker(App *a, int x, int y)
{
    StepFxEditor *editor = &a->fx_editor;
    StepFx *effect = &editor->draft;
    const FxParameter *parameter = fx_parameter(a);
    if (!parameter)
        return;
    int index = editor->marker;
    FxPoint *point = &effect->points[index];
    int time = marker_time(a, x);
    if (index > 0) {
        int minimum = effect->points[index - 1].time + 1;
        int maximum = index + 1 < effect->count ? effect->points[index + 1].time - 1 : fx_duration(a);
        point->time = clamp_int(time, minimum, maximum);
    }
    float ratio = clamp_int(FX_GRAPH_Y + FX_GRAPH_H - y, 0, FX_GRAPH_H) / (float)FX_GRAPH_H;
    float value = parameter->low + ratio * (parameter->high - parameter->low);
    point->value = parameter->integer ? roundf(value) : value;
    fx_load_value(a);
    a->dirty = true;
}

static void fx_graph_down(App *a, int x, int y, Uint8 kind, const FxParameter *p)
{
    StepFxEditor *editor = &a->fx_editor;
    StepFx *effect = &editor->draft;
    int marker = -1, distance = 110;
    for (int i = 0; i < effect->count; i++) {
        int dx = marker_x(a, &effect->points[i]) - x, dy = marker_y(p, &effect->points[i]) - y;
        int squared = dx * dx + dy * dy;
        if (squared < distance) {
            distance = squared;
            marker = i;
        }
    }
    if (kind == SDL_BUTTON_RIGHT) {
        if (marker <= 0)
            return;
        effect->count--;
        memmove(effect->points + marker, effect->points + marker + 1,
            (effect->count - marker) * sizeof(FxPoint));
        editor->marker = marker - 1;
    } else if (kind == SDL_BUTTON_LEFT) {
        if (marker < 0) {
            int time = marker_time(a, x);
            marker = 0;
            while (marker < effect->count && effect->points[marker].time < time)
                marker++;
            if (marker == effect->count || effect->points[marker].time != time) {
                if (effect->count == JB_FX_POINTS) {
                    app_status(a, "THIS STEP ALREADY HAS 16 MARKERS");
                    return;
                }
                memmove(effect->points + marker + 1, effect->points + marker,
                    (effect->count - marker) * sizeof(FxPoint));
                effect->count++;
                effect->points[marker].time = time;
            }
            editor->marker = marker;
            fx_move_marker(a, x, y);
        } else {
            editor->marker = marker;
        }
        editor->dragging = true;
    }
    fx_load_value(a);
}

static void step_fx_down(App *a, int x, int y, Uint8 kind)
{
    StepFxEditor *editor = &a->fx_editor;
    const FxDefinition *definition = fx_definition(a);
    const FxParameter *parameter = fx_parameter(a);
    Pattern *pattern = &a->engine.project.patterns[a->pattern];
    if (kind == SDL_BUTTON_LEFT && hit(x, y, 655, 532, 104, 32)) {
        editor->open = false;
        fx_focus(a, FX_FOCUS_NONE);
        return;
    }
    if (!fx_commit_value(a))
        return;
    if (!editor->modulation && kind == SDL_BUTTON_LEFT && hit(x, y, 268, 552, 106, 24)) {
        if (editor->slot >= 0 && pattern->fx_count < JB_STEP_FX)
            edit_step_effect(a, pattern, editor->draft, -1);
    } else if (!editor->modulation && kind == SDL_BUTTON_LEFT &&
               (hit(x, y, 126, 552, 30, 24) || hit(x, y, 220, 552, 30, 24))) {
        int direction = x < 220 ? -1 : 1;
        int slot = editor->slot >= 0 ? editor->slot : pattern->fx_count;
        for (int i = slot + direction; i >= 0 && i < pattern->fx_count; i += direction) {
            if (jb_same_fx_cell(&pattern->effects[i], &editor->draft)) {
                edit_step_effect(a, pattern, editor->draft, i);
                break;
            }
        }
    } else if (editor->modulation && kind == SDL_BUTTON_LEFT && hit(x, y, 706, 120, 169, 28)) {
        editor->group = 1 + (editor->group - 1 + (x < 743 ? JB_GROUPS - 1 : 1)) % JB_GROUPS;
    } else if (kind == SDL_BUTTON_LEFT && hit(x, y, FX_LEFT, FX_SEARCH_Y, FX_LIST_W, 28)) {
        fx_focus(a, FX_FOCUS_SEARCH);
    } else if (kind == SDL_BUTTON_LEFT && hit(x, y, FX_LEFT, FX_LIST_Y, FX_LIST_W, FX_ROWS * FX_ROW)) {
        const FxDefinition *matches[FX_CATALOG_LIMIT];
        int count = fx_matches(a, matches);
        int selected = editor->offset + (y - FX_LIST_Y) / FX_ROW;
        if (selected < count && matches[selected] != definition) {
            definition = matches[selected];
            SDL_strlcpy(editor->draft.effect, definition->name, JB_FX_NAME);
            fx_select_parameter(a, definition->count ? &definition->parameters[0] : NULL);
            fx_focus(a, FX_FOCUS_NONE);
        }
    } else if (kind == SDL_BUTTON_LEFT && hit(x, y, FX_LEFT, 520, 115, 28)) {
        fx_scroll(a, x < FX_LEFT + 55 ? -FX_ROWS : FX_ROWS);
    } else if (kind == SDL_BUTTON_LEFT && parameter &&
               hit(x, y, FX_GRAPH_X, 196, 296, 30)) {
        int index = (int)(parameter - definition->parameters);
        int direction = x < FX_GRAPH_X + 30 ? -1 : 1;
        index = (index + direction + definition->count) % definition->count;
        fx_select_parameter(a, &definition->parameters[index]);
        fx_focus(a, FX_FOCUS_NONE);
    } else if (kind == SDL_BUTTON_LEFT && parameter && hit(x, y, FX_GRAPH_X + 310, 196, 190, 30)) {
        editor->draft.smooth = x < FX_GRAPH_X + 405;
        fx_focus(a, FX_FOCUS_NONE);
    } else if (parameter && hit(x, y, FX_GRAPH_X - 7, FX_GRAPH_Y - 7, FX_GRAPH_W + 15, FX_GRAPH_H + 15)) {
        fx_focus(a, FX_FOCUS_NONE);
        fx_graph_down(a, x, y, kind, parameter);
    } else if (kind == SDL_BUTTON_LEFT && parameter && editor->modulation &&
               editor->marker && hit(x, y, 677, 481, 72, 26)) {
        editor->replace_value = true;
        fx_focus(a, FX_FOCUS_TIME);
    } else if (kind == SDL_BUTTON_LEFT && parameter && hit(x, y, 789, 481, 86, 26)) {
        editor->replace_value = true;
        fx_focus(a, FX_FOCUS_VALUE);
    } else if (kind == SDL_BUTTON_LEFT && hit(x, y, 766, 532, 109, 32) && editor->draft.effect[0]) {
        ModLane lane = {.group = editor->group, .curve = editor->draft};
        bool applied = editor->modulation ? jb_set_mod_lane(pattern, editor->slot, &lane)
                                         : jb_set_step_fx(pattern, editor->slot, &editor->draft);
        if (applied) {
            editor->open = false;
            fx_focus(a, FX_FOCUS_NONE);
            app_status(a, editor->modulation ? "MODULATION LANE APPLIED" : "STEP FX APPLIED");
        } else {
            app_status(a, editor->modulation ? "COULD NOT ADD MODULATION LANE" :
                "STEP FX OVERLAPS AN EXISTING CELL OR THE PATTERN IS FULL");
        }
    } else if (kind == SDL_BUTTON_LEFT && editor->slot >= 0 && hit(x, y, 540, 532, 108, 32)) {
        if (editor->modulation)
            jb_remove_mod_lane(pattern, editor->slot);
        else
            jb_remove_step_fx(pattern, editor->slot);
        editor->open = false;
        fx_focus(a, FX_FOCUS_NONE);
        app_status(a, editor->modulation ? "MODULATION LANE REMOVED" : "STEP FX REMOVED");
    }
}

static void step_fx_key(App *a, SDL_Keycode sym, bool ctrl)
{
    StepFxEditor *editor = &a->fx_editor;
    if (sym == SDLK_ESCAPE) {
        if (editor->focus == FX_FOCUS_VALUE || editor->focus == FX_FOCUS_TIME)
            fx_load_value(a);
        else
            editor->open = false;
        fx_focus(a, FX_FOCUS_NONE);
    } else if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) {
        if (editor->focus == FX_FOCUS_SEARCH)
            fx_focus(a, FX_FOCUS_NONE);
        else
            fx_commit_value(a);
    } else if (editor->focus != FX_FOCUS_NONE && ((ctrl && sym == SDLK_a) ||
               sym == SDLK_BACKSPACE || sym == SDLK_DELETE)) {
        char *target = editor->focus == FX_FOCUS_SEARCH ? editor->search :
            editor->focus == FX_FOCUS_TIME ? editor->time_value : editor->value;
        size_t length = strlen(target);
        if (ctrl || sym == SDLK_DELETE || (editor->focus != FX_FOCUS_SEARCH && editor->replace_value))
            target[0] = 0;
        else if (length)
            target[length - 1] = 0;
        editor->replace_value = false;
        if (editor->focus == FX_FOCUS_SEARCH)
            editor->offset = 0;
    } else if (editor->focus == FX_FOCUS_NONE && sym == SDLK_SPACE) {
        transport(a);
    }
}

static void step_fx_text(App *a, const char *input)
{
    StepFxEditor *editor = &a->fx_editor;
    if (editor->focus == FX_FOCUS_NONE)
        return;
    bool is_search = editor->focus == FX_FOCUS_SEARCH;
    char *target = is_search ? editor->search :
        editor->focus == FX_FOCUS_TIME ? editor->time_value : editor->value;
    size_t limit = is_search ? sizeof editor->search : sizeof editor->value;
    size_t length = !is_search && editor->replace_value ? 0 : strlen(target);
    for (const unsigned char *c = (const unsigned char *)input; *c && length + 1 < limit; c++)
        if (is_search ? (isalnum(*c) || strchr(" _-/.&", *c)) : (isdigit(*c) || strchr(".-+eE", *c)))
            target[length++] = (char)tolower(*c);
    target[length] = '\0';
    editor->replace_value = false;
    if (is_search)
        editor->offset = 0;
    a->dirty = true;
}

enum { MOD_Y = 245, MOD_H = 34, MOD_ROWS = 10, MOD_X = 260, MOD_W = 605 };

static int group_color(int group)
{
    const int colors[] = {GRAY, PEACH, MINT, LILAC, 0xf1bc78, 0x83d3d8,
        0xdba4dc, 0xa9c78c, 0xc4b2f0};
    return colors[group];
}

static void draw_pad_groups(App *a)
{
    const Project *project = &a->engine.project;
    fill(a, 83, 130, 834, 416, INK);
    stroke(a, 83, 130, 834, 416, LILAC);
    text(a, 108, 152, "PAD GROUPS", 2, WHITE);
    text(a, 108, 179, "CHOOSE A GROUP, THEN CLICK PADS TO ASSIGN THEM. RIGHT CLICK TO CLEAR A PAD.", 1, LILAC);
    for (int group = 0; group <= JB_GROUPS; group++) {
        char label[16];
        if (group)
            snprintf(label, sizeof label, "GROUP %d", group);
        else
            snprintf(label, sizeof label, "NONE");
        int x = 107 + group * 87;
        button(a, x, 204, 83, 31, label, group_color(group));
        if (group == a->group_pick)
            stroke(a, x - 1, 203, 85, 33, WHITE);
    }
    for (int pad = 0; pad < JB_PADS; pad++) {
        int x = 107 + (pad % 8) * 99, y = 256 + (pad / 8) * 53;
        int group = project->pad_group[pad];
        const Pad *sample = &project->pads[pad];
        fill(a, x, y, 94, 48, group ? group_color(group) : GRID);
        char label[16];
        snprintf(label, sizeof label, "PAD %02d", pad + 1);
        text(a, x + 8, y + 9, label, 1, group ? INK : WHITE);
        if (group) {
            snprintf(label, sizeof label, "G%d", group);
            text(a, x + 73, y + 9, label, 1, INK);
        }
        if (sample->name[0])
            textn(a, x + 8, y + 27, sample->name, 1, group ? INK : WHITE, 13);
        if (pad == a->pad)
            stroke(a, x, y, 94, 48, WHITE);
    }
    button(a, 773, 489, 118, 35, "DONE", MINT);
}

static void pad_groups_down(App *a, int x, int y, Uint8 kind)
{
    if (kind == SDL_BUTTON_LEFT && hit(x, y, 107, 204, 783, 31)) {
        a->group_pick = (x - 107) / 87;
    } else if (hit(x, y, 107, 256, 792, 212) &&
               (kind == SDL_BUTTON_LEFT || kind == SDL_BUTTON_RIGHT)) {
        int pad = (x - 107) / 99 + ((y - 256) / 53) * 8;
        a->engine.project.pad_group[pad] = kind == SDL_BUTTON_RIGHT ? 0 : a->group_pick;
    } else if (kind == SDL_BUTTON_LEFT && hit(x, y, 773, 489, 118, 35)) {
        a->group_picker = false;
    }
}

static void draw_lane_graph(App *a, const StepFx *curve, int y, int duration, int shade)
{
    float low = curve->points[0].value, high = low;
    for (int i = 1; i < curve->count; i++) {
        low = fminf(low, curve->points[i].value);
        high = fmaxf(high, curve->points[i].value);
    }
    int px = MOD_X, py = y + MOD_H / 2;
    for (int i = 0; i < curve->count; i++) {
        const FxPoint *point = &curve->points[i];
        int x = MOD_X + point->time * MOD_W / duration;
        int v = y + (high > low ? 27 - (int)(20 * (point->value - low) / (high - low)) : MOD_H / 2);
        color(a, shade);
        if (i && !curve->smooth) {
            SDL_RenderDrawLine(a->renderer, px, py, x, py);
            SDL_RenderDrawLine(a->renderer, x, py, x, v);
        } else if (i) {
            SDL_RenderDrawLine(a->renderer, px, py, x, v);
        }
        fill(a, x - 2, v - 2, 5, 5, shade);
        px = x;
        py = v;
    }
    color(a, shade);
    SDL_RenderDrawLine(a->renderer, px, py, MOD_X + MOD_W, py);
}

static void draw_modulation(App *a, const Pattern *pattern)
{
    button(a, 24, 179, 97, 33, "NOTES", WHITE);
    button(a, 128, 179, 121, 33, "PAD GROUPS", LILAC);
    button(a, 256, 179, 144, 33, "ADD LANE", pattern->lane_count == JB_LANES ? GRAY : MINT);
    int first = SDL_min(a->mod_offset, SDL_max(0, pattern->lane_count - MOD_ROWS));
    char label[32];
    for (int step = 0; step < pattern->steps; step += pattern->steps <= 16 ? 1 : 4) {
        int x = MOD_X + step * MOD_W / pattern->steps;
        if (pattern->steps <= 32 || step % 8 == 0) {
            snprintf(label, sizeof label, "%d", step + 1);
            text(a, x, 227, label, 1, LILAC);
        }
    }
    if (!pattern->lane_count)
        text(a, 24, 264, "ADD A MODULATION LANE AND CHOOSE ITS PAD GROUP.", 2, WHITE);
    for (int i = 0; i < MOD_ROWS && first + i < pattern->lane_count; i++) {
        int y = MOD_Y + i * MOD_H;
        const ModLane *lane = &pattern->lanes[first + i];
        int shade = group_color(lane->group);
        fill(a, 24, y + 1, 218, MOD_H - 2, DARK);
        fill(a, 24, y + 1, 4, MOD_H - 2, shade);
        const FxDefinition *definition = find_fx_definition(a, lane->curve.effect);
        snprintf(label, sizeof label, "G%d  %.29s", lane->group,
            definition ? definition->label : lane->curve.effect);
        text(a, 34, y + 6, label, 1, shade);
        textn(a, 34, y + 20, lane->curve.parameter[0] ? lane->curve.parameter : "DEFAULT SETTINGS", 1, WHITE, 30);
        fill(a, MOD_X, y + 1, MOD_W + 1, MOD_H - 2, DARK);
        for (int step = 0; step < pattern->steps; step += pattern->steps <= 16 ? 1 : 4)
            fill(a, MOD_X + step * MOD_W / pattern->steps, y + 1, 1, MOD_H - 2, GRID);
        draw_lane_graph(a, &lane->curve, y, pattern->steps * JB_SUBSTEPS * JB_GROUP_RES, shade);
        button(a, 879, y + 2, 42, 28, "UP", first + i ? WHITE : GRAY);
        button(a, 927, y + 2, 49, 28, "DOWN", first + i + 1 < pattern->lane_count ? WHITE : GRAY);
    }
    if (a->playing_pattern == a->pattern && a->playing_step >= 0 && pattern->lane_count) {
        int x = MOD_X + a->playing_step * MOD_W / (pattern->steps * JB_SUBSTEPS);
        fill(a, x, MOD_Y, 1, SDL_min(MOD_ROWS, pattern->lane_count) * MOD_H, PEACH);
    }
    if (pattern->lane_count > MOD_ROWS) {
        button(a, 865, 596, 52, 30, "PREV", first ? WHITE : GRAY);
        button(a, 924, 596, 52, 30, "NEXT", first + MOD_ROWS < pattern->lane_count ? WHITE : GRAY);
    }
}

static void modulation_scroll(App *a, int delta)
{
    int count = a->engine.project.patterns[a->pattern].lane_count;
    a->mod_offset = clamp_int(a->mod_offset + delta, 0, SDL_max(0, count - MOD_ROWS));
}

static void edit_mod_lane(App *a, const Pattern *pattern, int index)
{
    int group = a->engine.project.pad_group[a->pad];
    a->fx_editor = (StepFxEditor){.open = true, .modulation = true, .slot = index,
        .group = group ? group : SDL_max(a->group_pick, 1), .draft = {.count = 1, .smooth = true}};
    if (index >= 0) {
        a->fx_editor.draft = pattern->lanes[index].curve;
        a->fx_editor.group = pattern->lanes[index].group;
        fx_load_value(a);
    }
    fx_focus(a, index < 0 ? FX_FOCUS_SEARCH : FX_FOCUS_NONE);
    app_load_fx_catalog(a);
}

static void modulation_down(App *a, Pattern *pattern, int x, int y)
{
    if (hit(x, y, 24, 179, 97, 33)) {
        a->mod_view = false;
    } else if (hit(x, y, 128, 179, 121, 33)) {
        a->group_pick = a->engine.project.pad_group[a->pad];
        if (!a->group_pick)
            a->group_pick = 1;
        a->group_picker = true;
    } else if (hit(x, y, 256, 179, 144, 33)) {
        if (pattern->lane_count < JB_LANES)
            edit_mod_lane(a, pattern, -1);
        else
            app_status(a, "THIS PATTERN ALREADY HAS 16 MODULATION LANES");
    } else if (hit(x, y, 24, MOD_Y, 952, MOD_ROWS * MOD_H)) {
        int first = SDL_min(a->mod_offset, SDL_max(0, pattern->lane_count - MOD_ROWS));
        int index = first + (y - MOD_Y) / MOD_H;
        if (index >= pattern->lane_count)
            return;
        if (x < 879) {
            edit_mod_lane(a, pattern, index);
        } else {
            int next = index + (x < 925 ? -1 : 1);
            if (next >= 0 && next < pattern->lane_count) {
                ModLane lane = pattern->lanes[index];
                pattern->lanes[index] = pattern->lanes[next];
                pattern->lanes[next] = lane;
            }
        }
    } else if (hit(x, y, 865, 596, 111, 30)) {
        modulation_scroll(a, x < 921 ? -MOD_ROWS : MOD_ROWS);
    }
}

static void set_pattern(App *a, int next)
{
    if (a->pattern != next) {
        a->roll_page = 0;
        a->mod_offset = 0;
    }
    a->pattern = next;
    if ((a->engine.playing && !a->engine.song_mode) || (a->step_fx.waiting && !a->step_fx.song))
        app_play(a, next, false);
}

static void release_mouse(App *a)
{
    if (a->held_pad >= 0)
        jb_release(&a->engine, a->held_pad, a->held_note);
    a->held_pad = -1;
}

static void hold_mouse(App *a, int pad, int key)
{
    release_mouse(a);
    app_trigger(a, pad, key);
    a->held_pad = pad;
    a->held_note = key;
}

static void pad_down(App *a, int x, int y, int left, int top, int w, int h, Uint8 button_id)
{
    if (!hit(x, y, left, top, w, h))
        return;
    int index = (x - left) / (w / 4) + (y - top) / (h / 4) * 4;
    if (index >= 16)
        return;
    index += a->pad / 16 * 16;
    a->pad = index;
    if (button_id == SDL_BUTTON_LEFT)
        hold_mouse(a, index, a->engine.project.pads[index].root);
}

static float position(int x, int left, int width)
{
    return clamp_int(x - left, 0, width) / (float)width;
}

static uint32_t waveform_frame(const Pad *pad, int x)
{
    return (uint32_t)((uint64_t)clamp_int(x - 294, 0, 674) * pad->frames / 674);
}

void ui_move(App *a, int x, int y)
{
    if (a->fx_editor.open) {
        if (a->fx_editor.dragging)
            fx_move_marker(a, x, y);
        return;
    }
    if (a->roll_pressed) {
        a->roll_box |= abs(x - a->roll_start.x) >= 4 || abs(y - a->roll_start.y) >= 4;
        a->roll_end = (SDL_Point){clamp_int(x, ROLL_X, ROLL_X + ROLL_W - 1),
            clamp_int(y, ROLL_Y, ROLL_Y + ROLL_H - 1)};
        a->dirty = true;
        return;
    }
    if (!a->drag)
        return;
    if (a->panel) {
        face_dial(a, y);
        a->dirty = true;
        return;
    }
    Pad *pad = &a->engine.project.pads[a->pad];
    Project *p = &a->engine.project;
    float first = position(x, 286, 207);
    float second = position(x, 526, 207);
    float third = position(x, 769, 207);
    float effect = position(x, 663, 313);
    switch (a->drag) {
    case TRIM: {
        uint32_t frame = waveform_frame(pad, x);
        if (!a->trim_end) {
            if (frame == pad->frames)
                frame--;
            if (frame != pad->last)
                pad->first = frame;
        } else if (frame != pad->first) {
            pad->last = frame;
        }
        break;
    }
    case GAIN: pad->gain = first * 2; break;
    case PAN: pad->pan = second * 2 - 1; break;
    case TUNE: pad->tune = (int)lroundf(third * 48) - 24; break;
    case ATTACK: pad->attack = first; break;
    case RELEASE: pad->release = second * 2; break;
    case ROOT: pad->root = (int)lroundf(third * 72) + 24; break;
    case FILTER: p->filter = effect; break;
    case ECHO: p->echo = effect; break;
    case CRUSH: p->crush = effect; break;
    default: break;
    }
    a->dirty = true;
}

static void sample_down(App *a, int x, int y, Uint8 kind)
{
    if (hit(x, y, 24, 142, 240, 420)) {
        pad_down(a, x, y, 24, 142, 240, 420, kind);
        return;
    }
    Pad *pad = &a->engine.project.pads[a->pad];
    if (kind == SDL_BUTTON_RIGHT && hit(x, y, 286, 177, 690, 157)) {
        if (!pad->pcm) {
            app_status(a, "LOAD A SAMPLE BEFORE COPYING A TRIM");
            return;
        }
        a->waveform_menu_open = true;
        a->waveform_menu_x = clamp_int(x + 9, 286, 976 - WAVEFORM_MENU_W);
        a->waveform_menu_y = y + 9;
        return;
    }
    if (kind != SDL_BUTTON_LEFT)
        return;
    if (hit(x, y, IMPORT_X, SAMPLE_ACTION_Y, IMPORT_W, SAMPLE_ACTION_H))
        app_open_dialog(a, IMPORT);
    else if (hit(x, y, KIT_X, KIT_Y, KIT_W, KIT_H))
        app_open_dialog(a, IMPORT_KIT);
    else if (hit(x, y, FIG_X, FIG_Y, FIG_W, FIG_H))
        app_import_fig_sound(a, NULL);
    else if (hit(x, y, RECORD_X, SAMPLE_ACTION_Y, RECORD_W, SAMPLE_ACTION_H))
        app_record(a);
    else if (hit(x, y, RESAMPLE_X, SAMPLE_ACTION_Y, RESAMPLE_W, SAMPLE_ACTION_H))
        app_resample(a);
    else if (hit(x, y, EXPORT_X, SAMPLE_ACTION_Y, EXPORT_W, SAMPLE_ACTION_H))
        app_open_dialog(a, EXPORT_PAD);
    else if (hit(x, y, BANK_X, BANK_Y, BANK_W, BANK_H))
        a->pad = (a->pad + 16) % JB_PADS;
    else if (hit(x, y, CLEAR_X, SAMPLE_ACTION_Y, CLEAR_W, SAMPLE_ACTION_H) && pad->pcm) {
        jb_silence(&a->engine);
        jb_clear(pad);
        a->peaks_pad = -1;
        app_status(a, "PAD CLEARED");
    } else if (hit(x, y, 286, 487, 110, 36)) {
        app_audition(a);
    } else if (hit(x, y, 403, 487, 111, 36)) {
        pad->reverse = !pad->reverse;
    } else if (hit(x, y, 521, 487, 99, 36)) {
        pad->loop = !pad->loop;
    } else if (hit(x, y, 634, 487, 92, 36)) {
        pad->first = 0;
        pad->last = pad->frames;
    } else if (hold_repeat_hit(&a->repeat, x, y, 735, 487, 32, 36) ||
        hold_repeat_hit(&a->repeat, x, y, 772, 487, 32, 36)) {
        a->slice_count = clamp_int(a->slice_count + (x < 770 ? -1 : 1), 2, 15);
    } else if (hit(x, y, 810, 487, 166, 36)) {
        bool ok = jb_slice(&a->engine.project, a->pad, a->slice_count, a->transient_chop);
        app_status(a, ok ? "SLICES LOADED INTO EMPTY PADS" : "CHOP NEEDS A SAMPLE AND ENOUGH EMPTY PADS");
    } else if (hit(x, y, 810, 530, 166, 28)) {
        a->transient_chop = !a->transient_chop;
    } else if (pad->pcm && hit(x, y, 286, 177, 690, 157)) {
        double frame = waveform_frame(pad, x);
        a->trim_end = fabs(frame - pad->first) > fabs(frame - pad->last);
        a->drag = TRIM;
    } else {
        const int starts[] = {286, 526, 769};
        const Drag knobs[2][3] = {{GAIN, PAN, TUNE}, {ATTACK, RELEASE, ROOT}};
        for (int row = 0; row < 2; row++)
            for (int col = 0; col < 3; col++)
                if (hit(x, y, starts[col], 379 + row * 62, 207, 25))
                    a->drag = knobs[row][col];
    }
    ui_move(a, x, y);
}

static void erase_note(Pattern *p, int index)
{
    if (index < 0)
        return;
    for (int i = index + 1; i < p->count; i++)
        p->notes[i - 1] = p->notes[i];
    p->count--;
}

static int containing_note(const Project *project, const Pattern *p, int pad, int key, int step)
{
    for (int i = p->count - 1; i >= 0; i--) {
        const Note *note = &p->notes[i];
        if (note->pad == pad && note->key == key && step >= note->step &&
            step < note_end_step(project, p, note))
            return i;
    }
    return -1;
}

static void set_steps(App *a, Pattern *p, int wanted)
{
    if (a->roll_group && wanted < p->steps && a->roll_pattern == a->pattern)
        a->roll_pattern = -1;
    p->steps = clamp_int(wanted, 1, JB_STEPS);
    jb_trim_mod_lanes(p);
    a->roll_page = SDL_min(a->roll_page, last_roll_page(p));
    int end = p->steps * JB_SUBSTEPS;
    for (int i = p->fx_count - 1; i >= 0; i--)
        if (p->effects[i].step + p->effects[i].span > end)
            jb_remove_step_fx(p, i);
    for (int i = p->count - 1; i >= 0; i--) {
        Note *note = &p->notes[i];
        if (note->step >= end)
            erase_note(p, i);
        else if (note->step + note->length > end)
            note->length = end - note->step;
    }
}

static void set_velocity(App *a, Pattern *p, int value)
{
    a->velocity = clamp_int(value, 1, 127);
    int selected = selected_roll_note(a, p);
    if (selected >= 0)
        p->notes[selected].velocity = a->velocity;
}

static void set_note_length(App *a, int value)
{
    a->note_length = clamp_int(value, 1, JB_STEPS * JB_SUBSTEPS / a->grid);
    a->full_notes = false;
}

static void finish_roll_input(App *a, bool commit)
{
    if (commit && a->roll_input[0] && a->roll_input_changed) {
        Pattern *p = &a->engine.project.patterns[a->pattern];
        int value = atoi(a->roll_input);
        switch (a->roll_field) {
        case ROLL_FIELD_LEN: set_note_length(a, value); break;
        case ROLL_FIELD_VEL: set_velocity(a, p, value); break;
        case ROLL_FIELD_STEPS: set_steps(a, p, value); break;
        default: break;
        }
    }
    a->roll_field = ROLL_FIELD_NONE;
    SDL_StopTextInput();
}

static bool roll_input_down(App *a, int x, int y)
{
    for (RollField field = ROLL_FIELD_LEN; field <= ROLL_FIELD_STEPS; field++) {
        if (!hit(x, y, roll_fields[field].x, 174, roll_fields[field].width, 29))
            continue;
        const Pattern *p = &a->engine.project.patterns[a->pattern];
        int value = roll_field_value(a, p, field);
        snprintf(a->roll_input, sizeof a->roll_input, "%u", (unsigned)clamp_int(value, 0, 9999));
        a->roll_field = field;
        a->roll_replace = true;
        a->roll_input_changed = false;
        SDL_StartTextInput();
        return true;
    }
    return false;
}

static int roll_tick(const App *a, const Pattern *pattern, int x)
{
    return a->roll_page * ROLL_PAGE_TICKS +
        ((x - ROLL_X + 1) * visible_roll_ticks(a, pattern) - 1) / ROLL_W;
}

static int roll_pitch(const App *a, int y)
{
    return octave_root(a) + 11 - (y - ROLL_Y) / ROW;
}

static void finish_roll_box(App *a, Pattern *pattern)
{
    const Project *project = &a->engine.project;
    int first = roll_tick(a, pattern, SDL_min(a->roll_start.x, a->roll_end.x));
    int last = roll_tick(a, pattern, SDL_max(a->roll_start.x, a->roll_end.x));
    int low = roll_pitch(a, SDL_max(a->roll_start.y, a->roll_end.y));
    int high = roll_pitch(a, SDL_min(a->roll_start.y, a->roll_end.y));
    begin_roll_group(a);
    for (int i = 0; i < pattern->count; i++) {
        const Note *note = &pattern->notes[i];
        if (note->pad == a->pad && note->key >= low && note->key <= high &&
            note->step <= last && note_end_step(project, pattern, note) > first)
            mark_roll_note(a, note);
    }
}

static void roll_click_note(App *a, Pattern *pattern)
{
    Project *project = &a->engine.project;
    int at = roll_tick(a, pattern, a->roll_start.x);
    int step = at / a->grid * a->grid;
    int key = roll_pitch(a, a->roll_start.y);
    int existing = jb_find_note(pattern, a->pad, key, at);
    if (existing < 0)
        existing = a->roll_shift ? containing_note(project, pattern, a->pad, key, at) :
            jb_find_note(pattern, a->pad, key, step);
    int limit = pattern->steps * JB_SUBSTEPS;
    if (existing >= 0) {
        Note *note = &pattern->notes[existing];
        select_roll_note(a, note);
        if (a->roll_shift)
            note->length = a->full_notes ? 0 : SDL_min(a->note_length * a->grid, limit - note->step);
    } else {
        int length = a->full_notes ? 0 : SDL_min(a->note_length * a->grid, limit - step);
        Note note = {a->pad, key, step, length, a->velocity};
        if (!project->pads[a->pad].pcm)
            app_status(a, "LOAD A WAV OR RECORD A SAMPLE ON THIS PAD");
        else if (jb_add_note(pattern, note)) {
            select_roll_note(a, &note);
            if (!length)
                jb_trigger_full(&a->engine, a->pad, key, a->velocity);
            else
                jb_trigger(&a->engine, a->pad, key, a->velocity, JB_RATE / 4);
        } else {
            app_status(a, "PATTERN NOTE LIMIT REACHED");
        }
    }
}

static void copy_roll_selection(App *a, const Pattern *pattern)
{
    int count = 0, first = INT_MAX;
    for (int i = 0; i < pattern->count; i++) {
        Note note = pattern->notes[i];
        if (roll_note_selected(a, &note)) {
            a->roll_clip[count++] = note;
            first = SDL_min(first, note.step);
        }
    }
    if (!count)
        return;
    a->roll_clip_count = count;
    for (int i = 0; i < count; i++)
        a->roll_clip[i].step -= first;
    char message[48];
    snprintf(message, sizeof message, "%d %s COPIED", count, count == 1 ? "NOTE" : "NOTES");
    app_status(a, message);
}

static void paste_roll_selection(App *a, Pattern *pattern)
{
    if (!a->roll_clip_count)
        return;
    if (!a->engine.project.pads[a->pad].pcm) {
        app_status(a, "LOAD A SAMPLE ON THIS PAD BEFORE PASTING NOTES");
        return;
    }
    int first = pattern->count;
    for (int i = 0; i < a->roll_clip_count; i++) {
        Note note = a->roll_clip[i];
        note.pad = a->pad;
        note.step += a->roll_paste_step;
        if (!jb_add_note(pattern, note)) {
            pattern->count = first;
            app_status(a, "PASTE NEEDS ROOM IN THE PATTERN AND CLEAR NOTE STARTS");
            return;
        }
    }
    begin_roll_group(a);
    for (int i = first; i < pattern->count; i++)
        mark_roll_note(a, &pattern->notes[i]);
    app_status(a, a->roll_clip_count == 1 ? "NOTE PASTED" : "NOTES PASTED");
}

static void delete_roll_selection(App *a, Pattern *pattern)
{
    int kept = 0;
    for (int i = 0; i < pattern->count; i++)
        if (!roll_note_selected(a, &pattern->notes[i]))
            pattern->notes[kept++] = pattern->notes[i];
    pattern->count = kept;
    a->roll_pattern = -1;
}

static void roll_menu_down(App *a, int x, int y)
{
    if (!hit(x, y, a->roll_menu.x, a->roll_menu.y,
        ROLL_MENU_W, ROLL_MENU_ROW * ROLL_MENU_ROWS))
        return;
    Pattern *pattern = &a->engine.project.patterns[a->pattern];
    switch ((y - a->roll_menu.y) / ROLL_MENU_ROW) {
    case 0: copy_roll_selection(a, pattern); break;
    case 1: paste_roll_selection(a, pattern); break;
    case 2: delete_roll_selection(a, pattern); break;
    case 3: {
        int slot = jb_step_fx_at(pattern, a->pad, a->roll_fx_step);
        edit_step_effect(a, pattern,
            (StepFx){.step = a->roll_paste_step, .pad = a->pad, .span = a->grid}, slot);
        app_load_fx_catalog(a);
        break;
    }
    }
}

static void piano_down(App *a, int x, int y, Uint8 kind)
{
    Project *project = &a->engine.project;
    Pattern *p = &project->patterns[a->pattern];
    if (a->mod_view && y >= 171) {
        if (kind == SDL_BUTTON_LEFT)
            modulation_down(a, p, x, y);
        return;
    }
    if (kind == SDL_BUTTON_LEFT && hit(x, y, 602, 596, 105, 30)) {
        a->mod_view = true;
        if (p->lane_count)
            app_load_fx_catalog(a);
        return;
    }
    if (hit(x, y, ROLL_X, ROLL_Y, ROLL_W, ROLL_H)) {
        if (kind == SDL_BUTTON_LEFT) {
            a->roll_start = a->roll_end = (SDL_Point){x, y};
            a->roll_pressed = true;
            a->roll_box = false;
            a->roll_shift = (SDL_GetModState() & KMOD_SHIFT) != 0;
        } else if (kind == SDL_BUTTON_RIGHT) {
            int at = roll_tick(a, p, x);
            int existing = containing_note(project, p, a->pad, roll_pitch(a, y), at);
            if (existing >= 0 && !roll_note_selected(a, &p->notes[existing]))
                select_roll_note(a, &p->notes[existing]);
            a->roll_menu_open = true;
            a->roll_paste_step = at / a->grid * a->grid;
            a->roll_fx_step = at;
            a->roll_menu = (SDL_Point){SDL_min(x, UI_WIDTH - ROLL_MENU_W - 5),
                SDL_min(y, UI_HEIGHT - ROLL_MENU_ROW * ROLL_MENU_ROWS - 5)};
        }
        return;
    }
    if (kind != SDL_BUTTON_LEFT)
        return;
    if (hit(x, y, 24, ROLL_Y, 65, ROLL_H)) {
        hold_mouse(a, a->pad, octave_root(a) + 11 - (y - ROLL_Y) / ROW);
    } else if (hit(x, y, 24, 132, 512, 34)) {
        set_pattern(a, (x - 24) / 64);
    } else if (hit(x, y, 614, 132, 110, 34)) {
        int dst = (a->pattern + 1) % JB_PATTERNS;
        if (project->patterns[dst].count || project->patterns[dst].fx_count || project->patterns[dst].lane_count)
            app_status(a, "NEXT PATTERN ALREADY HAS NOTES OR EFFECTS");
        else {
            project->patterns[dst] = *p;
            set_pattern(a, dst);
        }
    } else if (hit(x, y, 730, 132, 110, 34)) {
        p->count = 0;
        a->roll_pattern = -1;
    } else if (hit(x, y, 846, 132, 130, 34)) {
        app_open_dialog(a, EXPORT_PATTERN);
    } else if (hold_repeat_hit(&a->repeat, x, y, 133, 174, 28, 29) ||
        hold_repeat_hit(&a->repeat, x, y, 167, 174, 28, 29)) {
        a->pad = clamp_int(a->pad + (x < 164 ? -1 : 1), 0, JB_PADS - 1);
    } else if (hold_repeat_hit(&a->repeat, x, y, 290, 174, 28, 29) ||
        hold_repeat_hit(&a->repeat, x, y, 323, 174, 28, 29)) {
        a->octave = clamp_int(a->octave + (x < 321 ? -1 : 1), 0, 8);
    } else if (hold_repeat_hit(&a->repeat, x, y, 455, 174, 28, 29) ||
        hold_repeat_hit(&a->repeat, x, y, 490, 174, 28, 29)) {
        set_note_length(a, a->note_length + (x < 486 ? -1 : 1));
    } else if (hit(x, y, 525, 174, 69, 29)) {
        a->full_notes = !a->full_notes;
        app_status(a, a->full_notes ? "FULL LENGTH. CLICK TO PLACE OR SHIFT CLICK TO UPDATE A NOTE" :
            "STEP LENGTH. CLICK TO PLACE OR SHIFT CLICK TO UPDATE A NOTE");
    } else if (hold_repeat_hit(&a->repeat, x, y, 696, 174, 28, 29) ||
        hold_repeat_hit(&a->repeat, x, y, 730, 174, 28, 29)) {
        set_velocity(a, p, roll_field_value(a, p, ROLL_FIELD_VEL) + (x < 727 ? -8 : 8));
    } else if (hold_repeat_hit(&a->repeat, x, y, 887, 174, 28, 29) ||
        hold_repeat_hit(&a->repeat, x, y, 920, 174, 28, 29)) {
        set_steps(a, p, p->steps + (x < 918 ? -1 : 1));
    } else if (hit(x, y, 85, 596, 256, 30)) {
        a->grid = JB_SUBSTEPS >> ((x - 85) / 64);
        a->note_length = SDL_min(a->note_length, JB_STEPS * JB_SUBSTEPS / a->grid);
    } else if (hold_repeat_hit(&a->repeat, x, y, 362, 596, 114, 30) ||
        hold_repeat_hit(&a->repeat, x, y, 483, 596, 114, 30)) {
        set_steps(a, p, p->steps + (x < 483 ? -ROLL_PAGE_STEPS : ROLL_PAGE_STEPS));
    } else if (hold_repeat_hit(&a->repeat, x, y, 714, 596, 35, 30)) {
        a->roll_page = SDL_max(0, a->roll_page - 1);
    } else if (hold_repeat_hit(&a->repeat, x, y, 941, 596, 35, 30)) {
        a->roll_page = SDL_min(a->roll_page + 1, last_roll_page(p));
    }
}

static void arrange_down(App *a, int x, int y)
{
    Project *p = &a->engine.project;
    if (hit(x, y, 24, 180, 960, 268)) {
        int scene = (x - 24) / 120 + (y - 180) / 67 * 8;
        if (scene < p->song_length)
            a->scene = scene;
    } else if (hit(x, y, 846, 130, 130, 36)) {
        app_open_dialog(a, EXPORT_SONG);
    } else if (hit(x, y, 24, 502, 512, 38) && p->song_length < JB_SONG) {
        if (a->engine.song_mode)
            app_stop(a);
        a->scene = p->song_length++;
        p->song[a->scene] = (x - 24) / 64;
    } else if (hit(x, y, 24, 566, 353, 40)) {
        int next = a->scene + (x < 200 ? -1 : 1);
        if (next >= 0 && next < p->song_length) {
            uint8_t selected = p->song[a->scene];
            p->song[a->scene] = p->song[next];
            p->song[next] = selected;
            a->scene = next;
        }
    } else if (hit(x, y, 390, 566, 170, 40) && p->song_length > 1) {
        if (a->engine.song_mode)
            app_stop(a);
        for (int i = a->scene + 1; i < p->song_length; i++)
            p->song[i - 1] = p->song[i];
        p->song_length--;
        a->scene = clamp_int(a->scene, 0, p->song_length - 1);
    }
}

static void mix_down(App *a, int x, int y, Uint8 kind)
{
    pad_down(a, x, y, 24, 144, 600, 468, kind);
    if (kind != SDL_BUTTON_LEFT)
        return;
    Project *p = &a->engine.project;
    if (hit(x, y, 663, 207, 313, 25))
        a->drag = FILTER;
    else if (hit(x, y, 663, 310, 313, 25))
        a->drag = ECHO;
    else if (hit(x, y, 663, 413, 313, 25))
        a->drag = CRUSH;
    else if (hold_repeat_hit(&a->repeat, x, y, 794, 486, 36, 36) ||
        hold_repeat_hit(&a->repeat, x, y, 839, 486, 36, 36))
        p->swing = clamp_int(p->swing + (x < 835 ? -5 : 5), 0, 50);
    else if (hit(x, y, 882, 486, 94, 36)) {
        p->crush = p->echo = p->highpass = p->ring = 0;
        p->filter = 1;
        p->swing = 0;
    } else if (hit(x, y, 663, 562, 313, 46)) {
        app_resample(a);
    }
    ui_move(a, x, y);
}

static void close_dialog(App *a)
{
    a->dialog = NO_FILE;
    SDL_StopTextInput();
}

static void select_import(App *a, int index)
{
    SDL_Keymod modifiers = SDL_GetModState();
    bool ctrl = (modifiers & KMOD_CTRL) != 0;
    bool range = (modifiers & KMOD_SHIFT) && a->file_anchor >= 0;
    if (!ctrl && !range && a->file_selected == 1 && a->files[index].selected) {
        app_accept_dialog(a);
        return;
    }

    int anchor = range ? a->file_anchor : index;
    if (!ctrl)
        app_clear_file_selection(a);
    if (range) {
        for (int row = SDL_min(anchor, index); row <= SDL_max(anchor, index); row++) {
            if (!a->files[row].directory && !a->files[row].selected) {
                a->files[row].selected = true;
                a->file_selected++;
            }
        }
    } else {
        a->files[index].selected = !a->files[index].selected;
        a->file_selected += a->files[index].selected ? 1 : -1;
    }
    a->file_anchor = anchor;
    app_set_path(a, "");
}

static void dialog_down(App *a, int x, int y)
{
    x -= picker_left(a);
    y -= PICKER_TOP;
    if (a->dialog == DEFAULT_EXPORT_NAME && hit(x, y, 411, 449, 103, 34)) {
        close_dialog(a);
    } else if (a->dialog == DEFAULT_EXPORT_NAME && y < PATH_TOP) {
        return;
    } else if (hit(x, y, 572, 13, 103, 33)) {
        close_dialog(a);
    } else if (hit(x, y, 455, 13, 106, 33)) {
        if (!app_native_picker(a, false) && a->picker_pid <= 0)
            app_status(a, "COULD NOT OPEN THE FILE PICKER");
    } else if (hit(x, y, 24, 60, 55, 28)) {
        char next[UI_PATH];
        if (snprintf(next, sizeof next, "%s/..", a->directory) < (int)sizeof next)
            app_browse(a, next);
    } else if (hit(x, y, 24, 95, 651, 286)) {
        int index = (y - 95) / 26 + a->file_offset;
        if (index >= a->file_count)
            return;
        FileEntry *entry = &a->files[index];
        char next[UI_PATH];
        if (snprintf(next, sizeof next, "%s/%s", a->directory, entry->name) >= (int)sizeof next)
            return;
        if (entry->directory) {
            if (a->dialog != IMPORT || !(SDL_GetModState() & (KMOD_CTRL | KMOD_SHIFT)))
                app_browse(a, next);
        } else if (a->dialog == IMPORT)
            select_import(a, index);
        else if (strcmp(next, a->path) == 0)
            app_accept_dialog(a);
        else
            app_set_path(a, next);
    } else if (hit(x, y, PATH_LEFT, PATH_TOP, PATH_WIDTH, PATH_HEIGHT)) {
        if (a->dialog == IMPORT)
            app_clear_file_selection(a);
        size_t position = path_view_start(a);
        int cells = (x - PATH_TEXT_X + PATH_CHAR_WIDTH / 2) / PATH_CHAR_WIDTH;
        for (int i = 0; i < cells && i < PATH_CELLS; i++)
            position = path_next(a->path, position);
        a->path_cursor = a->path_anchor = position;
    } else if (a->dialog >= EXPORT_PAD && hit(x, y, TAILS_LEFT, TAILS_TOP, TAILS_WIDTH, TAILS_HEIGHT)) {
        a->export_keep_tails = !a->export_keep_tails;
    } else if (a->dialog == IMPORT_KIT && hit(x, y, 162, 449, 64, 34)) {
        a->kit_part = clamp_int(a->kit_part + (x < 197 ? -1 : 1), 1, 256);
        a->dialog_version = 0;
    } else if (a->dialog == IMPORT_KIT && hit(x, y, 249, 449, 110, 34)) {
        const char *imports = a->defaults.imports[0] ? a->defaults.imports : SDL_getenv("JOJOBEANS_AUDIO_DIR");
        const char *home = SDL_getenv("HOME");
        if (imports || home)
            app_browse(a, imports ? imports : home);
    } else if (a->dialog == IMPORT_KIT && hit(x, y, 367, 449, 125, 34)) {
        app_browse(a, "/usr/share/hydrogen/data/drumkits");
    } else if (hit(x, y, 522, 449, 153, 34)) {
        app_accept_dialog(a);
    }
}

void ui_down(App *a, int x, int y, Uint8 kind)
{
    if (y < 0 || y >= UI_HEIGHT || x < 0 || x >= UI_WIDTH)
        return;
    a->dirty = true;
    if (a->group_picker) {
        pad_groups_down(a, x, y, kind);
        return;
    }
    if (a->fx_editor.open) {
        step_fx_down(a, x, y, kind);
        return;
    }
    if (a->roll_menu_open) {
        a->roll_menu_open = false;
        if (kind == SDL_BUTTON_LEFT) {
            roll_menu_down(a, x, y);
            return;
        }
    }
    if (a->waveform_menu_open) {
        a->waveform_menu_open = false;
        if (kind == SDL_BUTTON_LEFT && hit(x, y, a->waveform_menu_x, a->waveform_menu_y,
            WAVEFORM_MENU_W, WAVEFORM_MENU_H)) {
            if (y>=a->waveform_menu_y+32) {
                if (!sample_share_open("sampler")) app_status(a,"COULD NOT OPEN SAMPLE SEND");
                return;
            }
            int pad = jb_copy_trim(&a->engine.project, a->pad);
            if (pad >= 0) {
                a->pad = pad;
                a->peaks_pad = -1;
                char message[48];
                snprintf(message, sizeof message, "TRIM COPIED TO PAD %02d", pad + 1);
                app_status(a, message);
            } else {
                app_status(a, "COULD NOT COPY TRIM. CHECK EMPTY PADS AND AVAILABLE STORAGE");
            }
        }
        return;
    }
    if (a->panel) {
        face_down(a, x, y, kind);
        return;
    }
    if (a->dialog) {
        if (kind == SDL_BUTTON_LEFT)
            dialog_down(a, x, y);
        return;
    }
    if (a->settings) {
        if (kind == SDL_BUTTON_LEFT) {
            if (hit(x, y, 631, 500, 113, 34))
                a->settings = false;
            else if (hit(x, y, 253, 350, 33, 34))
                app_cycle_input(a, -1);
            else if (hit(x, y, 712, 350, 33, 34))
                app_cycle_input(a, 1);
            else if (hit(x, y, 253, 426, 155, 34))
                app_open_dialog(a, DEFAULT_IMPORT_DIR);
            else if (hit(x, y, 421, 426, 155, 34))
                app_open_dialog(a, DEFAULT_EXPORT_DIR);
            else if (hit(x, y, 589, 426, 155, 34))
                app_open_dialog(a, DEFAULT_EXPORT_NAME);
        }
        return;
    }

    if (a->roll_field != ROLL_FIELD_NONE)
        finish_roll_input(a, true);
    if (a->page == PIANO && kind == SDL_BUTTON_LEFT && roll_input_down(a, x, y))
        return;

    if (y < 114) {
        if (kind != SDL_BUTTON_LEFT)
            return;
        if (hit(x, y, NEW_X, 18, NEW_W, 34))
            app_new_project(a);
        else if (hit(x, y, DARK_PANEL_X, 18, DARK_PANEL_W, 34))
            app_choose_panel(a, PANEL_202);
        else if (hit(x, y, SILVER_PANEL_X, 18, SILVER_PANEL_W, 34))
            app_choose_panel(a, PANEL_303);
        else if (hit(x, y, 322, 18, 78, 34))
            app_open_dialog(a, OPEN_PROJECT);
        else if (hit(x, y, 408, 18, 78, 34))
            app_open_dialog(a, SAVE_PROJECT);
        else if (hit(x, y, 494, 18, 78, 34))
            app_open_dialog(a, a->page == ARRANGE ? EXPORT_SONG : a->page == SAMPLE ? EXPORT_PAD : EXPORT_PATTERN);
        else if (hit(x, y, 580, 18, 106, 34))
            a->settings = true;
        else if (hit(x, y, 716, 18, 102, 34))
            transport(a);
        else if (hit(x, y, 826, 18, 150, 34)) {
            a->sequence_record = !a->sequence_record;
            if (a->sequence_record && !a->engine.playing)
                app_play(a, a->pattern, false);
        } else if (a->tape.open && hit(x, y, 668, 68, 45, 34)) {
            app_send_to_tape(a, a->page == ARRANGE, a->page == SAMPLE ? a->pad : -1);
        } else if (hit(x, y, 24, 68, 640, 34)) {
            a->page = (x - 24) / 160;
        } else if (hold_repeat_hit(&a->repeat, x, y, 720, 68, 30, 34)) {
            a->engine.project.bpm = clamp_int(a->engine.project.bpm - 1, 40, 240);
        } else if (hold_repeat_hit(&a->repeat, x, y, 848, 68, 30, 34)) {
            a->engine.project.bpm = clamp_int(a->engine.project.bpm + 1, 40, 240);
        } else if (hit(x, y, 890, 68, 86, 34)) {
            a->chromatic = !a->chromatic;
        }
        return;
    }

    switch (a->page) {
    case SAMPLE: sample_down(a, x, y, kind); break;
    case PIANO: piano_down(a, x, y, kind); break;
    case ARRANGE:
        if (kind == SDL_BUTTON_LEFT)
            arrange_down(a, x, y);
        break;
    case MIX: mix_down(a, x, y, kind); break;
    }
}

void ui_up(App *a)
{
    release_mouse(a);
    a->repeat.next = 0;
    a->roll_pressed = a->roll_box = false;
    a->fx_editor.dragging = false;
    a->drag = NO_DRAG;
    a->dirty = true;
}

void ui_mouse_up(App *a, int x, int y, Uint8 button)
{
    if (a->roll_pressed && button == SDL_BUTTON_LEFT && a->page == PIANO &&
        !a->panel && !a->dialog && !a->settings) {
        ui_move(a, x, y);
        Pattern *pattern = &a->engine.project.patterns[a->pattern];
        if (a->roll_box)
            finish_roll_box(a, pattern);
        else
            roll_click_note(a, pattern);
    }
    ui_up(a);
}

void ui_wheel(App *a, int direction)
{
    if (a->group_picker)
        return;
    if (a->mod_view && a->page == PIANO && !a->fx_editor.open && !a->dialog && !a->settings) {
        modulation_scroll(a, -direction);
        a->dirty = true;
        return;
    }
    if (a->fx_editor.open) {
        fx_scroll(a, -direction * 3);
        a->dirty = true;
        return;
    }
    if (a->roll_pressed || a->roll_menu_open)
        return;
    if (a->dialog) {
        a->file_offset = clamp_int(a->file_offset - direction * 3, 0,
            a->file_count > 11 ? a->file_count - 11 : 0);
    } else if (a->page == PIANO) {
        a->octave = clamp_int(a->octave + (direction > 0 ? 1 : -1), 0, 8);
    }
    a->dirty = true;
}

void ui_text(App *a, const char *input)
{
    if (a->fx_editor.open) {
        step_fx_text(a, input);
        return;
    }
    if (a->roll_field != ROLL_FIELD_NONE) {
        size_t length = a->roll_replace ? 0 : strlen(a->roll_input);
        size_t digits = strspn(input, "0123456789");
        if (digits && input[digits] == '\0' && length + digits < sizeof a->roll_input) {
            memcpy(a->roll_input + length, input, digits + 1);
            a->roll_replace = false;
            a->roll_input_changed = true;
            a->dirty = true;
        }
        return;
    }
    if (!a->dialog)
        return;
    size_t first, last;
    path_selection(a, &first, &last);
    size_t length = strlen(a->path), inputs = strlen(input);
    if (length - (last - first) + inputs < sizeof a->path) {
        if (a->dialog == IMPORT)
            app_clear_file_selection(a);
        memmove(a->path + first + inputs, a->path + last, length - last + 1);
        memcpy(a->path + first, input, inputs);
        a->path_cursor = a->path_anchor = first + inputs;
        a->dialog_version = 0;
        a->dirty = true;
    }
}

static void roll_input_key(App *a, SDL_Keycode sym, bool ctrl)
{
    if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER || sym == SDLK_TAB) {
        finish_roll_input(a, true);
    } else if (sym == SDLK_ESCAPE) {
        finish_roll_input(a, false);
    } else if (sym == SDLK_BACKSPACE || sym == SDLK_DELETE) {
        size_t length = strlen(a->roll_input);
        if (length)
            a->roll_input[a->roll_replace || sym == SDLK_DELETE ? 0 : length - 1] = '\0';
        a->roll_replace = false;
        a->roll_input_changed = true;
    } else if (sym == SDLK_a && ctrl) {
        a->roll_replace = true;
    } else if (sym == SDLK_v && ctrl && SDL_HasClipboardText()) {
        char *value = SDL_GetClipboardText();
        if (value)
            ui_text(a, value);
        SDL_free(value);
    }
    a->dirty = true;
}

static void dialog_key(App *a, SDL_Keycode sym, bool ctrl, bool shift)
{
    if (sym == SDLK_ESCAPE) {
        close_dialog(a);
    } else if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) {
        app_accept_dialog(a);
    } else if (sym == SDLK_BACKSPACE || sym == SDLK_DELETE) {
        if (a->path_cursor == a->path_anchor) {
            a->path_anchor = sym == SDLK_BACKSPACE ? path_previous(a->path, a->path_cursor) :
                path_next(a->path, a->path_cursor);
        }
        ui_text(a, "");
    } else if (sym == SDLK_LEFT || sym == SDLK_RIGHT || sym == SDLK_HOME || sym == SDLK_END) {
        size_t first, last;
        path_selection(a, &first, &last);
        if (sym == SDLK_HOME)
            a->path_cursor = 0;
        else if (sym == SDLK_END)
            a->path_cursor = strlen(a->path);
        else if (sym == SDLK_LEFT)
            a->path_cursor = !shift && first != last ? first : path_previous(a->path, a->path_cursor);
        else
            a->path_cursor = !shift && first != last ? last : path_next(a->path, a->path_cursor);
        if (!shift)
            a->path_anchor = a->path_cursor;
    } else if (sym == SDLK_a && ctrl) {
        a->path_anchor = 0;
        a->path_cursor = strlen(a->path);
    } else if (sym == SDLK_v && ctrl && SDL_HasClipboardText()) {
        char *value = SDL_GetClipboardText();
        if (value && !strpbrk(value, "\r\n"))
            ui_text(a, value);
        SDL_free(value);
    }
}

void ui_key(App *a, const SDL_KeyboardEvent *event)
{
    SDL_Keycode sym = event->keysym.sym;
    SDL_Scancode sc = event->keysym.scancode;
    bool ctrl = event->keysym.mod & KMOD_CTRL;
    if (event->type==SDL_KEYDOWN && !event->repeat && ctrl &&
        (event->keysym.mod & KMOD_SHIFT) && sym==SDLK_s) {
        if (!sample_share_open("sampler")) app_status(a,"COULD NOT OPEN SAMPLE SEND");
        return;
    }
    if (event->type == SDL_KEYUP) {
        if (a->key_pad[sc] >= 0)
            jb_release(&a->engine, a->key_pad[sc], a->key_note[sc]);
        a->key_pad[sc] = -1;
        return;
    }
    if (a->group_picker) {
        if (sym == SDLK_ESCAPE || sym == SDLK_RETURN) {
            a->group_picker = false;
            a->dirty = true;
        }
        return;
    }
    if (a->fx_editor.open) {
        a->dirty = true;
        step_fx_key(a, sym, ctrl);
        return;
    }
    if (a->roll_menu_open) {
        a->roll_menu_open = false;
        a->dirty = true;
        if (sym == SDLK_ESCAPE)
            return;
    }
    a->roll_pressed = a->roll_box = false;
    if (a->roll_field != ROLL_FIELD_NONE) {
        roll_input_key(a, sym, ctrl);
        return;
    }
    if (event->repeat && !(a->dialog && (sym == SDLK_BACKSPACE || sym == SDLK_DELETE ||
        sym == SDLK_LEFT || sym == SDLK_RIGHT)))
        return;
    a->dirty = true;
    if (a->waveform_menu_open) {
        a->waveform_menu_open = false;
        if (sym == SDLK_ESCAPE)
            return;
    }
    if (a->panel) {
        face_key(a, event);
        return;
    }
    if (a->dialog) {
        dialog_key(a, sym, ctrl, (event->keysym.mod & KMOD_SHIFT) != 0);
        return;
    }
    if (a->settings) {
        if (sym == SDLK_ESCAPE || sym == SDLK_RETURN)
            a->settings = false;
        return;
    }
    if (ctrl) {
        if (sym == SDLK_t)
            app_send_to_tape(a, a->page == ARRANGE, a->page == SAMPLE ? a->pad : -1);
        else if (sym == SDLK_n)
            app_new_project(a);
        else if (sym == SDLK_o)
            app_open_dialog(a, OPEN_PROJECT);
        else if (sym == SDLK_s)
            app_open_dialog(a, SAVE_PROJECT);
        else if (sym == SDLK_i)
            app_open_dialog(a, IMPORT);
        else if (sym == SDLK_e)
            app_open_dialog(a, a->page == ARRANGE ? EXPORT_SONG : a->page == SAMPLE ? EXPORT_PAD : EXPORT_PATTERN);
        return;
    }
    if (a->page == PIANO && a->mod_view && sym == SDLK_ESCAPE) {
        a->mod_view = false;
        return;
    }
    if (a->page == PIANO && !a->mod_view && (sym == SDLK_DELETE || sym == SDLK_BACKSPACE)) {
        delete_roll_selection(a, &a->engine.project.patterns[a->pattern]);
        return;
    }
    if (sym == SDLK_SPACE) {
        transport(a);
        return;
    }
    if (sym == SDLK_ESCAPE) {
        app_stop(a);
        return;
    }
    if (sym == SDLK_TAB) {
        a->chromatic = !a->chromatic;
        return;
    }
    int pad = a->pad, key = -1;
    if (a->chromatic) {
        for (size_t i = 0; i < sizeof chromatic_keys / sizeof *chromatic_keys; i++)
            if (sc == chromatic_keys[i])
                key = octave_root(a) + (int)i;
    } else if (sym > 0 && sym < 128) {
        const char *mapped = strchr(pad_keys, toupper((int)sym));
        if (mapped) {
            pad = a->pad = a->pad / 16 * 16 + (int)(mapped - pad_keys);
            key = a->engine.project.pads[pad].root;
        }
    }
    if (key >= 0) {
        a->key_pad[sc] = pad;
        a->key_note[sc] = key;
        app_trigger(a, pad, key);
    }
}
