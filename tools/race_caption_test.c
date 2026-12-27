#include <string.h>
#include "world.h"
static WorldCity city;
int main(void) {
    city.nev = 1;
    strcpy(city.ev[0].info.name, "Local race");
    if (strcmp(world_event_caption(&city, 0, "Away race"), "Local race")) return 1;
    if (strcmp(world_event_caption(&city, -1, "Away race"), "Away race")) return 2;
    if (strcmp(world_event_caption(&city, 1, "Away race"), "Away race")) return 3;
    return 0;
}
