#include "face.h"

#include <stdio.h>

enum {
    SILVER = 0xbeb8a8, PLATE_INK = 0x252321, RECESS = 0x171619,
    RED_PRINT = 0xa5232b, LIGHT_PRINT = 0xded8ca
};

typedef enum {
    OPEN_EDIT, OPEN_PIANO, OPEN_SONG, OPEN_MIX, OPEN_IMPORT, OPEN_INPUT,
    CHOOSE_PATTERN, PLAY_PATTERN, STOP_PATTERN, TAP_TEMPO, LIVE_NOTES,
    PAD_GATE, PAD_LOOP, PAD_REVERSE, TEMPO_DOWN, TEMPO_UP, CHOOSE_202,
    CLEAR_SAMPLE, RECORD_SAMPLE, RESAMPLE_MIX, MARK_SAMPLE, HOLD_SAMPLE
} PanelAction;

typedef struct {
    SDL_Rect area;
    const char *label;
    PanelAction action;
    bool dark;
} PanelButton;

static const PanelButton buttons[] = {
    {{48, 321, 63, 28}, "EDIT", OPEN_EDIT, false},
    {{121, 321, 63, 28}, "PIANO", OPEN_PIANO, false},
    {{194, 321, 63, 28}, "SONG", OPEN_SONG, false},
    {{267, 321, 63, 28}, "MIX", OPEN_MIX, false},
    {{340, 321, 68, 28}, "IMPORT", OPEN_IMPORT, false},

    {{48, 363, 81, 29}, "PATT SELECT", CHOOSE_PATTERN, true},
    {{136, 363, 49, 29}, "PLAY", PLAY_PATTERN, false},
    {{192, 363, 49, 29}, "STOP", STOP_PATTERN, false},
    {{248, 363, 49, 29}, "TAP", TAP_TEMPO, false},
    {{304, 363, 49, 29}, "LIVE", LIVE_NOTES, false},

    {{48, 409, 65, 25}, "GATE", PAD_GATE, false},
    {{120, 409, 65, 25}, "LOOP", PAD_LOOP, false},
    {{192, 409, 70, 25}, "REVERSE", PAD_REVERSE, false},
    {{275, 409, 27, 25}, "-", TEMPO_DOWN, false},
    {{307, 409, 27, 25}, "+", TEMPO_UP, false},
    {{347, 409, 61, 25}, "DARK", CHOOSE_202, true},

    {{48, 452, 40, 28}, "DEL", CLEAR_SAMPLE, false},
    {{93, 452, 40, 28}, "REC", RECORD_SAMPLE, false},
    {{138, 452, 68, 28}, "RESAMPLE", RESAMPLE_MIX, false},
    {{211, 452, 47, 28}, "MARK", MARK_SAMPLE, false},

    {{338, 493, 70, 54}, "HOLD", HOLD_SAMPLE, false},
    {{338, 564, 70, 54}, "SOURCE", OPEN_INPUT, true}
};

static const int knob_x[] = {89, 181, 273, 365};
static const char *knob_names[] = {"VOLUME", "CTRL 1", "CTRL 2", "CTRL 3"};
static const char *knob_functions[] = {"MASTER", "LOW PASS", "HIGH PASS", "FX VALUE"};
static const FaceEffect effects[] = {FX_LOW, FX_PITCH, FX_DELAY, FX_CRUSH, FX_RING, FX_HIGH};
static const char *effect_names[] = {"LOW PASS", "PITCH", "DELAY", "CRUSH", "RING", "HIGH PASS"};

static bool contains(SDL_Rect area, int x, int y)
{
    return face_hit(x, y, area.x, area.y, area.w, area.h);
}

static SDL_Rect effect_area(int index)
{
    return (SDL_Rect){194 + index % 3 * 69, 183 + index / 3 * 32, 62, 26};
}

static SDL_Rect bank_area(int index)
{
    return (SDL_Rect){267 + index * 36, 452, 33, 28};
}

static SDL_Rect pad_area(int index)
{
    return (SDL_Rect){48 + index % 4 * 72, 493 + index / 4 * 71, 65, 54};
}

static void face303_body(App *a)
{
    face_color(a, 0x121214);
    SDL_RenderClear(a->renderer);
    face_rect(a, 18, 15, 422, 642, 0x0b0c0d);
    face_gradient(a, 14, 11, 426, 643, 0x404043, 0x232426);
    face_line(a, 20, 12, 436, 12, 0x646469);
    face_line(a, 15, 18, 15, 640, 0x626369);
    face_rect(a, 32, 29, 392, 615, 0x65605a);
    face_gradient(a, 34, 31, 388, 611, 0xd1ccbe, SILVER);
    face_line(a, 35, 31, 420, 31, 0xe4dfce);
    face_line(a, 36, 641, 420, 641, 0x9e9584);
    face_label(a, 48, 39, JB_APP_NAME, 3, PLATE_INK);
    face_rect(a, 50, 67, 356, 224, RECESS);
}

static void face303_effects(App *a)
{
    const Project *project = &a->engine.project;
    float values[] = {project->master, project->filter, project->highpass, face_control_value(a, a->fx)};
    for (int i = 0; i < 4; i++) {
        int x = knob_x[i];
        face_label(a, x - 20, 73, knob_names[i], 1, LIGHT_PRINT);
        face_knob(a, x, 118, values[i]);
        face_label(a, x - 25, 158, knob_functions[i], 1, LIGHT_PRINT);
    }
    face_line(a, 56, 174, 400, 174, 0x7b3536);
    face_label(a, 61, 176, "BPM", 1, LIGHT_PRINT);
    face_rect(a, 57, 184, 125, 62, 0x251312);
    face_digits(a, 67, 193, project->bpm);
    for (int i = 0; i < 6; i++) {
        SDL_Rect r = effect_area(i);
        face_keycap(a, r.x, r.y, r.w, r.h, effect_names[i], true, a->fx == (int)effects[i]);
    }
    face_line(a, 56, 254, 400, 254, 0x4f4542);
    if (a->capture) {
        face_label(a, 61, 270, "INPUT", 1, LIGHT_PRINT);
        for (int i = 0; i < 8; i++)
            face_rect(a, 103 + i * 12, 270, 8, 6, a->input_peak > i * 4096 ? 0xf16350 : 0x46302f);
    } else {
        const char *mode = a->face_patterns ? "PATTERN SELECT" : "SAMPLE PADS";
        face_label(a, 61, 270, mode, 1, LIGHT_PRINT);
    }
}

static bool button_is_on(const App *a, PanelAction action)
{
    const Pad *p = &a->engine.project.pads[a->pad];
    switch (action) {
    case CHOOSE_PATTERN: return a->face_patterns;
    case PLAY_PATTERN: return a->is_playing;
    case LIVE_NOTES: return a->sequence_record;
    case PAD_GATE: return p->gated;
    case PAD_LOOP: return p->loop;
    case PAD_REVERSE: return p->reverse;
    case RECORD_SAMPLE: return a->capture != 0;
    case RESAMPLE_MIX: return a->resampling;
    case HOLD_SAMPLE: return a->hold;
    default: return false;
    }
}

static void face303_pads(App *a)
{
    face_label(a, 48, 306, "EDITOR", 1, RED_PRINT);
    face_line(a, 48, 357, 408, 357, RED_PRINT);
    face_line(a, 48, 399, 408, 399, RED_PRINT);
    face_label(a, 48, 443, "SAMPLING", 1, RED_PRINT);
    face_label(a, 272, 443, "BANK", 1, RED_PRINT);
    face_line(a, 48, 486, 408, 486, 0x847d71);
    for (size_t i = 0; i < sizeof buttons / sizeof *buttons; i++) {
        const PanelButton *b = &buttons[i];
        SDL_Rect r = b->area;
        face_keycap(a, r.x, r.y, r.w, r.h, b->label, !b->dark, button_is_on(a, b->action));
    }
    for (int i = 0; i < 4; i++) {
        SDL_Rect r = bank_area(i);
        char label[] = {(char)('A' + i), 0};
        face_keycap(a, r.x, r.y, r.w, r.h, label, true, i == a->pad / 8);
    }
    for (int i = 0; i < 8; i++) {
        SDL_Rect r = pad_area(i);
        int index = a->pad / 8 * 8 + i;
        const Pad *pad = &a->engine.project.pads[index];
        bool selected = a->face_patterns ? a->pattern == i : a->pad == index;
        bool lit = a->face_patterns ? a->is_playing && a->playing_pattern == i :
            (a->lit_pads & (UINT32_C(1) << index)) != 0;
        face_keycap(a, r.x, r.y, r.w, r.h, "", true, lit);
        char number[] = {(char)('1' + i), 0};
        face_label(a, r.x + 23, r.y + 8, number, 4, PLATE_INK);
        if (selected)
            face_rect(a, r.x + 4, r.y + 4, 5, 4, RED_PRINT);
        if (a->face_patterns) {
            if (a->engine.project.patterns[i].count)
                face_label(a, r.x + 8, r.y + 42, "PATTERN", 1, PLATE_INK);
        } else if (pad->pcm) {
            ui_draw_text(a, r.x + 5, r.y + 42, pad->name, 1, PLATE_INK, 9);
        }
    }
    ui_draw_text(a, 20, 666, a->status, 1, LIGHT_PRINT, 69);
}

void face303_draw(App *a)
{
    face303_body(a);
    face303_effects(a);
    face303_pads(a);
}

static void press_button(App *a, PanelAction action)
{
    Pad *pad = &a->engine.project.pads[a->pad];
    switch (action) {
    case OPEN_EDIT: case MARK_SAMPLE: face_show_editor(a, SAMPLE); break;
    case OPEN_PIANO: face_show_editor(a, PIANO); break;
    case OPEN_SONG: face_show_editor(a, ARRANGE); break;
    case OPEN_MIX: face_show_editor(a, MIX); break;
    case OPEN_IMPORT: face_file_action(a, IMPORT); break;
    case OPEN_INPUT:
        face_show_editor(a, SAMPLE);
        a->settings = true;
        break;
    case CHOOSE_PATTERN:
        a->face_patterns = !a->face_patterns;
        app_status(a, a->face_patterns ? "TAP A PAD TO SELECT A PATTERN" : "TAP A PAD TO PLAY ITS SAMPLE");
        break;
    case PLAY_PATTERN: face_play(a); break;
    case STOP_PATTERN: app_stop(a); break;
    case TAP_TEMPO: face_tap(a); break;
    case LIVE_NOTES:
        a->face_patterns = false;
        a->sequence_record = !a->sequence_record;
        if (a->sequence_record && !a->engine.playing)
            app_play(a, a->pattern, false);
        break;
    case PAD_GATE: pad->gated = !pad->gated; break;
    case PAD_LOOP: pad->loop = !pad->loop; break;
    case PAD_REVERSE: pad->reverse = !pad->reverse; break;
    case TEMPO_DOWN: face_change_bpm(&a->engine.project, -1); break;
    case TEMPO_UP: face_change_bpm(&a->engine.project, 1); break;
    case CHOOSE_202: app_choose_panel(a, PANEL_202); break;
    case CLEAR_SAMPLE: face_clear_pad(a); break;
    case RECORD_SAMPLE: app_record(a); break;
    case RESAMPLE_MIX: app_resample(a); break;
    case HOLD_SAMPLE: face_toggle_hold(a); break;
    }
}

void face303_down(App *a, int x, int y, Uint8 button)
{
    for (int i = 0; i < 8; i++) {
        if (!contains(pad_area(i), x, y))
            continue;
        if (a->face_patterns) {
            if (button == SDL_BUTTON_LEFT)
                face_select_pattern(a, i);
        } else {
            face_pad(a, i, button == SDL_BUTTON_LEFT);
        }
        return;
    }
    if (button != SDL_BUTTON_LEFT)
        return;
    for (size_t i = 0; i < sizeof buttons / sizeof *buttons; i++) {
        if (contains(buttons[i].area, x, y)) {
            if (buttons[i].action == TEMPO_DOWN || buttons[i].action == TEMPO_UP) {
                SDL_Rect area = buttons[i].area;
                hold_repeat_hit(&a->repeat, x, y, area.x, area.y, area.w, area.h);
            }
            press_button(a, buttons[i].action);
            return;
        }
    }
    for (int i = 0; i < 4; i++) {
        if (contains(bank_area(i), x, y)) {
            a->pad = i * 8 + a->pad % 8;
            return;
        }
    }
    for (int i = 0; i < 6; i++) {
        if (contains(effect_area(i), x, y)) {
            a->fx = effects[i];
            return;
        }
    }
    for (int i = 0; i < 4; i++) {
        if (face_hit(x, y, knob_x[i] - 38, 83, 77, 71)) {
            FaceEffect effect = i == 1 ? FX_LOW : i == 2 ? FX_HIGH : a->fx;
            face_begin_dial(a, y, i == 0, effect);
            return;
        }
    }
}
