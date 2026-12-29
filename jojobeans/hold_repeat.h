#ifndef TEMPORAMAN_HOLD_REPEAT_H
#define TEMPORAMAN_HOLD_REPEAT_H

#include <SDL.h>
#include <stdbool.h>

typedef struct {
    SDL_Rect area;
    SDL_Point click;
    Uint64 next;
} HoldRepeat;

static inline bool hold_repeat_hit(HoldRepeat *hold, int x, int y, int left, int top,
    int width, int height)
{
    SDL_Rect area = {left, top, width, height};
    SDL_Point click = {x, y};
    if (!SDL_PointInRect(&click, &area))
        return false;
    if (!hold->next)
        *hold = (HoldRepeat){area, click, SDL_GetTicks64() + 350};
    return true;
}

static inline void hold_repeat_motion(HoldRepeat *hold, int x, int y)
{
    SDL_Point point = {x, y};
    if (hold->next && !SDL_PointInRect(&point, &hold->area))
        hold->next = 0;
}

static inline bool hold_repeat_due(HoldRepeat *hold)
{
    Uint64 now = SDL_GetTicks64();
    if (!hold->next || now < hold->next)
        return false;
    hold->next = now + 85;
    return true;
}

#endif
