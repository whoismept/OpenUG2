/* Real GL shader regression, no retail assets. Run: make headlight-render-test. */
#include "render.h"
#include "rhi_gl.h"
#include "legacy_draw.h"
#include <assert.h>
#include <stdio.h>

static unsigned char pixels[128*64*4];
static HeadlightShadows shadows;
static N2Batch *casters;
static int shadow_enabled, caster_count, shadow_draws;
static void wall(N2Batch *b,float x,float ymin) {
    BatchedVertex v[4]={0};
    const float pos[4][3]={{x,ymin,0},{x,3,0},{x,3,3},{x,ymin,3}};
    const uint16_t idx[]={0,1,2,0,2,3};
    for(int i=0;i<4;i++)memcpy(v[i].pos,pos[i],sizeof pos[i]);
    if(!b->vbo.id)b->vbo=rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_VERTEX,RHI_UPDATE_STATIC,sizeof v,v});
    else rhi_buffer_replace(b->vbo,sizeof v,v);
    if(!b->ibo.id)b->ibo=rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_INDEX,RHI_UPDATE_STATIC,sizeof idx,idx});
    else rhi_buffer_replace(b->ibo,sizeof idx,idx);
    b->index_count=6;
    b->bbox_min[0]=b->bbox_max[0]=x;b->bbox_min[1]=ymin;b->bbox_max[1]=3;
    b->bbox_min[2]=0;b->bbox_max[2]=3;
}
static int sample(const RProg *r,GpuMesh *road,const float model[16],int high,float gain,int x) {
    const float anchors[4][4]={{0,.65f,.7f,1},{0,-.65f,.7f,1},{0},{0}};
    render_headlights(r,model,anchors,high,high?1:4,high?85:35,gain);
    if(shadow_enabled) {
        GLboolean stencil=glIsEnabled(GL_STENCIL_TEST);
        glEnable(GL_STENCIL_TEST);
        shadow_draws=render_headlight_shadows(r,&shadows,casters,caster_count);
        assert(glIsEnabled(GL_STENCIL_TEST));
        if(!stencil)glDisable(GL_STENCIL_TEST);
        assert(shadow_draws>=0);
        GLint viewport[4],program,active;glGetIntegerv(GL_VIEWPORT,viewport);
        glGetIntegerv(GL_CURRENT_PROGRAM,&program);glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
        assert(viewport[2]==128 && viewport[3]==64 && program==(GLint)r->prog && active==GL_TEXTURE0);
    }
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    draw_gpumesh(road);glFinish();
    glReadPixels(0,0,128,64,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
    return pixels[(32*128+x)*4];
}
/* Rendering a local mesh through a model transform must match the same
 * vertices/normals baked into world space: bank, steering/spin and mirrored
 * hubs must affect lighting as well as clip-space geometry. No game assets. */
static void model_lighting_test(const RProg *r) {
    const float projection[]={.7f,0,0,0,0,.7f,0,0,0,0,.1f,0,0,0,0,1};
    float local[]={-.7f,-.7f,0,0,0, .7f,-.7f,0,1,0, .7f,.7f,0,1,1, -.7f,.7f,0,0,1,
                    0,0,1, 0,0,1, 0,0,1, 0,0,1};
    uint16_t indices[]={0,1,2,0,2,3};
    N2Mesh mesh={.verts=local,.idx=indices,.nverts=4,.nidx=6,.authored_normals=1};
    N2Scene scene={.meshes=&mesh,.count=1};
    assert(glGetUniformLocation(r->prog,"uModel")>=0);
    glViewport(0,0,128,64);glDisable(GL_BLEND);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);
    r->p->uUseTex = 0;r->p->uHeadGain = 0;r->p->uFogDensity = 0;
    ug2_vec3(r->p->uCamPos, 0, 0, 6);ug2_vec3(r->p->uLight, .3f, .4f, .8f);
    ug2_vec3(r->p->uColor, .12f, .16f, .20f);r->p->uAmbient = .3f;r->p->uDiffuse = .8f;
    r->p->uSpec = .4f;r->p->uGloss = 12;r->p->uEnv = .45f;
    r->p->uClearcoat = .2f;r->p->uAlpha = .25f;
    for(int pose=0;pose<3;pose++)for(int glass=0;glass<2;glass++) {
        const float pos[]={.1f,-.1f,.2f},up[]={0,.6f,.8f};
        float body[16],hub[16],model[16],mvp[16],baked[32];
        mat_car(pos,.7f,up,.15f,body);
        float angle=.4f*pose,c=cosf(angle),sn=sinf(angle),scale=pose?1.4f:1;
        float spin[]={scale*c,0,-scale*sn,0, 0,pose==2?-scale:scale,0,0,
                      scale*sn,0,scale*c,0, 0,0,0,1};
        mat_rotz(.2f*pose,hub);mat_mul(hub,spin,model);mat_mul(body,model,hub);
        memcpy(model,hub,sizeof model);mat_mul(projection,model,mvp);
        memcpy(baked,local,sizeof baked);
        for(int v=0;v<4;v++)for(int a=0;a<3;a++) {
            baked[v*5+a]=model[a]*local[v*5]+model[4+a]*local[v*5+1]+model[12+a];
            baked[20+v*3+a]=model[8+a]/scale;
        }
        r->p->uFresnel = (float)glass;
        unsigned char pixel[2][4];
        for(int pass=0;pass<2;pass++) {
            mesh.verts=pass?baked:local;GpuMesh *gpu=upload_scene(&scene);assert(gpu);
            render_model(r,pass?NULL:model);
            ug2_copy(r->p->uMVP, pass?projection:mvp, 16);
            glClear(GL_COLOR_BUFFER_BIT);draw_gpumesh(gpu);glFinish();
            glReadPixels(64,32,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel[pass]);
            free_scene_gpu(gpu,1);
        }
        printf("model lighting pose=%d glass=%d local=%u,%u,%u,%u baked=%u,%u,%u,%u\n",
               pose,glass,pixel[0][0],pixel[0][1],pixel[0][2],pixel[0][3],
               pixel[1][0],pixel[1][1],pixel[1][2],pixel[1][3]);fflush(stdout);
        assert(pixel[1][0]>5); /* sample is inside the mesh */
        for(int c=0;c<4;c++)assert(abs(pixel[0][c]-pixel[1][c])<=1);
    }
    render_model(r,NULL);
    puts("PASS: tilted bodies, steered/spinning mirrored hubs and glass match world-space shading");
}

static void tail_lamp_test(const RProg *r) {
    GpuMesh quad=make_quad();
    unsigned char rgb[]={32,4,3, 192,10,6};
    N2Tex image={.w=2,.h=1,.rgb=rgb};RhiTexture texture=upload_tex(&image);assert(texture.id);
    float mvp[]={2,0,0,0,0,2,0,0,0,0,1,0,-1,-1,0,1};
    render_model(r,NULL);ug2_copy(r->p->uMVP, mvp, 16);
    glViewport(0,0,128,64);glDisable(GL_BLEND);glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);r->p->uFresnel = 0;r->p->uAlpha = 1;
    r->p->uHeadGain = 0;r->p->uFogDensity = 0;
    r->p->uAmbient = .3f;r->p->uDiffuse = .8f;
    ug2_vec3(r->p->uLight, 0, 0, -1);ug2_vec3(r->p->uCamPos, .5f, .5f, 5);
    const int running[]={0,1,0,1,1,0,1},braking[]={0,0,1,1,0,0,0},boost[]={0,0,0,0,1,1,0};
    int red[2][7];
    for(int textured=0;textured<2;textured++)for(int state=0;state<7;state++) {
        render_tail_lamp(r,textured?texture:(RhiTexture){0},running[state],braking[state],boost[state],state==6?.25f:1);
        glClear(GL_COLOR_BUFFER_BIT);draw_gpumesh(&quad);glFinish();
        unsigned char pixel[4];glReadPixels(64,32,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);
        red[textured][state]=pixel[0];
        float use,emission[3];ug2_copy(&use, &r->p->uUseTex, 1);
        ug2_copy(emission, r->p->uEmissive, 3);
        assert(use==(float)textured);
        assert((emission[0]>0)==(running[state]||braking[state]));
        if(textured && state==1) {
            unsigned char left[4],right[4];
            glReadPixels(32,32,1,1,GL_RGBA,GL_UNSIGNED_BYTE,left);
            glReadPixels(96,32,1,1,GL_RGBA,GL_UNSIGNED_BYTE,right);
            assert(right[0]>left[0]+4); /* lighting retains the lens texture */
        }
    }
    for(int tex=0;tex<2;tex++) {
        assert(red[tex][1]>red[tex][0]+50);
        assert(red[tex][2]>red[tex][1]+10);
        assert(red[tex][2]==red[tex][3] && red[tex][3]==red[tex][4]);
        assert(red[tex][5]==red[tex][0]);
        assert(red[tex][6]>red[tex][0] && red[tex][6]<red[tex][1]);
        printf("tail lens textured=%d off=%d running=%d brake-day=%d brake-night=%d\n",
               tex,red[tex][0],red[tex][1],red[tex][2],red[tex][3]);
    }
    rhi_buffer_destroy(quad.vbo);rhi_buffer_destroy(quad.nbo);rhi_buffer_destroy(quad.ibo);
    rhi_texture_destroy(texture);ug2_vec3(r->p->uEmissive, 0, 0, 0);
    puts("PASS: rear lamps retain texture detail; day/night brakes, running lights and nitro response");
}

/* A fabricated pool lights the surface texture, and an out-of-range projection
   leaves the same surface unchanged. */
static void world_pool_test(const RProg *r) {
    GpuMesh quad=make_quad();
    unsigned char base_rgb[]={80,40,20}, pool_rgb[]={255,255,255};
    N2Tex base_image={.w=1,.h=1,.rgb=base_rgb}, pool_image={.w=1,.h=1,.rgb=pool_rgb};
    RhiTexture base=upload_tex(&base_image),pool=upload_tex(&pool_image);
    float mvp[]={2,0,0,0,0,2,0,0,0,0,1,0,-1,-1,0,1};
    render_model(r,NULL);ug2_copy(r->p->uMVP,mvp,16);
    r->p->uUseTex=1;r->p->uTex=0;r->p->uHeadPool=6;
    rhi_cmd_bind_texture(0,base);rhi_cmd_bind_texture(6,pool);
    r->p->uAmbient=.2f;r->p->uDiffuse=0;r->p->uVColor=0;
    r->p->uSpec=0;r->p->uClearcoat=0;r->p->uEnv=0;r->p->uFresnel=0;
    r->p->uAlpha=1;r->p->uHeadGain=0;r->p->uFogDensity=0;r->p->uWetness=0;
    ug2_vec3(r->p->uEmissive,0,0,0);ug2_vec3(r->p->uCamPos,0,0,5);
    ug2_vec4(r->p->uPoolOrigin,.5f,.5f,-5,0);
    ug2_vec4(r->p->uPoolFwd,0,0,1,0);ug2_vec4(r->p->uPoolRight,1,0,0,0);
    ug2_vec4(r->p->uPoolShape,1,1,1,100);ug2_vec4(r->p->uPoolColor,.5f,.5f,.5f,0);
    unsigned char pixel[3][4];
    for(int i=0;i<3;i++) {
        r->p->uPoolOn=i==0?0:1;
        if(i==2)r->p->uPoolOrigin[0]=100;
        glClear(GL_COLOR_BUFFER_BIT);draw_gpumesh(&quad);glFinish();
        glReadPixels(64,32,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel[i]);
    }
    assert(pixel[1][0]>pixel[0][0]+10 && pixel[1][1]>pixel[0][1]+5);
    assert(pixel[1][0]>pixel[1][1] && pixel[1][1]>pixel[1][2]);
    for(int c=0;c<3;c++)assert(abs(pixel[0][c]-pixel[2][c])<=1);
    r->p->uPoolOn=0;
    rhi_texture_destroy(base);rhi_texture_destroy(pool);
    rhi_buffer_destroy(quad.vbo);rhi_buffer_destroy(quad.nbo);rhi_buffer_destroy(quad.ibo);
    puts("PASS: world pool modulates the surface and leaves pixels outside it unchanged");
}

int main(void) {
    /* Window and lamp-cover order uses each slice's indices, not the shared
       pool (which also contains an unrelated far vertex). Equal depths are stable. */
    float glass_verts[]={0,0,0,0,0, 0,0,2,0,0, 0,0,999,0,0};
    uint16_t glass_idx[]={0,0,0,1,1,1};
    N2Mesh panes[5]={0};
    for(int i=0;i<5;i++) {
        panes[i].verts=glass_verts;panes[i].nverts=3;
        panes[i].idx=glass_idx+(i?3:0);panes[i].nidx=3;
        panes[i].cat=N2_CAR_GLASS;
    }
    panes[1].cat=N2_CAR_LIGHT;panes[1].car_material=N2_MAT_HEADLIGHTGLASS;
    panes[2].cat=N2_CAR_BODY;panes[4].car_mount=N2_MOUNT_WHEEL;
    N2Scene glass_scene={.meshes=panes,.count=5};
    float view[16]={0};view[11]=1;view[15]=10;int order[5];
    assert(render_car_glass_order(&glass_scene,view,order)==3);
    assert(order[0]==1 && order[1]==3 && order[2]==0);
    view[11]=-1;
    assert(render_car_glass_order(&glass_scene,view,order)==3);
    assert(order[0]==0 && order[1]==1 && order[2]==3);
    assert(SDL_Init(SDL_INIT_VIDEO)==0);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE,8);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,1);
    SDL_Window *window=SDL_CreateWindow("Headlight shader test",0,0,128,64,SDL_WINDOW_OPENGL|SDL_WINDOW_HIDDEN);
    assert(window);SDL_GLContext context=SDL_GL_CreateContext(window);assert(context);
    RProg r=render_program();glUseProgram(r.prog);GLint linked=0;glGetProgramiv(r.prog,GL_LINK_STATUS,&linked);assert(linked);
    /* The normal buffer uses authored smoothing, with a per-vertex fallback
       for zero/NaN source data. Position/UV layout stays five floats wide. */
    float normal_verts[]={0,0,0,0,0, 1,0,0,1,0, 0,1,0,0,1,
                          1.2f,0,1.6f, NAN,0,1, 0,0,0};
    uint16_t normal_idx[]={0,1,2};
    N2Mesh normal_mesh={.verts=normal_verts,.idx=normal_idx,.nverts=3,.nidx=3,.authored_normals=1};
    N2Scene normal_scene={.meshes=&normal_mesh,.count=1};
    for(int authored=1;authored>=0;authored--) {
        normal_mesh.authored_normals=(unsigned char)authored;
        GpuMesh *gpu=upload_scene(&normal_scene);assert(gpu);
        float uploaded[9];glBindBuffer(GL_ARRAY_BUFFER,rhi_gl_buffer_name(gpu[0].nbo));
        glGetBufferSubData(GL_ARRAY_BUFFER,0,sizeof uploaded,uploaded);
        assert(fabsf(uploaded[0]-(authored?.6f:0))<1e-6f && uploaded[1]==0);
        assert(fabsf(uploaded[2]-(authored?.8f:1))<1e-6f);
        for(int v=1;v<3;v++)assert(uploaded[v*3]==0 && uploaded[v*3+1]==0 && uploaded[v*3+2]==1);
        free_scene_gpu(gpu,1);
    }
    unsigned char white[]={255,255,255};N2Tex tex={.w=1,.h=1,.rgb=white};
    RhiTexture texture=upload_tex(&tex); /* shader sampler remains valid even for flat colour */
    float verts[]={0,-20,0,0,0,100,-20,0,1,0,100,20,0,1,1,0,20,0,0,1};
    uint16_t idx[]={0,1,2,0,2,3};
    N2Mesh mesh={.verts=verts,.idx=idx,.nverts=4,.nidx=6};N2Scene scene={.meshes=&mesh,.count=1};
    GpuMesh *road=upload_scene(&scene);assert(road);
    float projection[16]={.02f,0,0,0,0,.05f,0,0,0,0,.01f,0,-1,0,0,1};
    float model[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    glViewport(0,0,128,64);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);
    ug2_copy(r.p->uMVP, projection, 16);
    ug2_vec3(r.p->uColor, .3f, .3f, .3f);ug2_vec3(r.p->uCamPos, 0, 0, 10);
    r.p->uAmbient = .1f;r.p->uDiffuse = 0;
    int off=sample(&r,road,model,0,0,25);
    int low=sample(&r,road,model,0,1,25);
    int low_far=sample(&r,road,model,0,1,64);
    int high_far=sample(&r,road,model,1,1,64);
    assert(low>off+5 && low_far==off && high_far>low_far);
    model[0]=model[5]=-1;
    assert(sample(&r,road,model,1,1,25)==off); /* heading turns illumination away */
    model[0]=model[5]=1;
    N2Batch blocker={0};wall(&blocker,8,-3);
    casters=&blocker;caster_count=1;shadow_enabled=1;
    int blocked=sample(&r,road,model,0,1,25);
    assert(blocked==off && shadow_draws==2);
    assert(sample(&r,road,model,1,1,64)==off); /* high beam also stops */
    wall(&blocker,8,0);
    int one_lamp=sample(&r,road,model,0,1,25);
    assert(one_lamp>off && one_lamp<low); /* independently shadowed lamps */
    wall(&blocker,8,-3);
    blocker.drawmode=N2_DRAW_CUTOUT;
    unsigned char alpha=0;tex.alpha=&alpha;blocker.tex=upload_tex(&tex);
    assert(sample(&r,road,model,0,1,25)==low);
    rhi_texture_destroy(blocker.tex);alpha=255;blocker.tex=upload_tex(&tex);
    assert(sample(&r,road,model,0,1,25)==off);
    blocker.drawmode=N2_DRAW_BLEND;
    assert(sample(&r,road,model,0,1,25)==low && shadow_draws==0);
    blocker.drawmode=N2_DRAW_ADD;
    assert(sample(&r,road,model,0,1,25)==low && shadow_draws==0);
    blocker.drawmode=N2_DRAW_OPAQUE;
    wall(&blocker,-8,-3); /* behind lamps: frustum rejects it */
    assert(sample(&r,road,model,0,1,25)==low && shadow_draws==0);
    wall(&blocker,100,-3);
    assert(sample(&r,road,model,0,1,25)==low && shadow_draws==0);
    wall(&blocker,8,-3);
    glEnable(GL_SCISSOR_TEST);glScissor(0,0,128,64);glEnable(GL_DITHER);
    glDepthMask(GL_FALSE);glClearDepth(.25);
    assert(sample(&r,road,model,0,1,25)==off);
    GLfloat depth_clear;GLboolean depth_mask;
    glGetFloatv(GL_DEPTH_CLEAR_VALUE,&depth_clear);glGetBooleanv(GL_DEPTH_WRITEMASK,&depth_mask);
    assert(depth_clear==.25f && !depth_mask && glIsEnabled(GL_DITHER) && glIsEnabled(GL_SCISSOR_TEST));
    glDisable(GL_SCISSOR_TEST);glDepthMask(GL_TRUE);glClearDepth(1);
    caster_count=0;
    assert(sample(&r,road,model,0,1,25)==low); /* no stale occluder after reload */
    assert(sample(&r,road,model,0,0,25)==off && shadow_draws==0);
    /* The road also casts: a surface must not shadow itself. */
    BatchedVertex surface[4]={0};
    for(int v=0;v<4;v++)memcpy(surface[v].pos,verts+v*5,3*sizeof(float));
    rhi_buffer_replace(blocker.vbo,sizeof surface,surface);
    blocker.bbox_min[0]=0;blocker.bbox_max[0]=100;
    blocker.bbox_min[1]=-20;blocker.bbox_max[1]=20;blocker.bbox_max[2]=0;
    caster_count=1;
    assert(sample(&r,road,model,0,1,25)==low);
    assert(sample(&r,road,model,1,1,64)==high_far);
    shadow_enabled=0;
    rhi_texture_destroy(blocker.tex);glBindTexture(GL_TEXTURE_2D,rhi_gl_texture_name(texture));
    rhi_buffer_destroy(blocker.vbo);rhi_buffer_destroy(blocker.ibo);
    printf("PASS: world shadows blocked=%d single lamp=%d clear=%d; cutouts, culling, refresh and GL state\n",blocked,one_lamp,low);
    free_scene_gpu(road,1);
    /* Underside above lamp height: low-beam cutoff must reject it. */
    for(int v=0;v<4;v++)verts[v*5+2]=1.7f;
    const uint16_t down[]={0,2,1,0,3,2};mesh.idx=(uint16_t *)down;
    road=upload_scene(&scene);assert(road);
    assert(sample(&r,road,model,0,1,25)==off);
    assert(sample(&r,road,model,1,1,25)>off);
    assert(glGetError()==GL_NO_ERROR);
    printf("PASS: low road=%d off=%d; far low=%d high=%d; heading and upper cutoff\n",low,off,low_far,high_far);
    /* Two-sided car glass must not become opaque when seen from inside.
       Same pane and camera, opposite index winding; inspect the shader alpha. */
    r.p->uHeadGain = 0;r.p->uFresnel = 1;r.p->uAlpha = .2f;
    r.p->uSpec = .5f;r.p->uGloss = 40;r.p->uEnv = .4f;
    r.p->uFogDensity = 0;ug2_vec3(r.p->uLight, 0, 0, 1);
    ug2_vec3(r.p->uCamPos, 20, 0, 10);ug2_vec3(r.p->uColor, .05f, .05f, .05f);
    glDisable(GL_BLEND);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);
    unsigned char glass[2][4];
    for(int side=0;side<2;side++) {
        for(int v=0;v<4;v++)verts[v*5+2]=0;
        mesh.idx=side?(uint16_t *)down:idx;
        GpuMesh *pane=upload_scene(&scene);assert(pane);
        glClear(GL_COLOR_BUFFER_BIT);draw_gpumesh(pane);glFinish();
        glReadPixels(25,32,1,1,GL_RGBA,GL_UNSIGNED_BYTE,glass[side]);
        free_scene_gpu(pane,1);
    }
    printf("glass alpha front=%u back=%u\n",glass[0][3],glass[1][3]);fflush(stdout);
    assert(glass[0][3]>50 && glass[0][3]<240 && abs(glass[0][3]-glass[1][3])<=1);
    for(int c=0;c<3;c++)assert(abs(glass[0][c]-glass[1][c])<=1);
    assert(glGetError()==GL_NO_ERROR);
    puts("PASS: car glass tint/reflection/opacity agree from both sides");
    model_lighting_test(&r);
    tail_lamp_test(&r);
    world_pool_test(&r);
    free_headlight_shadows(&shadows);
    free_scene_gpu(road,1);rhi_texture_destroy(texture);rhi_shader_destroy(r.shader);
    SDL_GL_DeleteContext(context);SDL_DestroyWindow(window);SDL_Quit();return 0;
}
