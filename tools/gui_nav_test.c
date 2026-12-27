/* Interaction notifications from the real, asset-free menu models. */
#include "gui_nav.h"
#include "gui_carousel.h"
#include "gui_dialog.h"
#include "pause_screen.h"
#include "options_menu.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static int events[32], count;
static void record(void *user, int e) { assert(user==events); assert(count<32); events[count++]=e; }
int main(void) {
    GuiCarousel c; GuiDialog d; GdSpec spec; PauseScreen p;
    OptionsMenu o={0}; StGraphics gfx={0}; OmConfig cfg={0};
    gui_nav_set_hook(record,events);
    gc_init(&c,0); gc_set_entries(&c,2,NULL); assert(count==0);
    assert(!gc_step(&c,-1) && count==0);
    assert(gc_step(&c,1) && count==1 && events[0]==GUI_NAV_MOVE);
    assert(!gc_step(&c,1) && count==1);
    gd_spec(&spec,GD_DEFAULTS,NULL); gd_open(&d,&spec); assert(count==1);
    gd_input(&d,GD_IN_RIGHT); assert(count==1);
    gd_input(&d,GD_IN_LEFT); assert(count==2 && events[1]==GUI_NAV_MOVE);
    gd_input(&d,GD_IN_ACCEPT); assert(count==3 && events[2]==GUI_NAV_ACCEPT);
    gd_input(&d,GD_IN_ACCEPT); assert(count==3);
    memset(&p,0,sizeof p); ps_open(&p,NULL); assert(count==3);
    ps_input(&p,PS_IN_ACCEPT); assert(count==3); /* creation guard */
    p.fresh=0; p.entries[p.car.cur].disabled=1;
    ps_input(&p,PS_IN_ACCEPT); assert(count==4 && events[3]==GUI_NAV_REFUSED);
    ps_input(&p,PS_IN_BACK); assert(count==5 && events[4]==GUI_NAV_BACK);
    /* Audio is offered upstream but unimplemented: refuse activation. */
    om_open_frontend_hub(&o,&cfg,&gfx,NULL,NULL);
    count=0;
    om_input(&o,OM_IN_ACCEPT);
    assert(count==1); /* opening the default Audio page refuses */
    assert(events[0]==GUI_NAV_REFUSED);
    {
        ControlsMenu controls; CbBindings bindings;
        cb_bindings_defaults(&bindings); cm_open(&controls,&bindings,NULL);
        count=0;
        cm_input(&controls,CM_IN_RIGHT); assert(count==1 && events[0]==GUI_NAV_MOVE);
        cm_input(&controls,CM_IN_RIGHT); assert(count==1);
        cm_input(&controls,CM_IN_ACCEPT); assert(count==2 && events[1]==GUI_NAV_ACCEPT);
        cm_input(&controls,CM_IN_BACK); assert(count==2); /* capture owns input */
        cm_close(&controls);
    }
    {
        OmText text[] = {{0,"Only"}}; int value=0;
        OmHostRow row={0,"Choice",text,1,&value};
        om_open_host(&o,OM_SCREEN_QR_MODE,&row,1); count=0;
        om_input(&o,OM_IN_RIGHT); assert(value==0 && count==0);
        om_input(&o,OM_IN_ACCEPT); assert(count==0);
        int look=0; cfg.mouse_look=&look;
        om_open(&o,&cfg,&gfx,NULL,NULL,0);
        o.rows[0].id=OM_ID_MOUSE_LOOK; o.list.focus=0;
        count=0; om_input(&o,OM_IN_ACCEPT);
        assert(look==1 && count==1 && events[0]==GUI_NAV_ACCEPT);
    }
    count=0; gui_nav_set_hook(NULL,NULL); gc_step(&c,-1); assert(count==0);
    puts("gui_nav_test: PASS (moves, edges, dialog, creation guard, refusal and back)");
    return 0;
}
