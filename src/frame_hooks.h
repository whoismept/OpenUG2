#ifndef OPENUG2_FRAME_HOOKS_H
#define OPENUG2_FRAME_HOOKS_H
typedef int (*HostFrameHook)(void *);
typedef struct { HostFrameHook call; void *user; } HostFrameHookSlot;
static HostFrameHookSlot host_frame_hooks[2];
static void host_frame_hook_set(int slot, HostFrameHook call, void *user) {
    host_frame_hooks[slot] = (HostFrameHookSlot){call, user};
}
static int host_frame_hooks_run(void) {
    for (int i = 0; i < 2; i++)
        if (host_frame_hooks[i].call && !host_frame_hooks[i].call(host_frame_hooks[i].user)) return 0;
    return 1;
}
#endif
