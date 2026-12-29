/* SPDX-License-Identifier: GPL-3.0-only */
static uint32_t tape_read32(const uint8_t *p)
{ return p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
static int smoke_tape_render(void)
{
#define TAPE_CHECK(condition) do {if (!(condition)) {fprintf(stderr,"FM338 tape test line %d: %s\n",__LINE__,#condition);error=1;goto done;}} while(0)
    TapeSnapshot *saved=malloc(sizeof *saved),*fixture=malloc(sizeof *fixture);
    if (!saved || !fixture) {free(saved);free(fixture);return 1;}
    tape_capture(saved);__typeof__(fm_ui) saved_ui=fm_ui;
    char dir[]="/tmp/fm338-render-test-XXXXXX",path[4096];int error=0;
    FILE *files[5]={0};int64_t energies[4]={0};
    if (!mkdtemp(dir)) {free(saved);free(fixture);return 1;}
    fm_reset();memset(fm.bank,0,sizeof fm.bank);
    for (int bank=0;bank<FM_BANKS;bank++) for (int t=0;t<FM_TRACKS;t++)
        for (int p=0;p<FM_PATTERNS;p++) fm.bank[bank].length[t][p]=16;
    fm.settings.bpm=120;fm.settings.fx_switch=FM_FX_MASTER;
    fm.bank[0].bass[0][0][0]=(fm_bass_step_t){36,FM_GATE};
    fm.bank[0].bass[1][0][0]=(fm_bass_step_t){43,FM_GATE};
    fm.bank[0].drum808[0][0]=1;fm.bank[0].drum909[0][0].hit=1;
    for (int t=0;t<FM_TRACKS;t++) {fm.settings.channel[t].level=45;fm.settings.channel[t].send=0;fm.queued[t]=0;}
    fm_ui.track=0;tape_capture(fixture);fixture->master=4096;
    TAPE_CHECK(tape_snapshot_valid(fixture));
    TAPE_CHECK(!memcmp(&fm,&fixture->project,sizeof fm));
    for (int i=0;i<5;i++) {
        snprintf(path,sizeof path,"%s/%d.wav",dir,i);
        TAPE_CHECK(!tape_wav(path,fixture,0,i==4?15:1u<<i,16));
        files[i]=fopen(path,"rb");TAPE_CHECK(files[i]);
        uint8_t header[44];TAPE_CHECK(fread(header,1,44,files[i])==44);
        TAPE_CHECK(!memcmp(header,"RIFF",4) && tape_read32(header+24)==44100 && tape_read32(header+40)==88200*4);
    }
    for (int frame=0;frame<88200*2;frame++) {
        int total=0,mix=0;
        for (int i=0;i<5;i++) {
            int a=fgetc(files[i]),b=fgetc(files[i]);TAPE_CHECK(a!=EOF && b!=EOF);
            int value=(int16_t)(a|(b<<8));
            if (i<4) {energies[i]+=abs(value);total+=value;} else mix=value;
        }
        TAPE_CHECK(abs(total-mix)<=4);
    }
    for (int i=0;i<4;i++) TAPE_CHECK(energies[i]>1000);
    /* A seven-step pattern exports all seven steps, including an odd swing half. */
    fixture->project.settings.swing=30;
    snprintf(path,sizeof path,"%s/odd.wav",dir);
    TAPE_CHECK(!tape_wav(path,fixture,0,1,7));
    FILE *odd=fopen(path,"rb");TAPE_CHECK(odd);fseek(odd,0,SEEK_END);long size=ftell(odd);fclose(odd);
    TAPE_CHECK(size==44+4*(3*11025+11025/2+11025*30/400));
    /* The second sequence bar selects a different pattern and applies motion. */
    fixture->project.bars=2;fixture->project.arrangement[1][0]=1;
    fixture->project.bank[0].bass[0][1][0]=(fm_bass_step_t){60,FM_GATE};
    fixture->automation.count=1;
    fixture->automation.point[0]=(fm_auto_point_t){FM_AUTO_BAR,offsetof(fm_settings_t,bass[0].cut),110};
    snprintf(path,sizeof path,"%s/song.wav",dir);
    TAPE_CHECK(!tape_wav(path,fixture,1,1,32));
    TAPE_CHECK(fm.bar==1 && fm.song_pattern[0]==1 && fm_live.bass[0].cut==110);
    FILE *sequence=fopen(path,"rb");TAPE_CHECK(sequence);fseek(sequence,0,SEEK_END);size=ftell(sequence);fclose(sequence);
    TAPE_CHECK(size==44+4*176400);
    puts("FM338 WAV timing, four isolated stems, snapshot and song automation passed");
done:
    for (int i=0;i<5;i++) {if (files[i]) fclose(files[i]);snprintf(path,sizeof path,"%s/%d.wav",dir,i);unlink(path);}
    snprintf(path,sizeof path,"%s/odd.wav",dir);unlink(path);snprintf(path,sizeof path,"%s/song.wav",dir);unlink(path);rmdir(dir);
    fm_reset();fm=saved->project;fm_automation=saved->automation;memcpy(fm_locks,saved->locks,sizeof fm_locks);
    fm_ui=saved_ui;fm_export_mask=15;free(saved);free(fixture);return error;
#undef TAPE_CHECK
}
