/* SPDX-License-Identifier: GPL-3.0-only */
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#include "tape_render.c"

static const SDL_Rect tape_button={336,448,136,30};
static int tape_is_running(void)
{
    char path[4096];const char *root=getenv("TEMPORATAPE_HOME"),*home=getenv("HOME");
    int n=root?snprintf(path,sizeof path,"%s/editor.lock",*root?root:"."):
        home?snprintf(path,sizeof path,"%s/.local/share/temporatape/editor.lock",home):-1;
    if (n<0 || n>=(int)sizeof path) return 0;
    int fd=open(path,O_RDONLY|O_CLOEXEC);if (fd<0) return 0;
    int busy=flock(fd,LOCK_SH|LOCK_NB)<0 && errno==EWOULDBLOCK;close(fd);return busy;
}
static void tape_open_export(Desktop *desktop)
{
    if (desktop->tape_pid) {fm_notice("EXPORT WINDOW ALREADY OPEN");return;}
    if (!tape_is_running()) {fm_notice("OPEN TEMPTAPE FIRST");fm_ui.dirty=1;return;}
    char path[]="/tmp/fm338-tape-XXXXXX";int fd=mkstemp(path);
    if (fd<0) {fm_notice("CANNOT CREATE EXPORT SNAPSHOT");fm_ui.dirty=1;return;}
    TapeSnapshot *snapshot=malloc(sizeof *snapshot);FILE *file=fdopen(fd,"wb");
    int ok=snapshot&&file;
    if (ok) {tape_capture(snapshot);ok=fwrite(snapshot,1,sizeof *snapshot,file)==sizeof *snapshot;}
    free(snapshot);if (file) {if (fclose(file)) ok=0;} else close(fd);
    if (!ok) {unlink(path);fm_notice("CANNOT WRITE EXPORT SNAPSHOT");fm_ui.dirty=1;return;}
    const char *helper=getenv("FM338_TAPE_HELPER");if (!helper || !*helper) helper="/usr/local/libexec/temporaman-fm338-tape";
    char *args[]={(char *)helper,"--snapshot",path,"--renderer",(char *)desktop->executable,
        fm_ui.page==FM_ARRANGE?"--song":"--patterns","--machine",(char *)FM_NAMES[fm_ui.track],NULL};
    pid_t pid;int rc=posix_spawn(&pid,helper,NULL,NULL,args,environ);
    if (rc) {unlink(path);fm_notice("CANNOT OPEN TAPE EXPORT");}
    else {desktop->tape_pid=pid;release_inputs(desktop);}
    fm_ui.dirty=1;
}
static void tape_poll(Desktop *desktop,uint32_t now)
{
    if (desktop->tape_pid) {
        int status;pid_t result=waitpid(desktop->tape_pid,&status,WNOHANG);
        if (result==desktop->tape_pid) {
            desktop->tape_pid=0;
            fm_notice(WIFEXITED(status)&&WEXITSTATUS(status)==0?"SENT TO TEMPTAPE":
                WIFEXITED(status)&&WEXITSTATUS(status)==2?"EXPORT CANCELED":"TAPE EXPORT FAILED");
            fm_ui.dirty=1;
        }
    }
    if ((int32_t)(now-desktop->tape_check)>=0) {
        desktop->tape_check=now+500;desktop->tape_open=tape_is_running();
    }
}
static void tape_draw_button(Desktop *desktop)
{
    if (!desktop->tape_open || web_boot_ms) return;
    SDL_Renderer *r=desktop->renderer;
    SDL_SetRenderDrawColor(r,35,45,43,255);SDL_RenderFillRect(r,&tape_button);
    SDL_SetRenderDrawColor(r,126,143,128,255);SDL_RenderDrawRect(r,&tape_button);
    uint16_t pixels[64*16];int h=AF_S.h;
    cv_begin(64,(uint32_t)h,0x2165);cv_text_in(0,0,64,&AF_S,"To Tape",0xeee3,0x2165);
    for (int i=0;i<64*h;i++) pixels[i]=swap16(cv_px[i]);
    SDL_UpdateTexture(desktop->tape_label,NULL,pixels,64*2);
    SDL_Rect source={0,0,64,h},dest={340,449,128,28};
    SDL_RenderCopy(r,desktop->tape_label,&source,&dest);
}
