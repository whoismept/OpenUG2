#include "nis_anim.h"
#include "nis_test_data.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
int main(void) {
    unsigned char bun[60+8+1024], *elf=bun+68;
    NisCarPath path; float p[3],yaw;
    for (int bits=4;bits<=16;bits*=2) {
        fake_scene(bun); put32(bun+60,0xe34010); put32(bun+64,1024); fake_bank(elf,bits);
        assert(nis_car_path_load(&path,bun,sizeof bun,1));
        assert(path.nkeys==3 && path.frames==8);
        nis_car_path_sample(&path,2,p,&yaw);
        assert(fabsf(p[0]-.5f)<.0001f && fabsf(p[1]-2)<.0001f && yaw==0);
        nis_car_path_sample(&path,999,p,&yaw); assert(p[0]==2 && p[1]==5 && p[2]==8);
        nis_car_path_sample(&path,-10,p,&yaw); assert(p[0]==0 && p[1]==1);
        putf(elf+512+304+12+2*12,.70710678f);
        putf(elf+512+304+12+3*12,.70710678f);
        assert(nis_car_path_load(&path,bun,sizeof bun,1));
        nis_car_path_sample(&path,0,p,&yaw);assert(fabsf(yaw-1.5707963f)<.0001f);
        assert(!nis_car_path_load(&path,bun,sizeof bun,2));
        for (size_t n=0;n<sizeof bun;n++) assert(!nis_car_path_load(&path,bun,n,1));
        /* Reject non-finite initial values even on one-key channels. */
        putf(elf+512+208+12,NAN);
        assert(!nis_car_path_load(&path,bun,sizeof bun,1));
        fake_bank(elf,bits); elf[484]=3; /* unsupported relocation */
        assert(!nis_car_path_load(&path,bun,sizeof bun,1));
        fake_bank(elf,bits); put32(elf+484,(99u<<8)|2);
        assert(!nis_car_path_load(&path,bun,sizeof bun,1));
        fake_bank(elf,bits); put32(elf+352+32+4,0xfffffff0u);put32(elf+512+0x10,48);
        assert(!nis_car_path_load(&path,bun,sizeof bun,1));
        fake_bank(elf,bits);put32(elf+352+32+4,48);put32(elf+512+0x10,0xfffffff0u);
        assert(nis_car_path_load(&path,bun,sizeof bun,1));
        fake_bank(elf,bits); put32(elf+64+5*40+20,9);
        assert(!nis_car_path_load(&path,bun,sizeof bun,1));
        fake_bank(elf,bits); putf(elf+512+208+12,1e30f);
        assert(!nis_car_path_load(&path,bun,sizeof bun,1));
        fake_bank(elf,bits); put32(elf+0x20,0xfffffff0u);
        assert(!nis_car_path_load(&path,bun,sizeof bun,1));
    }
    nis_car_path_sample(NULL,2,p,&yaw); assert(p[0]==0 && yaw==0);
    puts("nis_anim_test: PASS (relocation, 4/8/16-bit channels, interpolation, truncation, invalid data)");
    return 0;
}
