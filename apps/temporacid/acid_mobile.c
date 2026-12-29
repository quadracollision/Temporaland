#define _POSIX_C_SOURCE 200809L
#include "acid_app.h"
#include "mobile.h"
#include "sample_share.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static void state(AcidApp *a, FILE *out)
{
    acid_lock(a);
    Acid *synth = acid_current(a);
    AcidPatch *patch = &synth->patch;
    fprintf(out, "{\"running\":true,\"state\":{\"channel\":%d,\"selected\":%d,\"playing\":%s,"
                 "\"playingStep\":%d,\"bpm\":%d,\"mix\":%.5f,\"volume\":%.5f,\"controls\":[",
            a->channel, a->selected, synth->playing ? "true" : "false",
            synth->step, patch->bpm, patch->mix, patch->volume);
    for (int i = 0; i < ACID_CONTROLS; i++)
        fprintf(out, "%s%.5f", i ? "," : "", patch->controls[i]);
    fprintf(out, "],\"oscillators\":[%d,%d],\"waves\":[", patch->oscillators[0], patch->oscillators[1]);
    for (int i = 0; i < ACID_WAVES; i++) {
        if (i) fputc(',', out);
        fprintf(out, "{\"id\":%d,\"name\":", i);
        mobile_string(out, acid_wave_name(i));
        fprintf(out, ",\"available\":%s}", acid_wave_available(i) ? "true" : "false");
    }
    fprintf(out, "],\"pages\":[");
    bool first = true;
    for (int i = 0; i < ACID_PAGES; i++) {
        int length = acid_page_length(patch, i);
        if (!length) continue;
        fprintf(out, "%s%d", first ? "" : ",", length);
        first = false;
    }
    fprintf(out, "],\"steps\":[");
    for (int i = 0; i < ACID_STEPS; i++) {
        AcidStep *step = &patch->steps[i];
        fprintf(out, "%s{\"key\":%d,\"on\":%s,\"accent\":%s,\"slide\":%s,\"slice\":%u,"
                     "\"full\":%s,\"end\":%u}",
                i ? "," : "", step->key, step->enabled ? "true" : "false",
                step->accent ? "true" : "false", step->slide ? "true" : "false",
                step->slice, step->full_slice ? "true" : "false", step->end_override);
    }
    fprintf(out, "],\"cleanSample\":%s,\"sample\":{\"name\":", patch->clean_sample ? "true" : "false");
    mobile_string(out, patch->sample.name);
    fprintf(out, ",\"frames\":%u,\"start\":%u,\"end\":%u,\"markers\":[",
            patch->sample.frames, patch->sample.first, patch->sample.last);
    for (unsigned i = 0; i < patch->marker_count; i++)
        fprintf(out, "%s%u", i ? "," : "", patch->markers[i]);
    fprintf(out, "],\"peaks\":[");
    for (int i = 0; i < WAVE_W; i += 2)
        fprintf(out, "%s[%d,%d]", i ? "," : "", a->peaks[i][0], a->peaks[i][1]);
    fprintf(out, "]},\"recording\":%s,\"source\":", a->input ? "true" : "false");
    mobile_string(out, a->source_name);
    fprintf(out, ",\"busy\":%s,\"status\":", a->media_thread || a->fx_thread ? "true" : "false");
    mobile_string(out, a->status);
    fprintf(out, "}}");
    acid_unlock(a);
}

void acid_mobile_command(void *context, char *line, FILE *out)
{
    AcidApp *a = context;
    char *save = NULL;
    const char *action = strtok_r(line, "\t", &save);
    char *args[6] = {0};
    int count = 0;
    while (count < 6 && (args[count] = strtok_r(NULL, "\t", &save)))
        count++;
    int index = count ? mobile_integer(args[0]) : 0;
    float value = count > 1 ? (float)mobile_number(args[1]) : 0;
    bool valid = true;
    if (action && (!strcmp(action,"import_empty") || !strcmp(action,"share_export")) &&
        (count<1 || !sample_share_path(args[0]))) {
        fprintf(out,"{\"error\":\"Choose a shared sample file.\"}");return;
    }
    if (!action) {
        valid = false;
    } else if (!strcmp(action, "layout")) {
        fprintf(out, "{\"layout\":{\"width\":400,\"height\":300,\"profile\":\"%s\"}}",
                a->fx_open || a->wave_slot >= 0 || a->page_view || a->wave_menu || a->slice_menu || a->input_menu ? "window" : "acid");
        return;
    } else if (!strcmp(action, "state")) {
        /* A state request never changes the app. */
    } else if (!strcmp(action,"import_empty") && count==1) {
        if (!acid_import_empty(a,args[0])) {
            fprintf(out,"{\"error\":");mobile_string(out,a->status);fprintf(out,"}");return;
        }
    } else if (!strcmp(action,"share_export") && count==2) {
        if (a->media_thread || a->input || a->picker_pid>0) {
            fprintf(out,"{\"error\":\"TemporAcid is busy.\"}");return;
        }
        AcidFileTask task=!strcmp(args[1],"sample") ? ACID_SHARE_SAMPLE :
            !strcmp(args[1],"page") ? ACID_SHARE_PAGE : ACID_WAV_EXPORT;
        if (task==ACID_SHARE_SAMPLE && !acid_current(a)->patch.sample.pcm) {
            fprintf(out,"{\"error\":\"No sample on this channel. Choose a rendered page instead.\"}");return;
        }
        acid_mobile_file(a,args[0],task);
    } else if (!strcmp(action, "channel") && count == 1 && index >= 0 && index < 2) {
        acid_select_channel(a, index);
    } else if (!strcmp(action, "play") && count == 0) {
        acid_mobile_play(a, false);
    } else if (!strcmp(action, "play_page") && count == 0) {
        acid_mobile_play(a, true);
    } else if (!strcmp(action, "stop") && count == 0) {
        acid_lock(a);
        acid_pair_stop(&a->synth);
        acid_unlock(a);
    } else if (!strcmp(action, "bpm") && count == 1 && index >= 40 && index <= 300) {
        acid_lock(a);
        a->synth.channels[0].patch.bpm = a->synth.channels[1].patch.bpm = index;
        acid_unlock(a);
    } else if (!strcmp(action,"clean_sample") && count==1 && index>=0 && index<=1) {
        acid_lock(a);
        Acid *synth=acid_current(a);
        synth->patch.clean_sample=index;
        memset(synth->filter,0,sizeof synth->filter);
        memset(synth->slice_filter,0,sizeof synth->slice_filter);
        acid_unlock(a);
    } else if (!strcmp(action, "select") && count == 1 && index >= 0 && index < ACID_STEPS) {
        a->selected = acid_clamp_step(&acid_current(a)->patch, index);
    } else if (!strcmp(action, "control") && count == 2 && index >= 0 && index < ACID_CONTROLS &&
               isfinite(value) && value >= 0 && value <= 1) {
        acid_lock(a);
        acid_set_control(acid_current(a), index, value);
        acid_end_touch(acid_current(a));
        acid_unlock(a);
    } else if ((!strcmp(action, "mix") || !strcmp(action, "volume")) && count == 1) {
        value = (float)mobile_number(args[0]);
        valid = isfinite(value) && value >= 0 && value <= 1;
        if (valid) {
            acid_lock(a);
            if (!strcmp(action, "mix")) acid_current(a)->patch.mix = value;
            else acid_current(a)->patch.volume = value;
            acid_unlock(a);
        }
    } else if (!strcmp(action, "oscillator") && count == 2 && index >= 0 && index < 2) {
        int wave = mobile_integer(args[1]);
        valid = wave >= 0 && wave < ACID_WAVES && acid_wave_available(wave);
        if (valid) {
            acid_lock(a);
            acid_current(a)->patch.oscillators[index] = wave;
            acid_current(a)->bank_pos[index] = 0;
            acid_unlock(a);
        }
    } else if (!strcmp(action, "step") && count == 3 && index >= 0 && index < ACID_STEPS) {
        int setting = mobile_integer(args[2]);
        acid_lock(a);
        AcidStep *step = &acid_current(a)->patch.steps[index];
        if (!strcmp(args[1], "key") && setting >= 12 && setting <= 107) step->key = setting;
        else if (!strcmp(args[1], "on") && setting >= 0 && setting <= 1) step->enabled = setting;
        else if (!strcmp(args[1], "accent") && setting >= 0 && setting <= 1) step->accent = setting;
        else if (!strcmp(args[1], "slide") && setting >= 0 && setting <= 1) step->slide = setting;
        else if (!strcmp(args[1], "full") && setting >= 0 && setting <= 1) step->full_slice = setting;
        else if (!strcmp(args[1], "slice") && setting >= 0 && setting <= ACID_SLICE_MARKERS + 1) step->slice = setting;
        else if (!strcmp(args[1], "end") && setting >= 0 && setting <= 3) step->end_override = setting;
        else valid = false;
        a->selected = index;
        acid_unlock(a);
    } else if (!strcmp(action, "page_length") && count == 2 && index >= 0 && index < ACID_PAGES) {
        acid_lock(a);
        valid = acid_set_page_length(&a->synth, index, mobile_integer(args[1]));
        acid_unlock(a);
    } else if (!strcmp(action, "page_copy") && count == 1 && index >= 0 && index < ACID_PAGES) {
        acid_lock(a);
        valid = acid_copy_page(&a->synth, index);
        acid_unlock(a);
    } else if (!strcmp(action, "page_delete") && count == 1 && index >= 0 && index < ACID_PAGES) {
        acid_lock(a);
        valid = acid_delete_page(&a->synth, index);
        a->selected = acid_clamp_step(&acid_current(a)->patch, a->selected);
        acid_unlock(a);
    } else if (!strcmp(action, "page_move") && count == 2 && index >= 0 && index < ACID_PAGES) {
        int destination = mobile_integer(args[1]);
        acid_lock(a);
        valid = acid_reorder_page(&a->synth, index, destination);
        if (valid) a->selected = destination * ACID_PAGE_STEPS;
        acid_unlock(a);
    } else if (!strcmp(action, "tape") && count == 1 && index >= 1 && index <= 4096) {
        acid_send_to_track(a, index);
    } else if (!strcmp(action, "record") && count == 0) {
        acid_record(a);
    } else if (!strcmp(action, "source_next") && count == 0) {
        acid_source_next(a);
    } else if (!strcmp(action, "trim") && count == 2) {
        double first = mobile_number(args[0]), last = mobile_number(args[1]);
        valid = isfinite(first) && isfinite(last) && first >= 0 && last <= 1 && first < last;
        if (valid) {
            acid_lock(a);
            Pad *sample = &acid_current(a)->patch.sample;
            valid = sample->frames > 0;
            if (valid) {
                sample->first = (uint32_t)(first * sample->frames);
                sample->last = SDL_max(sample->first + 1, (uint32_t)(last * sample->frames));
            }
            acid_unlock(a);
        }
    } else if (!strcmp(action, "marker") && count == 2) {
        acid_lock(a);
        AcidPatch *patch = &acid_current(a)->patch;
        if (!strcmp(args[0], "add")) {
            double fraction = mobile_number(args[1]);
            valid = isfinite(fraction) && fraction >= 0 && fraction <= 1 &&
                    acid_add_marker(patch, (uint32_t)(fraction * patch->sample.frames));
        } else if (!strcmp(args[0], "remove") && mobile_integer(args[1]) >= 0 &&
                   (unsigned)mobile_integer(args[1]) < patch->marker_count) {
            acid_remove_marker(patch, (unsigned)mobile_integer(args[1]));
        } else valid = false;
        acid_current(a)->audition = false;
        acid_current(a)->sample_pos = 0;
        acid_unlock(a);
    } else if ((!strcmp(action, "import") || !strcmp(action, "open") ||
                !strcmp(action, "save") || !strcmp(action, "export")) && count == 1) {
        AcidFileTask task = !strcmp(action, "import") ? ACID_SAMPLE_IMPORT :
                            !strcmp(action, "open") ? ACID_PROJECT_OPEN :
                            !strcmp(action, "save") ? ACID_PROJECT_SAVE : ACID_WAV_EXPORT;
        acid_mobile_file(a, args[0], task);
    } else {
        valid = false;
    }
    if (!valid) {
        fprintf(out, "{\"error\":\"Unsupported command or invalid value.\"}");
        return;
    }
    state(a, out);
}
