/* Synthetic parser and event checks; no game or window. */
#include "input_script.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static InputScript s;
static char err[160];
static void bad(const char *text) { assert(!is_parse(&s, text, err, sizeof err) && *err && !s.n); }
int main(int argc, char **argv) {
    assert(argc == 2);
    SDL_Event e[8];
    assert(is_parse(&s, "0:key=Return,2:pad=a,4:click=1:0,6:quit", err, sizeof err));
    assert(s.n == 4);
    assert(is_events(&s, 0, e, 8, 800, 600) == 1 && e[0].type == SDL_KEYDOWN && e[0].key.keysym.sym == SDLK_RETURN);
    assert(is_events(&s, 1, e, 8, 800, 600) == 1 && e[0].type == SDL_KEYUP);
    assert(is_events(&s, 2, e, 8, 800, 600) == 1 && e[0].type == SDL_CONTROLLERBUTTONDOWN && e[0].cbutton.button == SDL_CONTROLLER_BUTTON_A);
    assert(is_events(&s, 3, e, 8, 800, 600) == 1 && e[0].type == SDL_CONTROLLERBUTTONUP);
    assert(is_events(&s, 4, e, 8, 800, 600) == 2 && e[0].type == SDL_MOUSEMOTION && e[1].type == SDL_MOUSEBUTTONDOWN);
    assert(e[1].button.x == 799 && e[1].button.y == 0);
    assert(is_events(&s, 5, e, 8, 800, 600) == 1 && e[0].type == SDL_MOUSEBUTTONUP);
    assert(!is_quit(&s, 5) && is_quit(&s, 6) && is_quit(&s, 100));
    Uint8 live[SDL_NUM_SCANCODES] = {0}; live[SDL_SCANCODE_A] = 1;
    assert(is_keyboard(NULL, 0, live) == live);
    const Uint8 *keys = is_keyboard(&s, 0, live);
    assert(keys[SDL_SCANCODE_RETURN] && keys[SDL_SCANCODE_A] && !live[SDL_SCANCODE_RETURN]);
    assert(!is_keyboard(&s, 1, live)[SDL_SCANCODE_RETURN]);
    assert(is_parse(&s, "0:key=Comma", err, sizeof err));
    assert(is_events(&s, 0, e, 8, 1, 1) == 1 && e[0].key.keysym.sym == SDLK_COMMA);
    bad(""); bad("@/missing-input-fixture"); bad("-1:quit"); bad("999999999999999999999999:quit");
    bad("2:key=A,1:quit"); bad("0:key=Bad_Key"); bad("0:pad=bad"); bad("0:click=nan:0");
    bad("0:click=1.1:0"); bad("0:click=0:0oops"); bad("0:wait=MAIN"); bad("0:quitx");
    char path[600], spec[602]; snprintf(path, sizeof path, "%s/input-script-fixture.txt", argv[1]);
    FILE *f = fopen(path, "wb"); assert(f);
    fputs("# heading\n0:key=Left_Shift# tail\n1:key=A\n2:quit\n", f); assert(!fclose(f));
    snprintf(spec, sizeof spec, "@%s", path);
    assert(is_parse(&s, spec, err, sizeof err));
    assert(is_events(&s, 1, e, 8, 1, 1) == 2 && e[0].type == SDL_KEYUP && e[1].type == SDL_KEYDOWN);
    assert(is_events(&s, 1, e, 1, 1, 1) == 1);
    assert(is_events(&s, 1, NULL, 8, 1, 1) == 0);
    /* The production poll helper delivers each scripted event once per frame. */
    assert(SDL_Init(SDL_INIT_EVENTS) == 0);
    SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
    assert(is_poll(&s, 0, e, NULL) && e[0].type == SDL_KEYDOWN);
    assert(!is_poll(&s, 0, e, NULL));
    assert(is_poll(&s, 1, e, NULL) && e[0].type == SDL_KEYUP);
    assert(is_poll(&s, 1, e, NULL) && e[0].type == SDL_KEYDOWN);
    assert(!is_poll(&s, 1, e, NULL));
    assert(is_poll(&s, 2, e, NULL) && e[0].type == SDL_QUIT);
    SDL_Event real; memset(&real, 0, sizeof real); real.type = SDL_USEREVENT;
    assert(SDL_PushEvent(&real) == 1);
    int seen = 0;
    while (is_poll(NULL, 0, e, NULL)) seen |= e[0].type == SDL_USEREVENT;
    assert(seen); SDL_Quit();
    puts("input_script_test: PASS");
    return 0;
}
