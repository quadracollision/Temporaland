#define _POSIX_C_SOURCE 200809L
#include "acid_app.h"
#include "bitmap.h"
#include "sample_share.h"
#include "hold_repeat.h"
#include "mobile.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { WAVE_X = 10, WAVE_Y = 83, WAVE_H = 39, STEP_X = 66, STEP_W = 20,
    NOTE_Y = 173, ACCENT_Y = 196, SLIDE_Y = 215, CONTROL_SPACING = 64, CONTROL_WIDTH = 60 };
enum { PAGE_Y = 263, PAGE_LENGTH_X = 48, PAGE_LENGTH_W = 80,
    PAGE_NEXT_X = 132, PAGE_NEXT_W = 30, PAGE_VIEW_X = 166, PAGE_VIEW_W = 35,
    AUTO_REC_X = 328, AUTO_CLEAR_X = 360, AUTO_BUTTON_W = 30 };
enum { PROJECT_OPEN_X = 151, PROJECT_OPEN_W = 42, PROJECT_SAVE_X = 195, PROJECT_SAVE_W = 36,
    PROJECT_Y = 5, PROJECT_BUTTON_H = 19 };
enum { PAGE_PLAY_X = 257, PAGE_PLAY_Y = 282, PAGE_PLAY_W = 87 };
enum { PAGE_LIST_Y = 44, PAGE_ROW_H = 24, PAGE_ARROW_Y = 246,
    PAGE_VIEW_COPY_X = 235, PAGE_VIEW_COPY_W = 72, PAGE_VIEW_DELETE_X = 313, PAGE_VIEW_DELETE_W = 77 };
enum { CLEAR_ALL_X = 195, CLEAR_ALL_W = 58, FOOTER_Y = 282 };
enum { WAVE_MENU_W = 161, WAVE_MENU_ROW = 19, WAVE_MENU_ROWS = 8 };
enum { SLICE_MENU_W = 90, SLICE_MENU_ROW = 17, SLICE_MENU_ROWS = 9, MARKER_DRAG_DISTANCE = 3 };
enum { SAMPLE_ACTION_Y = 59, SAMPLE_ACTION_H = 19, AUDITION_X = 160, AUDITION_W = 108,
    INPUT_X = 334, INPUT_W = 56, INPUT_MENU_X = 204, INPUT_MENU_Y = 81, INPUT_MENU_W = 186,
    INPUT_MENU_H = 44, INPUT_MENU_BUTTON_Y = 102 };
enum { TRANSPOSE_MENU_X = 150, TRANSPOSE_MENU_Y = 95, TRANSPOSE_MENU_W = 240, TRANSPOSE_MENU_H = 142,
    TRANSPOSE_AMOUNT_Y = TRANSPOSE_MENU_Y + 18, TRANSPOSE_SCOPE_Y = TRANSPOSE_MENU_Y + 99, TRANSPOSE_ROW_H = 21 };
static const int transpose_amounts[] = {12, 1, 2};
static const char *const transpose_labels[] = {"OCTAVE (12 ST)", "HALF STEP (1 ST)", "WHOLE STEP (2 ST)"};
typedef enum {
    CASE, DARK, BLACK, LINE, TEXT, DIM, MINT, BLUE, RED, BEVEL, GRID, WAVEFORM, TRIMMED,
    SOUND_PANEL, CONTROL_PANEL, STEP_PANEL, STEP_ALT, ACCENT_PANEL, SLIDE_PANEL, COLOR_COUNT
} AcidColor;

static const struct {
    SDL_Keycode key;
    int colors[COLOR_COUNT];
} themes[] = {
    // Each row ends with the two control bands and four sequencer colors.
    {SDLK_z, {0x354764, 0x212f4b, 0x121d32, 0x4b6288,
        0xeaf0fc, 0xb5c4e2, 0xa2e6bc, 0xb9b6f4, 0xf097aa, 0x6881ac, 0x304462, 0x76e1b9, 0x597199,
        0x354764, 0x354764, 0x212f4b, 0x212f4b, 0x212f4b, 0x212f4b}},
    {SDLK_x, {0x49243b, 0x280f2b, 0x160a20, 0x784158,
        0xffecc1, 0xe7bbc9, 0xffc348, 0xf694ff, 0xff806b, 0xb46a80, 0x59304d, 0xffad44, 0xa86a6f,
        0x1e5350, 0x752e29, 0x2e2257, 0x453d70, 0x454619, 0x25364b}},
    {SDLK_c, {0x254833, 0x132b24, 0x081a1a, 0x426444,
        0xf0ffdc, 0xc3e1b6, 0xd8fd5e, 0x6ef4d8, 0xffa495, 0x6e9257, 0x31503b, 0xbafb72, 0x629269,
        0x254833, 0x49334f, 0x192d40, 0x233951, 0x46362e, 0x164640}},
    {SDLK_v, {0x323451, 0x1b1830, 0x0e1020, 0x594771,
        0xf5edff, 0xc7c7e4, 0x80fbd1, 0xd6afff, 0xff859b, 0x8179b1, 0x393a59, 0x9dfbdd, 0x6785aa,
        0x49304e, 0x314333, 0x222545, 0x302750, 0x553b24, 0x223a4c}},
    {SDLK_b, {0x592548, 0x37142c, 0x211025, 0x7a3454,
        0xffedf8, 0xffb6d3, 0xd0fb74, 0xff8dc8, 0xff9d74, 0xac5c89, 0x5a2850, 0xd0f67d, 0xa56c88,
        0x224362, 0x546021, 0x5a173c, 0x47213d, 0x6d392c, 0x1e4d4d}},
    {SDLK_n, {0xd8ebf3, 0xeaf8ff, 0xf7fcff, 0xc0ddea,
        0x162b42, 0x3a536c, 0x095d74, 0x534491, 0x92295a, 0x849db7, 0xb5cedf, 0x096376, 0x60889e,
        0xcce4f1, 0xecd8ff, 0xdef4ed, 0xcde9df, 0xffdfcb, 0xcfdff8}},
    {SDLK_m, {0xf2cbad, 0xffe7ca, 0xfff4df, 0xe8b39d,
        0x2f2237, 0x674257, 0x106655, 0x433d88, 0x9d3048, 0xa96b75, 0xd6a08d, 0x137062, 0x9a6869,
        0xffb6ab, 0xbed9a4, 0xf3d897, 0xffe9ae, 0xc7c4ef, 0xadcfd5}},
    {SDLK_COMMA, {0x193947, 0x102630, 0x07141f, 0x296071,
        0xdff9ff, 0xa7d7e3, 0x51eec9, 0xf1be6e, 0xfa9faa, 0x43868a, 0x2a5260, 0x51f3c6, 0x428895,
        0x194957, 0x542f37, 0x18323e, 0x234a53, 0x393457, 0x4e4226}},
    {SDLK_PERIOD, {0x353746, 0x21232e, 0x11131a, 0x505466,
        0xf2f5ff, 0xc2c8de, 0xdbe8fd, 0xb1bffa, 0xff947d, 0x81889d, 0x424655, 0xd0dcf4, 0x7d879e,
        0x38373f, 0x454348, 0x282c35, 0x3a414e, 0x493b44, 0x233e43}},
    {SDLK_SLASH, {0x39382a, 0x24281a, 0x12160e, 0x505633,
        0xf8fbe9, 0xdaddb5, 0xcbff42, 0xf2a6ff, 0xff7e92, 0x818a58, 0x3d4c2f, 0xbcf44d, 0x798f4c,
        0x53422e, 0x56395f, 0x183f43, 0x274d50, 0x612e42, 0x323747}},
};
enum { DRAG_NONE = -1, DRAG_LEVEL = ACID_CONTROLS, DRAG_START, DRAG_END, DRAG_MARKER, DRAG_NEW_MARKER };

static const char *const keys[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const controls[] = {"CUTOFF", "RES", "ENV", "DECAY", "GLIDE", "ACCENT"};
static const char *const sample_end_labels[] = {
    [ACID_END_STOP] = "STEP STOP", [ACID_END_LOOP] = "STEP LOOP", [ACID_END_CONTINUE] = "STEP THRU"
};
static const char *const wave_view_labels[] = {"WAVEFORM", "LIVE LINE", "LIVE SPECTROGRAM"};
enum { FX_ROWS = 8 };
enum { FX_CONTROL_X = 10, FX_TITLE_Y = 36, FX_TITLE_H = 22, FX_CELL_W = 95, FX_CELL_H = 66,
    FX_COLUMNS = 4, FX_CONTROL_ROWS = 3, FX_VISIBLE_CONTROLS = FX_COLUMNS * FX_CONTROL_ROWS,
    FX_OPTION_ROW = 18 };
enum { LEVEL_X = 215, LEVEL_W = 102 };

static int theme_index(SDL_Keycode key)
{
    for (unsigned i = 0; i < SDL_arraysize(themes); i++)
        if (themes[i].key == key)
            return (int)i;
    return -1;
}

static bool theme_file(char *path, size_t size)
{
    char *folder = SDL_GetPrefPath("Temporaman", "TemporAcid");
    if (!folder)
        return false;
    int length = snprintf(path, size, "%stheme", folder);
    SDL_free(folder);
    return length > 0 && (size_t)length < size;
}

static void load_theme(AcidApp *a)
{
    char path[4096];
    if (!theme_file(path, sizeof path))
        return;
    FILE *input = fopen(path, "rb");
    if (input) {
        int saved = theme_index(fgetc(input));
        if (saved >= 0) {
            int sound = theme_index(fgetc(input));
            int sequence = theme_index(fgetc(input));
            a->theme = (unsigned)saved;
            a->sound_theme = sound < 0 ? a->theme : (unsigned)sound;
            a->sequence_theme = sequence < 0 ? a->theme : (unsigned)sequence;
        }
        fclose(input);
    }
}

static bool save_theme(const AcidApp *a)
{
    char path[4096], temporary[4112];
    if (!theme_file(path, sizeof path))
        return false;
    snprintf(temporary, sizeof temporary, "%s.XXXXXX", path);
    int fd = mkstemp(temporary);
    if (fd < 0)
        return false;
    char keys[] = {(char)themes[a->theme].key, (char)themes[a->sound_theme].key,
        (char)themes[a->sequence_theme].key};
    bool wrote = write(fd, keys, sizeof keys) == (ssize_t)sizeof keys;
    bool closed = close(fd) == 0;
    if (wrote && closed && rename(temporary, path) == 0)
        return true;
    unlink(temporary);
    return false;
}

static void mix_theme(AcidApp *a)
{
    // Mix compatible dark panels so each random combination retains legible text.
    const unsigned dark[] = {0, 1, 2, 3, 4, 7, 8, 9};
    const unsigned count = SDL_arraysize(dark);
    unsigned base = (unsigned)rand() % count;
    unsigned sound = 1 + (unsigned)rand() % (count - 1);
    unsigned sequence = 1 + (unsigned)rand() % (count - 2);
    if (sequence >= sound)
        sequence++;
    unsigned sound_theme = dark[(base + sound) % count], sequence_theme = dark[(base + sequence) % count];
    if (a->theme == dark[base] && a->sound_theme == sound_theme && a->sequence_theme == sequence_theme) {
        unsigned swap = sound_theme;
        sound_theme = sequence_theme;
        sequence_theme = swap;
    }
    a->theme = dark[base];
    a->sound_theme = sound_theme;
    a->sequence_theme = sequence_theme;
}

static void render_color(AcidApp *a, AcidColor color)
{
    unsigned theme = color >= STEP_PANEL ? a->sequence_theme : color >= SOUND_PANEL ? a->sound_theme : a->theme;
    int rgb = themes[theme].colors[color];
    SDL_SetRenderDrawColor(a->renderer, rgb >> 16, (rgb >> 8) & 255, rgb & 255, 255);
}

static uint32_t blend_rgb(uint32_t from, uint32_t to, int amount)
{
    uint32_t color = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        int first = (from >> shift) & 255, last = (to >> shift) & 255;
        color |= (uint32_t)(first + (last - first) * amount / 255) << shift;
    }
    return color;
}

static int wordmark_coverage(const SDL_Surface *art, int x, int y)
{
    if (x < 0 || x >= art->w || y < 0 || y >= art->h)
        return 0;
    const uint32_t *row = (const uint32_t *)((const char *)art->pixels + y * art->pitch);
    return row[x] & 255u;
}

static uint32_t outlined_wordmark(const SDL_Surface *art, int x, int y, uint32_t fill,
                                 uint32_t inner, uint32_t outer)
{
    int coverage = wordmark_coverage(art, x, y);
    int inner_edge = coverage, outer_edge = coverage;
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            int distance = dx * dx + dy * dy;
            if (distance > 5)
                continue;
            int neighbor = wordmark_coverage(art, x + dx, y + dy);
            if (distance <= 1)
                inner_edge = SDL_max(inner_edge, neighbor);
            outer_edge = SDL_max(outer_edge, distance == 5 ? neighbor * 3 / 4 : neighbor);
        }
    }
    if (!outer_edge)
        return 0;
    uint32_t strokes = blend_rgb(outer, inner, inner_edge * 255 / outer_edge);
    uint32_t color = blend_rgb(strokes, fill, coverage * 255 / outer_edge);
    return (uint32_t)outer_edge << 24 | color;
}

static SDL_Texture *colored_brand(AcidApp *a, const SDL_Surface *art, bool logo)
{
    if (!art)
        return NULL;
    int height = art->h + (logo ? 0 : 2);
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, art->w, height, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!surface)
        return NULL;
    uint32_t first = themes[a->sound_theme].colors[MINT], last = themes[a->sequence_theme].colors[BLUE];
    uint32_t face = blend_rgb(first, 0xffffff, 92), paper = blend_rgb(last, 0xffffff, 65);
    uint32_t outline = blend_rgb(themes[a->theme].colors[BLACK], 0x120e1b, 210);
    uint32_t outer = blend_rgb(first, 0xffffff, 195);
    for (int y = 0; y < height; y++) {
        uint32_t *target = (uint32_t *)((char *)surface->pixels + y * surface->pitch);
        for (int x = 0; x < art->w; x++) {
            if (logo) {
                const uint32_t *source = (const uint32_t *)((const char *)art->pixels + y * art->pitch);
                uint32_t pixel = source[x];
                int red = (pixel >> 16) & 255, green = (pixel >> 8) & 255, blue = pixel & 255;
                uint32_t fill = red > blue + 40 ? face : paper;
                int light = SDL_max(red, SDL_max(green, blue));
                target[x] = (pixel & 0xff000000u) | blend_rgb(outline, fill, SDL_clamp((light - 80) * 2, 0, 255));
            } else {
                int amount = (x + y) * 255 / (art->w + height - 2);
                target[x] = outlined_wordmark(art, x, y - 1, blend_rgb(first, last, amount), outline, outer);
            }
        }
    }
    SDL_Texture *texture = SDL_CreateTextureFromSurface(a->renderer, surface);
    SDL_FreeSurface(surface);
    if (texture)
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    return texture;
}

static void update_brand(AcidApp *a)
{
    SDL_DestroyTexture(a->logo_texture);
    SDL_DestroyTexture(a->wordmark_texture);
    a->logo_texture = colored_brand(a, a->logo_art, true);
    a->wordmark_texture = colored_brand(a, a->wordmark_art, false);
}

static void box(AcidApp *a, int x, int y, int w, int h, AcidColor color)
{
    SDL_Rect rect = {x, y, w, h};
    render_color(a, color);
    SDL_RenderFillRect(a->renderer, &rect);
}

static void draw_text(AcidApp *a, int x, int y, const char *value, int scale, AcidColor color, int limit)
{
    jb_text(a->renderer, x, y, value, scale, themes[a->theme].colors[color], limit);
}

static void draw_title(AcidApp *a, const char *fallback)
{
    int x = 10;
    if (a->logo_texture) {
        SDL_Rect logo = {6, 2, 22, 22};
        SDL_RenderCopy(a->renderer, a->logo_texture, NULL, &logo);
        x = 30;
    }
    if (a->wordmark_texture && !fallback) {
        SDL_Rect title = {x, 0, 116, 28};
        SDL_RenderCopy(a->renderer, a->wordmark_texture, NULL, &title);
    } else {
        draw_text(a, x, 8, fallback ? fallback : "temporacid", 2, TEXT, 20);
    }
}

static void text(AcidApp *a, int x, int y, const char *value, AcidColor color)
{
    draw_text(a, x, y, value, 1, color, (ACID_WIDTH - x) / 6);
}

static void button(AcidApp *a, int x, int y, int w, int h, const char *label, AcidColor color)
{
    box(a, x, y, w, h, color);
    bool active = color == MINT || color == BLUE || color == RED;
    if (color != BLACK) {
        AcidColor top = active ? TEXT : BEVEL;
        box(a, x, y, w, 1, top);
        box(a, x, y + 1, 1, h - 2, top);
        box(a, x, y + h - 1, w, 1, BLACK);
        box(a, x + w - 1, y + 1, 1, h - 2, BLACK);
    }
    int chars = SDL_min((int)strlen(label), w / 6);
    draw_text(a, x + (w - chars * 6) / 2, y + (h - 7) / 2,
        label, 1, active ? BLACK : TEXT, chars);
}

static bool hit(int x, int y, int left, int top, int w, int h)
{
    return x >= left && x < left + w && y >= top && y < top + h;
}

static void note_name(char *label, int key)
{
    key = SDL_max(12, SDL_min(119, key));
    snprintf(label, 8, "%s%c", keys[key % 12], '0' + key / 12 - 1);
}

static int limit(int value, int low, int high)
{
    return SDL_max(low, SDL_min(high, value));
}

static int control_x(int index)
{
    return 10 + index * CONTROL_SPACING;
}

static int step_number(const AcidPatch *patch, int index)
{
    return acid_page_offset(patch, index / ACID_PAGE_STEPS) + index % ACID_PAGE_STEPS + 1;
}

static void slider(AcidApp *a, int x, int y, int w, const char *title, float value)
{
    text(a, x, y, title, DIM);
    box(a, x, y + 10, w, 9, BLACK);
    box(a, x + 1, y + 12, (int)((w - 2) * value), 5, LINE);
    box(a, x, y + 18, w, 1, BEVEL);
    box(a, x + 1 + (int)((w - 5) * value), y + 10, 4, 8, MINT);
}

static int wave_edge(const AcidApp *a, uint32_t frame)
{
    return (int)SDL_clamp(acid_wave_pixel(a, frame), 0, WAVE_W);
}

static int wave_handle(const AcidApp *a, uint32_t frame)
{
    int64_t pixel = acid_wave_pixel(a, frame);
    return pixel < 0 || pixel > WAVE_W ? -1 : SDL_min((int)pixel, WAVE_W - 1);
}

static int wave_marker_at(const AcidApp *a, const AcidPatch *patch, int x, int distance)
{
    int marker = -1;
    for (unsigned i = 0; i < patch->marker_count; i++) {
        int handle = wave_handle(a, patch->markers[i]);
        if (handle >= 0 && abs(x - WAVE_X - handle) < distance) {
            marker = (int)i;
            distance = abs(x - WAVE_X - handle);
        }
    }
    return marker;
}

static void draw_wave_menu(AcidApp *a, const AcidPatch *patch)
{
    int x = a->wave_menu_x, y = a->wave_menu_y;
    for (int row = 0; row < (int)SDL_arraysize(wave_view_labels); row++)
        button(a, x, y + row * WAVE_MENU_ROW, WAVE_MENU_W, WAVE_MENU_ROW,
            wave_view_labels[row], (AcidWaveView)row == a->wave_view ? MINT : LINE);
    if (a->wave_view == ACID_WAVE_SAMPLE && patch->sample.pcm) {
        button(a, x, y + 3 * WAVE_MENU_ROW, WAVE_MENU_W, WAVE_MENU_ROW, "ADD SLICE MARKER", LINE);
        button(a, x, y + 4 * WAVE_MENU_ROW, WAVE_MENU_W, WAVE_MENU_ROW, "REMOVE NEAREST MARKER",
            wave_marker_at(a, patch, a->wave_menu_point, WAVE_W + 1) >= 0 ? LINE : DARK);
        button(a, x, y + 5 * WAVE_MENU_ROW, WAVE_MENU_W, WAVE_MENU_ROW, "CROP TO START/END",
            patch->sample.first || patch->sample.last != patch->sample.frames ? LINE : DARK);
    }
    button(a,x,y+6*WAVE_MENU_ROW,WAVE_MENU_W,WAVE_MENU_ROW,"SEND SAMPLE...",LINE);
    button(a,x,y+7*WAVE_MENU_ROW,WAVE_MENU_W,WAVE_MENU_ROW,
        patch->clean_sample ? "CLEAN SAMPLE: ON" : "CLEAN SAMPLE: OFF",patch->clean_sample ? MINT : LINE);
}

static bool update_monitor_window(AcidApp *a)
{
    acid_lock(a);
    bool updated = a->monitor_written - a->monitor_drawn >= ACID_MONITOR_INTERVAL;
    if (updated) {
        size_t start = a->monitor_written % ACID_MONITOR_FRAMES;
        size_t first = ACID_MONITOR_FRAMES - start;
        memcpy(a->monitor_window, a->monitor_audio + start, first * sizeof(float));
        memcpy(a->monitor_window + first, a->monitor_audio, start * sizeof(float));
        a->monitor_drawn = a->monitor_written;
    }
    acid_unlock(a);
    return updated;
}

static void draw_monitor(AcidApp *a)
{
    bool updated = update_monitor_window(a);
    if (a->wave_view == ACID_WAVE_LINE) {
        int mid = WAVE_Y + WAVE_H / 2;
        box(a, WAVE_X, WAVE_Y, WAVE_W, WAVE_H, BLACK);
        box(a, WAVE_X, mid, WAVE_W, 1, GRID);
        SDL_Point line[WAVE_W];
        for (int x = 0; x < WAVE_W; x++) {
            float value = a->monitor_window[x * (ACID_MONITOR_FRAMES - 1) / (WAVE_W - 1)];
            line[x] = (SDL_Point){WAVE_X + x,
                mid - lroundf(SDL_clamp(value, -1.f, 1.f) * (WAVE_H / 2 - 1))};
        }
        render_color(a, WAVEFORM);
        SDL_RenderDrawLines(a->renderer, line, WAVE_W);
        return;
    }
    if (updated) {
        uint8_t bands[ACID_MONITOR_BANDS];
        acid_monitor_spectrum(a->monitor_window, bands);
        for (int row = 0; row < ACID_MONITOR_BANDS; row++) {
            memmove(a->spectrum[row], a->spectrum[row] + 1, ACID_MONITOR_COLUMNS - 1);
            a->spectrum[row][ACID_MONITOR_COLUMNS - 1] = bands[ACID_MONITOR_BANDS - 1 - row];
        }
    }
    uint32_t ramp[256];
    int low = themes[a->theme].colors[BLACK], high = themes[a->theme].colors[WAVEFORM];
    for (int i = 0; i < 256; i++) {
        ramp[i] = 0xff000000u | blend_rgb(low, high, i);
    }
    uint32_t pixels[ACID_MONITOR_BANDS][ACID_MONITOR_COLUMNS];
    for (int row = 0; row < ACID_MONITOR_BANDS; row++)
        for (int column = 0; column < ACID_MONITOR_COLUMNS; column++)
            pixels[row][column] = ramp[a->spectrum[row][column]];
    SDL_UpdateTexture(a->spectrum_texture, NULL, pixels, sizeof pixels[0]);
    SDL_Rect rect = {WAVE_X, WAVE_Y, WAVE_W, WAVE_H};
    SDL_RenderCopy(a->renderer, a->spectrum_texture, NULL, &rect);
}

static void draw_wave(AcidApp *a, const AcidPatch *patch, double cursor)
{
    if (a->wave_view != ACID_WAVE_SAMPLE) {
        draw_monitor(a);
        return;
    }
    const Pad *sample = &patch->sample;
    box(a, WAVE_X, WAVE_Y, WAVE_W, WAVE_H, BLACK);
    if (!sample->pcm) {
        text(a, 18, 98, "DROP A WAV OR MP3, IMPORT, OR RECORD", DIM);
        return;
    }
    int first = wave_edge(a, sample->first);
    int end = wave_edge(a, sample->last);
    box(a, WAVE_X + first, WAVE_Y, end - first, WAVE_H, DARK);
    unsigned slice = a->slice_preview;
    if (slice) {
        Pad selection = acid_slice_sample(patch, slice);
        int left = wave_edge(a, selection.first);
        int right = wave_edge(a, selection.last);
        if (right > left) {
            box(a, WAVE_X + left, WAVE_Y, right - left, WAVE_H, LINE);
            box(a, WAVE_X + left, WAVE_Y, right - left, 1, BLUE);
            box(a, WAVE_X + left, WAVE_Y + WAVE_H - 1, right - left, 1, BLUE);
        }
    }
    int mid = WAVE_Y + WAVE_H / 2;
    box(a, WAVE_X, mid, WAVE_W, 1, GRID);
    for (int column = 1; column < 4; column++)
        box(a, WAVE_X + column * WAVE_W / 4, WAVE_Y, 1, WAVE_H, GRID);
    for (int x = 0; x < WAVE_W; x++) {
        int lo = a->peaks[x][0] * (WAVE_H / 2 - 1) / 32768;
        int hi = a->peaks[x][1] * (WAVE_H / 2 - 1) / 32768;
        box(a, WAVE_X + x, mid - hi, 1, hi - lo + 1, x >= first && x < end ? WAVEFORM : TRIMMED);
    }
    int trim_start = wave_handle(a, sample->first);
    int trim_end = wave_handle(a, sample->last);
    if (trim_start >= 0)
        box(a, WAVE_X + trim_start, WAVE_Y, 1, WAVE_H, TEXT);
    if (trim_end >= 0)
        box(a, WAVE_X + trim_end, WAVE_Y, 1, WAVE_H, TEXT);
    int nearest = a->wave_menu ? wave_marker_at(a, patch, a->wave_menu_point, WAVE_W + 1) : -1;
    for (unsigned i = 0; i < patch->marker_count; i++) {
        int x = wave_handle(a, patch->markers[i]);
        if (x >= 0) {
            AcidColor color = (int)i == nearest ? RED : BLUE;
            box(a, WAVE_X + x, WAVE_Y, 1, WAVE_H, color);
            int left = SDL_max(0, x - 2), right = SDL_min(WAVE_W, x + 3);
            box(a, WAVE_X + left, WAVE_Y, right - left, 4, color);
        }
    }
    if (cursor >= 0) {
        int64_t x = acid_wave_pixel(a, cursor);
        if (x >= 0 && x < WAVE_W)
            box(a, WAVE_X + (int)x, WAVE_Y + 2, 1, WAVE_H - 4, TEXT);
    }
    for (unsigned number = 1; number <= patch->marker_count + 1; number++) {
        Pad region = acid_slice_sample(patch, number);
        int left = wave_edge(a, region.first), right = wave_edge(a, region.last);
        /* Keep complete labels inside their slice, including while zoomed. */
        if (right - left < 22)
            continue;
        char label[8];
        snprintf(label, sizeof label, "S%02u", number);
        box(a, WAVE_X + left + 2, WAVE_Y + 5, 20, 9, BLACK);
        text(a, WAVE_X + left + 3, WAVE_Y + 6, label, number == slice ? TEXT : BLUE);
    }
    if (a->wave_span < sample->frames) {
        int left = (uint64_t)a->wave_start * WAVE_W / sample->frames;
        int width = (uint64_t)a->wave_span * WAVE_W / sample->frames;
        box(a, WAVE_X, WAVE_Y + WAVE_H + 1, WAVE_W, 2, BLACK);
        box(a, WAVE_X + left, WAVE_Y + WAVE_H + 1, SDL_max(1, width), 2, BLUE);
    }
}

static const FxDefinition *effect_definition(const AcidApp *a, const char *name)
{
    if (a->fx_catalog)
        for (int i = 0; i < a->fx_catalog->count; i++)
            if (!strcmp(name, a->fx_catalog->effects[i].name))
                return &a->fx_catalog->effects[i];
    return NULL;
}

static int effect_parameter(const FxDefinition *definition, const StepFx *fx)
{
    if (definition)
        for (int i = 0; i < definition->count; i++)
            if (!strcmp(fx->parameter, definition->parameters[i].name))
                return i;
    return -1;
}

static bool matches_search(const char *text, const char *query)
{
    size_t length = strlen(query);
    if (!length)
        return true;
    for (; *text; text++)
        if (!SDL_strncasecmp(text, query, length))
            return true;
    return false;
}

static int effect_matches(const AcidApp *a, const FxDefinition **results)
{
    int count = 0;
    if (a->fx_catalog)
        for (int i = 0; i < a->fx_catalog->count; i++) {
            const FxDefinition *effect = &a->fx_catalog->effects[i];
            if (matches_search(effect->label, a->fx_search) || matches_search(effect->name, a->fx_search))
                results[count++] = effect;
        }
    return count;
}

static int wave_matches(const AcidApp *a, AcidWave results[ACID_WAVES])
{
    int count = 0;
    for (AcidWave wave = ACID_OFF; wave < ACID_WAVES; wave++)
        if (matches_search(acid_wave_name(wave), a->wave_search))
            results[count++] = wave;
    return count;
}

static void draw_wave_picker(AcidApp *a, const AcidPatch *patch)
{
    box(a, 0, 0, ACID_WIDTH, 280, CASE);
    box(a, 0, 0, ACID_WIDTH, 29, DARK);
    char title[32];
    snprintf(title, sizeof title, "%c / OSC %d", 'A' + a->channel, a->wave_slot + 1);
    draw_title(a, title);
    button(a, 328, 5, 62, 19, "CLOSE", LINE);
    box(a, 10, 35, 380, 22, BLACK);
    text(a, 16, 43, a->wave_search[0] ? a->wave_search : "SEARCH OSCILLATORS", TEXT);
    AcidWave results[ACID_WAVES];
    int count = wave_matches(a, results);
    for (int row = 0; row < FX_ROWS && a->wave_offset + row < count; row++) {
        AcidWave wave = results[a->wave_offset + row];
        box(a, 10, 64 + 23 * row, 380, 21, patch->oscillators[a->wave_slot] == wave ? LINE : DARK);
        text(a, 16, 71 + 23 * row, acid_wave_name(wave), acid_wave_available(wave) ? TEXT : DIM);
    }
    if (!count)
        text(a, 16, 72, "NO MATCHING OSCILLATORS", DIM);
    button(a, 10, 254, 74, 20, "PREV", a->wave_offset ? LINE : DARK);
    button(a, 90, 254, 74, 20, "NEXT", a->wave_offset + FX_ROWS < count ? LINE : DARK);
}

static int override_index(const FxOverrides *effect, const FxParameter *parameter)
{
    for (unsigned i = 0; i < effect->count; i++)
        if (!strcmp(effect->values[i].parameter, parameter->name))
            return (int)i;
    return -1;
}

static int rack_title_rows(const AcidFxRack *rack)
{
    return rack->effect_count + (rack->effect_count < ACID_STEP_FX_SLOTS);
}

static SDL_Rect control_cell(const AcidFxRack *rack, int visible)
{
    int top = FX_TITLE_Y + rack_title_rows(rack) * FX_TITLE_H + 4;
    int height = SDL_min(FX_CELL_H, (262 - top) / FX_CONTROL_ROWS);
    return (SDL_Rect){FX_CONTROL_X + visible % FX_COLUMNS * FX_CELL_W,
        top + visible / FX_COLUMNS * height, FX_CELL_W, height};
}

static SDL_Rect option_menu(const AcidApp *a, const AcidFxRack *rack, const FxParameter *parameter)
{
    SDL_Rect cell = control_cell(rack, a->fx_dropdown - a->fx_control_page * FX_VISIBLE_CONTROLS);
    int height = FX_OPTION_ROW * parameter->option_count;
    return (SDL_Rect){cell.x + 2, SDL_min(cell.y + 46, 277 - height), FX_CELL_W - 4, height};
}

static float knob_position(const FxParameter *parameter, float value)
{
    float lo = parameter->low, hi = parameter->high;
    value = SDL_clamp(value, lo, hi);
    if (hi <= lo)
        return 0;
    return parameter->logarithmic ? logf(value / lo) / logf(hi / lo) : (value - lo) / (hi - lo);
}

static float knob_value(const FxParameter *parameter, float position)
{
    position = SDL_clamp(position, 0.f, 1.f);
    float lo = parameter->low, hi = parameter->high;
    float value = parameter->logarithmic ? lo * powf(hi / lo, position) : lo + (hi - lo) * position;
    return SDL_clamp(parameter->integer ? roundf(value) : value, lo, hi);
}

static const char *option_label(const char *option)
{
    if (!strcmp(option, "false"))
        return "Off";
    if (!strcmp(option, "true"))
        return "On";
    return option;
}

static void draw_fx_knob(AcidApp *a, int x, int y, int radius, float position, bool enabled)
{
    const float pi = 3.14159265358979323846f;
    SDL_Point ring[25];
    for (unsigned i = 0; i < SDL_arraysize(ring); i++) {
        float angle = 2.f * pi * i / (SDL_arraysize(ring) - 1);
        ring[i] = (SDL_Point){x + lroundf(radius * cosf(angle)), y + lroundf(radius * sinf(angle))};
    }
    render_color(a, enabled ? TEXT : DIM);
    SDL_RenderDrawLines(a->renderer, ring, SDL_arraysize(ring));
    float angle = pi * (.75f + 1.5f * position);
    render_color(a, enabled ? MINT : DIM);
    SDL_RenderDrawLine(a->renderer, x, y,
        x + lroundf((radius - 3) * cosf(angle)), y + lroundf((radius - 3) * sinf(angle)));
}

static void draw_fx_rack(AcidApp *a, const AcidFxRack *rack)
{
    for (unsigned slot = 0; slot < rack->effect_count; slot++) {
        const FxOverrides *effect = &rack->effects[slot];
        const FxDefinition *definition = effect_definition(a, effect->name);
        bool expanded = (int)slot == a->fx_expanded;
        int y = FX_TITLE_Y + slot * FX_TITLE_H;
        box(a, 10, y, 380, FX_TITLE_H - 2, expanded ? LINE : DARK);
        text(a, 18, y + 6, expanded ? "[-]" : "[+]", expanded ? MINT : TEXT);
        draw_text(a, 43, y + 6, definition ? definition->label : effect->name, 1, TEXT, 38);
        button(a, 282, y + 1, 50, FX_TITLE_H - 4, "CHANGE", BLACK);
        button(a, 338, y + 1, 48, FX_TITLE_H - 4, "REMOVE", BLACK);
    }
    if (rack->effect_count < ACID_STEP_FX_SLOTS)
        button(a, 10, FX_TITLE_Y + rack->effect_count * FX_TITLE_H, 104, FX_TITLE_H - 2, "ADD EFFECT", MINT);
    if (a->fx_expanded < 0 || a->fx_expanded >= rack->effect_count)
        return;
    const FxOverrides *effect = &rack->effects[a->fx_expanded];
    const FxDefinition *definition = effect_definition(a, effect->name);
    if (!definition)
        return;

    int first = a->fx_control_page * FX_VISIBLE_CONTROLS;
    for (int i = first; i < definition->controls && i < first + FX_VISIBLE_CONTROLS; i++) {
        const FxParameter *parameter = &definition->parameters[i];
        int index = override_index(effect, parameter);
        const FxOverride *value = index < 0 ? NULL : &effect->values[index];
        bool enabled = value && value->enabled;
        SDL_Rect cell = control_cell(rack, i - first);
        box(a, cell.x + 1, cell.y, cell.w - 3, cell.h - 2, CONTROL_PANEL);
        char label[FX_LABEL_SIZE];
        SDL_strlcpy(label, parameter->label, sizeof label);
        for (char *c = label; *c; c++)
            if (*c == '_')
                *c = ' ';
        draw_text(a, cell.x + 4, cell.y + 6, label, 1, TEXT, 14);
        button(a, cell.x + 5, cell.y + 21, 14, 14, enabled ? "X" : "", enabled ? MINT : BLACK);
        if (parameter->option_count) {
            const char *choice = value && value->choice ? value->value.option : parameter->options[(int)parameter->initial];
            box(a, cell.x + 22, cell.y + 22, cell.w - 25, 18, enabled ? LINE : DARK);
            draw_text(a, cell.x + 24, cell.y + 28, option_label(choice), 1, enabled ? TEXT : DIM, 9);
            text(a, cell.x + cell.w - 13, cell.y + 28, "v", enabled ? TEXT : DIM);
        } else {
            float number = value && !value->choice ? value->value.number : parameter->initial;
            bool compact = cell.h < 53;
            draw_fx_knob(a, cell.x + 50, cell.y + (compact ? 23 : 30), compact ? 10 : 13,
                knob_position(parameter, number), enabled);
            char display[16];
            snprintf(display, sizeof display, parameter->integer ? "%.0f" : "%.4g", number);
            draw_text(a, cell.x + 50 - (int)strlen(display) * 3, cell.y + cell.h - 10,
                display, 1, enabled ? TEXT : DIM, 10);
        }
    }
    if (definition->controls > FX_VISIBLE_CONTROLS) {
        button(a, 10, 263, 52, 14, "PREV", first ? LINE : DARK);
        button(a, 66, 263, 52, 14, "NEXT", first + FX_VISIBLE_CONTROLS < definition->controls ? LINE : DARK);
    }
    if (a->fx_dropdown >= 0) {
        const FxParameter *parameter = &definition->parameters[a->fx_dropdown];
        SDL_Rect menu = option_menu(a, rack, parameter);
        for (int option = 0; option < parameter->option_count; option++)
            button(a, menu.x, menu.y + FX_OPTION_ROW * option, menu.w, FX_OPTION_ROW,
                option_label(parameter->options[option]), LINE);
    }
}

static void draw_fx(AcidApp *a, const AcidPatch *patch, bool playing)
{
    const StepFx *effects = patch->effects;
    unsigned count = patch->fx_count;
    char title[32] = "FigLib54 FX";
    if (a->fx_scope == ACID_FX_SEQUENCE)
        snprintf(title, sizeof title, "%c SEQUENCE FX", 'A' + a->channel);
    else if (a->fx_scope == ACID_FX_STEP)
        snprintf(title, sizeof title, "%c STEP %02d FX", 'A' + a->channel,
            step_number(patch, a->selected));
    box(a, 0, 0, ACID_WIDTH, 280, CASE);
    box(a, 0, 0, ACID_WIDTH, 29, DARK);
    draw_title(a, title);
    button(a, 260, 5, 62, 19, playing ? "STOP" : "PLAY", MINT);
    button(a, 328, 5, 62, 19, a->fx_picker ? "BACK" : "CLOSE", LINE);
    if (a->fx_picker) {
        box(a, 10, 35, 380, 22, BLACK);
        text(a, 16, 43, a->fx_search[0] ? a->fx_search : "SEARCH EFFECTS", TEXT);
        const FxDefinition *results[FX_CATALOG_LIMIT];
        int count = effect_matches(a, results);
        for (int row = 0; row < FX_ROWS && a->fx_offset + row < count; row++) {
            box(a, 10, 64 + 23 * row, 380, 21, DARK);
            text(a, 16, 71 + 23 * row, results[a->fx_offset + row]->label, TEXT);
        }
        if (!count)
            text(a, 16, 72, a->fx_catalog_job ? "LOADING EFFECTS" : "NO MATCHING EFFECTS", DIM);
        button(a, 10, 254, 74, 20, "PREV", a->fx_offset ? LINE : DARK);
        button(a, 90, 254, 74, 20, "NEXT", a->fx_offset + FX_ROWS < count ? LINE : DARK);
        return;
    }

    if (a->fx_scope != ACID_FX_MASTER) {
        draw_fx_rack(a, a->fx_scope == ACID_FX_SEQUENCE ? &patch->sequence_fx : &patch->steps[a->selected].fx);
        return;
    }
    int selected = SDL_min(a->fx_slot, (int)count);
    for (unsigned i = 0; i < count; i++) {
        const StepFx *fx = &effects[i];
        const FxDefinition *definition = effect_definition(a, fx->effect);
        int y = 36 + 28 * i;
        box(a, 10, y, 380, 24, (int)i == selected ? LINE : DARK);
        text(a, 18, y + 8, definition ? definition->label : fx->effect, TEXT);
        button(a, 282, y + 2, 50, 20, "CHANGE", BLACK);
        button(a, 338, y + 2, 48, 20, "REMOVE", BLACK);
    }
    if (count < ACID_FX_SLOTS)
        button(a, 10, 36 + 28 * count, 104, 24, "ADD EFFECT", MINT);
    if (selected >= (int)count)
        return;
    const StepFx *fx = &effects[selected];
    const FxDefinition *definition = effect_definition(a, fx->effect);
    int param = effect_parameter(definition, fx);
    if (param < 0)
        return;
    box(a, 0, 163, ACID_WIDTH, 117, CONTROL_PANEL);
    const FxParameter *setting = &definition->parameters[param];
    char value[24];
    snprintf(value, sizeof value, "%.4g", fx->points[0].value);
    button(a, 10, 171, 28, 22, "<", LINE);
    box(a, 44, 171, 250, 22, DARK);
    text(a, 51, 179, setting->label, TEXT);
    button(a, 300, 171, 28, 22, ">", LINE);
    text(a, 335, 179, value, TEXT);
    float range = setting->high - setting->low;
    slider(a, 10, 203, 380, "VALUE", range > 0 ? (fx->points[0].value - setting->low) / range : 0);
    button(a, 10, 238, 28, 22, "-", LINE);
    button(a, 44, 238, 28, 22, "+", LINE);
}

static void page_move_button(AcidApp *a, int x, bool up, bool enabled)
{
    button(a, x, PAGE_ARROW_Y, 106, 22, up ? "MOVE UP" : "MOVE DOWN", enabled ? LINE : DARK);
    int center = PAGE_ARROW_Y + 11;
    int tip = center + (up ? -3 : 3);
    SDL_Point arrow[] = {{x + 9, 2 * center - tip}, {x + 13, tip}, {x + 17, 2 * center - tip}};
    render_color(a, TEXT);
    SDL_RenderDrawLines(a->renderer, arrow, 3);
}

static void draw_page_view(AcidApp *a, int playing)
{
    const AcidPatch *master = &a->synth.channels[0].patch;
    int selected = a->selected / ACID_PAGE_STEPS;
    box(a, 0, 0, ACID_WIDTH, 280, CASE);
    box(a, 0, 0, ACID_WIDTH, 29, DARK);
    draw_title(a, "Pages");
    button(a, 302, 5, 88, 19, "BACK", LINE);
    text(a, 140, 33, "A", BLUE);
    text(a, 267, 33, "B", MINT);
    for (int page = 0; page < ACID_PAGES; page++) {
        int length = acid_page_length(master, page);
        if (!length)
            break;
        int y = PAGE_LIST_Y + page * PAGE_ROW_H;
        bool drop_here = page == a->page_hover && a->page_drag != page;
        box(a, 10, y, 380, PAGE_ROW_H - 2, page == selected ? LINE : page % 2 ? STEP_ALT : STEP_PANEL);
        if (playing >= 0 && page == playing / ACID_PAGE_STEPS)
            box(a, 10, y, 3, PAGE_ROW_H - 2, MINT);
        if (drop_here)
            box(a, 10, y + (page > a->page_drag ? PAGE_ROW_H - 2 : 0), 380, 2, MINT);
        char label[24];
        snprintf(label, sizeof label, "%d   %d steps", page + 1, length);
        text(a, 19, y + 7, label, TEXT);
        for (int channel = 0; channel < 2; channel++) {
            const AcidStep *steps = &a->synth.channels[channel].patch.steps[page * ACID_PAGE_STEPS];
            for (int i = 0; i < length; i++)
                box(a, 140 + channel * 127 + i * 7, y + 7, 5, 7,
                    steps[i].enabled ? (channel ? MINT : BLUE) : BLACK);
        }
    }
    page_move_button(a, 10, true, selected > 0);
    page_move_button(a, 123, false, acid_page_length(master, selected + 1) > 0);
    button(a, PAGE_VIEW_COPY_X, PAGE_ARROW_Y, PAGE_VIEW_COPY_W, 22, "COPY NEXT",
        acid_page_length(master, ACID_PAGES - 1) ? DARK : LINE);
    button(a, PAGE_VIEW_DELETE_X, PAGE_ARROW_Y, PAGE_VIEW_DELETE_W, 22, "DELETE PAGE",
        acid_page_length(master, 1) ? LINE : DARK);
}

static int draw(AcidApp *a)
{
    int width, height;
    if (SDL_GetRendererOutputSize(a->renderer, &width, &height) == 0 && width > 0 && height > 0)
        SDL_RenderSetScale(a->renderer, width / (float)ACID_WIDTH, height / (float)ACID_HEIGHT);
    acid_lock(a);
    const AcidPatch *master = &a->synth.channels[0].patch;
    AcidPatch patch = a->fx_open && a->fx_scope == ACID_FX_MASTER ? *master : acid_current(a)->patch;
    unsigned fx_count = master->fx_count;
    float volume = acid_current(a)->patch.volume;
    int playing = acid_current(a)->step;
    bool on = acid_current(a)->playing;
    int playing_page = acid_current(a)->page_loop - 1;
    bool auditioning = acid_current(a)->audition;
    int last_note = acid_current(a)->last_note;
    bool sampled_note = on && last_note >= 0 && !patch.steps[last_note].full_slice &&
        acid_current(a)->active && (acid_current(a)->frame << 32) < acid_current(a)->gate &&
        (patch.oscillators[0] == ACID_SAMPLE || patch.oscillators[1] == ACID_SAMPLE);
    double cursor = -1;
    if (auditioning || sampled_note) {
        unsigned slice = auditioning ? acid_current(a)->audition_slice : patch.steps[last_note].slice;
        double position = auditioning ? acid_current(a)->audition_pos : acid_current(a)->sample_pos;
        unsigned override = auditioning ? acid_current(a)->audition_end_override : patch.steps[last_note].end_override;
        Pad region = acid_playback_sample(&patch, slice, acid_sample_end(&patch, override));
        if (position < jb_trim_frames(&region))
            cursor = region.first + position;
    } else if (on && acid_current(a)->slice_voice_count) {
        const AcidSliceVoice *voice = &acid_current(a)->slice_voices[acid_current(a)->slice_voice_count - 1];
        cursor = voice->first + voice->position;
    }
    bool recording = acid_current(a)->automation_record;
    int touched = acid_current(a)->touched_control;
    float live[ACID_CONTROLS];
    memcpy(live, acid_current(a)->live, sizeof live);
    acid_unlock(a);
    if (a->page_view) {
        draw_page_view(a, playing);
        goto status;
    }
    if (a->wave_slot >= 0) {
        draw_wave_picker(a, &patch);
        goto status;
    }
    if (a->fx_open) {
        draw_fx(a, &patch, on);
        goto status;
    }
    box(a, 0, 0, ACID_WIDTH, ACID_HEIGHT, CASE);
    box(a, 0, 0, ACID_WIDTH, 29, DARK);
    box(a, 0, 28, ACID_WIDTH, 1, BEVEL);
    box(a, 0, 29, ACID_WIDTH, WAVE_Y - 29, SOUND_PANEL);
    box(a, 0, 125, ACID_WIDTH, 27, CONTROL_PANEL);
    draw_title(a, NULL);
    button(a, PROJECT_OPEN_X, PROJECT_Y, PROJECT_OPEN_W, PROJECT_BUTTON_H, "OPEN", LINE);
    button(a, PROJECT_SAVE_X, PROJECT_Y, PROJECT_SAVE_W, PROJECT_BUTTON_H, "SAVE", LINE);
    button(a, 237, 5, 53, 19, on ? "STOP" : "PLAY", MINT);
    button(a, 297, 5, 18, 19, "-", LINE);
    button(a, 372, 5, 18, 19, "+", LINE);
    char label[48];
    snprintf(label, sizeof label, "%d BPM", patch.bpm);
    text(a, 324, 11, label, TEXT);

    button(a, 10, 34, 36, 20, "A", a->channel == 0 ? MINT : LINE);
    button(a, 50, 34, 36, 20, "B", a->channel == 1 ? MINT : LINE);
    for (int slot = 0; slot < 2; slot++) {
        snprintf(label, sizeof label, "%d %.7s", slot + 1, acid_wave_name(patch.oscillators[slot]));
        button(a, 92 + slot * 60, 34, 58, 20, label, LINE);
    }
    slider(a, LEVEL_X, 34, LEVEL_W, "MIX", volume);
    AcidSampleEnd selected_end = acid_sample_end(&patch, patch.steps[a->selected].end_override);
    button(a, 328, 34, 62, 20, sample_end_labels[selected_end], selected_end == ACID_END_STOP ? LINE : MINT);
    button(a, 10, SAMPLE_ACTION_Y, 62, SAMPLE_ACTION_H, "IMPORT", LINE);
    button(a, 78, SAMPLE_ACTION_Y, 76, SAMPLE_ACTION_H, "EXPORT WAV", LINE);
    button(a, INPUT_X, SAMPLE_ACTION_Y, INPUT_W, SAMPLE_ACTION_H, a->input ? "STOP REC" : "INPUT",
        a->input ? RED : a->input_menu ? MINT : LINE);
    if (a->input) {
        box(a, 272, 64, 54, 9, BLACK);
        box(a, 272, 64, 54 * a->peak / 32768, 9, MINT);
    } else if (patch.sample.pcm) {
        button(a, AUDITION_X, SAMPLE_ACTION_Y, AUDITION_W, SAMPLE_ACTION_H, auditioning ? "STOP PREVIEW" :
            patch.steps[a->selected].slice ? "AUDITION SLICE" : "AUDITION", auditioning ? MINT : LINE);
    }
    if (a->tape.open)
        button(a, 272, SAMPLE_ACTION_Y, 58, SAMPLE_ACTION_H, "TO TAPE", LINE);
    draw_wave(a, &patch, cursor);
    for (int i = 0; i < ACID_CONTROLS; i++) {
        slider(a, control_x(i), 128, CONTROL_WIDTH, controls[i], on && touched != i ? live[i] : patch.controls[i]);
        if (patch.automated & (1u << i))
            box(a, control_x(i) + CONTROL_WIDTH - 7, 130, 5, 5, recording ? RED : BLUE);
    }

    box(a, 10, 152, 380, 83, STEP_PANEL);
    for (int column = 4; column < ACID_PAGE_STEPS; column += 8)
        box(a, STEP_X + column * STEP_W, 153, 4 * STEP_W, ACCENT_Y - 153, STEP_ALT);
    box(a, 10, ACCENT_Y - 1, 380, SLIDE_Y - ACCENT_Y, ACCENT_PANEL);
    box(a, 10, SLIDE_Y - 1, 380, 236 - SLIDE_Y, SLIDE_PANEL);
    if (patch.sample.pcm)
        text(a, 16, 159, "SLICE", BLUE);
    button(a, 10, NOTE_Y, STEP_X - 13, 19, "NOTES", patch.sequence_fx.effect_count ? MINT : LINE);
    text(a, 16, ACCENT_Y + 5, "ACCENT", TEXT);
    text(a, 16, SLIDE_Y + 5, "SLIDE", TEXT);
    int first = a->selected / ACID_PAGE_STEPS * ACID_PAGE_STEPS;
    int page = first / ACID_PAGE_STEPS;
    int page_length = acid_page_length(&patch, page);
    for (int column = 0; column < ACID_PAGE_STEPS; column++) {
        int i = first + column;
        const AcidStep *step = &patch.steps[i];
        int x = STEP_X + column * STEP_W;
        if (column >= page_length) {
            box(a, x, 153, STEP_W - 1, 81, BLACK);
            continue;
        }
        if (i == a->selected || i == playing)
            box(a, x, 153, STEP_W - 1, 81, i == playing ? LINE : CASE);
        else if (i % 4 == 0)
            box(a, x, 153, 1, 81, LINE);
        if (step->slice)
            snprintf(label, sizeof label, "S%02u", step->slice);
        else
            snprintf(label, sizeof label, "%d", step_number(&patch, i));
        text(a, x + (STEP_W - (int)strlen(label) * 6) / 2, 159, label,
            i == playing || step->full_slice ? MINT : step->slice ? BLUE : DIM);
        note_name(label, step->key);
        button(a, x + 1, NOTE_Y, STEP_W - 2, 19, step->enabled ? label : "-",
            step->enabled ? MINT : BLACK);
        if (step->fx.effect_count)
            box(a, x + 3, NOTE_Y + 15, STEP_W - 6, 2, step->enabled ? BLACK : BLUE);
        button(a, x + 1, ACCENT_Y, STEP_W - 2, 15, step->accent ? "A" : ".", step->accent ? BLUE : BLACK);
        bool linked = acid_slide_destination(&patch, i) >= 0;
        button(a, x + 1, SLIDE_Y, STEP_W - 2, 15, step->slide ? "S>" : ".", linked ? MINT : step->slide ? BLUE : BLACK);
    }
    snprintf(label, sizeof label, "STEP %02d", step_number(&patch, a->selected));
    text(a, 10, 248, label, TEXT);
    const AcidStep *selected_step = &patch.steps[a->selected];
    if (acid_step_can_play_full(&patch, selected_step))
        button(a, 57, 242, 45, 18, "FULL", selected_step->full_slice ? MINT : LINE);
    button(a, 107, 242, 22, 18, "-", LINE);
    button(a, 133, 242, 22, 18, "+", LINE);
    const char *pitch_down = a->transpose_amount == 1 ? "-1ST" : a->transpose_amount == 2 ? "-2ST" : "-OCT";
    const char *pitch_up = a->transpose_amount == 1 ? "+1ST" : a->transpose_amount == 2 ? "+2ST" : "+OCT";
    button(a, 162, 242, 40, 18, pitch_down, LINE);
    button(a, 206, 242, 40, 18, pitch_up, LINE);
    if (patch.sample.pcm) {
        note_name(label, patch.sample.root);
        text(a, 253, 248, "ROOT", DIM);
        button(a, 283, 242, 20, 18, "-", LINE);
        text(a, 310, 248, label, TEXT);
        button(a, 336, 242, 20, 18, "+", LINE);
    }
    button(a, 357, 242, 33, 18, "CLEAR", LINE);
    button(a, 10, PAGE_Y, 34, 15, "PREV", page ? LINE : DARK);
    if (a->page_edit) {
        if (a->page_draft)
            snprintf(label, sizeof label, "%d", a->page_draft);
        else
            SDL_strlcpy(label, "1-16", sizeof label);
    } else {
        snprintf(label, sizeof label, "PAGE %d %d/%d", page + 1, page_length, patch.step_count);
    }
    button(a, PAGE_LENGTH_X, PAGE_Y, PAGE_LENGTH_W, 15, label, a->page_edit ? MINT : LINE);
    button(a, PAGE_NEXT_X, PAGE_Y, PAGE_NEXT_W, 15, "NEXT", page + 1 < ACID_PAGES ? LINE : DARK);
    button(a, PAGE_VIEW_X, PAGE_Y, PAGE_VIEW_W, 15, "PAGES", LINE);
    button(a, AUTO_REC_X, PAGE_Y, AUTO_BUTTON_W, 15, "A.REC", recording ? RED : LINE);
    button(a, AUTO_CLEAR_X, PAGE_Y, AUTO_BUTTON_W, 15, "A.CLR", LINE);
    if (a->wave_menu)
        draw_wave_menu(a, &patch);
    if (a->slice_menu) {
        unsigned current = patch.steps[a->selected].slice;
        for (unsigned slice = 0; slice < patch.marker_count + 2; slice++) {
            if (slice)
                snprintf(label, sizeof label, "SLICE %02u", slice);
            else
                SDL_strlcpy(label, "WHOLE SAMPLE", sizeof label);
            button(a, a->slice_menu_x + slice / SLICE_MENU_ROWS * SLICE_MENU_W,
                a->slice_menu_y + slice % SLICE_MENU_ROWS * SLICE_MENU_ROW,
                SLICE_MENU_W, SLICE_MENU_ROW, label, current == slice ? MINT : DARK);
        }
    }
    if (a->input_menu) {
        box(a, INPUT_MENU_X, INPUT_MENU_Y, INPUT_MENU_W, INPUT_MENU_H, BLACK);
        draw_text(a, INPUT_MENU_X + 6, INPUT_MENU_Y + 7,
            a->source_name[0] ? a->source_name : "DEFAULT AUDIO INPUT", 1, TEXT, 29);
        button(a, INPUT_MENU_X + 5, INPUT_MENU_BUTTON_Y, 90, 18, "NEXT INPUT", LINE);
        button(a, INPUT_MENU_X + 100, INPUT_MENU_BUTTON_Y, 81, 18, "RECORD", MINT);
    }
    if (a->transpose_menu) {
        box(a, TRANSPOSE_MENU_X, TRANSPOSE_MENU_Y, TRANSPOSE_MENU_W, TRANSPOSE_MENU_H, BLACK);
        text(a, TRANSPOSE_MENU_X + 8, TRANSPOSE_MENU_Y + 6, "STEP AMOUNT", DIM);
        for (int i = 0; i < 3; i++) {
            bool chosen = (a->transpose_amount ? a->transpose_amount : 12) == transpose_amounts[i];
            button(a, TRANSPOSE_MENU_X + 4, TRANSPOSE_AMOUNT_Y + i * TRANSPOSE_ROW_H,
                TRANSPOSE_MENU_W - 8, TRANSPOSE_ROW_H - 1, transpose_labels[i], chosen ? MINT : LINE);
        }
        text(a, TRANSPOSE_MENU_X + 8, TRANSPOSE_MENU_Y + 85, "APPLY TO", DIM);
        button(a, TRANSPOSE_MENU_X + 4, TRANSPOSE_SCOPE_Y, TRANSPOSE_MENU_W - 8, TRANSPOSE_ROW_H - 1,
            "CURRENT STEP", a->transpose_current ? MINT : LINE);
        button(a, TRANSPOSE_MENU_X + 4, TRANSPOSE_SCOPE_Y + TRANSPOSE_ROW_H, TRANSPOSE_MENU_W - 8, TRANSPOSE_ROW_H - 1,
            "ALL STEPS", a->transpose_current ? LINE : MINT);
    }
status:
    box(a, 0, 280, ACID_WIDTH, 20, DARK);
    static const char *const rendering[] = {"RENDERING.", "RENDERING..", "RENDERING..."};
    const char *status_text = a->fx_dots ? rendering[a->fx_dots - 1] : a->status;
    draw_text(a, 10, 287, status_text, 1, TEXT, a->page_view ? 63 : a->fx_open || a->wave_slot >= 0 ? 55 : 30);
    if (!a->fx_open && a->wave_slot < 0 && !a->page_view) {
        button(a, CLEAR_ALL_X, FOOTER_Y, CLEAR_ALL_W, 16, "CLEAR ALL", a->clear_deadline ? RED : LINE);
        bool active = on && playing_page == a->selected / ACID_PAGE_STEPS;
        button(a, PAGE_PLAY_X, PAGE_PLAY_Y, PAGE_PLAY_W, 16, active ? "STOP PAGE" : "PLAY PAGE",
            active ? MINT : LINE);
    }
    char fx_label[12];
    snprintf(fx_label, sizeof fx_label, "FX %u", fx_count);
    if (!a->page_view)
        button(a, 349, 282, 41, 16, fx_label, fx_count ? MINT : LINE);
    SDL_RenderPresent(a->renderer);
    return playing;
}

static void playback(AcidApp *a)
{
    a->slice_preview = 0;
    acid_lock(a);
    if (acid_current(a)->playing)
        acid_pair_stop(&a->synth);
    else {
        acid_pair_start(&a->synth);
        if (!a->fx_pcm && !a->fx_thread)
            a->fx_pending = true;
    }
    acid_unlock(a);
}

static void close_wave_picker(AcidApp *a)
{
    a->wave_slot = -1;
    SDL_StopTextInput();
}

static void choose_wave(AcidApp *a, AcidWave wave)
{
    if (!acid_wave_available(wave)) {
        acid_status(a, "FIGLIB54 OSCILLATOR BANK UNAVAILABLE");
        return;
    }
    acid_lock(a);
    Acid *synth = acid_current(a);
    synth->patch.oscillators[a->wave_slot] = wave;
    synth->bank_pos[a->wave_slot] = 0;
    acid_unlock(a);
    char label[56];
    snprintf(label, sizeof label, "%c / OSC %d: %s", 'A' + a->channel, a->wave_slot + 1, acid_wave_name(wave));
    acid_status(a, label);
    close_wave_picker(a);
}

static void move_wave_picker(AcidApp *a, int rows)
{
    AcidWave results[ACID_WAVES];
    int last = SDL_max(0, wave_matches(a, results) - FX_ROWS);
    a->wave_offset = SDL_clamp(a->wave_offset + rows, 0, last);
}

static void wave_picker_click(AcidApp *a, int x, int y)
{
    if (hit(x, y, 328, 5, 62, 19))
        close_wave_picker(a);
    else if (hit(x, y, 10, 254, 74, 20))
        move_wave_picker(a, -FX_ROWS);
    else if (hit(x, y, 90, 254, 74, 20))
        move_wave_picker(a, FX_ROWS);
    else if (hit(x, y, 10, 64, 380, 23 * FX_ROWS)) {
        AcidWave results[ACID_WAVES];
        int index = a->wave_offset + (y - 64) / 23;
        if (index < wave_matches(a, results))
            choose_wave(a, results[index]);
    }
}

static void playback_page(AcidApp *a)
{
    a->slice_preview = 0;
    int page = a->selected / ACID_PAGE_STEPS;
    acid_lock(a);
    if (acid_current(a)->playing && acid_current(a)->page_loop == page + 1)
        acid_pair_stop(&a->synth);
    else {
        acid_pair_start_page(&a->synth, page);
        if (!a->fx_pcm && !a->fx_thread)
            a->fx_pending = true;
    }
    acid_unlock(a);
}

void acid_mobile_play(AcidApp *a, bool page)
{
    if (page)
        playback_page(a);
    else
        playback(a);
}

static void open_fx_picker(AcidApp *a)
{
    a->fx_picker = true;
    a->fx_search[0] = '\0';
    a->fx_offset = 0;
    SDL_StartTextInput();
}

static void expand_fx_rack(AcidApp *a, int slot)
{
    a->fx_expanded = slot;
    a->fx_control_page = 0;
    a->fx_dropdown = a->fx_drag_index = -1;
}

static AcidFxRack *selected_fx_rack(AcidApp *a);

static void open_fx(AcidApp *a, AcidFxScope scope)
{
    a->fx_open = true;
    a->fx_scope = scope;
    a->fx_slot = 0;
    expand_fx_rack(a, scope != ACID_FX_MASTER && selected_fx_rack(a)->effect_count ? 0 : -1);
    if (!a->fx_catalog && !a->fx_catalog_job) {
        a->fx_catalog_job = fx_start_acid_catalog();
        if (!a->fx_catalog_job)
            acid_status(a, "COULD NOT LOAD FIGLIB EFFECTS");
    }
}

static void close_fx_picker(AcidApp *a)
{
    a->fx_picker = false;
    SDL_StopTextInput();
}

static void fx_page(AcidApp *a, int amount)
{
    const FxDefinition *results[FX_CATALOG_LIMIT];
    int last = SDL_max(0, effect_matches(a, results) - FX_ROWS);
    a->fx_offset = SDL_clamp(a->fx_offset + amount, 0, last);
}

static void select_effect_parameter(StepFx *fx, const FxParameter *parameter)
{
    SDL_strlcpy(fx->parameter, parameter->name, sizeof fx->parameter);
    fx->points[0].value = parameter->initial;
}

static AcidFxRack *selected_fx_rack(AcidApp *a)
{
    AcidPatch *patch = &acid_current(a)->patch;
    return a->fx_scope == ACID_FX_SEQUENCE ? &patch->sequence_fx : &patch->steps[a->selected].fx;
}

static FxOverrides *selected_rack_effect(AcidApp *a)
{
    AcidFxRack *rack = selected_fx_rack(a);
    return a->fx_expanded < 0 || a->fx_expanded >= rack->effect_count
        ? NULL : &rack->effects[a->fx_expanded];
}

static int control_at(const AcidApp *a, const AcidFxRack *rack, const FxDefinition *definition, int x, int y)
{
    SDL_Rect cell = control_cell(rack, 0);
    if (!definition || !hit(x, y, cell.x, cell.y, FX_COLUMNS * cell.w, FX_CONTROL_ROWS * cell.h))
        return -1;
    int index = a->fx_control_page * FX_VISIBLE_CONTROLS +
        (y - cell.y) / cell.h * FX_COLUMNS + (x - cell.x) / cell.w;
    return index < definition->controls ? index : -1;
}

static void rack_fx_click(AcidApp *a, int x, int y)
{
    AcidFxRack *rack = selected_fx_rack(a);
    FxOverrides *effect = selected_rack_effect(a);
    const FxDefinition *definition = effect ? effect_definition(a, effect->name) : NULL;
    if (a->fx_dropdown >= 0 && definition) {
        const FxParameter *parameter = &definition->parameters[a->fx_dropdown];
        SDL_Rect menu = option_menu(a, rack, parameter);
        a->fx_dropdown = -1;
        int index = override_index(effect, parameter);
        if (index >= 0 && hit(x, y, menu.x, menu.y, menu.w, menu.h)) {
            acid_lock(a);
            SDL_strlcpy(effect->values[index].value.option, parameter->options[(y - menu.y) / FX_OPTION_ROW],
                sizeof effect->values[index].value.option);
            acid_unlock(a);
        }
        return;
    }
    if (hit(x, y, 10, FX_TITLE_Y, 380, rack_title_rows(rack) * FX_TITLE_H)) {
        int slot = (y - FX_TITLE_Y) / FX_TITLE_H;
        if (slot == rack->effect_count) {
            if (x < 114) {
                a->fx_slot = slot;
                open_fx_picker(a);
            }
        } else if (x >= 338) {
            acid_lock(a);
            unsigned remaining = --rack->effect_count - slot;
            if (remaining)
                memmove(&rack->effects[slot], &rack->effects[slot + 1],
                    remaining * sizeof rack->effects[0]);
            rack->effects[rack->effect_count] = (FxOverrides){0};
            acid_unlock(a);
            if (slot == a->fx_expanded)
                expand_fx_rack(a, -1);
            else if (slot < a->fx_expanded)
                a->fx_expanded--;
        } else if (x >= 282) {
            a->fx_slot = slot;
            open_fx_picker(a);
        } else {
            expand_fx_rack(a, slot == a->fx_expanded ? -1 : slot);
        }
        return;
    }
    if (definition && definition->controls > FX_VISIBLE_CONTROLS && hit(x, y, 10, 263, 108, 14)) {
        a->fx_control_page = SDL_clamp(a->fx_control_page + (x < 64 ? -1 : 1), 0,
            (definition->controls - 1) / FX_VISIBLE_CONTROLS);
        return;
    }
    int control = control_at(a, rack, definition, x, y);
    if (control < 0)
        return;
    SDL_Rect cell = control_cell(rack, control % FX_VISIBLE_CONTROLS);
    const FxParameter *parameter = &definition->parameters[control];
    int index = override_index(effect, parameter);
    if (hit(x, y, cell.x + 2, cell.y + 17, 20, 24)) {
        acid_lock(a);
        if (index < 0 && effect->count < FX_OVERRIDE_LIMIT) {
            index = effect->count++;
            FxOverride *value = &effect->values[index];
            *value = (FxOverride){.choice = parameter->option_count != 0};
            SDL_strlcpy(value->parameter, parameter->name, sizeof value->parameter);
            if (value->choice)
                SDL_strlcpy(value->value.option, parameter->options[(int)parameter->initial], sizeof value->value.option);
            else
                value->value.number = parameter->initial;
        }
        if (index >= 0)
            effect->values[index].enabled = !effect->values[index].enabled;
        acid_unlock(a);
    } else if (index >= 0 && effect->values[index].enabled && y >= cell.y + 16) {
        if (parameter->option_count) {
            a->fx_dropdown = control;
        } else {
            a->fx_drag_index = control;
            a->fx_drag_y = y;
            a->fx_drag_value = knob_position(parameter, effect->values[index].value.number);
        }
    }
}

static void adjust_rack_fx(AcidApp *a, int control, float delta, bool dragging)
{
    FxOverrides *effect = selected_rack_effect(a);
    const FxDefinition *definition = effect ? effect_definition(a, effect->name) : NULL;
    if (!definition || control < 0 || control >= definition->controls)
        return;
    const FxParameter *parameter = &definition->parameters[control];
    int index = override_index(effect, parameter);
    if (index < 0 || !effect->values[index].enabled || parameter->option_count)
        return;
    acid_lock(a);
    FxOverride *value = &effect->values[index];
    if (parameter->integer && !dragging)
        value->value.number = SDL_clamp(value->value.number + delta, parameter->low, parameter->high);
    else {
        float from = dragging ? a->fx_drag_value : knob_position(parameter, value->value.number);
        value->value.number = knob_value(parameter, from + (dragging ? delta : delta / 100.f));
    }
    acid_unlock(a);
}

static void fx_click(AcidApp *a, int x, int y)
{
    if (a->fx_scope != ACID_FX_MASTER && a->fx_dropdown >= 0) {
        rack_fx_click(a, x, y);
        return;
    }
    if (hit(x, y, 260, 5, 62, 19)) {
        playback(a);
        return;
    }
    if (hit(x, y, 328, 5, 62, 19) || hit(x, y, 349, 282, 41, 16)) {
        if (a->fx_picker)
            close_fx_picker(a);
        else
            a->fx_open = false;
        return;
    }
    AcidPatch *patch = &a->synth.channels[0].patch;
    StepFx *effects = patch->effects;
    unsigned used = patch->fx_count;
    if (a->fx_picker) {
        if (hit(x, y, 10, 254, 154, 20)) {
            fx_page(a, x < 84 ? -FX_ROWS : FX_ROWS);
        } else if (hit(x, y, 10, 64, 380, 23 * FX_ROWS)) {
            const FxDefinition *results[FX_CATALOG_LIMIT];
            int count = effect_matches(a, results);
            int row = a->fx_offset + (y - 64) / 23;
            int slots = a->fx_scope != ACID_FX_MASTER ? ACID_STEP_FX_SLOTS : ACID_FX_SLOTS;
            if (row < count && a->fx_slot < slots) {
                const FxDefinition *definition = results[row];
                acid_lock(a);
                if (a->fx_scope != ACID_FX_MASTER) {
                    AcidFxRack *rack = selected_fx_rack(a);
                    FxOverrides *effect = &rack->effects[a->fx_slot];
                    *effect = (FxOverrides){0};
                    SDL_strlcpy(effect->name, definition->name, sizeof effect->name);
                    if (a->fx_slot == rack->effect_count)
                        rack->effect_count++;
                    expand_fx_rack(a, a->fx_slot);
                } else {
                    StepFx *fx = &effects[a->fx_slot];
                    *fx = (StepFx){.count = 1};
                    SDL_strlcpy(fx->effect, definition->name, sizeof fx->effect);
                    if (definition->count)
                        select_effect_parameter(fx, &definition->parameters[0]);
                    if ((unsigned)a->fx_slot == used)
                        patch->fx_count++;
                }
                acid_unlock(a);
                close_fx_picker(a);
            }
        }
        return;
    }
    if (a->fx_scope != ACID_FX_MASTER) {
        rack_fx_click(a, x, y);
        return;
    }
    if (hit(x, y, 10, 36, 380, 28 * ACID_FX_SLOTS)) {
        int slot = (y - 36) / 28;
        if ((unsigned)slot < used) {
            a->fx_slot = slot;
            if (x >= 338) {
                acid_lock(a);
                unsigned remaining = --used - slot;
                if (remaining)
                    memmove(&effects[slot], &effects[slot + 1], remaining * sizeof effects[0]);
                effects[used] = (StepFx){0};
                patch->fx_count = used;
                acid_unlock(a);
                a->fx_slot = SDL_max(0, SDL_min(slot, (int)used - 1));
            } else if (x >= 282) {
                open_fx_picker(a);
            }
        } else if ((unsigned)slot == used && x < 114) {
            a->fx_slot = slot;
            open_fx_picker(a);
        }
        return;
    }
    if ((unsigned)a->fx_slot >= used)
        return;
    StepFx *fx = &effects[a->fx_slot];
    const FxDefinition *definition = effect_definition(a, fx->effect);
    int parameter = effect_parameter(definition, fx);
    if (parameter < 0)
        return;
    const FxParameter *setting = &definition->parameters[parameter];
    acid_lock(a);
    if (hit(x, y, 10, 171, 28, 22) || hit(x, y, 300, 171, 28, 22)) {
        int next = (parameter + (x < 38 ? definition->count - 1 : 1)) % definition->count;
        select_effect_parameter(fx, &definition->parameters[next]);
    } else {
        float value = fx->points[0].value;
        float range = setting->high - setting->low;
        if (hit(x, y, 10, 203, 380, 20))
            value = setting->low + (x - 10) / 379.f * range;
        else if (hit(x, y, 10, 238, 28, 22) || hit(x, y, 44, 238, 28, 22))
            value += (x < 38 ? -1.f : 1.f) * (setting->integer ? 1 : range / 100.f);
        fx->points[0].value = SDL_clamp(setting->integer ? roundf(value) : value, setting->low, setting->high);
    }
    acid_unlock(a);
}

static void step_pitch(AcidApp *a, int semitones)
{
    AcidStep *step = &acid_current(a)->patch.steps[a->selected];
    step->key = limit(step->key + semitones, 12, 95);
    step->enabled = true;
}

static void transpose_pitch(AcidApp *a, int direction)
{
    const int amount = a->transpose_amount ? a->transpose_amount : 12;
    if (a->transpose_current) {
        step_pitch(a, direction * amount);
    } else {
        int changed = acid_transpose_notes(&acid_current(a)->patch, direction * amount);
        if (changed < 0) {
            acid_status(a, "PITCH LIMIT - SEQUENCE UNCHANGED");
            return;
        }
        if (!changed) {
            acid_status(a, "NO NOTES TO TRANSPOSE");
            return;
        }
    }
    char label[100];
    snprintf(label, sizeof label, "CHANNEL %c %s %c%d ST", 'A' + a->channel,
        a->transpose_current ? "CURRENT STEP" : "ALL STEPS", direction < 0 ? '-' : '+', amount);
    acid_status(a, label);
}

static int note_key_pitch(SDL_Keycode key)
{
    switch (key) {
    case SDLK_q: return 0;
    case SDLK_2: return 1;
    case SDLK_w: return 2;
    case SDLK_3: return 3;
    case SDLK_e: return 4;
    case SDLK_r: return 5;
    case SDLK_5: return 6;
    case SDLK_t: return 7;
    case SDLK_6: return 8;
    case SDLK_y: return 9;
    case SDLK_7: return 10;
    case SDLK_u: return 11;
    default: return -1;
    }
}

static void enter_step_note(AcidApp *a, SDL_Keycode key, int pitch)
{
    AcidStep *step = &acid_current(a)->patch.steps[a->selected];
    int octave = limit(step->key / 12 - 1, 1, 6);
    if (a->last_note_key == key)
        octave = octave == 6 ? 1 : octave + 1;
    step->key = (octave + 1) * 12 + pitch;
    step->enabled = true;
    a->last_note_key = key;
}

static void assign_slice(AcidApp *a, unsigned slice)
{
    AcidPatch *patch = &acid_current(a)->patch;
    AcidStep *step = &patch->steps[a->selected];
    step->slice = slice;
    a->slice_preview = acid_current(a)->playing ? 0 : slice;
    if (slice)
        step->enabled = true;
    else
        step->full_slice = false;
    char message[48];
    if (slice)
        snprintf(message, sizeof message, "STEP %d USES SLICE %d", step_number(patch, a->selected), (int)slice);
    else
        snprintf(message, sizeof message, "STEP %d USES THE WHOLE TRIMMED SAMPLE", step_number(patch, a->selected));
    acid_status(a, message);
}

static void change_wave_marker(AcidApp *a, uint32_t frame, int marker)
{
    a->slice_preview = 0;
    AcidPatch *patch = &acid_current(a)->patch;
    if (marker >= 0) {
        acid_remove_marker(patch, marker);
        acid_status(a, "SLICE MARKER REMOVED");
    } else if (acid_add_marker(patch, frame)) {
        acid_status(a, "SHIFT CLICK A SLICE TO ASSIGN IT TO THIS STEP");
    } else {
        acid_status(a, "PLACE MARKERS INSIDE THE TRIM. MAX 16 SLICES.");
        return;
    }
    acid_current(a)->audition = false;
    acid_current(a)->sample_pos = 0;
}

static void wave_click(AcidApp *a, int x, int y, Uint8 mouse)
{
    AcidPatch *patch = &acid_current(a)->patch;
    const Pad *sample = &patch->sample;
    uint32_t frame = acid_wave_frame(a, x - WAVE_X);
    int marker = wave_marker_at(a, patch, x, 5);
    if (mouse == SDL_BUTTON_RIGHT) {
        change_wave_marker(a, frame, marker);
    } else if (mouse == SDL_BUTTON_LEFT && (SDL_GetModState() & KMOD_SHIFT)) {
        if (patch->marker_count && frame >= sample->first && frame < sample->last)
            assign_slice(a, acid_slice_at(patch, frame));
    } else if (mouse == SDL_BUTTON_LEFT) {
        int first = wave_handle(a, sample->first);
        int end = wave_handle(a, sample->last);
        int to_start = first < 0 ? WAVE_W : abs(x - WAVE_X - first);
        int to_end = end < 0 ? WAVE_W : abs(x - WAVE_X - end);
        if (marker < 0 && SDL_min(to_start, to_end) <= 4) {
            a->drag = to_start <= to_end ? DRAG_START : DRAG_END;
        } else {
            a->drag = marker >= 0 ? DRAG_MARKER : DRAG_NEW_MARKER;
            a->drag_marker = marker;
            a->wave_press_x = x;
            a->wave_press_y = y;
            a->wave_press_moved = false;
        }
    }
}

static void set_wave_view(AcidApp *a, AcidWaveView view)
{
    if (view == a->wave_view)
        return;
    if (view == ACID_WAVE_SPECTRUM && !a->spectrum_texture) {
        a->spectrum_texture = SDL_CreateTexture(a->renderer, SDL_PIXELFORMAT_ARGB8888,
            SDL_TEXTUREACCESS_STREAMING, ACID_MONITOR_COLUMNS, ACID_MONITOR_BANDS);
        if (!a->spectrum_texture) {
            acid_status(a, "COULD NOT OPEN SPECTROGRAM");
            return;
        }
    }
    acid_lock(a);
    a->wave_view = view;
    a->monitor_active = false;
    a->monitor_written = a->monitor_drawn = 0;
    SDL_zeroa(a->monitor_audio);
    acid_unlock(a);
    SDL_zeroa(a->monitor_window);
    SDL_zeroa(a->spectrum);
    acid_status(a, wave_view_labels[view]);
}

static void open_wave_menu(AcidApp *a, int x, int y)
{
    a->wave_menu_point = x;
    a->wave_menu_x = SDL_min(x, ACID_WIDTH - 10 - WAVE_MENU_W);
    a->wave_menu_y = SDL_min(y,ACID_HEIGHT-10-WAVE_MENU_ROWS*WAVE_MENU_ROW);
    a->wave_menu = true;
}

static void wave_menu_down(AcidApp *a, int x, int y, Uint8 mouse)
{
    a->wave_menu = false;
    if (mouse == SDL_BUTTON_RIGHT && hit(x, y, WAVE_X, WAVE_Y, WAVE_W, WAVE_H)) {
        open_wave_menu(a, x, y);
        return;
    }
    if (mouse != SDL_BUTTON_LEFT || !hit(x, y, a->wave_menu_x, a->wave_menu_y, WAVE_MENU_W, WAVE_MENU_ROWS * WAVE_MENU_ROW))
        return;
    int row = (y - a->wave_menu_y) / WAVE_MENU_ROW;
    if (row==7) {
        acid_lock(a);
        Acid *synth=acid_current(a);
        synth->patch.clean_sample=!synth->patch.clean_sample;
        memset(synth->filter,0,sizeof synth->filter);
        memset(synth->slice_filter,0,sizeof synth->slice_filter);
        acid_unlock(a);
        acid_status(a,synth->patch.clean_sample ? "CLEAN STEREO SAMPLE. FX RACK STILL ACTIVE." : "303 SAMPLE COLOR RESTORED");
        return;
    }
    if (row==6) {
        if (!sample_share_open("acid")) acid_status(a,"COULD NOT OPEN SAMPLE SEND");
        return;
    }
    if (row < (int)SDL_arraysize(wave_view_labels)) {
        set_wave_view(a, (AcidWaveView)row);
    } else if (a->wave_view == ACID_WAVE_SAMPLE && acid_current(a)->patch.sample.pcm) {
        if (row == 5) {
            acid_crop_sample(a);
            return;
        }
        acid_lock(a);
        if (row == 3) {
            change_wave_marker(a, acid_wave_frame(a, a->wave_menu_point - WAVE_X), -1);
        } else {
            int marker = wave_marker_at(a, &acid_current(a)->patch, a->wave_menu_point, WAVE_W + 1);
            if (marker >= 0)
                change_wave_marker(a, 0, marker);
        }
        acid_unlock(a);
    }
}

static void drag(AcidApp *a, int x)
{
    if (a->drag == DRAG_NONE || a->drag == DRAG_NEW_MARKER)
        return;
    AcidPatch *patch = &acid_current(a)->patch;
    if (a->drag == DRAG_MARKER) {
        if ((unsigned)a->drag_marker < patch->marker_count) {
            int i = a->drag_marker;
            uint32_t left = i ? patch->markers[i - 1] : patch->sample.first;
            uint32_t right = (unsigned)(i + 1) < patch->marker_count
                ? patch->markers[i + 1] : patch->sample.last;
            patch->markers[i] = SDL_clamp(acid_wave_frame(a, x - WAVE_X), left + 1, right - 1);
        }
    } else if (a->drag == DRAG_START || a->drag == DRAG_END) {
        Pad *sample = &patch->sample;
        uint32_t frame = acid_wave_frame(a, x - WAVE_X);
        if (a->drag == DRAG_START)
            sample->first = SDL_min(frame, (patch->marker_count ? patch->markers[0] : sample->last) - 1);
        else
            sample->last = SDL_max(frame, (patch->marker_count ?
                patch->markers[patch->marker_count - 1] : sample->first) + 1);
    } else {
        int left = a->drag == DRAG_LEVEL ? LEVEL_X : control_x(a->drag);
        int range = a->drag == DRAG_LEVEL ? LEVEL_W - 1 : CONTROL_WIDTH - 1;
        float value = (float)limit(x - left, 0, range) / range;
        if (a->drag == DRAG_LEVEL)
            patch->volume = value;
        else
            acid_set_control(acid_current(a), (AcidControl)a->drag, value);
    }
}

static void edit_click(AcidApp *a, HoldRepeat *repeat, int x, int y, Uint8 mouse, int last_note_click)
{
    AcidPatch *patch = &acid_current(a)->patch;
    AcidPatch *other = &a->synth.channels[1 - a->channel].patch;
    int page = a->selected / ACID_PAGE_STEPS;
    if (hit(x, y, STEP_X, 153, STEP_W * ACID_PAGE_STEPS, 77) &&
        (x - STEP_X) / STEP_W >= acid_page_length(patch, page))
        return;
    if (hit(x, y, STEP_X, 153, STEP_W * ACID_PAGE_STEPS, NOTE_Y - 153)) {
        a->selected = a->selected / ACID_PAGE_STEPS * ACID_PAGE_STEPS + (x - STEP_X) / STEP_W;
        if (patch->marker_count && mouse == SDL_BUTTON_LEFT) {
            int choices = patch->marker_count + 2;
            int columns = (choices + SLICE_MENU_ROWS - 1) / SLICE_MENU_ROWS;
            a->slice_menu_x = SDL_min(x, ACID_WIDTH - 10 - columns * SLICE_MENU_W);
            a->slice_menu_y = SDL_min(y, 278 - SDL_min(SLICE_MENU_ROWS, choices) * SLICE_MENU_ROW);
            a->slice_menu = true;
        }
    } else if (patch->sample.pcm && hit(x, y, 10, 153, STEP_X - 10, NOTE_Y - 153)) {
        acid_status(a, "CLICK WAVEFORM TO ADD OR REMOVE MARKERS");
    } else if (hit(x, y, STEP_X, NOTE_Y, STEP_W * ACID_PAGE_STEPS, 57)) {
        int first = a->selected / ACID_PAGE_STEPS * ACID_PAGE_STEPS;
        a->selected = first + (x - STEP_X) / STEP_W;
        AcidStep *step = &patch->steps[a->selected];
        if (y < ACCENT_Y) {
            if (mouse == SDL_BUTTON_LEFT) {
                int note_click = a->selected + 1;
                step->enabled = !step->enabled || last_note_click != note_click;
                a->note_click_step = step->enabled ? note_click : 0;
            } else {
                step->enabled = mouse != SDL_BUTTON_RIGHT;
            }
        } else if (y < SLIDE_Y) {
            step->accent = !step->accent;
            acid_status(a, step->accent ? "ACCENT ON THIS STEP. SET STRENGTH WITH ACCENT." : "ACCENT OFF FOR THIS STEP");
        } else {
            step->slide = !step->slide;
            int next = acid_slide_destination(patch, a->selected);
            if (next >= 0) {
                char description[64];
                const char *action = step->key == patch->steps[next].key ? "TIE SAME PITCH" : "SLIDE";
                snprintf(description, sizeof description, "%s FROM STEP %d TO %d", action,
                    step_number(patch, a->selected), step_number(patch, next));
                acid_status(a, description);
            } else {
                acid_status(a, step->slide ? "PLACE A NOTE HERE AND ANOTHER NOTE TO SLIDE TO" : "SLIDE OFF FOR THIS STEP");
            }
        }
    } else if (hit(x, y, 328, 34, 62, 20)) {
        static const char *const labels[] = {
            [ACID_END_STOP] = "STOP AT THE SLICE END",
            [ACID_END_LOOP] = "LOOP THIS SLICE",
            [ACID_END_CONTINUE] = "PLAY THROUGH SLICE MARKERS"
        };
        AcidStep *step = &patch->steps[a->selected];
        AcidSampleEnd end = acid_sample_end(patch, step->end_override);
        end = end == ACID_END_CONTINUE ? ACID_END_STOP : end + 1;
        step->end_override = (uint8_t)end + 1;
        acid_status(a, labels[end]);
    } else if (hit(x, y, LEVEL_X, 33, LEVEL_W, 22)) {
        a->drag = DRAG_LEVEL;
    } else if (hit(x, y, 10, 126, 380, 24)) {
        a->drag = (x - 10) / CONTROL_SPACING;
    } else if (a->wave_view == ACID_WAVE_SAMPLE && patch->sample.pcm && hit(x, y, WAVE_X, WAVE_Y, WAVE_W, WAVE_H)) {
        wave_click(a, x, y, mouse);
        if (a->drag == DRAG_MARKER || a->drag == DRAG_NEW_MARKER)
            return;
    } else if (hit(x, y, AUTO_REC_X, PAGE_Y, AUTO_BUTTON_W, 15)) {
        acid_current(a)->automation_record = !acid_current(a)->automation_record;
        acid_status(a, acid_current(a)->automation_record ? "AUTO REC ARMED. PLAY AND MOVE A SOUND SLIDER." :
            "AUTO REC OFF. RECORDED MOVES STILL PLAY.");
    } else if (hit(x, y, AUTO_CLEAR_X, PAGE_Y, AUTO_BUTTON_W, 15)) {
        acid_clear_automation(acid_current(a));
        acid_status(a, "AUTOMATION CLEARED");
    } else if (hold_repeat_hit(repeat, x, y, 297, 5, 18, 19) ||
        hold_repeat_hit(repeat, x, y, 372, 5, 18, 19)) {
        other->bpm = patch->bpm = limit(patch->bpm + (x < 350 ? -1 : 1), 40, 240);
    } else if (y >= 242 && y < 260) {
        AcidStep *step = &patch->steps[a->selected];
        if (acid_step_can_play_full(patch, step) && mouse == SDL_BUTTON_LEFT && hit(x, y, 57, 242, 45, 18)) {
            step->full_slice = !step->full_slice;
            acid_status(a, step->full_slice
                ? (step->slice ? "FULL SLICE PLAYS PAST THE STEP GATE" : "FULL SAMPLE PLAYS PAST THE STEP GATE")
                : "SAMPLE FOLLOWS THE STEP GATE");
        } else if (hold_repeat_hit(repeat, x, y, 107, 242, 22, 18) ||
            hold_repeat_hit(repeat, x, y, 133, 242, 22, 18))
            step_pitch(a, x < 133 ? -1 : 1);
        else if (hold_repeat_hit(repeat, x, y, 162, 242, 40, 18) ||
            hold_repeat_hit(repeat, x, y, 206, 242, 40, 18))
            transpose_pitch(a, x < 206 ? -1 : 1);
        else if (patch->sample.pcm && (hold_repeat_hit(repeat, x, y, 283, 242, 20, 18) ||
            hold_repeat_hit(repeat, x, y, 336, 242, 20, 18)))
            patch->sample.root = limit(patch->sample.root + (x < 310 ? -1 : 1), 12, 95);
        else if (x >= 357 && x < 390)
            for (int i = 0; i < ACID_STEPS; i++)
                patch->steps[i] = (AcidStep){.key = ACID_ROOT};
    } else if (hold_repeat_hit(repeat, x, y, 10, PAGE_Y, 34, 15)) {
        if (page)
            a->selected = (page - 1) * ACID_PAGE_STEPS;
    } else if (hold_repeat_hit(repeat, x, y, PAGE_NEXT_X, PAGE_Y, PAGE_NEXT_W, 15)) {
        if (acid_page_length(patch, page + 1) ||
            acid_set_page_length(&a->synth, page + 1, ACID_PAGE_STEPS))
            a->selected = (page + 1) * ACID_PAGE_STEPS;
    }
    drag(a, x);
}

static void edit_page_order(AcidApp *a, bool copy)
{
    int page = a->selected / ACID_PAGE_STEPS;
    int *other = &a->channel_step[1 - a->channel];
    acid_lock(a);
    bool changed = copy ? acid_copy_page(&a->synth, page) : acid_delete_page(&a->synth, page);
    if (changed) {
        AcidPatch *patch = &acid_current(a)->patch;
        if (*other / ACID_PAGE_STEPS > page)
            *other += copy ? ACID_PAGE_STEPS : -ACID_PAGE_STEPS;
        *other = acid_clamp_step(patch, *other);
        a->selected = acid_clamp_step(patch, a->selected + (copy ? ACID_PAGE_STEPS : 0));
    }
    acid_unlock(a);
    acid_status(a, copy ? (changed ? "COPIED TO NEXT PAGE" : "ALL EIGHT PAGES ARE IN USE") :
        (changed ? "CURRENT PAGE DELETED" : "KEEP AT LEAST ONE PAGE"));
}

static void reorder_page(AcidApp *a, int from, int to)
{
    acid_lock(a);
    bool moved = acid_reorder_page(&a->synth, from, to);
    if (moved) {
        int *positions[] = {&a->selected, &a->channel_step[1 - a->channel]};
        for (int i = 0; i < 2; i++) {
            int step = *positions[i];
            int page = acid_page_after_move(step / ACID_PAGE_STEPS, from, to);
            *positions[i] = page * ACID_PAGE_STEPS + step % ACID_PAGE_STEPS;
        }
    }
    acid_unlock(a);
    if (moved) {
        char label[48];
        snprintf(label, sizeof label, "PAGE %d MOVED TO %d", from + 1, to + 1);
        acid_status(a, label);
    }
}

static int page_row_at(const AcidApp *a, int x, int y)
{
    if (!hit(x, y, 10, PAGE_LIST_Y, 380, ACID_PAGES * PAGE_ROW_H))
        return -1;
    int page = (y - PAGE_LIST_Y) / PAGE_ROW_H;
    return acid_page_length(&a->synth.channels[0].patch, page) ? page : -1;
}

static void close_page_view(AcidApp *a)
{
    a->page_view = false;
    a->page_drag = a->page_hover = -1;
}

static void page_view_down(AcidApp *a, int x, int y)
{
    int selected = a->selected / ACID_PAGE_STEPS;
    int page = page_row_at(a, x, y);
    if (page >= 0) {
        if (page != selected)
            a->selected = page * ACID_PAGE_STEPS;
        a->page_drag = a->page_hover = page;
    } else if (hit(x, y, 302, 5, 88, 19)) {
        close_page_view(a);
    } else if (hit(x, y, 10, PAGE_ARROW_Y, 106, 22)) {
        reorder_page(a, selected, selected - 1);
    } else if (hit(x, y, 123, PAGE_ARROW_Y, 106, 22)) {
        reorder_page(a, selected, selected + 1);
    } else if (hit(x, y, PAGE_VIEW_COPY_X, PAGE_ARROW_Y, PAGE_VIEW_COPY_W, 22)) {
        edit_page_order(a, true);
    } else if (hit(x, y, PAGE_VIEW_DELETE_X, PAGE_ARROW_Y, PAGE_VIEW_DELETE_W, 22)) {
        edit_page_order(a, false);
    }
}

static void mouse_down(AcidApp *a, HoldRepeat *repeat, const SDL_MouseButtonEvent *event)
{
    int last_note_click = a->note_click_step;
    a->note_click_step = 0;
    a->last_note_key = SDLK_UNKNOWN;
    a->slice_preview = 0;
    int x = event->x, y = event->y;
    if (a->transpose_menu) {
        a->transpose_menu = false;
        if (event->button == SDL_BUTTON_LEFT) {
            if (hit(x, y, TRANSPOSE_MENU_X + 4, TRANSPOSE_AMOUNT_Y, TRANSPOSE_MENU_W - 8, 3 * TRANSPOSE_ROW_H))
                a->transpose_amount = transpose_amounts[(y - TRANSPOSE_AMOUNT_Y) / TRANSPOSE_ROW_H];
            else if (hit(x, y, TRANSPOSE_MENU_X + 4, TRANSPOSE_SCOPE_Y, TRANSPOSE_MENU_W - 8, 2 * TRANSPOSE_ROW_H))
                a->transpose_current = (y - TRANSPOSE_SCOPE_Y) / TRANSPOSE_ROW_H == 0;
        }
        return;
    }
    if (!a->fx_open && !a->page_view && a->wave_slot < 0 && event->button == SDL_BUTTON_RIGHT &&
        (hit(x, y, 162, 242, 40, 18) || hit(x, y, 206, 242, 40, 18))) {
        repeat->next = 0;
        a->wave_menu = a->input_menu = a->slice_menu = false;
        a->transpose_menu = true;
        return;
    }
    if (a->slice_menu) {
        a->slice_menu = false;
        if (event->button == SDL_BUTTON_LEFT) {
            const AcidPatch *patch = &acid_current(a)->patch;
            unsigned choices = patch->marker_count + 2;
            int columns = (choices + SLICE_MENU_ROWS - 1) / SLICE_MENU_ROWS;
            if (hit(x, y, a->slice_menu_x, a->slice_menu_y, columns * SLICE_MENU_W,
                    SDL_min(SLICE_MENU_ROWS, choices) * SLICE_MENU_ROW)) {
                unsigned slice = (x - a->slice_menu_x) / SLICE_MENU_W * SLICE_MENU_ROWS +
                    (y - a->slice_menu_y) / SLICE_MENU_ROW;
                if (slice < choices) {
                    acid_lock(a);
                    assign_slice(a, slice);
                    acid_unlock(a);
                }
            }
            return;
        }
    }
    if (a->input_menu) {
        if (event->button == SDL_BUTTON_LEFT && hit(x, y, INPUT_MENU_X + 5, INPUT_MENU_BUTTON_Y, 90, 18))
            acid_source_next(a);
        else if (event->button == SDL_BUTTON_LEFT && hit(x, y, INPUT_MENU_X + 100, INPUT_MENU_BUTTON_Y, 81, 18)) {
            acid_record(a);
            a->input_menu = !a->input;
        } else
            a->input_menu = false;
        return;
    }
    if (a->wave_menu) {
        wave_menu_down(a, x, y, event->button);
        return;
    }
    if (a->page_view) {
        if (event->button == SDL_BUTTON_LEFT)
            page_view_down(a, x, y);
        return;
    }
    if (a->wave_slot >= 0) {
        if (event->button == SDL_BUTTON_LEFT)
            wave_picker_click(a, x, y);
        return;
    }
    if (!a->fx_open && event->button == SDL_BUTTON_RIGHT &&
        !(SDL_GetModState() & KMOD_CTRL) && hit(x, y, WAVE_X, WAVE_Y, WAVE_W, WAVE_H)) {
        open_wave_menu(a, x, y);
        return;
    }
    if (!a->fx_open && event->button == SDL_BUTTON_LEFT && hit(x, y, CLEAR_ALL_X, FOOTER_Y, CLEAR_ALL_W, 16)) {
        if (a->input || a->media_thread || a->picker_pid > 0) {
            a->clear_deadline = 0;
            acid_status(a, "FINISH FILE OR RECORDING FIRST");
        } else if (!a->clear_deadline || SDL_GetTicks64() > a->clear_deadline) {
            a->clear_deadline = SDL_GetTicks64() + 3000;
            acid_status(a, "CLICK CLEAR ALL AGAIN");
        } else {
            acid_lock(a);
            acid_pair_clear(&a->synth);
            acid_unlock(a);
            a->clear_deadline = 0;
            a->channel = a->selected = a->channel_step[0] = a->channel_step[1] = 0;
            a->wave_start = a->wave_span = 0;
            a->project_path[0] = '\0';
            a->page_edit = false;
            a->drag = DRAG_NONE;
            acid_status(a, "BOTH CHANNELS CLEARED");
        }
        return;
    }
    a->clear_deadline = 0;
    if (!a->fx_open && event->button == SDL_BUTTON_LEFT &&
        hit(x, y, PAGE_LENGTH_X, PAGE_Y, PAGE_LENGTH_W, 15)) {
        a->page_edit = true;
        a->page_draft = 0;
        acid_status(a, "TYPE 1-16 STEPS FOR THIS PAGE AND PRESS ENTER");
        return;
    }
    a->page_edit = false;
    if (a->fx_open) {
        if (event->button == SDL_BUTTON_LEFT)
            fx_click(a, x, y);
    } else if (event->button == SDL_BUTTON_LEFT && hit(x, y, 10, NOTE_Y, STEP_X - 13, 19)) {
        open_fx(a, ACID_FX_SEQUENCE);
    } else if (event->button == SDL_BUTTON_RIGHT && !(SDL_GetModState() & KMOD_CTRL) &&
               hit(x, y, STEP_X, 153, STEP_W * ACID_PAGE_STEPS, SLIDE_Y + 15 - 153)) {
        int page = a->selected / ACID_PAGE_STEPS;
        int column = (x - STEP_X) / STEP_W;
        if (column < acid_page_length(&acid_current(a)->patch, page)) {
            a->selected = page * ACID_PAGE_STEPS + column;
            open_fx(a, ACID_FX_STEP);
        }
    } else if (event->button == SDL_BUTTON_LEFT && hit(x, y, 10, 34, 76, 20)) {
        acid_select_channel(a, x >= 50);
        char label[56];
        const Pad *sample = &acid_current(a)->patch.sample;
        snprintf(label, sizeof label, "CHANNEL %c  %s", 'A' + a->channel,
            sample->pcm ? sample->name : "");
        acid_status(a, label);
    } else if (event->button == SDL_BUTTON_LEFT && hit(x, y, 92, 34, 118, 20)) {
        a->wave_slot = x >= 152;
        a->wave_offset = 0;
        a->wave_search[0] = '\0';
        SDL_StartTextInput();
    } else if (event->button == SDL_BUTTON_LEFT &&
               hit(x, y, PAGE_VIEW_X, PAGE_Y, PAGE_VIEW_W, 15)) {
        a->page_view = true;
        a->page_drag = a->page_hover = -1;
        acid_status(a, "DRAG A PAGE OR USE THE MOVE BUTTONS");
    } else if (event->button == SDL_BUTTON_LEFT &&
               hit(x, y, PAGE_PLAY_X, PAGE_PLAY_Y, PAGE_PLAY_W, 16)) {
        playback_page(a);
    } else if (hit(x, y, 349, 282, 41, 16)) {
        open_fx(a, ACID_FX_MASTER);
    } else if (hit(x, y, 10, SAMPLE_ACTION_Y, 62, SAMPLE_ACTION_H))
        acid_open(a);
    else if (hit(x, y, INPUT_X, SAMPLE_ACTION_Y, INPUT_W, SAMPLE_ACTION_H)) {
        if (a->input)
            acid_record(a);
        else if (event->button == SDL_BUTTON_LEFT)
            a->input_menu = true;
    } else if (a->tape.open && event->button == SDL_BUTTON_LEFT && hit(x, y, 272, SAMPLE_ACTION_Y, 58, SAMPLE_ACTION_H))
        acid_send_to_tape(a, (SDL_GetModState() & KMOD_SHIFT) != 0);
    else if (hit(x, y, 78, SAMPLE_ACTION_Y, 76, SAMPLE_ACTION_H))
        acid_export(a);
    else if (hit(x, y, PROJECT_OPEN_X, PROJECT_Y, PROJECT_OPEN_W, PROJECT_BUTTON_H))
        acid_open_project(a);
    else if (hit(x, y, PROJECT_SAVE_X, PROJECT_Y, PROJECT_SAVE_W, PROJECT_BUTTON_H))
        acid_save_project(a);
    else if (hit(x, y, AUDITION_X, SAMPLE_ACTION_Y, AUDITION_W, SAMPLE_ACTION_H) && !a->input) {
        acid_lock(a);
        if (acid_current(a)->patch.sample.pcm) {
            bool start = !acid_current(a)->audition;
            acid_pair_stop(&a->synth);
            acid_current(a)->audition = start;
            acid_current(a)->audition_pos = 0;
            acid_current(a)->audition_slice = acid_current(a)->patch.steps[a->selected].slice;
            acid_current(a)->audition_end_override = acid_current(a)->patch.steps[a->selected].end_override;
            acid_status(a, !start ? "AUDITION STOPPED" :
                acid_current(a)->audition_slice ? "AUDITIONING THE SELECTED SLICE" : "AUDITIONING THE TRIMMED SAMPLE");
        }
        acid_unlock(a);
    } else if (hit(x, y, 237, 5, 53, 19))
        playback(a);
    else {
        acid_lock(a);
        edit_click(a, repeat, x, y, event->button, last_note_click);
        if (event->button != SDL_BUTTON_LEFT)
            repeat->next = 0;
        acid_unlock(a);
    }
}

static void keyboard(AcidApp *a, const SDL_KeyboardEvent *key)
{
    a->note_click_step = 0;
    a->clear_deadline = 0;
    SDL_Keycode symbol = key->keysym.sym;
    if (!key->repeat && (key->keysym.mod & KMOD_CTRL) && (key->keysym.mod & KMOD_SHIFT) && symbol==SDLK_s) {
        if (!sample_share_open("acid")) acid_status(a,"COULD NOT OPEN SAMPLE SEND");
        return;
    }
    if (a->wave_menu || a->input_menu || a->slice_menu || a->transpose_menu) {
        if (symbol == SDLK_ESCAPE) {
            a->wave_menu = false;
            a->input_menu = false;
            a->slice_menu = false;
            a->transpose_menu = false;
        }
        return;
    }
    if (a->wave_slot < 0 && !a->fx_picker && !a->page_edit && !key->repeat &&
        !(key->keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI))) {
        int index = theme_index(symbol);
        if (index >= 0) {
            if (symbol == SDLK_SLASH)
                mix_theme(a);
            else
                a->theme = a->sound_theme = a->sequence_theme = (unsigned)index;
            update_brand(a);
            if (!save_theme(a))
                acid_status(a, "COULD NOT SAVE THEME");
            return;
        }
    }
    if (a->page_view) {
        int page = a->selected / ACID_PAGE_STEPS;
        if (symbol == SDLK_ESCAPE || symbol == SDLK_RETURN || symbol == SDLK_KP_ENTER)
            close_page_view(a);
        else if (a->page_drag < 0 && (symbol == SDLK_UP || symbol == SDLK_DOWN))
            reorder_page(a, page, page + (symbol == SDLK_UP ? -1 : 1));
        else if (symbol == SDLK_SPACE && !key->repeat)
            playback(a);
        return;
    }
    if (a->wave_slot >= 0) {
        if (symbol == SDLK_ESCAPE)
            close_wave_picker(a);
        else if (symbol == SDLK_BACKSPACE) {
            size_t length = strlen(a->wave_search);
            if (length)
                a->wave_search[length - 1] = '\0';
            a->wave_offset = 0;
        } else if (symbol == SDLK_UP || symbol == SDLK_DOWN) {
            move_wave_picker(a, symbol == SDLK_UP ? -1 : 1);
        } else if (symbol == SDLK_RETURN || symbol == SDLK_KP_ENTER) {
            AcidWave results[ACID_WAVES];
            if (a->wave_offset < wave_matches(a, results))
                choose_wave(a, results[a->wave_offset]);
        }
        return;
    }
    if (a->page_edit) {
        if (symbol == SDLK_ESCAPE) {
            a->page_edit = false;
            acid_status(a, "PAGE LENGTH EDIT CANCELED");
        } else if (symbol == SDLK_RETURN || symbol == SDLK_KP_ENTER) {
            if (a->page_draft >= 1 && a->page_draft <= ACID_PAGE_STEPS) {
                int page = a->selected / ACID_PAGE_STEPS;
                acid_lock(a);
                acid_set_page_length(&a->synth, page, a->page_draft);
                a->selected = acid_clamp_step(&acid_current(a)->patch, a->selected);
                acid_unlock(a);
                a->page_edit = false;
                char message[48];
                snprintf(message, sizeof message, "PAGE %d SET TO %d STEP%s", page + 1, a->page_draft,
                    a->page_draft == 1 ? "" : "S");
                acid_status(a, message);
            } else {
                acid_status(a, "ENTER A PAGE LENGTH FROM 1 TO 16");
            }
        } else if (symbol == SDLK_BACKSPACE) {
            a->page_draft /= 10;
        } else if (!key->repeat && !(key->keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI))) {
            int digit = -1;
            if (symbol >= SDLK_0 && symbol <= SDLK_9)
                digit = symbol - SDLK_0;
            else if (symbol == SDLK_KP_0)
                digit = 0;
            else if (symbol >= SDLK_KP_1 && symbol <= SDLK_KP_9)
                digit = symbol - SDLK_KP_1 + 1;
            if (digit >= 0 && a->page_draft < 10)
                a->page_draft = a->page_draft * 10 + digit;
        }
        return;
    }
    int pitch = note_key_pitch(symbol);
    if (pitch < 0 || (key->keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)))
        a->last_note_key = SDLK_UNKNOWN;
    if (a->fx_picker) {
        if (symbol == SDLK_ESCAPE)
            close_fx_picker(a);
        else if (symbol == SDLK_BACKSPACE) {
            size_t length = strlen(a->fx_search);
            if (length)
                a->fx_search[length - 1] = '\0';
            a->fx_offset = 0;
        }
        return;
    }
    if (a->fx_open) {
        if (symbol == SDLK_ESCAPE) {
            if (a->fx_dropdown >= 0)
                a->fx_dropdown = -1;
            else
                a->fx_open = false;
        }
        else if (symbol == SDLK_SPACE && !key->repeat)
            playback(a);
        return;
    }
    if (key->keysym.mod & KMOD_CTRL) {
        if (!key->repeat && symbol == SDLK_o)
            acid_open_project(a);
        else if (!key->repeat && symbol == SDLK_s)
            acid_save_project(a);
        return;
    }
    if (symbol == SDLK_SPACE && !key->repeat) {
        playback(a);
        return;
    }
    if (pitch >= 0) {
        if (!key->repeat && !(key->keysym.mod & (KMOD_ALT | KMOD_GUI))) {
            acid_lock(a);
            enter_step_note(a, symbol, pitch);
            acid_unlock(a);
        }
        return;
    }
    acid_lock(a);
    AcidPatch *patch = &acid_current(a)->patch;
    if (symbol == SDLK_LEFT) {
        a->slice_preview = 0;
        a->selected = acid_clamp_step(patch, a->selected ? a->selected - 1 : ACID_STEPS - 1);
    } else if (symbol == SDLK_RIGHT) {
        a->slice_preview = 0;
        a->selected = acid_next_step(patch, a->selected);
    } else if (symbol == SDLK_UP || symbol == SDLK_DOWN)
        step_pitch(a, symbol == SDLK_UP ? 1 : -1);
    else if (symbol == SDLK_DELETE || symbol == SDLK_BACKSPACE)
        acid_current(a)->patch.steps[a->selected].enabled = false;
    else if (symbol == SDLK_ESCAPE)
        acid_pair_stop(&a->synth);
    acid_unlock(a);
}

static void window_to_ui(SDL_Window *window, int *x, int *y)
{
    int width, height;
    SDL_GetWindowSize(window, &width, &height);
    *x = (int)((int64_t)*x * ACID_WIDTH / SDL_max(1, width));
    *y = (int)((int64_t)*y * ACID_HEIGHT / SDL_max(1, height));
}

static void wheel(AcidApp *a, SDL_Window *window, const SDL_MouseWheelEvent *wheel_event)
{
    a->note_click_step = 0;
    if (a->page_view || a->wave_menu || a->input_menu || a->slice_menu)
        return;
    a->last_note_key = SDLK_UNKNOWN;
    int amount = wheel_event->direction == SDL_MOUSEWHEEL_FLIPPED ? -wheel_event->y : wheel_event->y;
    if (a->wave_slot >= 0) {
        move_wave_picker(a, -amount);
        return;
    }
    int x, y;
#if SDL_VERSION_ATLEAST(2, 26, 0)
    x = wheel_event->mouseX;
    y = wheel_event->mouseY;
#else
    SDL_GetMouseState(&x, &y);
#endif
    window_to_ui(window, &x, &y);
    if (a->fx_open) {
        if (a->fx_picker) {
            fx_page(a, -amount);
        } else if (a->fx_scope != ACID_FX_MASTER && a->fx_dropdown < 0) {
            const FxOverrides *effect = selected_rack_effect(a);
            if (effect) {
                const FxDefinition *definition = effect_definition(a, effect->name);
                adjust_rack_fx(a, control_at(a, selected_fx_rack(a), definition, x, y), amount, false);
            }
        }
        return;
    }
    if (hit(x, y, WAVE_X, WAVE_Y, WAVE_W, WAVE_H)) {
        if (a->wave_view == ACID_WAVE_SAMPLE)
            acid_wave_zoom(a, x - WAVE_X, amount);
        return;
    }
    acid_lock(a);
    if (hit(x, y, STEP_X, NOTE_Y, STEP_W * ACID_PAGE_STEPS, 19)) {
        int page = a->selected / ACID_PAGE_STEPS;
        int column = (x - STEP_X) / STEP_W;
        if (column < acid_page_length(&acid_current(a)->patch, page)) {
            a->selected = page * ACID_PAGE_STEPS + column;
            step_pitch(a, amount);
        }
    } else if (hit(x, y, 296, 5, 94, 19)) {
        int bpm = limit(acid_current(a)->patch.bpm + amount, 40, 240);
        a->synth.channels[0].patch.bpm = a->synth.channels[1].patch.bpm = bpm;
    }
    acid_unlock(a);
}

static void end_drag(AcidApp *a)
{
    a->fx_drag_index = -1;
    a->drag = DRAG_NONE;
    acid_lock(a);
    acid_end_touch(acid_current(a));
    acid_unlock(a);
}

static bool marker_press_moved(const AcidApp *a, int x, int y)
{
    return a->wave_press_moved || abs(x - a->wave_press_x) >= MARKER_DRAG_DISTANCE ||
        abs(y - a->wave_press_y) >= MARKER_DRAG_DISTANCE;
}

static SDL_Surface *load_art(const char *name)
{
    char path[4096];
    const char *icons = SDL_getenv("TEMPORAMAN_ICON_DIR");
    snprintf(path, sizeof path, "%s/%s", icons && *icons ? icons : "/usr/local/share/icons", name);
    SDL_Surface *image = SDL_LoadBMP(path);
    if (!image) {
        char *base = SDL_GetBasePath();
        if (base) {
            int size = snprintf(path, sizeof path, "%s../../deploy/desktop/icons/%s", base, name);
            if (size > 0 && size < (int)sizeof path)
                image = SDL_LoadBMP(path);
            SDL_free(base);
        }
    }
    if (!image)
        return NULL;
    SDL_Surface *art = SDL_ConvertSurfaceFormat(image, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(image);
    return art;
}

int main(int argc, char **argv)
{
    static AcidApp app = {.source = -1, .drag = DRAG_NONE, .wave_slot = -1, .running = true, .transpose_amount = 12};
    acid_pair_clear(&app.synth);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) < 0) {
        fprintf(stderr, "%s\n", SDL_GetError());
        return 1;
    }
    srand((unsigned)SDL_GetPerformanceCounter());
    load_theme(&app);
    acid_session_restore(&app);
    SDL_Window *window = SDL_CreateWindow("TemporAcid", SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED, ACID_WIDTH, ACID_HEIGHT, SDL_WINDOW_RESIZABLE);
    app.renderer = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE) : NULL;
    if (!app.renderer) {
        fprintf(stderr, "%s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    app.logo_art = load_art("temporacid-window.bmp");
    app.wordmark_art = load_art("temporacid-wordmark.bmp"); /* Pacifico wordmark mask. */
    if (app.logo_art)
        SDL_SetWindowIcon(window, app.logo_art);
    update_brand(&app);
    const char *bank = SDL_getenv("TEMPORAMAN_ACID_OSCILLATORS");
    bool loaded = acid_bank_load(bank ? bank :
        "/usr/local/share/temporaman/figlib-sampler/acid-oscillators.bin");
    if (!loaded && !bank) {
        char *base = SDL_GetBasePath();
        if (base) {
            char path[4096];
            int n = snprintf(path, sizeof path, "%sacid-oscillators.bin", base);
            if (n > 0 && n < (int)sizeof path)
                loaded = acid_bank_load(path);
            SDL_free(base);
        }
    }
    if (!loaded)
        fprintf(stderr, "TemporAcid: FigLib54 oscillator bank unavailable\n");
    SDL_AudioSpec spec = {.freq = JB_RATE, .format = AUDIO_F32SYS, .channels = JB_CHANNELS,
        .samples = 512, .callback = acid_output, .userdata = &app};
    app.output = SDL_OpenAudioDevice(NULL, 0, &spec, NULL, 0);
    if (app.output)
        SDL_PauseAudioDevice(app.output, 0);
    acid_status(&app, app.output ? "QWERTYU 23567 SET NOTES. SPACE PLAYS." : "AUDIO UNAVAILABLE. WAV EXPORT STILL WORKS");
    if (argc == 2)
        acid_import(&app, argv[1]);
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    int drawn = draw(&app);
    int last_tick = -1;
    bool preview_drawn = false;
    HoldRepeat repeat = {0};
    MobileServer mobile = {0};
    while (app.running) {
        SDL_Event event;
        bool dirty = SDL_WaitEventTimeout(&event, 32) != 0;
        if (app.clear_deadline && SDL_GetTicks64() > app.clear_deadline) {
            app.clear_deadline = 0;
            acid_status(&app, "CLEAR CANCELED");
            dirty = true;
        }
        if (dirty) {
            do {
                switch (event.type) {
                case SDL_QUIT: app.running = false; break;
                case SDL_MOUSEBUTTONDOWN:
                    repeat.next = 0;
                    window_to_ui(window, &event.button.x, &event.button.y);
                    mouse_down(&app, &repeat, &event.button);
                    break;
                case SDL_MOUSEBUTTONUP:
                    repeat.next = 0;
                    if (event.button.button == SDL_BUTTON_LEFT &&
                        (app.drag == DRAG_MARKER || app.drag == DRAG_NEW_MARKER)) {
                        window_to_ui(window, &event.button.x, &event.button.y);
                        if (!marker_press_moved(&app, event.button.x, event.button.y) &&
                            hit(event.button.x, event.button.y, WAVE_X, WAVE_Y, WAVE_W, WAVE_H)) {
                            acid_lock(&app);
                            change_wave_marker(&app, acid_wave_frame(&app, app.wave_press_x - WAVE_X), app.drag_marker);
                            acid_unlock(&app);
                        }
                    }
                    if (app.page_view && app.page_drag >= 0 && event.button.button == SDL_BUTTON_LEFT) {
                        window_to_ui(window, &event.button.x, &event.button.y);
                        reorder_page(&app, app.page_drag, page_row_at(&app, event.button.x, event.button.y));
                        app.page_drag = app.page_hover = -1;
                    }
                    end_drag(&app);
                    break;
                case SDL_WINDOWEVENT:
                    if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
                        event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                        end_drag(&app);
                        app.page_drag = app.page_hover = -1;
                        app.wave_menu = false;
                        app.input_menu = false;
                        app.slice_menu = false;
                        app.fx_dropdown = -1;
                    }
                    if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
                        event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                        event.window.event == SDL_WINDOWEVENT_LEAVE)
                        repeat.next = 0;
                    break;
                case SDL_MOUSEMOTION:
                    window_to_ui(window, &event.motion.x, &event.motion.y);
                    hold_repeat_motion(&repeat, event.motion.x, event.motion.y);
                    if (app.page_view && app.page_drag >= 0)
                        app.page_hover = page_row_at(&app, event.motion.x, event.motion.y);
                    if (app.fx_open && app.fx_scope != ACID_FX_MASTER && app.fx_drag_index >= 0)
                        adjust_rack_fx(&app, app.fx_drag_index, (app.fx_drag_y - event.motion.y) / 75.f, true);
                    if (app.drag == DRAG_MARKER || app.drag == DRAG_NEW_MARKER)
                        app.wave_press_moved = marker_press_moved(&app, event.motion.x, event.motion.y);
                    if (app.drag != DRAG_NONE && (app.drag != DRAG_MARKER || app.wave_press_moved)) {
                        acid_lock(&app);
                        drag(&app, event.motion.x);
                        acid_unlock(&app);
                    }
                    break;
                case SDL_MOUSEWHEEL: wheel(&app, window, &event.wheel); break;
                case SDL_KEYDOWN:
                    repeat.next = 0;
                    keyboard(&app, &event.key);
                    break;
                case SDL_TEXTINPUT:
                    if (app.fx_picker || app.wave_slot >= 0) {
                        char *search = app.fx_picker ? app.fx_search : app.wave_search;
                        size_t capacity = app.fx_picker ? sizeof app.fx_search : sizeof app.wave_search;
                        size_t length = strlen(search);
                        for (const unsigned char *p = (const unsigned char *)event.text.text;
                             *p && length < capacity - 1; p++)
                            if (*p >= 32 && *p < 127)
                                search[length++] = *p;
                        search[length] = '\0';
                        if (app.fx_picker)
                            app.fx_offset = 0;
                        else
                            app.wave_offset = 0;
                    }
                    break;
                case SDL_DROPFILE:
                    repeat.next = 0;
                    app.wave_menu = false;
                    app.input_menu = false;
                    app.slice_menu = false;
                    if (event.drop.file)
                        acid_import(&app, event.drop.file);
                    SDL_free(event.drop.file);
                    break;
                case SDL_AUDIODEVICEREMOVED:
                    if (app.input && event.adevice.iscapture && event.adevice.which == app.input)
                        acid_capture_finish(&app);
                    break;
                default: break;
                }
            } while (SDL_PollEvent(&event));
        }
        if (mobile_poll(&mobile, "acid", &app, acid_mobile_command))
            dirty = true;
        if (app.input) {
            acid_drain(&app);
            if (app.capture_error || app.taken == JB_RIFF_FRAMES)
                acid_capture_finish(&app);
            dirty = true;
        }
        if (app.running && tape_poll_open(&app.tape, SDL_GetTicks64()))
            dirty = true;
        if (app.running && acid_media_poll(&app))
            dirty = true;
        if (app.running && acid_fx_poll(&app))
            dirty = true;
        if (app.running)
            acid_session_poll(&app);
        acid_lock(&app);
        if (app.running && hold_repeat_due(&repeat)) {
            edit_click(&app, &repeat, repeat.click.x, repeat.click.y, SDL_BUTTON_LEFT, 0);
            dirty = true;
        }
        int playing = acid_current(&app)->step;
        bool preview = acid_current(&app)->audition;
        int tick = acid_current(&app)->automation_tick;
        bool sample_track = acid_current(&app)->patch.sample.pcm && (acid_current(&app)->patch.oscillators[0] == ACID_SAMPLE ||
            acid_current(&app)->patch.oscillators[1] == ACID_SAMPLE);
        bool motion = (acid_current(&app)->patch.automated || sample_track || acid_current(&app)->slice_voice_count) &&
            last_tick != tick;
        bool monitor = app.wave_view != ACID_WAVE_SAMPLE && !app.page_view && !app.fx_open && app.wave_slot < 0 &&
            app.monitor_written - app.monitor_drawn >= ACID_MONITOR_INTERVAL;
        acid_unlock(&app);
        if (dirty || drawn != playing || preview || preview_drawn || motion || monitor) {
            drawn = draw(&app);
            preview_drawn = preview;
            last_tick = tick;
        }
    }
    mobile_close(&mobile);
    if (app.input)
        acid_capture_finish(&app);
    if (app.output)
        SDL_CloseAudioDevice(app.output);
    app.output = 0;
    SDL_HideWindow(window);
    acid_media_close(&app);
    app.media_thread = NULL;
    acid_session_close(&app);
    acid_fx_close(&app);
    acid_bank_close();
    for (int channel = 0; channel < 2; channel++)
        jb_clear(&app.synth.channels[channel].patch.sample);
    SDL_DestroyTexture(app.spectrum_texture);
    SDL_DestroyTexture(app.logo_texture);
    SDL_DestroyTexture(app.wordmark_texture);
    SDL_FreeSurface(app.logo_art);
    SDL_FreeSurface(app.wordmark_art);
    SDL_DestroyRenderer(app.renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
