/* SPDX-License-Identifier: GPL-3.0-only */
/* Regression coverage for actual desktop event dispatch and existing DSP controls. */
static void test_lcd_press(Desktop *desktop, int x, int y)
{
    SDL_Event event={.button={.type=SDL_MOUSEBUTTONDOWN,.button=SDL_BUTTON_LEFT,
        .x=lcd.x+x*2,.y=lcd.y+y*2}};
    handle_event(desktop,&event);
}

static void test_lcd_motion(Desktop *desktop, int x, int y)
{
    SDL_Event event={.motion={.type=SDL_MOUSEMOTION,.x=lcd.x+x*2,.y=lcd.y+y*2}};
    handle_event(desktop,&event);
}

static void test_mouse_release(Desktop *desktop)
{
    SDL_Event event={.button={.type=SDL_MOUSEBUTTONUP,.button=SDL_BUTTON_LEFT}};
    handle_event(desktop,&event);
}

static void test_lcd_click(Desktop *desktop, int x, int y)
{
    test_lcd_press(desktop,x,y);
    test_mouse_release(desktop);
}

static int smoke_mouse_controls(Desktop *desktop)
{
#define MOUSE_CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"FM338 mouse check failed at line %d: %s\n",__LINE__,#condition); return 1; } } while (0)
    fm_song_t saved=fm;
    __typeof__(fm_ui) saved_ui=fm_ui;
    uint32_t master=web_master_adc;
    fm_transport(0);
    fm.mode=FM_PATTERN;fm_ui.track=0;fm_ui.options=fm_ui.step_fx=0;fm_page(FM_RACK);
    fm.settings.bass[0].cut=64;
    test_lcd_press(desktop,100,58);
    test_lcd_motion(desktop,100,48);
    MOUSE_CHECK(fm.settings.bass[0].cut==74);
    test_lcd_motion(desktop,100,58);
    MOUSE_CHECK(fm.settings.bass[0].cut==64);
    test_lcd_motion(desktop,100,-900);
    MOUSE_CHECK(fm.settings.bass[0].cut==127);
    test_lcd_motion(desktop,100,900);
    MOUSE_CHECK(fm.settings.bass[0].cut==0);
    test_mouse_release(desktop);
    MOUSE_CHECK(!desktop->screen_drag);
    fm.settings.bass[1].res=50;
    test_lcd_press(desktop,116,106);test_lcd_motion(desktop,116,98);test_mouse_release(desktop);
    MOUSE_CHECK(fm_ui.track==1 && fm.settings.bass[1].res==58);
    fm_ui.track=0;fm.settings.bass[0].tune=-2;
    desktop->mouse_x=lcd.x+84*2;desktop->mouse_y=lcd.y+58*2;
    SDL_Event wheel={.wheel={.type=SDL_MOUSEWHEEL,.y=1}};
    handle_event(desktop,&wheel);
    MOUSE_CHECK(fm.settings.bass[0].tune==-1);
    int power=fm_module_enabled(FM_DELAY,0);
    test_lcd_click(desktop,214,RACK_TOP+38*2+17);
    MOUSE_CHECK(fm_module_enabled(FM_DELAY,0)!=power);
    test_lcd_click(desktop,214,RACK_TOP+38*2+17);
    fm.mode=FM_SONG;fm.playing=1;fm.auto_arm=0;fm_live=fm.settings;
    fm.settings.bass[0].cut=30;fm_live.bass[0].cut=80;
    test_lcd_press(desktop,100,58);
    MOUSE_CHECK(desktop->screen_value==80);
    test_lcd_motion(desktop,100,53);test_mouse_release(desktop);
    MOUSE_CHECK(fm_live.bass[0].cut==85);
    fm.playing=0;fm.mode=FM_PATTERN;
    test_lcd_click(desktop,25,50);
    MOUSE_CHECK(fm_pattern_slot(fm.queued[0])==2);
    test_lcd_click(desktop,46,38);
    MOUSE_CHECK(fm_ui.page==FM_ENV);
    int cut=fm_control(0).value;
    test_lcd_press(desktop,37,154);test_lcd_motion(desktop,37,149);test_mouse_release(desktop);
    MOUSE_CHECK(fm_control(0).value==fm_limit(cut+5,0,127));
    fm_page(FM_EDIT);fm_ui.cursor[0]=0;
    int note=fm_control(0).value;
    test_lcd_press(desktop,37,154);test_lcd_motion(desktop,37,149);test_mouse_release(desktop);
    MOUSE_CHECK(fm_control(0).value==fm_limit(note+5,12,95));
    fm_ui.track=FM_808;fm_ui.lane[0]=0;fm_page(FM_RACK);
    uint32_t old=fm_step_value(FM_808,fm_edit_pattern(),0);
    test_lcd_click(desktop,45,RACK_TOP+FM_808*RACK_ROW+36);
    MOUSE_CHECK(fm_step_value(FM_808,fm_edit_pattern(),0)!=(old&1u));
    fm_page(FM_EDIT);
    test_lcd_click(desktop,36,57);
    MOUSE_CHECK(fm_lane()==FM_808_ACC && fm_ui.cursor[FM_808]==0);
    fm_page(FM_SOUND);test_lcd_click(desktop,40,94);
    MOUSE_CHECK(fm_lane()==1);
    fm_knob_t control=fm_control(0);
    test_lcd_press(desktop,35,157);test_lcd_motion(desktop,35,152);test_mouse_release(desktop);
    MOUSE_CHECK(fm_control(0).value==fm_limit(control.value+5,control.lo,control.hi));
    fm_ui.track=0;fm_ui.step_fx=0;fm_page(FM_MIX);
    test_lcd_press(desktop,48,100);
    MOUSE_CHECK(fm.settings.channel[0].level==(182-100)*127/121);
    test_lcd_motion(desktop,48,182);MOUSE_CHECK(fm.settings.channel[0].level==0);
    test_lcd_motion(desktop,48,61);test_mouse_release(desktop);
    MOUSE_CHECK(fm.settings.channel[0].level==127);
    test_lcd_click(desktop,140,12);MOUSE_CHECK(fm_ui.step_fx);
    test_lcd_press(desktop,48,170);test_mouse_release(desktop);
    MOUSE_CHECK(fm.settings.channel[0].level==127 && fm_control(0).value==(182-170)*127/121);
    fm_lock_clear(0,fm_edit_pattern(),fm_ui.cursor[0],1);fm_ui.step_fx=0;
    test_lcd_click(desktop,50,230);MOUSE_CHECK(fm_ui.page==FM_MASTER);
    test_lcd_press(desktop,120,80);test_mouse_release(desktop);
    MOUSE_CHECK(web_master_adc==(110-80)*1023/59);
    test_lcd_click(desktop,90,230);MOUSE_CHECK(fm_ui.page==FM_PCF);
    test_lcd_press(desktop,38,127);test_mouse_release(desktop);
    MOUSE_CHECK(fm.settings.pcf_freq==127);
    test_lcd_click(desktop,130,230);MOUSE_CHECK(fm_ui.page==FM_DELAY);
    old=fm.settings.delay_triplet;test_lcd_click(desktop,150,55);
    MOUSE_CHECK(fm.settings.delay_triplet!=old);
    fm_page(FM_ARRANGE);fm.bars=32;
    fm.arrangement[3][1]=5;
    test_lcd_press(desktop,95,86);
    MOUSE_CHECK(fm.row==3 && fm_ui.track==1);
    test_lcd_motion(desktop,95,83);test_mouse_release(desktop);
    MOUSE_CHECK(fm.arrangement[3][1]==8);
    fm_page(FM_RACK);test_lcd_press(desktop,100,58);
    SDL_Event lost={.window={.type=SDL_WINDOWEVENT,.event=SDL_WINDOWEVENT_FOCUS_LOST}};
    handle_event(desktop,&lost);MOUSE_CHECK(!desktop->screen_drag);
    fm=saved;fm_ui=saved_ui;web_master(master);
    desktop->screen_drag=0;
    puts("FM338 direct mouse controls passed");
    return 0;
#undef MOUSE_CHECK
}
