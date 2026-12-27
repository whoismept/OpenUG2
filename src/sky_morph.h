#ifndef SKY_MORPH_H
#define SKY_MORPH_H

/* A simple presentation cycle. The timing is a local choice. */
typedef struct {
    float elapsed;
    int current, previous, moving;
} SkyMorph;

static void sky_morph_reset(SkyMorph *s) {
    *s = (SkyMorph){0.0f, N2_SKY_NIGHT, N2_SKY_NIGHT, 0};
}

static void sky_morph_step(SkyMorph *s, float dt) {
    static const int next[] = {N2_SKY_NIGHT, N2_SKY_NIGHT, N2_SKY_SUNRISE, N2_SKY_SUNSET};
    if (dt <= 0.0f) return;
    s->elapsed += dt;
    while (s->elapsed >= (s->moving ? 15.0f : 45.0f)) {
        s->elapsed -= s->moving ? 15.0f : 45.0f;
        if (s->moving) s->moving = 0;
        else {
            int last = s->previous;
            s->previous = s->current;
            s->current = s->current == N2_SKY_NIGHT && last == N2_SKY_SUNRISE
                       ? next[3] : next[s->current];
            s->moving = 1;
        }
    }
}
#endif
