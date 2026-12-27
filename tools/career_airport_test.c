#include "career_airport.h"
#include "nis_test_data.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static unsigned char camera[184], scene[60], markers[64];
static int missing = -1;

static unsigned char *read_test(const char *path, long *length)
{
    const unsigned char *source = NULL;
    size_t size = 0;
    int item = strstr(path, "InGameFreeRoam") ? 0 : strstr(path, "Scene_Career") ? 1 : 2;
    if (item == missing) return NULL;
    if (item == 0) { source = camera; size = sizeof camera; }
    else if (item == 1) { source = scene; size = sizeof scene; }
    else { source = markers; size = sizeof markers; }
    unsigned char *copy = malloc(size);
    assert(copy);
    memcpy(copy, source, size); *length = (long)size;
    return copy;
}

int main(void)
{
    put32(camera, 0x3b210); put32(camera+4, 176);
    put32(camera+8, hash_name("CareerNis1")); put32(camera+12, 1);
    unsigned char *h = camera+16; h[16] = 1; memcpy(h+18, "Track 0", 8);
    unsigned char *k = h+32; k[4] = k[5] = 1;
    putf(k+36, 4); putf(k+52, 1); putf(k+64, 1); putf(k+72, 40); putf(k+76, 40);
    fake_scene(scene); put32(scene+8, hash_name("CareerNis1"));
    put32(markers, 0x34146); put32(markers+4, 56);
    put32(markers+8+8+8, hash_name("ForwardStartingPosition"));
    putf(markers+8+8+16, 10); putf(markers+8+8+20, 20); putf(markers+8+8+24, 30);
    put16(markers+8+8+32, 16384);
    float pose[4] = {0};
    assert(career_airport_marker(markers, sizeof markers, pose));
    assert(pose[0] == 10 && pose[1] == 20 && pose[2] == 30 && fabsf(pose[3]-1.5707963f)<1e-5f);
    assert(!career_airport_marker(markers, sizeof markers-1, pose));
    put32(markers+8+8+12, 1); assert(!career_airport_marker(markers, sizeof markers, pose));
    put32(markers+8+8+12, 0);
    putf(markers+8+8+16, NAN); assert(!career_airport_marker(markers, sizeof markers, pose));
    putf(markers+8+8+16, 10);
    CareerAirport a = {0};
    for (missing = 0; missing < 3; missing++) {
        assert(!career_airport_load(&a, "fixture", read_test));
        assert(!a.waiting && !a.active);
    }
    missing = -1;
    assert(career_airport_load(&a, "fixture", read_test) && a.waiting && !a.active);
    assert(a.camera.ticks == 8 && a.pose[0] == 10);
    career_airport_start(&a); assert(!a.waiting && a.active && a.tick == 0);
    career_airport_step(&a, 3); assert(a.active && a.tick == 3);
    career_airport_skip(&a); assert(!a.active && !a.waiting);
    career_airport_start(&a); assert(!a.active);
    assert(career_airport_load(&a, "fixture", read_test)); career_airport_start(&a);
    career_airport_step(&a, 8); assert(!a.active);
    k[4] = k[5] = 3;
    assert(!career_airport_load(&a, "fixture", read_test) && !a.waiting);
    puts("career_airport_test: PASS");
    return 0;
}
