/* Compare a full load with the two standalone loaders. Optional: TRACKS STREAMname. */
#include "world.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "world_load_test:%d: %s\n", __LINE__, #x); exit(1); \
} } while (0)

static void release(World *w) {
    world_city_free(&w->city);
    world_neighborhood_free(&w->neighborhood);
    CHECK(!w->city.nav && !w->neighborhood.grid.start);
}

static void compare_loads(World *w, const char *root, const char *track,
                          const WLoadOptions *options, int empty) {
    int meshes = world_load_ex(w, root, track, options);
    int regions = w->neighborhood.nreg, width = w->neighborhood.grid.gw;
    int height = w->neighborhood.grid.gh;
    int nodes = w->city.nnav, events = w->city.nev, districts = w->city.ndist;
    CHECK(w->city.mode == MODE_FREEROAM && w->city.active_ev == -1);
    CHECK(meshes == w->neighborhood.scene.count);
    if (empty) CHECK(meshes == 0 && nodes == 0);
    else CHECK(meshes > 0 && width > 0 && height > 0 && nodes > 0);
    release(w);

    CHECK(world_neighborhood_load(&w->neighborhood, root, track, options) == meshes);
    CHECK(w->neighborhood.nreg == regions);
    CHECK(w->neighborhood.grid.gw == width && w->neighborhood.grid.gh == height);
    CHECK(world_city_load(&w->city, &w->neighborhood, root, track) == nodes);
    CHECK(w->city.nev == events && w->city.ndist == districts);
    CHECK(w->city.mode == MODE_FREEROAM && w->city.active_ev == -1);
    release(w);
}

int main(int argc, char **argv) {
    static World w;
    CHECK(argc == 1 || argc == 3);
    CHECK(world_load(NULL, ".", "ALL") == 0);
    w.neighborhood.nreg = w.city.nev = 1;
    CHECK(world_load(&w, NULL, "ALL") == 0);
    CHECK(w.neighborhood.nreg == 0 && w.city.nev == 0);
    release(&w);
    CHECK(world_load_ex(&w, ".", NULL, NULL) == 0);
    release(&w);

    /* BUN collision and instance mode each reject ALL before reading assets.
       An empty neighborhood must still initialize the city's free-roam state. */
    const WLoadOptions instances = { .enabled = 1 };
    CHECK(world_collision_init_source(WCOLLISION_LEGACY));
    compare_loads(&w, ".", "ALL", &instances, 1);
    CHECK(world_collision_init_source(WCOLLISION_BUN));
    compare_loads(&w, ".", "ALL", NULL, 1);
    if (argc == 3) compare_loads(&w, argv[1], argv[2], NULL, 0);
    puts("world_load_test: PASS");
    return 0;
}
