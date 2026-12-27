#include "race_intro_hydraulics.h"
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); failures++; } } while (0)
typedef struct { float frame, value; int car, wheel, extend; } Row;
static int files, rows;
static void check_file(const char *path) {
    FILE *f=fopen(path,"rb"); if (!f) return;
    char text[65536], line[512]; size_t n=fread(text,1,sizeof text,f); fclose(f);
    CHECK(n<sizeof text); if(n>=sizeof text)return;
    IntroHydTrack track; intro_hyd_parse(&track,text,n); files++;
    Row row[128]; int nr=0;
    for (size_t at=0;at<n;) {
        size_t end=at; while(end<n && text[end]!='\n')end++;
        size_t len=end-at; if(len>=sizeof line)len=sizeof line-1;
        memcpy(line,text+at,len); line[len]=0;
        for(size_t z=1;z<len;z++) if(line[z]=='f' && line[z-1]>='0' && line[z-1]<='9' &&
            (line[z+1]==' ' || line[z+1]=='\t' || line[z+1]=='\r' || !line[z+1]))line[z]=' ';
        float frame,value; int car; char kind[80],wheel[80];
        if(sscanf(line," EVENT: %f %79s %d %79s %f",&frame,kind,&car,wheel,&value)==5 &&
           (!strcmp(kind,"CAR_HYDRAULIC_BOUNCE") || !strcmp(kind,"CAR_HYDRAULIC_EXTEND"))) {
            static const char *names[]={"CAR_WHEEL_FL","CAR_WHEEL_FR","CAR_WHEEL_RL","CAR_WHEEL_RR"};
            int w=0; while(w<4 && strcmp(wheel,names[w]))w++;
            CHECK(w<4 && car>=1 && car<=INTRO_HYD_CARS && nr<128);
            if(w<4 && car>=1 && car<=INTRO_HYD_CARS && nr<128) {
                row[nr++]=(Row){frame,value,car-1,w,!strcmp(kind,"CAR_HYDRAULIC_EXTEND")}; rows++;
            }
        }
        at=end<n?end+1:end;
    }
    CHECK(track.count==nr);
    for(int i=0;i<nr;i++) for(int before=0;before<=1;before++) {
        int tick=(int)(row[i].frame*2)-before; if(tick<0)continue;
        float values[INTRO_HYD_CARS][2][4]; intro_hyd_sample(&track,tick,values);
        for(int c=0;c<INTRO_HYD_CARS;c++) for(int k=0;k<2;k++) for(int w=0;w<4;w++) {
            int chosen=-1;
            for(int j=0;j<nr;j++) if(row[j].car==c && row[j].extend==k && row[j].wheel==w && row[j].frame<=tick*.5f &&
                (chosen<0 || row[j].frame>=row[chosen].frame))chosen=j;
            CHECK(fabsf(values[c][k][w]-(chosen<0?0:row[chosen].value))<1e-6f);
        }
        if(!before) {
            IntroHydTrack one={0}; IntroHydEvent *e=&one.event[one.count++];
            e->car=(unsigned char)row[i].car; e->wheel=(unsigned char)row[i].wheel; e->extend=(unsigned char)row[i].extend;
            e->value=values[e->car][e->extend][e->wheel];
            IntroHydState state={.tick=0}; state.car[e->car].phase=1.5707963267948966;
            if(e->value==0)state.car[e->car].corner[e->wheel]=.05f;
            intro_hyd_step(&state,&one,1);
            for(int c=0;c<INTRO_HYD_CARS;c++) for(int w=0;w<4;w++) {
                float actual=state.car[c].corner[w];
                if(c==e->car && w==e->wheel) { if(e->value>0)CHECK(actual>0); else CHECK(actual<.05f); }
                else CHECK(actual==0);
            }
        }
    }
}
int main(int argc, char **argv) {
    const char *bad = "EVENT: nan CAR_HYDRAULIC_EXTEND 1 CAR_WHEEL_FL 1\n"
        "EVENT: 0 CAR_HYDRAULIC_BOUNCE 1junk CAR_WHEEL_FL 1\n"
        "EVENT: 0 CAR_HYDRAULIC_EXTEND 1 CAR_WHEEL_BAD 1\n"
        "EVENT: 0 CAR_HYDRAULIC_EXTEND 1 CAR_WHEEL_FR junk\n"
        "EVENT: 0 CAR_HYDRAULIC_EXTEND 99999999999999999999 CAR_WHEEL_FR 1\n"
        "EVENT: 0 CAR_HYDRAULIC_BOUNCE 1 CAR_WHEEL_FL inf\n";
    IntroHydTrack track;
    intro_hyd_parse(&track, bad, strlen(bad)); CHECK(track.count==0);
    IntroHydState state={.tick=-1}; intro_hyd_step(&state,&track,10);
    for(int c=0;c<INTRO_HYD_CARS;c++) for(int w=0;w<4;w++) CHECK(state.car[c].corner[w]==0);
    const char *text="EVENT: 0 CAR_HYDRAULIC_EXTEND 2 CAR_WHEEL_RL 1\n"
        "EVENT: 9 CAR_HYDRAULIC_EXTEND 2 CAR_WHEEL_RL 1\n"
        "EVENT: 7 CAR_HYDRAULIC_EXTEND 2 CAR_WHEEL_RL 0\n"
        "EVENT: 9 CAR_HYDRAULIC_EXTEND 2 CAR_WHEEL_RL .5";
    intro_hyd_parse(&track,text,strlen(text)); CHECK(track.count==4);
    intro_hyd_step(&state,&track,-1); intro_hyd_step(&state,&track,13);
    CHECK(state.car[1].corner[2]>.4f && state.car[1].corner[2]<.5f);
    for(int c=0;c<INTRO_HYD_CARS;c++) for(int w=0;w<4;w++) if(c!=1 || w!=2) CHECK(state.car[c].corner[w]==0);
    IntroHydState paused=state; intro_hyd_step(&state,&track,13); CHECK(!memcmp(&state,&paused,sizeof state));
    intro_hyd_step(&state,&track,14); CHECK(state.car[1].corner[2]<paused.car[1].corner[2]);
    intro_hyd_step(&state,&track,60); CHECK(fabsf(state.car[1].corner[2]-.25f)<1e-6f);
    IntroHydState forward=state; intro_hyd_step(&state,&track,5); intro_hyd_step(&state,&track,60);
    CHECK(!memcmp(&state,&forward,sizeof state));
    float wheels[4][16]={{0}},up[3]={0,0,1};
    for(int w=0;w<4;w++){wheels[w][12]=w<2?1:-1;wheels[w][13]=w%2?-1:1;}
    intro_hyd_up(&state.car[1],(const float (*)[16])wheels,0,up);
    CHECK(up[0]>0 && up[1]<0 && up[2]>0);
    intro_hyd_step(&state,&track,-1); CHECK(state.tick==-1 && state.car[1].lift==0 && state.car[1].wheel[2]==0);
    intro_hyd_parse(&track,NULL,0); CHECK(track.count==0);
    if(argc>1 && argv[1][0]) {
        char path[4096];
        for(int type=0;type<2;type++)for(int i=1;i<=28;i++) {
            snprintf(path,sizeof path,"%s/NIS/Scene_%sNis%02d_EvtTrk.txt",argv[1],type?"Ending":"Intro",i);
            check_file(path);
        }
        CHECK(files==30 && rows==46);
    }
    printf("race intro hydraulics: %d files, %d rows, %d failures\n",files,rows,failures);
    return failures?1:0;
}
