/* Optional aggregate consistency checks on the player's files. No asset values
 * or file bytes are printed or checked into the repository. */
#include "race_intro.h"
#include "nfsu2.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc,char **argv) {
    if (argc<2 || !argv[1][0]) { puts("nis_data_test: SKIP (supply DATA)"); return 0; }
    char path[1024];snprintf(path,sizeof path,"%s/NIS",argv[1]);
    DIR *dir=opendir(path);
    if (!dir) { puts("nis_data_test: SKIP (no NIS directory)"); return 0; }
    snprintf(path,sizeof path,"%s/GLOBAL/InGameRace.bun",argv[1]);
    long camera_len=0;unsigned char *camera=n2_read_file(path,&camera_len);
    if (!camera || camera_len<=0) { free(camera);closedir(dir);puts("nis_data_test: SKIP (no race cameras)");return 0; }
    int scenes=0,tracks=0,paths=0,matched=0,local=0,fails=0,without_camera=0;
    int candidates=0,event_masks=0,event_rows=0,type_matches=0;
    long common_len=0,event_len=0;
    snprintf(path,sizeof path,"%s/GLOBAL/InGameCommon.bun",argv[1]);
    unsigned char *common=n2_read_file(path,&common_len);
    snprintf(path,sizeof path,"%s/GLOBAL/GLOBALB.BUN",argv[1]);
    unsigned char *events=n2_read_file(path,&event_len);
    N2Leaf leaves[8];int count=0;
    if(common && common_len>0)n2_find_leaves(common,0,common_len,0x37070,leaves,&count,8);
    if(count && leaves[0].size>=0x18) {
        const unsigned char *p=common+leaves[0].off;
        candidates=(int)n2_u32(p+12);event_masks=(int)n2_u32(p+20);
    }
    count=0;
    if(events && event_len>0)n2_find_leaves(events,0,event_len,0x34201,leaves,&count,8);
    for(int l=0;l<count;l++) {
        if(leaves[l].size%296)continue;
        for(long at=leaves[l].off;at<leaves[l].off+leaves[l].size;at+=296) {
            static RaceIntro selected;
            const unsigned char *e=events+at;event_rows++;
            int id=(int)n2_u32(e+140),type=e[0xf6],cars=type==3?6:4;
            if(common && common_len>0 && race_intro_select(&selected,common,(size_t)common_len,id,type,cars,cars,0))type_matches++;
        }
    }
    free(common);free(events);
    struct dirent *entry;
    while ((entry=readdir(dir))) {
        int number=0,used=0;
        if (sscanf(entry->d_name,"Scene_IntroNis%2d_BundleB.bun%n",&number,&used)!=1 ||
            !used || entry->d_name[used]) continue;
        snprintf(path,sizeof path,"%s/NIS/%s",argv[1],entry->d_name);
        long n=0;unsigned char *data=n2_read_file(path,&n);static RaceIntro ri;
        memset(&ri,0,sizeof ri);ri.scene=number;
        if (!data || n<=0 || !race_intro_timing(&ri,data,(size_t)n)) { free(data);fails++;continue; }
        scenes++;
        char name[32];snprintf(name,sizeof name,"IntroNis%02d",number);
        int scene_tracks=0;
        for (int t=0;t<10;t++) {
            NisFlyoverTrack track;
            if (nis_scene_camera_load_track(&track,name,camera,(size_t)camera_len,data,(size_t)n,t)) {
                scene_tracks++;tracks++;local+=track.local;
                if (track.ticks!=2*ri.c) fails++;
            }
        }
        if (!scene_tracks) without_camera++;
        for (int car=1;car<=ri.cars;car++) {
            NisCarPath p;
            if (!nis_car_path_load(&p,data,(size_t)n,car)) { fails++;continue; }
            paths++;matched+=abs(2*(p.nkeys-1)-ri.a)<=1;
        }
        free(data);
    }
    free(camera);closedir(dir);
    if (scenes && !tracks) fails++;
    printf("nis_data_test: %s; %d scenes, %d tracks (%d local), %d car paths, %d path lengths within one frame of scene end\n",
        fails?"FAIL":"PASS",scenes,tracks,local,paths,matched);
    printf("nis_data_test: %d scenes without a supported camera (no intro)\n",without_camera);
    printf("nis_data_test: %d candidate rows, %d event masks, %d event records; %d select a type-compatible scene\n",
        candidates,event_masks,event_rows,type_matches);
    return fails!=0;
}
