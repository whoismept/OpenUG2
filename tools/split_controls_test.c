#include "controls_sdl.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    CxInput c={0};
    for(int i=0;i<CB_KB_ENTRIES;i++) {c.b.kb.e[i].action=i/2+1;c.b.kb.e[i].key=100+i;}
    CbBindings saved=c.b;
    Uint8 keys[SDL_NUM_SCANCODES]={0};
    for(int k=1;k<SDL_NUM_SCANCODES;k++) {
        memset(keys,0,sizeof keys);keys[k]=1;
        assert(!cx_split_key(k,0) || !cx_split_key(k,1));
        for(int a=1;a<32;a++) {
            int expected=k>=100 && k<100+CB_KB_ENTRIES && (k-100)/2+1==a;
            assert(cx_action_down(&c,keys,a)==expected);
            assert(cx_key_is(&c,k,a)==expected);
            c.drive_sources=CX_SRC_LEFT_KEYS;
            assert(cx_action_down(&c,keys,a)==(cx_split_key(k,0)==a));
            assert(cx_key_is(&c,k,a)==(cx_split_key(k,0)==a));
            assert(cx_action_down_src(&c,keys,a,CX_SRC_RIGHT_KEYS)==(cx_split_key(k,1)==a));
            c.drive_sources=0;
        }
        int action=k>=100 && k<100+CB_KB_ENTRIES?(k-100)/2+1:0;
        assert(cx_throttle(&c,keys)==(action==CB_ACT_THROTTLE?1:action==CB_ACT_BRAKE?-1:0));
        assert(cx_steer(&c,keys)==(action==CB_ACT_STEER_LEFT?1:action==CB_ACT_STEER_RIGHT?-1:0));
    }
    memset(keys,0,sizeof keys);keys[SDL_SCANCODE_W]=keys[SDL_SCANCODE_DOWN]=1;
    assert(cx_throttle_src(&c,keys,CX_SRC_LEFT_KEYS)==1);
    assert(cx_throttle_src(&c,keys,CX_SRC_RIGHT_KEYS)==-1);
    assert(!memcmp(&c.b,&saved,sizeof saved));
    Uint8 damaged_keys[SDL_NUM_SCANCODES+101]={0};
    damaged_keys[SDL_NUM_SCANCODES+100]=1;
    c.b.kb.e[0].key=SDL_NUM_SCANCODES+100;
    assert(!cx_action_down(&c,damaged_keys,c.b.kb.e[0].action));
    c.b=saved;
    assert(SDL_Init(SDL_INIT_JOYSTICK)==0);
    int device[2];
    for(int i=0;i<2;i++) device[i]=SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,2,2,1);
    if(device[0]<0 || device[1]<0) {
        puts("split_controls_test: keyboard PASS; virtual pads SKIP");SDL_Quit();return 0;
    }
    for(int i=0;i<2;i++) {
        c.joy[i]=SDL_JoystickOpen(device[i]);assert(c.joy[i]);
        memset(&c.b.pad[i],0,sizeof c.b.pad[i]);c.b.pad[i].present=1;
        c.b.pad[i].dev.binding[0]=CB_ACT_THROTTLE;
        c.b.pad[i].dev.binding[CB_BIND_BUTTONS+CB_DIR_UP]=CB_ACT_CAMERA;
        c.b.pad[i].dev.assigned[CB_ROLE_STEER]=1;
        c.b.pad[i].dev.axis[CB_ROLE_STEER]=0;c.b.pad[i].dev.dir[CB_ROLE_STEER]=1;
    }
    c.drive_sources=CX_SRC_LEFT_KEYS|CX_SRC_PAD(0);
    assert(SDL_JoystickSetVirtualButton(c.joy[1],0,1)==0);
    assert(SDL_JoystickSetVirtualAxis(c.joy[1],0,24000)==0);
    SDL_JoystickUpdate();
    assert(cx_throttle(&c,NULL)==0 && cx_steer(&c,NULL)==0);
    assert(cx_throttle_src(&c,NULL,CX_SRC_PAD(1))==1 && cx_steer_src(&c,NULL,CX_SRC_PAD(1))<-.5f);
    assert(SDL_JoystickSetVirtualButton(c.joy[0],0,1)==0);SDL_JoystickUpdate();
    assert(cx_throttle(&c,NULL)==1);
    for(int i=0;i<2;i++) {
        SDL_Event e={0};e.type=SDL_JOYHATMOTION;e.jhat.which=SDL_JoystickInstanceID(c.joy[i]);e.jhat.hat=0;e.jhat.value=SDL_HAT_UP;
        assert(cx_event_source(&c,&e)==CX_SRC_PAD(i));
        assert(cx_joy_edges(&c,&e)==(1u<<CB_ACT_CAMERA));assert(cx_joy_edges(&c,&e)==0);
        e.type=SDL_JOYDEVICEREMOVED;e.jdevice.which=SDL_JoystickInstanceID(c.joy[i]);
        assert(cx_event_source(&c,&e)==CX_SRC_PAD(i));
    }
#if defined(N2_IOS) || defined(N2_ANDROID)
    {
        SDL_Event e;
        SDL_JoystickID p2=SDL_JoystickInstanceID(c.joy[1]);
        int found=0;
        while(SDL_PollEvent(&e)) {} /* discard events queued before removal */
        int detached=SDL_JoystickDetachVirtual(device[1]);
        assert(detached==0);
        while(SDL_PollEvent(&e)) {
            if(e.type!=SDL_JOYDEVICEREMOVED || e.jdevice.which!=p2) continue;
            found=1;
            assert(cx_event_source(&c,&e)==CX_SRC_PAD(1));
            uint32_t edges=cx_joy_edges(&c,&e);
            assert(edges==0);
            assert(cx_event_source(&c,&e)==0);
            assert(!c.joy[1] && !c.b.pad[1].present);
            assert(c.joy[0] && c.b.pad[0].present);
            assert(cx_throttle(&c,NULL)==1);
            assert(cx_throttle_src(&c,NULL,CX_SRC_PAD(1))==0);
            assert(cx_steer_src(&c,NULL,CX_SRC_PAD(1))==0);
        }
        assert(found);
        puts("split_controls_test: mobile removal cleared only player two's pad");
    }
    SDL_JoystickClose(c.joy[0]);SDL_JoystickDetachVirtual(device[0]);
#else
    for(int i=1;i>=0;i--) {SDL_JoystickClose(c.joy[i]);SDL_JoystickDetachVirtual(device[i]);}
#endif
    SDL_Quit();puts("split_controls_test: PASS (all keyboard keys, legacy queries, two virtual pads, axes, hats, disconnect identity)");
    return 0;
}
