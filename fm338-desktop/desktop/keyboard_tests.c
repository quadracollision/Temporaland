/* SPDX-License-Identifier: GPL-3.0-only */
/* Exercise navigation through the preserved bindings and real firmware input. */
static int smoke_keyboard_navigation(Desktop *desktop)
{
    fm_song_t saved=fm;
    __typeof__(fm_ui) saved_ui=fm_ui;
    const int buttons[]={B_ARP,B_EDIT,B_ENV,B_FX,B_GLO,B_SEQ,B_HOME};
    const int pages[]={FM_EDIT,FM_SOUND,FM_ENV,FM_MIX,FM_CLOCK,FM_ARRANGE,FM_RACK};
    fm_transport(0);
    for (int track=0;track<FM_TRACKS;track++) {
        fm_ui.track=(uint8_t)track;
        for (unsigned i=0;i<sizeof buttons/sizeof buttons[0];i++) {
            SDL_Scancode key=desktop->bindings[buttons[i]];
            smoke_key(desktop,SDL_KEYDOWN,key);
            web_render(AUDIO_FRAMES);
            smoke_key(desktop,SDL_KEYUP,key);
            web_render(AUDIO_FRAMES);
            if (fm_ui.page!=pages[i] || fm_ui.track!=track) {
                fprintf(stderr,"FM338 keyboard navigation failed: track %d, button %d\n",track,buttons[i]);
                return 1;
            }
        }
    }
    const SDL_Scancode number_keys[]={SDL_SCANCODE_1,SDL_SCANCODE_2,SDL_SCANCODE_3,
        SDL_SCANCODE_4,SDL_SCANCODE_5,SDL_SCANCODE_6,SDL_SCANCODE_7,SDL_SCANCODE_8};
    const int number_pages[]={FM_EDIT,FM_SOUND,FM_ENV,FM_MIX,FM_MASTER,FM_MASTER,FM_ARRANGE,FM_CLOCK};
    for (int track=0;track<FM_TRACKS;track++) {
        fm_ui.track=(uint8_t)track;
        for (unsigned i=0;i<sizeof number_keys/sizeof number_keys[0];i++) {
            smoke_key(desktop,SDL_KEYDOWN,number_keys[i]);web_render(AUDIO_FRAMES);
            smoke_key(desktop,SDL_KEYUP,number_keys[i]);web_render(AUDIO_FRAMES);
            if (fm_ui.page!=number_pages[i] || fm_ui.track!=track) return 1;
        }
    }
    smoke_key(desktop,SDL_KEYDOWN,SDL_SCANCODE_1);web_render(AUDIO_FRAMES);
    smoke_key(desktop,SDL_KEYUP,SDL_SCANCODE_1);
    fm_ui.track=0;fm_ui.options=0;
    smoke_key(desktop,SDL_KEYDOWN,SDL_SCANCODE_9);web_render(AUDIO_FRAMES);
    smoke_key(desktop,SDL_KEYUP,SDL_SCANCODE_9);web_render(AUDIO_FRAMES);
    if (!fm_ui.options) return 1;
    smoke_key(desktop,SDL_KEYDOWN,desktop->bindings[B_ENV]);web_render(AUDIO_FRAMES);
    smoke_key(desktop,SDL_KEYUP,desktop->bindings[B_ENV]);
    smoke_key(desktop,SDL_KEYDOWN,SDL_SCANCODE_ESCAPE);
    smoke_key(desktop,SDL_KEYUP,SDL_SCANCODE_ESCAPE);
    if (fm_ui.page!=FM_RACK) return 1;
    fm.mode=FM_PATTERN;fm_ui.track=0;fm.queued[0]=4;
    smoke_key(desktop,SDL_KEYDOWN,SDL_SCANCODE_UP);web_render(AUDIO_FRAMES);
    smoke_key(desktop,SDL_KEYUP,SDL_SCANCODE_UP);web_render(AUDIO_FRAMES);
    if (fm_ui.track!=0 || fm.queued[0]!=4) return 1;
    for (int track=1;track<FM_TRACKS;track++) {
        int pattern=fm.queued[track];
        smoke_key(desktop,SDL_KEYDOWN,SDL_SCANCODE_DOWN);web_render(AUDIO_FRAMES);
        smoke_key(desktop,SDL_KEYUP,SDL_SCANCODE_DOWN);web_render(AUDIO_FRAMES);
        if (fm_ui.track!=track || fm.queued[track]!=pattern) return 1;
        fm.queued[track]=4;
        smoke_key(desktop,SDL_KEYDOWN,SDL_SCANCODE_RIGHT);web_render(AUDIO_FRAMES);
        smoke_key(desktop,SDL_KEYUP,SDL_SCANCODE_RIGHT);web_render(AUDIO_FRAMES);
        if (fm_ui.track!=track || fm.queued[track]!=5) return 1;
        smoke_key(desktop,SDL_KEYDOWN,SDL_SCANCODE_LEFT);web_render(AUDIO_FRAMES);
        smoke_key(desktop,SDL_KEYUP,SDL_SCANCODE_LEFT);web_render(AUDIO_FRAMES);
        if (fm_ui.track!=track || fm.queued[track]!=4) return 1;
        smoke_key(desktop,SDL_KEYDOWN,SDL_SCANCODE_RETURN);web_render(AUDIO_FRAMES);
        smoke_key(desktop,SDL_KEYUP,SDL_SCANCODE_RETURN);web_render(AUDIO_FRAMES);
        if (fm_ui.track!=track || fm_ui.page!=FM_EDIT) return 1;
        smoke_key(desktop,SDL_KEYDOWN,SDL_SCANCODE_ESCAPE);
        smoke_key(desktop,SDL_KEYUP,SDL_SCANCODE_ESCAPE);
    }
    smoke_key(desktop,SDL_KEYDOWN,SDL_SCANCODE_UP);web_render(AUDIO_FRAMES);
    smoke_key(desktop,SDL_KEYUP,SDL_SCANCODE_UP);web_render(AUDIO_FRAMES);
    if (fm_ui.track!=FM_TRACKS-2) return 1;
    smoke_key(desktop,SDL_KEYDOWN,SDL_SCANCODE_4);web_render(AUDIO_FRAMES);
    smoke_key(desktop,SDL_KEYUP,SDL_SCANCODE_4);
    for (int i=0;i<5;i++) web_render(AUDIO_FRAMES);
    if (fm_ui.page!=FM_MIX) return 1;
    /* Check the rendered panel, not just the page enum, for the reported blank view. */
    uint16_t first=web_screen()[45*LCD_SIZE+20];int distinct=0;
    for (int y=45;y<185;y++) for (int x=20;x<220;x++) distinct+=web_screen()[y*LCD_SIZE+x]!=first;
    if (distinct<1000) return 1;
    fm.mode=FM_PATTERN;fm.playing=0;fm_ui.copy_ready=0;
    for (int track=0;track<FM_TRACKS;track++) {
        fm_ui.track=(uint8_t)track;fm.queued[track]=3;
        int focus=desktop->focused;
        for (int bank=1;bank<=FM_BANKS;bank++) {
            smoke_key(desktop,SDL_KEYDOWN,SDL_SCANCODE_TAB);
            smoke_key(desktop,SDL_KEYUP,SDL_SCANCODE_TAB);
            if (fm.queued[track]!=(bank%FM_BANKS)*FM_PATTERNS+3 || desktop->focused!=focus) return 1;
        }
        SDL_Event back={.key={.type=SDL_KEYDOWN,.keysym={.scancode=SDL_SCANCODE_TAB,.mod=KMOD_SHIFT}}};
        handle_event(desktop,&back);smoke_key(desktop,SDL_KEYUP,SDL_SCANCODE_TAB);
        if (fm.queued[track]!=(FM_BANKS-1)*FM_PATTERNS+3) return 1;
        SDL_Event repeat={.key={.type=SDL_KEYDOWN,.repeat=1,.keysym.scancode=SDL_SCANCODE_TAB}};
        handle_event(desktop,&repeat);
        if (fm.queued[track]!=(FM_BANKS-1)*FM_PATTERNS+3) return 1;
    }
    fm_ui.track=0;fm.mode=FM_SONG;fm.playing=1;
    fm.song_pattern[0]=3;fm.song_pending=0;
    smoke_key(desktop,SDL_KEYDOWN,SDL_SCANCODE_TAB);smoke_key(desktop,SDL_KEYUP,SDL_SCANCODE_TAB);
    if (fm.song_queue[0]!=FM_PATTERNS+3 || !(fm.song_pending&1)) return 1;
    smoke_key(desktop,SDL_KEYDOWN,SDL_SCANCODE_TAB);smoke_key(desktop,SDL_KEYUP,SDL_SCANCODE_TAB);
    if (fm.song_queue[0]!=2*FM_PATTERNS+3 || fm.song_pattern[0]!=3) return 1;
    fm=saved;fm_ui=saved_ui;release_inputs(desktop);
    puts("FM338 number-row page navigation passed");
    return 0;
}
