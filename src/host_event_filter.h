#ifndef HOST_EVENT_FILTER_H
#define HOST_EVENT_FILTER_H
#include <SDL.h>
#include <stdint.h>
typedef struct {
    int (*fn)(void *, const SDL_Event *, SDL_Window *, uint32_t);
    void *user;
} HostEventFilter;
static inline int host_event_filter(const HostEventFilter *filters, unsigned count,
                                    const SDL_Event *event, SDL_Window *window, uint32_t pad_edge) {
    for (unsigned i = 0; i < count; ++i)
        if (filters[i].fn && filters[i].fn(filters[i].user, event, window, pad_edge)) return 1;
    return 0;
}
#endif
