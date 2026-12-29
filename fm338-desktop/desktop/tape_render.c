/* SPDX-License-Identifier: GPL-3.0-only */
/* Snapshot and headless render worker: never touches the live SDL/audio state. */
typedef struct {
    char magic[8];
    uint32_t bytes, master, track, patterns[FM_TRACKS];
    fm_song_t project;
    fm_automation_t automation;
    fm_lock_bank_t locks[FM_BANKS];
} TapeSnapshot;

static void tape_capture(TapeSnapshot *snapshot)
{
    memset(snapshot,0,sizeof *snapshot);
    memcpy(snapshot->magic,"FM338T01",8);snapshot->bytes=sizeof *snapshot;
    snapshot->master=song.master_q12;snapshot->track=fm_ui.track;
    snapshot->project=fm;snapshot->automation=fm_automation;
    memcpy(snapshot->locks,fm_locks,sizeof fm_locks);
    for (uint32_t track=0;track<FM_TRACKS;track++)
        snapshot->patterns[track]=fm.playing && fm.mode==FM_SONG && (fm.song_pending&(1u<<track)) ?
            fm.song_queue[track] : rack_pattern(track);
}

static int tape_snapshot_valid(const TapeSnapshot *s)
{
    if (memcmp(s->magic,"FM338T01",8) || s->bytes!=sizeof *s || s->master>4096 ||
        s->track>=FM_TRACKS || !s->project.bars || s->project.bars>FM_ROWS || s->automation.count>FM_AUTO_MAX) return 0;
    fm_settings_t settings=s->project.settings;settings.legacy_bars=1;
    for (int bank=0;bank<FM_BANKS;bank++)
        if (!fm338_valid(&settings,&s->project.bank[bank]) || !fm_lock_valid(&s->locks[bank])) return 0;
    for (int track=0;track<FM_TRACKS;track++) if (s->patterns[track]>=FM_BANKS*FM_PATTERNS) return 0;
    for (int bar=0;bar<s->project.bars;bar++) for (int track=0;track<FM_TRACKS;track++)
        if (s->project.arrangement[bar][track]>=FM_BANKS*FM_PATTERNS) return 0;
    for (unsigned i=0;i<s->automation.count;i++) {
        int32_t lo,hi;const fm_auto_point_t *p=&s->automation.point[i];
        if (!fm_auto_range(p->target,&lo,&hi) || fm_auto_value(p->value)<lo || fm_auto_value(p->value)>hi ||
            (i && fm_auto_key(&s->automation.point[i-1])>=fm_auto_key(p))) return 0;
    }
    return 1;
}

static void tape_le16(FILE *file,uint32_t value)
{
    fputc(value&255,file);fputc((value>>8)&255,file);
}
static void tape_le32(FILE *file,uint32_t value)
{
    tape_le16(file,value);tape_le16(file,value>>16);
}
static int tape_wav(const char *path,const TapeSnapshot *snapshot,int sequence,uint32_t mask,uint32_t steps)
{
    fm_reset();fm=snapshot->project;fm_automation=snapshot->automation;
    memcpy(fm_locks,snapshot->locks,sizeof fm_locks);
    fm.auto_arm=0;fm.row=0;fm.mode=sequence?FM_SONG:FM_PATTERN;
    for (int t=0;t<FM_TRACKS;t++) fm.queued[t]=(uint8_t)snapshot->patterns[t];
    fm_export_mask=mask;fm_transport(1);
    uint32_t pair=44100u*30u/fm.settings.bpm;
    uint64_t frames=(uint64_t)(steps/2)*pair;
    if (steps%2) frames+=pair/2+pair*fm.settings.swing/400;
    if (!frames || frames>(UINT32_MAX-36)/4) return 1;
    FILE *file=fopen(path,"wb");if (!file) return 1;
    uint32_t data=(uint32_t)frames*4;
    fwrite("RIFF",1,4,file);tape_le32(file,36+data);fwrite("WAVEfmt ",1,8,file);
    tape_le32(file,16);tape_le16(file,1);tape_le16(file,2);tape_le32(file,44100);
    tape_le32(file,44100*4);tape_le16(file,4);tape_le16(file,16);fwrite("data",1,4,file);tape_le32(file,data);
    while (frames) {
        uint32_t count=frames>256?256:(uint32_t)frames;int32_t pcm[256*2];
        /* Match the live firmware's control-rate blocks, including automation. */
        for (uint32_t offset=0;offset<count;offset+=CTL) {
            uint32_t n=count-offset;if (n>CTL) n=CTL;
            fm_render(pcm+offset*2,n,snapshot->master);
        }
        uint8_t bytes[256*4];
        for (uint32_t i=0;i<count*2;i++) {
            int16_t value=(int16_t)fm_limit(pcm[i],-32768,32767);
            bytes[i*2]=(uint8_t)value;bytes[i*2+1]=(uint8_t)((uint16_t)value>>8);
        }
        if (fwrite(bytes,4,count,file)!=count) {fclose(file);unlink(path);return 1;}
        frames-=count;
    }
    int error=ferror(file);if (fclose(file)) error=1;
    if (error) unlink(path);
    return error;
}

static int tape_render_cli(int argc,char **argv)
{
    if (argc!=8) return 2;
    int priority=nice(5);(void)priority;
    int sequence=!strcmp(argv[4],"song"),selected=!strcmp(argv[5],"selected"),stems=!strcmp(argv[6],"stems");
    char *end;long repeats=strtol(argv[7],&end,10);
    if (*end || repeats<1 || repeats>32 || (strcmp(argv[4],"song") && strcmp(argv[4],"patterns")) ||
        (strcmp(argv[5],"all") && !selected) || (strcmp(argv[6],"mix") && !stems)) return 2;
    TapeSnapshot *s=malloc(sizeof *s);if (!s) return 1;
    FILE *file=fopen(argv[2],"rb");
    int valid=file && fread(s,1,sizeof *s,file)==sizeof *s && fgetc(file)==EOF;
    if (file) fclose(file);
    if (!valid || !tape_snapshot_valid(s)) {fprintf(stderr,"Invalid FM338 export snapshot\n");free(s);return 1;}
    uint32_t steps=sequence?s->project.bars*FM_STEPS:selected?
        s->project.bank[s->patterns[s->track]/FM_PATTERNS].length[s->track][s->patterns[s->track]%FM_PATTERNS]:FM_STEPS;
    steps*=(uint32_t)repeats;
    if (steps>16384) {fprintf(stderr,"Export exceeds 4096 beats; reduce repeats.\n");free(s);return 1;}
    const char *names[]={"303-A","303-B","808","909"};char path[4096];
    int count=stems&&!selected?FM_TRACKS:1,error=0;
    for (int i=0;i<count && !error;i++) {
        int track=selected?(int)s->track:i;uint32_t mask=selected||stems?1u<<track:15;
        const char *name=selected||stems?names[track]:"mix";
        if (snprintf(path,sizeof path,"%s/FM338-%s-%s.wav",argv[3],sequence?"sequence":"pattern",name)>=(int)sizeof path) {error=1;break;}
        error=tape_wav(path,s,sequence,mask,steps);
    }
    if (!error) {
        printf("{\"bpm\":%u,\"steps\":%u,\"stems\":%s,\"files\":[",s->project.settings.bpm,steps,stems?"true":"false");
        for (int i=0;i<count;i++) printf("%s\"FM338-%s-%s.wav\"",i?",":"",sequence?"sequence":"pattern",selected||stems?names[selected?s->track:(uint32_t)i]:"mix");
        puts("]}");
    }
    free(s);return error;
}
