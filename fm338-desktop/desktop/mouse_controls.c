/* SPDX-License-Identifier: GPL-3.0-only */
/* Desktop-only hit regions for the existing 240x240 firmware artwork. */
static fm_knob_t mouse_parameter(const char *name, void *param, int value, int low, int high, int type)
{
    return (fm_knob_t){name, value, low, high, param, type};
}

static int screen_rect(int x, int y, int left, int top, int width, int height)
{
    return x >= left && x < left + width && y >= top && y < top + height;
}

static uint32_t screen_pattern(uint32_t track)
{
    if (fm.playing && fm.mode==FM_SONG && (fm.song_pending & (1u<<track)))
        return fm.song_queue[track];
    return rack_pattern(track);
}

static int screen_target(int x, int y, ScreenControl *out)
{
    int page = fm_ui.page, track = fm_ui.track;
    ScreenControl hit = {.kind = SCREEN_PARAM, .track = track, .row = -1};
    int index = -1;
    if (page == FM_RACK) {
        if (screen_rect(x,y,9,6,37,21)) {
            hit.knob = mouse_parameter("BPM", &fm.settings.bpm, fm.settings.bpm,40,240,FM_K_U16);
        } else if (x >= 220 && x < 237 && y >= RACK_TOP && y < RACK_TOP + 5*38 &&
                   (y-RACK_TOP)%38 >= 17) {
            int module = (y-RACK_TOP)/38;
            if (!module) hit.kind = SCREEN_MASTER;
            else if (module == 1) hit.knob = mouse_parameter("AMOUNT",&fm.settings.pcf_depth,fm.settings.pcf_depth,0,127,FM_K_U8);
            else if (module == 2) hit.knob = mouse_parameter("FEEDBACK",&fm.settings.feedback,fm.settings.feedback,0,115,FM_K_U8);
            else if (module == 3) hit.knob = mouse_parameter("DRIVE",&fm.settings.channel[track].drive,fm.settings.channel[track].drive,0,127,FM_K_U8);
            else hit.knob = mouse_parameter("COMP",&fm.settings.comp,fm.settings.comp,0,127,FM_K_U8);
        } else if (y >= RACK_TOP && y < RACK_TOP + RACK_ROW*FM_TRACKS) {
            track = (y-RACK_TOP)/RACK_ROW;
            int row_y = RACK_TOP + track*RACK_ROW, dy = y-row_y;
            hit.track = track;
            if (screen_rect(x,dy,9,30,26,12)) hit.kind = SCREEN_PATTERN;
            else if (screen_rect(x,dy,183,13,12,29)) {
                hit.knob = mouse_parameter("LEVEL",&fm.settings.channel[track].level,fm.settings.channel[track].level,0,127,FM_K_U8);
                hit.top = row_y+16; hit.bottom = row_y+36;
            } else if (screen_rect(x,dy,195,12,12,13))
                hit.knob = mouse_parameter("PAN",&fm.settings.channel[track].pan,fm.settings.channel[track].pan,-64,63,FM_K_I8);
            else if (screen_rect(x,dy,195,25,12,19))
                hit.knob = mouse_parameter("SEND",&fm.settings.channel[track].send,fm.settings.channel[track].send,0,127,FM_K_U8);
            else if (track < FM_808 && x >= 76 && x < 180 && dy >= 12 && dy < 38) {
                index = (x-76)/16;
                if (index < 6) hit.knob = fm_rack_control(track,(uint32_t)index);
            } else if (track >= FM_808 && x >= 69 && x < 179 && dy >= 12 && dy < 31) {
                int start = fm_ui.track == track ? fm_ui.rack_start[track] : 0;
                int first = start > 5 ? start-5 : 0;
                index = (x-69)/13;
                if (index < FM_RACK_VISIBLE_DRUMS)
                    hit.knob = fm_rack_control(track,(first+index)%fm_rack_knob_count(track));
            }
        }
    } else if (page >= FM_EDIT && page <= FM_ENV) {
        if (track < FM_808) {
            if (screen_rect(x,y,9,123,220,61)) index = (x-9)/55;
            else if (screen_rect(x,y,202,9,26,15)) hit.kind = SCREEN_PATTERN;
        } else if (screen_rect(x,y,69,16,110,19)) {
            int slot=(x-69)/13;
            if (slot<FM_RACK_VISIBLE_DRUMS) hit.knob=fm_rack_control(track,slot);
        } else if (screen_rect(x,y,183,17,12,29)) {
            hit.knob=mouse_parameter("LEVEL",&fm.settings.channel[track].level,fm.settings.channel[track].level,0,127,FM_K_U8);
            hit.top=20;hit.bottom=40;
        } else if (screen_rect(x,y,195,16,12,13))
            hit.knob=mouse_parameter("PAN",&fm.settings.channel[track].pan,fm.settings.channel[track].pan,-64,63,FM_K_I8);
        else if (screen_rect(x,y,195,29,12,19))
            hit.knob=mouse_parameter("SEND",&fm.settings.channel[track].send,fm.settings.channel[track].send,0,127,FM_K_U8);
        else if (page == FM_EDIT) {
            if (screen_rect(x,y,9,193,220,27)) index = (x-9)/55;
        } else {
            int count=0;
            while (count<4 && fm_control(count).label) count++;
            if (count && screen_rect(x,y,12,122,216,70)) index = (x-12)/(216/count);
        }
    } else if (page >= FM_MIX && page <= FM_COMP) {
        if (fm_ui.options) {
            if (page == FM_PCF && screen_rect(x,y,10,129,220,66)) index=(x-10)/55;
            else if (page == FM_DELAY && screen_rect(x,y,80,129,80,65)) index=0;
        } else if (page == FM_MIX) {
            if (screen_rect(x,y,28,52,42,135)) {index=0;hit.top=61;hit.bottom=182;}
            else if (screen_rect(x,y,96,44,47,48)) index=1;
            else if (screen_rect(x,y,96,130,47,50)) index=2;
            else if (screen_rect(x,y,168,130,48,50)) index=3;
        } else if (page == FM_MASTER) {
            if (screen_rect(x,y,100,45,40,70)) {hit.kind=SCREEN_MASTER;hit.top=51;hit.bottom=110;}
            else if (screen_rect(x,y,20,140,216,45)) {index=(x-20)/54;hit.top=147;hit.bottom=181;}
        } else if (page == FM_PCF) {
            if (screen_rect(x,y,15,116,220,70)) {index=(x-15)/55;hit.top=127;hit.bottom=182;}
        } else if (page == FM_DELAY) {
            if (screen_rect(x,y,26,45,55,34)) index=0;
            else if (screen_rect(x,y,40,118,52,54)) index=1;
            else if (screen_rect(x,y,148,118,52,54)) index=2;
            else if (screen_rect(x,y,130,78,66,16)) index=3;
        } else if (page == FM_DIST || page == FM_COMP) {
            if (screen_rect(x,y,35,110,59,65)) index=0;
            else if (screen_rect(x,y,145,110,59,65)) index=1;
        }
    } else if (page == FM_CLOCK) {
        if (screen_rect(x,y,21,47,65,34)) index=0;
        else if (screen_rect(x,y,20,133,50,50)) index=1;
        else if (screen_rect(x,y,155,133,60,50)) index=3;
    } else if (page == FM_ARRANGE) {
        if (fm_ui.options && screen_rect(x,y,102,30,69,15)) index=0;
        else if (!fm_ui.options && screen_rect(x,y,36,56,160,144)) {
            int bar=(fm.row/FM_ARRANGE_ROWS)*FM_ARRANGE_ROWS+(y-56)/9;
            if (bar < fm.bars) {
                /* Song cells select a bar and expose its assigned pattern. */
                int cell=(x-36)/40;
                hit.track=cell;hit.row=bar;
                hit.knob=mouse_parameter(FM_NAMES[cell],&fm.arrangement[bar][cell],fm.arrangement[bar][cell],0,31,FM_K_U8);
            }
        }
    }
    if (index >= 0 && index < 4 && !hit.knob.label) hit.knob=fm_control((uint32_t)index);
    if (hit.kind == SCREEN_MASTER) hit.knob=mouse_parameter("MASTER",NULL,web_master_adc,0,1023,FM_K_U16);
    if (hit.kind == SCREEN_PATTERN) hit.knob=mouse_parameter("PATTERN",NULL,screen_pattern(hit.track),0,31,FM_K_U8);
    if (!hit.knob.label) return 0;
    if (hit.kind==SCREEN_PARAM && fm.playing && fm.mode==FM_SONG) {
        int target=fm_auto_target(hit.knob.param);
        if (target>=0 && !fm_step_fx_target(target))
            hit.knob.value=(int16_t)fm_auto_value(((const uint8_t *)&fm_live)[target])+
                (hit.knob.param==&fm.settings.pcf_pattern);
    }
    *out=hit;
    return 1;
}

static void screen_apply(Desktop *desktop, int value)
{
    ScreenControl *hit=&desktop->screen_control;
    value=fm_limit(value,hit->knob.lo,hit->knob.hi);
    if (value==desktop->screen_last) return;
    fm_ui.track=(uint8_t)hit->track;
    if (hit->row>=0) {fm.row=(uint8_t)hit->row;fm_ui.clear_bar=0;}
    if (hit->kind==SCREEN_MASTER) web_master((uint32_t)value);
    else if (hit->kind==SCREEN_PATTERN) fm_pattern_change(value-desktop->screen_last,0);
    else {
        fm_knob_t setting=hit->knob;
        setting.value=(int16_t)desktop->screen_last;
        fm_set_control(setting,value);
    }
    desktop->screen_last=value;
    fm_ui.dirty=1;
}

static void screen_motion(Desktop *desktop, int y)
{
    if (fm_ui.page != desktop->screen_page || fm_ui.track != desktop->screen_control.track) {
        desktop->screen_drag=0;
        return;
    }
    ScreenControl *hit=&desktop->screen_control;
    int value=hit->bottom>hit->top ? hit->knob.lo+
        (hit->bottom-y)*(hit->knob.hi-hit->knob.lo)/(hit->bottom-hit->top) :
        desktop->screen_value+(desktop->screen_y-y)*(hit->kind==SCREEN_MASTER?8:1);
    screen_apply(desktop,value);
}

static void screen_begin(Desktop *desktop, ScreenControl hit, int y)
{
    desktop->screen_control=hit;
    desktop->screen_page=fm_ui.page;
    desktop->screen_y=y;
    desktop->screen_value=desktop->screen_last=hit.knob.value;
    desktop->screen_drag=1;
    fm_ui.track=(uint8_t)hit.track;
    if (hit.row>=0) {fm.row=(uint8_t)hit.row;fm_ui.clear_bar=0;}
    fm_ui.dirty=1;
    SDL_CaptureMouse(SDL_TRUE);
    if (hit.bottom>hit.top) screen_motion(desktop,y);
}

static void screen_press(Desktop *desktop, int x, int y)
{
    ScreenControl target;
    if (screen_target(x,y,&target)) {screen_begin(desktop,target,y);return;}
    if (fm_ui.page==FM_RACK) {
        if (screen_rect(x,y,49,13,20,13)) {fm_transport(1);fm_ui.dirty=1;return;}
        if (screen_rect(x,y,70,13,20,13)) {fm_transport(0);fm_ui.dirty=1;return;}
        if (x>=208 && x<237 && y>=RACK_TOP && y<RACK_TOP+5*38 && (y-RACK_TOP)%38<11) {
            fm_page(FM_MASTER+(y-RACK_TOP)/38);fm_ui.dirty=1;return;
        }
        if (y>=RACK_TOP && y<RACK_TOP+RACK_ROW*FM_TRACKS) {
            int track=(y-RACK_TOP)/RACK_ROW,dy=(y-RACK_TOP)%RACK_ROW;
            if (dy<RACK_FACE_HEIGHT && x>=6 && x<181) {
                fm_ui.track=(uint8_t)track;fm_ui.dirty=1;
                if (screen_rect(x,dy,8,13,28,16)) {
                    int slot=(dy-13)/8*4+(x-8)/7;
                    fm_pattern_change(slot-(int)fm_pattern_slot(screen_pattern(track)),0);
                } else if (track<FM_808 && screen_rect(x,dy,43,14,24,13)) {
                    fm_knob_t wave=fm_wave_control(track);
                    fm_set_control(wave,(wave.value+1)%FM_WAVE_COUNT);
                } else if (track>=FM_808 && dy>=33 && dy<42) {
                    for (int step=0;step<16;step++) {
                        int left=42+step*8+step/4*2;
                        if (x>=left && x<left+7) {fm_edit_step(step);break;}
                    }
                } else if (x>=39 && x<74 && dy<13) fm_page(track<FM_808?FM_ENV:FM_SOUND);
                return;
            }
        }
    } else if (fm_ui.track>=FM_808 && fm_ui.page>=FM_EDIT && fm_ui.page<=FM_ENV) {
        int kit=fm_ui.track-FM_808;
        if (fm_ui.page==FM_EDIT && y>=56 && y<56+(kit?11:17)*(kit?10:7)) {
            int row=(y-56)/(kit?10:7),lane=kit?row:row?row-1:FM_808_ACC;
            fm_ui.lane[kit]=(uint8_t)lane;
            for (int step=0;step<16;step++) {
                int left=32+step*12+step/4*2;
                if (x>=left && x<left+10) {fm_edit_step(step);break;}
            }
            fm_ui.dirty=1;return;
        }
        if (fm_ui.page!=FM_EDIT && screen_rect(x,y,10,85,220,19)) {
            int index=(x-10)/(kit?20:13);
            if (index < (kit?11:17)) fm_ui.lane[kit]=(uint8_t)(kit?index:index?index-1:FM_808_ACC);
            fm_ui.dirty=1;return;
        }
        if (fm_ui.page!=FM_EDIT && y>=200 && y<212) {
            for (int step=0;step<16;step++) {
                int left=10+step*13+step/4*3;
                if (x>=left && x<left+11) {
                    fm_ui.cursor[fm_ui.track]=(uint8_t)step;
                    if (!fm_ui.step_fx) fm_edit_step(step);
                    fm_ui.dirty=1;return;
                }
            }
        }
    } else if (fm_ui.page==FM_ARRANGE && screen_rect(x,y,9,56,222,144)) {
        int bar=(fm.row/FM_ARRANGE_ROWS)*FM_ARRANGE_ROWS+(y-56)/9;
        if (bar<fm.bars) {fm.row=(uint8_t)bar;fm_ui.dirty=1;}
        return;
    }
    if (fm_ui.page>=FM_MIX && fm_ui.page<=FM_COMP) {
        if (screen_rect(x,y,128,7,56,25) && fm_step_fx_page()) {
            fm_ui.step_fx^=1;fm_ui.dirty=1;return;
        }
        if (fm_ui.page==FM_DELAY && screen_rect(x,y,115,49,85,18)) {
            fm.settings.delay_triplet^=1;fm_ui.dirty=1;return;
        }
        if (fm_ui.page==FM_MIX && screen_rect(x,y,175,49,55,76)) {
            int module=y<68?FM_PCF:y<89?FM_COMP:y<106?FM_DIST:FM_DELAY;
            fm_toggle_module(module,fm_ui.track);fm_ui.dirty=1;return;
        }
    }
    /* Existing switch routing and bass note/gate/accent/slide cells. */
    web_switch(x,y);
}

static void screen_wheel(Desktop *desktop, int x, int y, int steps)
{
    ScreenControl target;
    if (desktop->screen_drag || !steps || !screen_target(x,y,&target)) return;
    desktop->screen_control=target;
    desktop->screen_last=target.knob.value;
    screen_apply(desktop,target.knob.value+steps*(target.kind==SCREEN_MASTER?18:1));
}
