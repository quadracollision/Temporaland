#define _GNU_SOURCE
#include "sample_share.h"
#include <SDL.h>
#include <errno.h>
#include <spawn.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <unistd.h>
#include <sys/wait.h>
extern char **environ;
bool sample_share_path(const char *path)
{
    const char *home=SDL_getenv("TEMPORAMAN_MOBILE_HOME");
    if (!home) home=SDL_getenv("HOME");
    if (!home || !path || path[0]!='/' || strpbrk(path,"\t\r\n")) return false;
    char root[PATH_MAX],parent[PATH_MAX],resolved_root[PATH_MAX],resolved_parent[PATH_MAX];
    if (snprintf(root,sizeof root,"%s/imports/shared_samples",home)>=(int)sizeof root || strlen(path)>=sizeof parent) return false;
    strcpy(parent,path);char *slash=strrchr(parent,'/');
    if (!slash || !slash[1] || !strcmp(slash+1,".") || !strcmp(slash+1,"..")) return false;
    *slash='\0';
    if (!realpath(root,resolved_root) || !realpath(parent,resolved_parent) || strcmp(resolved_root,resolved_parent)) return false;
    char existing[PATH_MAX];
    if (realpath(path,existing)) {
        char *end=strrchr(existing,'/');if (!end) return false;*end='\0';
        if (strcmp(existing,resolved_root)) return false;
    }
    return true;
}

static int collect_share(void *context)
{
    pid_t pid=(pid_t)(intptr_t)context;int status;
    while (waitpid(pid,&status,0)<0 && errno==EINTR) {}
    return 0;
}
bool sample_share_open(const char *source)
{
    const char *helper=SDL_getenv("TEMP_SUITE_SEND");
    if (!helper || !*helper) helper="/usr/local/libexec/temporaman-send-sample";
    char *args[]={(char *)helper,"--source",(char *)source,NULL};pid_t pid;
    if (posix_spawn(&pid,helper,NULL,NULL,args,environ)) return false;
    SDL_Thread *thread=SDL_CreateThread(collect_share,"sample-send",(void *)(intptr_t)pid);
    if (thread) SDL_DetachThread(thread);
    return true;
}
