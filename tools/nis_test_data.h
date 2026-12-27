#ifndef NIS_TEST_DATA_H
#define NIS_TEST_DATA_H
/* Entirely invented assets; no game files are needed by the tests. */
#include <stdint.h>
#include <string.h>
static void put32(unsigned char *p, uint32_t v) {
    for (int i=0;i<4;i++) p[i]=(unsigned char)(v>>(i*8));
}
static void put16(unsigned char *p, unsigned v) { p[0]=v; p[1]=v>>8; }
static void putf(unsigned char *p, float f) { uint32_t u; memcpy(&u,&f,4); put32(p,u); }
static uint32_t hash_name(const char *s) {
    uint32_t h=~0u; while (*s) h=h*33u+(unsigned char)*s++; return h;
}
static void fake_scene(unsigned char scene[60]) {
    memset(scene,0,60); put32(scene,0x37030); put32(scene+4,52);
    put32(scene+8,hash_name("IntroNis01"));
    put32(scene+8+0x24,1); put32(scene+8+0x28,8);
    put32(scene+8+0x2c,6); put32(scene+8+0x30,4);
}
/* ELF32 with .data, .symtab, .strtab and .rel.data. One bank, two
 * delta channels, three keys each. Relocation symbol adds 16 to bank+0x10. */
static void fake_bank(unsigned char elf[1024], int bits) {
    memset(elf,0,1024); memcpy(elf,"\177ELF",4); elf[4]=elf[5]=elf[6]=1;
    put32(elf+0x20,64); put16(elf+0x2e,40); put16(elf+0x30,6); put16(elf+0x32,1);
    const char names[]="\0.shstrtab\0.data\0.symtab\0.strtab\0.rel.data\0";
    memcpy(elf+304,names,sizeof names);
    unsigned offsets[]={0,304,512,352,400,480}, sizes[]={0,sizeof names,512,48,80,8};
    unsigned no[]={0,1,11,17,25,33};
    for (int i=1;i<6;i++) {
        unsigned char *sh=elf+64+40*i;
        put32(sh,no[i]); put32(sh+16,offsets[i]); put32(sh+20,sizes[i]);
    }
    const char syms[]="\0__AnimationBank:::fixture\0";
    memcpy(elf+400,syms,sizeof syms);
    put32(elf+352+16,1); put32(elf+352+20,0); put16(elf+352+30,2);
    put32(elf+352+32+4,16); put16(elf+352+32+14,2);
    put32(elf+480,0x10); put32(elf+484,(2u<<8)|2);
    unsigned char *d=elf+512;
    put32(d+4,2); put32(d+0x10,16); put32(d+0x14,40);
    put32(d+32,128); put32(d+36,160); put32(d+40,64); put32(d+44,80);
    memcpy(d+64,"ZPM_Car1_t",11); memcpy(d+80,"ZPM_Car1_q",11);
    for (int ch=0;ch<2;ch++) {
        unsigned char *a=d+128+ch*32, *q=d+208+ch*96;
        put16(a,15); put16(a+8,1); put32(a+12,144+ch*32);
        put16(a+16,ch?11:10); put32(a+20,208+ch*96); put16(a+24,3);
        int nc=ch?4:3; put16(q,nc); q[2]=bits;
        for (int c=0;c<nc;c++) {
            putf(q+4+c*12,0); putf(q+8+c*12,ch?0:1);
            putf(q+12+c*12,ch?(c==3?1:0):(float)c);
        }
        unsigned char *codes=q+4+nc*12;
        for (int k=0;k<2;k++) for (int c=0;c<nc;c++) {
            unsigned code=ch?0:c+1;
            int row=bits==16?nc*2:bits==8?nc:(nc+1)/2;
            if (bits==16) put16(codes+k*row+c*2,code);
            else if (bits==8) codes[k*row+c]=code;
            else codes[k*row+c/2]|=code<<(4*(c&1));
        }
    }
}
#endif
