#include "style_points.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static void put32(unsigned char *p,uint32_t value) {
    for(int i=0;i<4;i++)p[i]=(unsigned char)(value>>(8*i));
}
static void putfloat(unsigned char *p,float value) {
    uint32_t bits;memcpy(&bits,&value,4);put32(p,bits);
}
static void configuration(void) {
    unsigned char data[16+STYLE_ROW_COUNT*48]={0};
    put32(data,0x34a07u);put32(data+4,sizeof data-8);
    for(int i=0;i<STYLE_ROW_COUNT;i++) {
        unsigned char *p=data+16+i*48;
        put32(p,1234+i);p[4]=(unsigned char)i;p[5]=(unsigned char)i;p[7]=8;
        putfloat(p+40,11.0f+i);
    }
    StyleConfig config;
    assert(style_config_read(&config,data,sizeof data));
    assert(style_config_row(&config,34,8)->rate==45);
    assert(style_config_row(&config,34,8)->language==1268);
    assert(!style_config_row(&config,34,4));
    assert(!style_config_row(&config,-1,8));
    assert(!style_config_row(&config,STYLE_ROW_COUNT,8));
    assert(!style_config_read(&config,data,sizeof data-1) && !config.valid);
    putfloat(data+16+40,NAN);
    assert(!style_config_read(&config,data,sizeof data));
    putfloat(data+16+40,1);
    data[16+4]=1;
    assert(!style_config_read(&config,data,sizeof data));
    data[16+4]=0;
    unsigned char duplicate[sizeof data*2];
    memcpy(duplicate,data,sizeof data);memcpy(duplicate+sizeof data,data,sizeof data);
    assert(!style_config_read(&config,duplicate,sizeof duplicate));
    assert(!style_config_read(&config,NULL,0));
}
static void installed(const char *root) {
    char path[4096];snprintf(path,sizeof path,"%s/GLOBAL/GLOBALB.BUN",root);
    FILE *f=fopen(path,"rb");assert(f);
    assert(!fseek(f,0,SEEK_END));long length=ftell(f);assert(length>0);
    rewind(f);unsigned char *data=malloc((size_t)length);assert(data);
    assert(fread(data,1,(size_t)length,f)==(size_t)length);fclose(f);
    StyleConfig config;assert(style_config_read(&config,data,(size_t)length));
    assert(style_config_row(&config,34,1));
    assert(!style_config_row(&config,34,4));
    assert(style_config_row(&config,36,2));
    assert(!style_config_row(&config,18,64));
    free(data);
}
static void scoring(void) {
    StyleState s={0};
    StyleRow row={.timed=1,.delay=.1f,.grace=.3f,.minimum=50,.rate=100,
        .max_multiplier=3,.multiplier_step=1,.flags={255}};
    StyleEvent e=style_timed_step(&s,&row,0,.1,1,1,0,0);
    assert(e.phase==STYLE_EV_NONE && e.delta==0);
    for(int i=1;i<5;i++)e=style_timed_step(&s,&row,i*.1,.1,1,1,0,i*3);
    assert(e.phase==STYLE_EV_SHOW && e.score==50 && !e.delta);
    e=style_timed_step(&s,&row,.5,.1,1,1,0,15);
    assert(e.phase==STYLE_EV_UPDATE && e.score==60 && !e.delta);
    e=style_timed_step(&s,&row,.9,.1,0,0,0,18);
    assert(e.phase==STYLE_EV_BANK && e.delta==60 && s.multiplier==2 && s.longest_seconds==.9 && s.longest_distance==15);
    e=style_timed_step(&s,&row,1,.1,1,1,0,20);
    assert(e.phase==STYLE_EV_NONE && s.score==20);
    e=style_timed_step(&s,&row,1.4,.1,0,0,0,21);
    assert(e.phase==STYLE_EV_NONE && s.state==STYLE_IDLE);
    style_chain_reset(&s);assert(s.multiplier==1);
    for(int i=0;i<5;i++)e=style_timed_step(&s,&row,2+i*.1,.1,1,1,0,30+i);
    assert(e.phase==STYLE_EV_SHOW);
    e=style_timed_step(&s,&row,2.5,.1,1,1,1,35);
    assert(e.phase==STYLE_EV_CRASH && !e.delta && s.state==STYLE_IDLE);
    assert(style_timed_step(&s,&row,3,NAN,1,1,0,1).phase==STYLE_EV_NONE);
    StyleState tail={0};
    style_timed_step(&tail,&row,0,.1,1,.5,0,0);
    style_timed_step(&tail,&row,.1,.1,0,0,0,0);
    assert(fabs(tail.raw-10)<1e-8);
    style_timed_step(&tail,&row,.25,.1,0,0,0,0);
    assert(fabs(tail.raw-10)<1e-8);
    StyleState q={0};StyleRow immediate={.rate=100,.max_multiplier=2,.multiplier_step=1,.flags={2}};
    e=style_immediate(&q,&immediate,1);assert(e.phase==STYLE_EV_IMMEDIATE && e.delta==100);
    e=style_immediate(&q,&immediate,1);assert(e.delta==200 && e.multiplier==2);
    assert(!style_immediate(&q,&immediate,1).phase);
    immediate.rate=-50;immediate.minimum=-30;immediate.flags[0]=255;q=(StyleState){0};
    assert(!style_immediate(&q,&immediate,.5).phase);
    assert(style_immediate(&q,&immediate,1).delta==-50);
    StyleState finish={0};
    for(int i=0;i<5;i++)style_timed_step(&finish,&row,4+i*.1,.1,1,1,0,40+i);
    e=style_finish(&finish,&row,4.4);
    assert(e.phase==STYLE_EV_BANK && e.delta==50 && finish.state==STYLE_IDLE);
    assert(!style_finish(&finish,&row,4.4).delta); /* finish banks once */
    style_timed_step(&finish,&row,5,.1,1,1,0,45);
    assert(!style_finish(&finish,&row,5).delta && finish.state==STYLE_IDLE);
    assert(style_mode(0,0,0,0)==1 && style_mode(0,0,0,1)==8 &&
           style_mode(1,0,0,0)==2 && style_mode(0,1,0,0)==4 && style_mode(0,0,1,0)==64);
}
static void detectors(void) {
    assert(style_spray_show(1,1,0,20));
    assert(style_spray_show(1,1,1,1));
    assert(!style_spray_show(0,1,0,0) && !style_spray_show(1,0,0,0));
    assert(!style_spray_show(1,1,1,20));
    assert(style_powerslide_factor(1,25,.5f,4)>0);
    assert(!style_powerslide_factor(1,17,.5f,4));
    assert(!style_powerslide_factor(1,25,.5f,3));
    assert(style_reverse(1,-18) && !style_reverse(1,-17));
    assert(style_drafting_factor(1,21,.5f)==.5f);
    assert(!style_drafting_factor(1,20,.5f) && !style_drafting_factor(1,21,.25f));
    assert(style_head_start(1,2,1.2,1,3));
    assert(!style_head_start(1,1,1.2,1,3) && !style_head_start(1,2,1,1,3));
    int best=4;assert(style_gain_position(1,2,3,&best)==30 && best==3);
    {int b=0;assert(!style_gain_position(1,.7,1,&b) && !b);            /* a tie on the grid is no baseline */
     assert(!style_gain_position(1,1.6,6,&b) && b==6 && !style_gain_position(1,2,5,&b) && b==6);
     assert(style_gain_position(1,3,4,&b)==29 && style_gain_position(1,4,1,&b)==32 && b==1);}
    assert(!style_gain_position(1,2,4,&best));
    int armed=0;assert(!style_jturn_step(&armed,1,4,1,-14,14) && armed);
    assert(style_jturn_step(&armed,1,4,1,9,9) && !armed);
    assert(!style_jturn_step(&armed,1,4,0,-14,14) && !armed);
    StyleSpin spin={0};
    assert(!style_spin_step(&spin,1,4,3,0));
    assert(!style_spin_step(&spin,1,4,1,3.141592653589793));
    assert(!spin.stage);
    assert(!style_spin_step(&spin,1,4,3,0));
    assert(!style_spin_step(&spin,1,4,1.1,3.141592653589793));
    assert(style_spin_step(&spin,1,4,1.1,0) && !spin.stage);
    assert(!style_spin_step(&spin,1,3,3,0) && !spin.stage);
    float d[3]={5,0,0},v[3]={25,0,0};
    assert(style_drafting_pair(d,v)>0);
    v[0]=-25;assert(style_drafting_pair(d,v)==0);
    v[0]=25;d[0]=61;assert(style_drafting_pair(d,v)==0);
    d[0]=0;assert(style_drafting_pair(d,v)==0);
}
int main(int argc,char **argv) {
    configuration();scoring();detectors();if(argc>1)installed(argv[1]);
    puts("style_points_test: PASS");return 0;
}
