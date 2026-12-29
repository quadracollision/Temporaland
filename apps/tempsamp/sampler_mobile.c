#define _POSIX_C_SOURCE 200809L
#include "ui.h"
#include "mobile.h"
#include "sample_share.h"
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static void state(App *a, FILE *out)
{
    app_lock(a);
    Project *project = &a->engine.project;
    Pattern *pattern = &project->patterns[a->pattern];
    Pad *pad = &project->pads[a->pad];
    fprintf(out, "{\"running\":true,\"state\":{\"pad\":%d,\"pattern\":%d,\"playing\":%s,"
                 "\"playingStep\":%d,\"bpm\":%d,\"steps\":%d,\"master\":%.5f,\"swing\":%d,\"status\":",
            a->pad, a->pattern, a->engine.playing ? "true" : "false", a->engine.step,
            project->bpm, pattern->steps, project->master, project->swing);
    mobile_string(out, a->status);
    fprintf(out, ",\"pads\":[");
    for (int i = 0; i < JB_PADS; i++) {
        fprintf(out, "%s{\"name\":", i ? "," : "");
        mobile_string(out, project->pads[i].name);
        fprintf(out, ",\"loaded\":%s,\"group\":%d}", project->pads[i].pcm ? "true" : "false", project->pad_group[i]);
    }
    fprintf(out, "],\"sample\":{\"frames\":%u,\"start\":%u,\"end\":%u,\"gain\":%.5f,"
                 "\"pan\":%.5f,\"attack\":%.5f,\"release\":%.5f,\"root\":%d,\"tune\":%d,"
                 "\"loop\":%s,\"reverse\":%s,\"gated\":%s,\"peaks\":[",
            pad->frames, pad->first, pad->last, pad->gain, pad->pan, pad->attack, pad->release,
            pad->root, pad->tune, pad->loop ? "true" : "false", pad->reverse ? "true" : "false",
            pad->gated ? "true" : "false");
    if (pad->pcm) {
        for (unsigned bucket = 0; bucket < 160; bucket++) {
            uint32_t first = (uint64_t)bucket * pad->frames / 160;
            uint32_t last = (uint64_t)(bucket + 1) * pad->frames / 160;
            uint32_t stride = SDL_max(1, (last - first) / 100);
            int low = 0, high = 0;
            for (uint32_t frame = first; frame < last; frame += stride)
                for (int channel = 0; channel < JB_CHANNELS; channel++) {
                    int value = pad->pcm[(size_t)frame * JB_CHANNELS + channel];
                    low = SDL_min(low, value);
                    high = SDL_max(high, value);
                }
            fprintf(out, "%s[%d,%d]", bucket ? "," : "", low, high);
        }
    }
    fprintf(out, "]},\"notes\":[");
    for (int i = 0; i < pattern->count; i++) {
        Note *note = &pattern->notes[i];
        fprintf(out, "%s{\"id\":%d,\"pad\":%d,\"key\":%d,\"step\":%u,\"length\":%u,\"velocity\":%u}",
                i ? "," : "", i, note->pad, note->key, note->step, note->length, note->velocity);
    }
    fprintf(out, "],\"recording\":%s,\"source\":", a->capture ? "true" : "false");
    mobile_string(out, a->capture_name);
    fprintf(out, ",\"busy\":%s}}", a->pending || a->step_fx.export_job || a->picker_pid>0 ? "true":"false");
    app_unlock(a);
}

static bool pad_setting(Pad *pad, const char *name, const char *text)
{
    double value = mobile_number(text);
    if (!isfinite(value)) return false;
    const struct { const char *name; size_t offset; float low, high; } fields[] = {
        {"gain", offsetof(Pad, gain), 0, 4}, {"pan", offsetof(Pad, pan), -1, 1},
        {"attack", offsetof(Pad, attack), 0, 10}, {"release", offsetof(Pad, release), 0, 10},
    };
    for (size_t i = 0; i < sizeof fields / sizeof *fields; i++)
        if (!strcmp(name, fields[i].name) && value >= fields[i].low && value <= fields[i].high) {
            *(float *)((char *)pad + fields[i].offset) = value;
            return true;
        }
    if (!strcmp(name,"root") && value >= 12 && value <= 107) pad->root = (int)value;
    else if (!strcmp(name,"tune") && value >= -48 && value <= 48) pad->tune = (int)value;
    else if (!strcmp(name,"loop") && (value == 0 || value == 1)) pad->loop = value;
    else if (!strcmp(name,"reverse") && (value == 0 || value == 1)) pad->reverse = value;
    else if (!strcmp(name,"gated") && (value == 0 || value == 1)) pad->gated = value;
    else if (!strcmp(name,"start") && value >= 0 && value < pad->frames && value != pad->last) pad->first = (uint32_t)value;
    else if (!strcmp(name,"end") && value >= 0 && value <= pad->frames && value != pad->first) pad->last = (uint32_t)value;
    else return false;
    return true;
}

void sampler_mobile_command(void *context, char *line, FILE *out)
{
    App *a = context;
    char *save = NULL, *args[8] = {0};
    const char *action = strtok_r(line, "\t", &save);
    int count = 0;
    while (count < 8 && (args[count] = strtok_r(NULL, "\t", &save))) count++;
    int index = count ? mobile_integer(args[0]) : 0;
    bool valid = true;
    if (action && (!strcmp(action,"import_empty") || !strcmp(action,"share_export")) &&
        (count<1 || !sample_share_path(args[0]))) {
        fprintf(out,"{\"error\":\"Choose a shared sample file.\"}");return;
    }
    if (!action) valid = false;
    else if (!strcmp(action,"layout")) {
        bool modal = a->dialog || a->settings || a->fx_editor.open || a->waveform_menu_open || a->roll_menu_open || a->group_picker;
        fprintf(out, "{\"layout\":{\"width\":%d,\"height\":%d,\"profile\":\"%s\"}}",
                a->panel ? FACE_WIDTH : UI_WIDTH, UI_HEIGHT,
                modal || a->panel ? "window" : a->page == SAMPLE ? "sampler" : "sampler-sequence");
        return;
    }
    else if (!strcmp(action,"state")) {}
    else if (!strcmp(action,"import_empty") && count==1) {
        if (a->pending || a->dialog || a->picker_pid>0 || a->capture) {
            fprintf(out,"{\"error\":\"TempSamp is busy.\"}");return;
        }
        int pad=-1;
        for (int i=0;i<JB_PADS;i++) if (!a->engine.project.pads[i].pcm) {pad=i;break;}
        if (pad<0) {fprintf(out,"{\"error\":\"No empty TempSamp pads. Clear a pad first.\"}");return;}
        a->pad=pad;a->peaks_pad=-1;a->shared_import=true;a->batch_count=0;
        app_set_path(a,args[0]);a->pending=IMPORT;
    } else if (!strcmp(action,"share_export") && count==2) {
        if (a->step_fx.export_job || !a->engine.project.pads[a->pad].pcm) {
            fprintf(out,"{\"error\":\"Select a loaded pad and finish any current export first.\"}");return;
        }
        app_lock(a);
        a->step_fx.export_job=fx_start_sample_render(&a->engine.project,a->pad,args[0]);
        app_unlock(a);valid=a->step_fx.export_job!=NULL;
    }
    else if (!strcmp(action,"pad") && count == 1 && index >= 0 && index < JB_PADS) {
        a->pad = index; a->peaks_pad = -1;
    } else if (!strcmp(action,"hit") && count == 1 && index >= 0 && index < JB_PADS) {
        a->pad = index;
        a->peaks_pad = -1;
        app_lock(a);
        app_trigger(a, index, a->engine.project.pads[index].root);
        app_unlock(a);
    } else if (!strcmp(action,"release") && count == 1 && index >= 0 && index < JB_PADS) {
        app_lock(a);
        jb_release(&a->engine,index,a->engine.project.pads[index].root);
        app_unlock(a);
    } else if ((!strcmp(action,"play") || !strcmp(action,"play_song") || !strcmp(action,"stop")) && count == 0) {
        app_lock(a);
        if (!strcmp(action,"stop")) app_stop(a);
        else app_play(a,a->pattern,!strcmp(action,"play_song"));
        app_unlock(a);
    }
    else if (!strcmp(action,"pattern") && count == 1 && index >= 0 && index < JB_PATTERNS) {
        a->pattern = index; a->roll_pattern = -1;
    } else if ((!strcmp(action,"bpm") || !strcmp(action,"steps") || !strcmp(action,"swing")) && count == 1) {
        valid = !strcmp(action,"bpm") ? index >= 40 && index <= 300 :
                !strcmp(action,"steps") ? index >= 1 && index <= JB_STEPS : index >= 0 && index <= 75;
        if (valid) {
            app_lock(a);
            if (!strcmp(action,"bpm")) a->engine.project.bpm = index;
            else if (!strcmp(action,"steps")) a->engine.project.patterns[a->pattern].steps = index;
            else a->engine.project.swing = index;
            app_unlock(a);
        }
    } else if (!strcmp(action,"pad_setting") && count == 2) {
        app_lock(a);
        valid = pad_setting(&a->engine.project.pads[a->pad],args[0],args[1]);
        a->peaks_pad = -1;
        app_unlock(a);
    } else if (!strcmp(action,"note_add") && count == 5) {
        int pad=mobile_integer(args[0]), key=mobile_integer(args[1]), step=mobile_integer(args[2]), length=mobile_integer(args[3]), velocity=mobile_integer(args[4]);
        valid = pad>=0 && pad<JB_PADS && key>=12 && key<=107 && step>=0 && step<JB_STEPS*JB_SUBSTEPS &&
                length>=0 && length<=JB_STEPS*JB_SUBSTEPS && velocity>0 && velocity<=127;
        if (valid) {
            app_lock(a);
            valid = jb_add_note(&a->engine.project.patterns[a->pattern],
                               (Note){.pad=pad,.key=key,.step=step,.length=length,.velocity=velocity});
            app_unlock(a);
        }
    } else if (!strcmp(action,"note_delete") && count == 1 &&
               index>=0 && index<a->engine.project.patterns[a->pattern].count) {
        app_lock(a);
        Pattern *pattern=&a->engine.project.patterns[a->pattern];
        memmove(pattern->notes+index,pattern->notes+index+1,(size_t)(--pattern->count-index)*sizeof(Note));
        app_unlock(a);
    } else if (!strcmp(action,"group") && count == 1 && index >= 0 && index <= JB_GROUPS) {
        app_lock(a);
        a->engine.project.pad_group[a->pad] = index;
        app_unlock(a);
    } else if (!strcmp(action,"record") && count == 0) {
        app_lock(a);
        app_record(a);
        app_unlock(a);
    } else if (!strcmp(action,"source_next") && count == 0) {
        if (!a->capture) app_cycle_input(a,1);
    } else if (!strcmp(action,"copy_trim") && count == 0) {
        app_lock(a);
        int destination = jb_copy_trim(&a->engine.project,a->pad);
        if (destination >= 0) a->pad = destination;
        else valid = false;
        a->peaks_pad = -1;
        app_unlock(a);
    } else if ((!strcmp(action,"import") || !strcmp(action,"open") || !strcmp(action,"save") ||
                !strcmp(action,"import_kit") ||
                !strcmp(action,"export")) && count == 1) {
        valid = !a->pending && a->dialog == NO_FILE && a->picker_pid <= 0;
        if (valid) {
            app_set_path(a,args[0]);
            a->pending = !strcmp(action,"import") ? IMPORT : !strcmp(action,"import_kit") ? IMPORT_KIT :
                         !strcmp(action,"open") ? OPEN_PROJECT :
                         !strcmp(action,"save") ? SAVE_PROJECT : EXPORT_PAD;
        }
    } else if (!strcmp(action,"fig") && count == 1) app_import_fig_sound(a,args[0]);
    else if (!strcmp(action,"tape") && count == 2 && index>0 && index<=4096) {
        valid = !a->step_fx.export_job && tape_is_open();
        if (valid) {
            bool song=!strcmp(args[1],"song");
            int pad=!strcmp(args[1],"pad") ? a->pad : -1;
            app_lock(a);
            a->step_fx.export_job=fx_start_tape_render_to(&a->engine.project,a->pattern,song,pad,index);
            app_unlock(a);
            a->step_fx.send_to_tape=a->step_fx.export_job != NULL;
            valid=a->step_fx.send_to_tape;
            app_status(a,valid ? "SENDING TO TAPE" : "COULD NOT START TAPE SEND");
        }
    } else valid=false;
    if (!valid) fprintf(out,"{\"error\":\"Unsupported control or invalid value.\"}");
    else state(a,out);
    if (action && strcmp(action,"state")) a->dirty=true;
}
