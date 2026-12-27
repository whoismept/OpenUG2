/* Player tyre smoke. Asset values are supplied by the installed bundles. */
#ifndef TYRE_FX_H
#define TYRE_FX_H
#include "nitro_flame.h"
typedef struct {
    float centre[4][3], axes[3][3];
    uint8_t emit[4];
} TyreFxInput;
typedef struct {
    NitroFlame effect;
    NitroFlameState axle[2];
} TyreFx;
/* Read only the named road-skid emitter and its linked placement. */
int tyre_fx_read(NitroFlame *out, const unsigned char *data, long len);
/* Host policy: contacting, sliding wheels with slip above 1 m/s on road.
 * Update once per simulation tick; drawing does not advance clocks. */
void tyre_fx_step(TyreFx *fx, const TyreFxInput *input, int active, float dt);
void tyre_fx_reset(TyreFx *fx);
#endif
