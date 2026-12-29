/* SPDX-License-Identifier: GPL-3.0-only */
#include <SDL.h>
#include <errno.h>
#include <sys/file.h>
#include <fcntl.h>

/* The host core supplies firmware versions of these routines. */
#undef memset
#undef memcpy
#include "../web/emu/felucca_web.c"

enum { WIDTH = 480, HEIGHT = 480, LCD_SIZE = 240, NOTES = 27,
       MASTER = NE, AUDIO_FRAMES = 256 };

static const SDL_Rect lcd = {0, 0, WIDTH, HEIGHT};
enum {
    MAP_NOTE = NB, MAP_HOME = MAP_NOTE + NOTES, MAP_PLAY, MAP_SELECT_UP, MAP_SELECT_DOWN,
    MAP_ALGO_UP, MAP_ALGO_DOWN, MAP_TURN_UP, MAP_TURN_DOWN, MAP_FOCUS, MAP_COUNT
};

static const SDL_Scancode default_keys[MAP_COUNT] = {
    SDL_SCANCODE_4, SDL_SCANCODE_F2, SDL_SCANCODE_3, SDL_SCANCODE_9,
    SDL_SCANCODE_2, SDL_SCANCODE_8, SDL_SCANCODE_F1, SDL_SCANCODE_0,
    SDL_SCANCODE_1, SDL_SCANCODE_7, SDL_SCANCODE_MINUS, SDL_SCANCODE_EQUALS,
    SDL_SCANCODE_LEFTBRACKET, SDL_SCANCODE_RIGHTBRACKET,
    [MAP_NOTE] = SDL_SCANCODE_Z, SDL_SCANCODE_S, SDL_SCANCODE_X, SDL_SCANCODE_D, SDL_SCANCODE_C,
    SDL_SCANCODE_F, SDL_SCANCODE_V, SDL_SCANCODE_B, SDL_SCANCODE_H, SDL_SCANCODE_N,
    SDL_SCANCODE_J, SDL_SCANCODE_M, SDL_SCANCODE_COMMA, SDL_SCANCODE_L,
    SDL_SCANCODE_PERIOD, SDL_SCANCODE_SEMICOLON, SDL_SCANCODE_SLASH, SDL_SCANCODE_APOSTROPHE,
    SDL_SCANCODE_Q, SDL_SCANCODE_W, SDL_SCANCODE_E, SDL_SCANCODE_R, SDL_SCANCODE_T,
    SDL_SCANCODE_Y, SDL_SCANCODE_U, SDL_SCANCODE_I, SDL_SCANCODE_O,
    [MAP_HOME] = SDL_SCANCODE_HOME, SDL_SCANCODE_SPACE, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN,
    SDL_SCANCODE_RIGHT, SDL_SCANCODE_LEFT, SDL_SCANCODE_PAGEUP, SDL_SCANCODE_PAGEDOWN, SDL_SCANCODE_TAB,
};

enum { SCREEN_NONE, SCREEN_PARAM, SCREEN_MASTER, SCREEN_PATTERN };
typedef struct {
    fm_knob_t knob;
    int kind, track, row, top, bottom;
} ScreenControl;

typedef struct {
    SDL_Renderer *renderer;
    SDL_Texture *screen, *tape_label;
    SDL_AudioDeviceID audio;
    SDL_Scancode bindings[MAP_COUNT];
    const char *keymap_path;
    uint32_t keyboard_buttons, shortcuts, keyboard_notes, mouse_buttons, mouse_notes;
    uint32_t screen_draws, flash_writes;
    int mouse_x, mouse_y, focused;
    int quit, save_failed;
    ScreenControl screen_control;
    int screen_drag, screen_page, screen_y, screen_value, screen_last;
    const char *project, *executable;
    pid_t tape_pid;
    int tape_open;
    uint32_t tape_check;
} Desktop;

static int inside(SDL_Rect rect, int x, int y)
{
    return SDL_PointInRect(&(SDL_Point){x, y}, &rect);
}

static void sync_input(const Desktop *desktop)
{
    web_buttons(desktop->keyboard_buttons | desktop->shortcuts | desktop->mouse_buttons);
    web_keys(desktop->keyboard_notes | desktop->mouse_notes);
}

static void turn_knob(int role, int steps)
{
    if (role == MASTER) {
        int volume = (int)web_master_adc + steps * 18;
        web_master((uint32_t)(volume < 0 ? 0 : volume));
    } else {
        web_enc((uint32_t)role, steps);
    }
}

static int binding_for(const SDL_Scancode *bindings, SDL_Scancode key)
{
    if (key != SDL_SCANCODE_UNKNOWN)
        for (int action = 0; action < MAP_COUNT; ++action)
            if (bindings[action] == key)
                return action;
    return -1;
}

static int reserved_key(SDL_Scancode key)
{
    return key == SDL_SCANCODE_ESCAPE || key == SDL_SCANCODE_BACKSPACE;
}

static void release_inputs(Desktop *desktop)
{
    desktop->keyboard_buttons = desktop->keyboard_notes = desktop->shortcuts = 0;
    desktop->mouse_buttons = desktop->mouse_notes = 0;
    desktop->screen_drag = 0;
    SDL_CaptureMouse(SDL_FALSE);
    sync_input(desktop);
}

#include "tape_export.c"

static void keyboard(Desktop *desktop, const SDL_KeyboardEvent *event)
{
    SDL_Scancode key = event->keysym.scancode;
    int pressed = event->type == SDL_KEYDOWN;
    if (key==SDL_SCANCODE_T && (event->keysym.mod & KMOD_CTRL)) {
        if (pressed && !event->repeat) tape_open_export(desktop);
        return;
    }
    if (key == SDL_SCANCODE_ESCAPE) {
        if (pressed && !event->repeat) {
            release_inputs(desktop);
            fm_page(FM_RACK);
            fm_ui.dirty = 1;
        }
        return;
    }

    if (key == SDL_SCANCODE_TAB) {
        if (pressed && !event->repeat) {
            uint32_t track=fm_ui.track,pattern=fm_edit_pattern();
            if (fm.playing && fm.mode==FM_SONG)
                pattern=fm.song_pending & (1u<<track) ? fm.song_queue[track] : fm.song_pattern[track];
            else if (fm_copy_song_destination(track)) pattern=fm_ui.copy_dest;
            int bank=(int)(pattern/FM_PATTERNS);
            int next=(bank+(event->keysym.mod & KMOD_SHIFT ? FM_BANKS-1 : 1))%FM_BANKS;
            fm_pattern_change(next-bank,1);
            fm_ui.dirty=1;
        }
        return;
    }

    /* The effects section starts at Master; arrows reach the other modules. */
    if (key == SDL_SCANCODE_5 || key == SDL_SCANCODE_6) {
        if (pressed && !event->repeat) {
            desktop->screen_drag = 0;
            SDL_CaptureMouse(SDL_FALSE);
            fm_page(FM_MASTER);
            fm_ui.dirty = 1;
        }
        return;
    }

    if (fm_ui.page == FM_RACK && (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_DOWN ||
            key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_RIGHT)) {
        if (pressed) {
            int vertical = key == SDL_SCANCODE_UP || key == SDL_SCANCODE_DOWN;
            int delta = key == SDL_SCANCODE_UP || key == SDL_SCANCODE_LEFT ? -1 : 1;
            turn_knob(vertical ? EN_ALGO : EN_SELECT, delta);
        }
        return;
    }
    int action = key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER ?
        B_ARP : binding_for(desktop->bindings, key);
    if (action >= MAP_SELECT_UP) {
        if (!pressed)
            return;
        switch (action) {
        case MAP_SELECT_UP: turn_knob(EN_SELECT, 1); break;
        case MAP_SELECT_DOWN: turn_knob(EN_SELECT, -1); break;
        case MAP_ALGO_UP: turn_knob(EN_ALGO, 1); break;
        case MAP_ALGO_DOWN: turn_knob(EN_ALGO, -1); break;
        case MAP_TURN_UP: turn_knob(desktop->focused, 1); break;
        case MAP_TURN_DOWN: turn_knob(desktop->focused, -1); break;
        case MAP_FOCUS:
            if (!event->repeat)
                desktop->focused = (desktop->focused +
                    (event->keysym.mod & KMOD_SHIFT ? MASTER : 1)) % (MASTER + 1);
            break;
        }
    } else if (action >= 0 && !event->repeat) {
        uint32_t *held, bit;
        if (action >= MAP_HOME) {
            held = &desktop->shortcuts;
            bit = 1u << (action == MAP_HOME ? B_HOME : B_PLAY);
        } else if (action >= MAP_NOTE) {
            held = &desktop->keyboard_notes;
            bit = 1u << (action - MAP_NOTE);
        } else {
            held = &desktop->keyboard_buttons;
            bit = 1u << action;
        }
        *held = pressed ? *held | bit : *held & ~bit;
        sync_input(desktop);
    }
}

#include "mouse_controls.c"

static void mouse_press(Desktop *desktop, const SDL_MouseButtonEvent *event)
{
    int x = event->x, y = event->y;
    desktop->mouse_x = x;
    desktop->mouse_y = y;
    if (event->button != SDL_BUTTON_LEFT)
        return;
    if (desktop->tape_open && !web_boot_ms && inside(tape_button,x,y)) {
        tape_open_export(desktop);return;
    }
    if (inside(lcd, x, y)) {
        if (web_boot_ms == 0)
            screen_press(desktop, (x - lcd.x) / 2, (y - lcd.y) / 2);
        return;
    }

}

static void handle_event(Desktop *desktop, const SDL_Event *event)
{
    switch (event->type) {
    case SDL_QUIT:
        desktop->quit = 1;
        break;
    case SDL_WINDOWEVENT:
        if (event->window.event == SDL_WINDOWEVENT_FOCUS_LOST)
            release_inputs(desktop);
        break;
    case SDL_KEYDOWN:
    case SDL_KEYUP:
        keyboard(desktop, &event->key);
        break;
    case SDL_MOUSEBUTTONDOWN:
        mouse_press(desktop, &event->button);
        break;
    case SDL_MOUSEBUTTONUP:
        if (event->button.button == SDL_BUTTON_LEFT) {
            desktop->screen_drag = 0;
            SDL_CaptureMouse(SDL_FALSE);
            desktop->mouse_buttons = desktop->mouse_notes = 0;
            sync_input(desktop);
        }
        break;
    case SDL_MOUSEMOTION:
        desktop->mouse_x = event->motion.x;
        desktop->mouse_y = event->motion.y;
        if (desktop->screen_drag)
            screen_motion(desktop, (desktop->mouse_y - lcd.y) / 2);
        break;
    case SDL_MOUSEWHEEL: {
        if (inside(lcd, desktop->mouse_x, desktop->mouse_y) && web_boot_ms == 0) {
            screen_wheel(desktop, (desktop->mouse_x - lcd.x) / 2,
                         (desktop->mouse_y - lcd.y) / 2,
                         event->wheel.y * (event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1 : 1));
            break;
        }
        break;
    }
    }
}

static void draw(Desktop *desktop)
{
    SDL_Renderer *renderer = desktop->renderer;
    SDL_SetRenderDrawColor(renderer, 12, 14, 13, 255);
    SDL_RenderClear(renderer);
    uint32_t draws = web_screen_draws();
    if (desktop->screen_draws != draws) {
        uint16_t pixels[LCD_SIZE * LCD_SIZE];
        const uint16_t *screen = web_screen();
        for (int i = 0; i < LCD_SIZE * LCD_SIZE; ++i)
            pixels[i] = swap16(screen[i]);
        SDL_UpdateTexture(desktop->screen, NULL, pixels, LCD_SIZE * sizeof(uint16_t));
        desktop->screen_draws = draws;
    }
    SDL_RenderCopy(renderer, desktop->screen, NULL, &lcd);
    tape_draw_button(desktop);
    SDL_RenderPresent(renderer);
}

static int load_project(const char *path)
{
    web_nor_erase();
    if (!path)
        return 0;
    FILE *file = fopen(path, "rb");
    if (!file)
        return errno == ENOENT ? 0 : -1;
    int valid = fread(web_nor(), 1, web_nor_size(), file) == web_nor_size() &&
                fgetc(file) == EOF && !ferror(file);
    fclose(file);
    if (!valid)
        errno = EINVAL;
    return valid ? 0 : -1;
}

static int save_bytes(const char *path, const uint8_t *data, size_t remaining)
{
    char *temporary = malloc(strlen(path) + sizeof(".XXXXXX"));
    if (!temporary)
        return -1;
    sprintf(temporary, "%s.XXXXXX", path);
    int fd = mkstemp(temporary);
    if (fd < 0) {
        free(temporary);
        return -1;
    }
    while (remaining) {
        ssize_t written = write(fd, data, remaining);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0) {
            if (written == 0)
                errno = EIO;
            break;
        }
        remaining -= (size_t)written;
        data += written;
    }
    int error = remaining || fsync(fd) != 0 ? errno : 0;
    if (close(fd) != 0 && !error)
        error = errno;
    if (!error && rename(temporary, path) != 0)
        error = errno;
    if (error)
        unlink(temporary);
    free(temporary);
    errno = error;
    return error ? -1 : 0;
}

/* Bindings use SDL scancodes in action order. The header versions that order. */
static const uint8_t keymap_header[] = {'F', 'M', 'K', '1'};
enum { KEYMAP_BYTES = sizeof keymap_header + MAP_COUNT * 2 };

static int load_keymap(SDL_Scancode *bindings, const char *path)
{
    if (!path)
        return 0;
    FILE *file = fopen(path, "rb");
    if (!file)
        return errno == ENOENT ? 0 : -1;

    uint8_t data[KEYMAP_BYTES];
    int valid = fread(data, 1, sizeof data, file) == sizeof data &&
                fgetc(file) == EOF && !ferror(file) &&
                !memcmp(data, keymap_header, sizeof keymap_header);
    fclose(file);

    SDL_Scancode loaded[MAP_COUNT] = {0};
    for (int i = 0; valid && i < MAP_COUNT; ++i) {
        size_t byte = sizeof keymap_header + i * 2;
        unsigned key = data[byte] | (unsigned)data[byte + 1] << 8;
        if (key >= SDL_NUM_SCANCODES || reserved_key((SDL_Scancode)key) ||
            binding_for(loaded, (SDL_Scancode)key) >= 0)
            valid = 0;
        else
            loaded[i] = (SDL_Scancode)key;
    }
    if (!valid) {
        errno = EINVAL;
        return -1;
    }
    /* The old UI saved its defaults on disk. Upgrade only that exact map;
       retain independently customized note and navigation bindings. */
    SDL_Scancode legacy[MAP_COUNT];
    memcpy(legacy, default_keys, sizeof legacy);
    const SDL_Scancode old_buttons[NB] = {
        SDL_SCANCODE_1, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4,
        SDL_SCANCODE_5, SDL_SCANCODE_6, SDL_SCANCODE_7, SDL_SCANCODE_8,
        SDL_SCANCODE_9, SDL_SCANCODE_0, SDL_SCANCODE_MINUS, SDL_SCANCODE_EQUALS,
        SDL_SCANCODE_LEFTBRACKET, SDL_SCANCODE_RIGHTBRACKET,
    };
    memcpy(legacy, old_buttons, sizeof old_buttons);
    if (!memcmp(loaded, legacy, sizeof loaded))
        memcpy(loaded, default_keys, sizeof loaded);
    memcpy(bindings, loaded, sizeof loaded);
    return 0;
}

static int lock_project(const char *path)
{
    char *lock = malloc(strlen(path) + sizeof(".lock"));
    if (!lock)
        return -1;
    sprintf(lock, "%s.lock", path);
    int fd = open(lock, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    free(lock);
    if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0) {
        int error = errno;
        close(fd);
        errno = error;
        return -1;
    }
    return fd;
}

static int flush_project(Desktop *desktop)
{
    uint32_t writes = web_flash_writes_count();
    if (writes == desktop->flash_writes || !desktop->project)
        return 0;
    if (save_bytes(desktop->project, web_nor(), web_nor_size()) != 0) {
        if (!desktop->save_failed)
            fprintf(stderr, "Could not save %s: %s\n", desktop->project, strerror(errno));
        desktop->save_failed = 1;
        return -1;
    }
    desktop->save_failed = 0;
    desktop->flash_writes = writes;
    return 0;
}

static int pump_audio(SDL_AudioDeviceID device)
{
    float samples[AUDIO_FRAMES * 2];
    while (SDL_GetQueuedAudioSize(device) < 3 * sizeof(samples)) {
        web_render(AUDIO_FRAMES);
        for (int frame = 0; frame < AUDIO_FRAMES; ++frame) {
            samples[frame * 2] = web_out_l()[frame];
            samples[frame * 2 + 1] = web_out_r()[frame];
        }
        if (SDL_QueueAudio(device, samples, sizeof(samples)) != 0)
            return -1;
    }
    return 0;
}

static void smoke_key(Desktop *desktop, uint32_t type, SDL_Scancode key)
{
    SDL_Event event = {.key = {.type = type, .keysym.scancode = key}};
    handle_event(desktop, &event);
}

#include "mouse_tests.c"
#include "keyboard_tests.c"
#include "tape_tests.c"

static int smoke_test(Desktop *desktop)
{
    for (int i = 0; i < 90; ++i)
        web_render(AUDIO_FRAMES);
    if (fm_ui.page != FM_RACK || web_screen_draws() == 0)
        return 1;
    int delay = fm_module_enabled(FM_DELAY, fm_ui.track);
    SDL_Event click = {.button = {
        .type = SDL_MOUSEBUTTONDOWN, .button = SDL_BUTTON_LEFT, .x = lcd.x + 2 * 212, .y = lcd.y + 2 * (RACK_TOP + 2 * 38 + 15),
    }};
    handle_event(desktop, &click);
    if (fm_module_enabled(FM_DELAY, fm_ui.track) == delay)
        return 1;

    if (smoke_mouse_controls(desktop) || smoke_keyboard_navigation(desktop) || smoke_tape_render())
        return 1;
    smoke_key(desktop, SDL_KEYDOWN, SDL_SCANCODE_Z);
    if (web_key_mask != 1u)
        return 1;
    int audible = 0;
    for (int block = 0; block < 20; ++block) {
        web_render(AUDIO_FRAMES);
        for (int frame = 0; frame < AUDIO_FRAMES; ++frame)
            audible |= fabsf(web_out_l()[frame]) > 0.001f;
    }
    smoke_key(desktop, SDL_KEYUP, SDL_SCANCODE_Z);
    draw(desktop);
    if (!audible || web_key_mask != 0 || pump_audio(desktop->audio) != 0)
        return 1;

    if (desktop->project) {
        smoke_key(desktop, SDL_KEYDOWN, desktop->bindings[B_SAVE]);
        web_render(AUDIO_FRAMES);
        if (!web_flash_writes_count() || flush_project(desktop) != 0)
            return 1;
    }
    puts("FM338 desktop smoke test passed");
    return 0;
}

int main(int argc, char **argv)
{
    if (argc>1 && !strcmp(argv[1],"--render-tape")) {
        web_nor_erase();web_boot();return tape_render_cli(argc,argv);
    }
    Desktop desktop = {.screen_draws = UINT32_MAX, .executable=argv[0]};
    memcpy(desktop.bindings, default_keys, sizeof default_keys);
    int smoke = 0, lock_fd = -1, status = 1;
    char *default_path = NULL, *default_keymap = NULL;
    SDL_Window *window = NULL;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--project") && i + 1 < argc)
            desktop.project = argv[++i];
        else if (!strcmp(argv[i], "--keymap") && i + 1 < argc)
            desktop.keymap_path = argv[++i];
        else if (!strcmp(argv[i], "--smoke-test"))
            smoke = 1;
        else {
            int help = !strcmp(argv[i], "--help");
            fprintf(help ? stdout : stderr, "Usage: fm338 [--project PATH] [--keymap PATH] [--smoke-test]\n");
            return help ? 0 : 2;
        }
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0)
        goto sdl_error;
    if (!smoke && (!desktop.project || !desktop.keymap_path)) {
        char *directory = SDL_GetPrefPath("Vegnus", "FM338");
        if (!directory)
            goto sdl_error;
        size_t length = strlen(directory) + sizeof("project.bin");
        if (!desktop.project) {
            default_path = SDL_malloc(length);
            if (default_path)
                SDL_snprintf(default_path, length, "%sproject.bin", directory);
            desktop.project = default_path;
        }
        if (!desktop.keymap_path) {
            default_keymap = SDL_malloc(length);
            if (default_keymap)
                SDL_snprintf(default_keymap, length, "%skeymap.bin", directory);
            desktop.keymap_path = default_keymap;
        }
        SDL_free(directory);
        if (!desktop.project || !desktop.keymap_path)
            goto sdl_error;
    }
    if (desktop.project && desktop.keymap_path && !strcmp(desktop.project, desktop.keymap_path)) {
        fprintf(stderr, "Use separate files for the project and key mapping.\n");
        goto done;
    }
    if (load_keymap(desktop.bindings, desktop.keymap_path) != 0)
        fprintf(stderr, "Could not load %s, using default keys: %s\n", desktop.keymap_path, strerror(errno));
    if (desktop.project) {
        lock_fd = lock_project(desktop.project);
        if (lock_fd < 0) {
            fprintf(stderr, "Could not lock %s: %s\n", desktop.project, strerror(errno));
            goto done;
        }
    }
    if (load_project(desktop.project) != 0) {
        fprintf(stderr, "Could not load %s: %s\n", desktop.project, strerror(errno));
        goto done;
    }

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    window = SDL_CreateWindow("FM338", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                              WIDTH, HEIGHT, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!window)
        goto sdl_error;
    desktop.renderer = SDL_CreateRenderer(window, -1, 0);
    if (!desktop.renderer || SDL_RenderSetLogicalSize(desktop.renderer, WIDTH, HEIGHT) != 0)
        goto sdl_error;
    desktop.screen = SDL_CreateTexture(desktop.renderer, SDL_PIXELFORMAT_RGB565,
                                       SDL_TEXTUREACCESS_STREAMING, LCD_SIZE, LCD_SIZE);
    desktop.tape_label = SDL_CreateTexture(desktop.renderer,SDL_PIXELFORMAT_RGB565,
                                           SDL_TEXTUREACCESS_STREAMING,64,AF_S.h);
    if (!desktop.screen || !desktop.tape_label)
        goto sdl_error;
    SDL_AudioSpec requested = {.freq = FS, .format = AUDIO_F32SYS, .channels = 2, .samples = AUDIO_FRAMES};
    desktop.audio = SDL_OpenAudioDevice(NULL, 0, &requested, NULL, 0);
    if (!desktop.audio)
        goto sdl_error;

    web_boot();
    if (smoke) {
        status = smoke_test(&desktop);
        if (status)
            fprintf(stderr, "FM338 desktop smoke test failed\n");
        goto done;
    }

    if (pump_audio(desktop.audio) != 0)
        goto sdl_error;
    SDL_PauseAudioDevice(desktop.audio, 0);
    uint32_t last_draw = SDL_GetTicks() - 16u;
    uint32_t last_save_retry = 0;
    int save_failed = 0;
    while (!desktop.quit) {
        SDL_Event event;
        if (SDL_WaitEventTimeout(&event, 2)) {
            handle_event(&desktop, &event);
            while (SDL_PollEvent(&event))
                handle_event(&desktop, &event);
        }
        if (pump_audio(desktop.audio) != 0)
            goto sdl_error;
        uint32_t now = SDL_GetTicks();
        tape_poll(&desktop,now);
        if (now - last_draw >= 16u) {
            draw(&desktop);
            last_draw = now;
        }
        if (!desktop.save_failed || now - last_save_retry >= 1000u) {
            flush_project(&desktop);
            if (save_failed != desktop.save_failed)
                SDL_SetWindowTitle(window, desktop.save_failed ? "FM338 (save failed)" : "FM338");
            save_failed = desktop.save_failed;
            last_save_retry = now;
        }
    }
    status = flush_project(&desktop) != 0;
    goto done;

sdl_error:
    fprintf(stderr, "FM338 desktop: %s\n", SDL_GetError());
done:
    if (desktop.audio)
        SDL_CloseAudioDevice(desktop.audio);
    if (desktop.renderer)
        SDL_DestroyRenderer(desktop.renderer);
    if (window)
        SDL_DestroyWindow(window);
    if (lock_fd >= 0)
        close(lock_fd);
    SDL_free(default_path);
    SDL_free(default_keymap);
    SDL_Quit();
    return status;
}
