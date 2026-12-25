#include "rear_mirror.h"
#include "generated_shaders.h"

void rear_mirror_reset(RearMirror *m) {
    m->ready=0;m->scene_draws=0;m->panel_draws=0;
}
void rear_mirror_destroy(RearMirror *m) {
    if(!m)return;
    rear_mirror_finish(m);
    rhi_texture_destroy(m->color);rhi_texture_destroy(m->depth);
    rhi_shader_destroy(m->shader);rhi_buffer_destroy(m->vertices);
    memset(m,0,sizeof *m);
}
static int prepare(RearMirror *m) {
    static const char *const names[]={"aPosition","aUV"};
    static const float vertices[]={-1,-1,0,0, 1,-1,1,0, -1,1,0,1,
                                   -1,1,0,1, 1,-1,1,0, 1,1,1,1};
    if(m->color.id)return 1;
    m->color=rhi_texture_create(&(RhiTextureDesc){RHI_TEXTURE_2D,RHI_FORMAT_RGBA8,
        REAR_MIRROR_WIDTH,REAR_MIRROR_HEIGHT,RHI_TEXTURE_SAMPLED|RHI_TEXTURE_COLOR_TARGET});
    m->depth=rhi_texture_create(&(RhiTextureDesc){RHI_TEXTURE_2D,RHI_FORMAT_D16,
        REAR_MIRROR_WIDTH,REAR_MIRROR_HEIGHT,RHI_TEXTURE_DEPTH_TARGET});
    if(!m->color.id || !m->depth.id || rhi_texture_upload(m->color,0,0,NULL,0)!=RHI_OK)return 0;
    RhiSampler sampler=rhi_sampler_create(&(RhiSamplerDesc){RHI_FILTER_LINEAR,RHI_FILTER_LINEAR,
        RHI_MIP_NONE,RHI_WRAP_CLAMP,RHI_WRAP_CLAMP,1});
    if(rhi_texture_set_sampler(m->color,sampler)!=RHI_OK)return 0;
    m->shader=render_shader_create("rear mirror",GLSL_VS_HEADER,
        src_shaders_rear_mirror_vert,src_shaders_rear_mirror_vert_len,GLSL_FS_HEADER,
        src_shaders_rear_mirror_frag,src_shaders_rear_mirror_frag_len,names,2,NULL,0);
    m->vertices=rhi_buffer_create(&(RhiBufferDesc){RHI_BUFFER_VERTEX,RHI_UPDATE_STATIC,sizeof vertices,vertices});
    RhiPipelineDesc pd;rhi_pipeline_desc_init(&pd);pd.shader=m->shader;
    pd.vertex.attrib_count=2;pd.vertex.stride[0]=4*sizeof(float);
    pd.vertex.attribs[0]=(RhiVertexAttrib){0,0,0,RHI_VERTEX_FLOAT2};
    pd.vertex.attribs[1]=(RhiVertexAttrib){1,0,2*sizeof(float),RHI_VERTEX_FLOAT2};
    pd.depth_test=pd.depth_write=0;pd.cull=RHI_CULL_NONE;
    m->pipeline=rhi_pipeline_create(&pd);
    return m->shader.id && m->vertices.id && m->pipeline.id;
}
int rear_mirror_begin(RearMirror *m,const float fog[3]) {
    const RhiCaps *caps=rhi_caps();
    if(!m || m->failed || m->active || !caps || !rear_mirror_supported(caps->backend))return 0;
    rhi_cmd_save_state(&m->saved);
    if(!prepare(m) || rhi_cmd_begin_pass(&(RhiPassDesc){{m->color,0},{m->depth,0},
        RHI_LOAD_CLEAR,RHI_LOAD_CLEAR,{fog[0],fog[1],fog[2],1},1})!=RHI_OK) {
        RhiStateSnapshot saved=m->saved;
        rear_mirror_destroy(m);m->failed=1;
        rhi_cmd_restore_state(&saved);return 0;
    }
    m->active=1;m->ready=0;return 1;
}
void rear_mirror_finish(RearMirror *m) {
    if(!m || !m->active)return;
    rhi_cmd_end_pass();rhi_cmd_restore_state(&m->saved);
    m->active=0;m->ready=1;
}
int rear_mirror_render(RearMirror *m,const RProg *r,
    const UG2WorldPipelines *wp,const UG2CarPipelines *cp,
    const N2Batch *world,int count,const N2Batch *sky,int nsky,
    const RearMirrorActor *actors,int nactors,const float pos[3],float heading,float roof,float vcolor,float prelit_gain) {
    rear_mirror_reset(m);
    if(!rear_mirror_begin(m,r->p->uFogColor))return 0;
    UG2Params saved=*r->p;
    float eye[3],dir[3],p[16],v[16],matrix[16];
    rear_mirror_camera(pos,heading,roof,eye,dir);
    mat_lookat(eye,dir,v);
    memset(r->p,0,sizeof *r->p);
    /* Preserve sampler assignments: cube and 2D samplers must never alias. */
    r->p->uTex=saved.uTex;r->p->uEnvCube=saved.uEnvCube;
    r->p->uReflectionColor=saved.uReflectionColor;r->p->uReflectionDepth=saved.uReflectionDepth;
    memcpy(r->p->uHeadShadowMap,saved.uHeadShadowMap,sizeof saved.uHeadShadowMap);
    r->p->uAlpha=1;r->p->uGloss=20;
    r->p->uAmbient=saved.uAmbient;r->p->uDiffuse=saved.uDiffuse;
    ug2_copy(r->p->uFogColor,saved.uFogColor,3);ug2_copy(r->p->uLight,saved.uLight,3);
    ug2_copy(r->p->uCamPos,eye,3);render_model(r,NULL);
    mat_persp(.30f,265.f/45.f,.2f,30000,p);mat_mul(p,v,matrix);
    ug2_copy(r->p->uMVP,matrix,16);r->p->uEmissiveTex=1;
    ug2_vec3(r->p->uColor,1,1,1);
    for(int k=0;k<nsky;k++)if(sky[k].tex.id && sky[k].index_count>0) {
        rhi_cmd_bind_pipeline(sky[k].drawmode==N2_DRAW_BLEND?wp->sky_cap:wp->sky_dome);
        r->p->uUseTex=1;rhi_cmd_bind_texture(0,sky[k].tex);
        render_draw_batch(sky+k);m->scene_draws++;
    }
    r->p->uEmissiveTex=0;r->p->uFogDensity=saved.uFogDensity;r->p->uVColor=vcolor;
    if(prelit_gain>0 && vcolor>.001f) {
        r->p->uAmbient=prelit_gain/1.35f;r->p->uDiffuse=0;
    }
    mat_persp(.30f,265.f/45.f,.2f,REAR_MIRROR_DISTANCE,p);mat_mul(p,v,matrix);
    ug2_copy(r->p->uMVP,matrix,16);rhi_cmd_bind_pipeline(wp->opaque);
    for(int k=0;k<count;k++) {
        const N2Batch *b=world+k;
        if(!rear_mirror_batch_allowed(b,eye) || !render_batch_in_view(b,matrix))continue;
        r->p->uUseTex=b->tex.id!=0;r->p->uAlphaTest=b->drawmode==N2_DRAW_CUTOUT;
        ug2_vec3(r->p->uColor,.28f,.29f,.31f);rhi_cmd_bind_texture(0,b->tex);
        render_draw_batch(b);m->scene_draws++;
    }
    rhi_cmd_bind_pipeline(cp->opaque[RHI_CULL_NONE]);
    r->p->uVColor=0;r->p->uAlphaTest=0;r->p->uUseTex=0;
    r->p->uAmbient=saved.uAmbient;r->p->uDiffuse=saved.uDiffuse;
    for(int k=0;k<nactors;k++) {
        const RearMirrorActor *a=actors+k;
        float dx=a->pos[0]-eye[0],dy=a->pos[1]-eye[1];
        if(!a->scene || !a->gpu || dx*dx+dy*dy>120.f*120.f)continue;
        float model[16],mvp[16];
        mat_car(a->pos,a->heading,(float[]){0,0,1},a->ride,model);
        mat_mul(matrix,model,mvp);
        N2Batch bounds={0};memcpy(bounds.bbox_min,a->bounds,3*sizeof(float));
        memcpy(bounds.bbox_max,a->bounds+3,3*sizeof(float));
        if(!render_batch_in_view(&bounds,mvp))continue;
        ug2_copy(r->p->uMVP,mvp,16);render_model(r,model);
        ug2_copy(r->p->uColor,a->color,3);r->p->uSpec=.2f;
        for(int i=0;i<a->scene->count;i++) {
            const N2Mesh *mesh=a->scene->meshes+i;
            if(mesh->car_mount!=N2_MOUNT_BODY || a->gpu[i].cat==N2_CAR_GLASS || a->gpu[i].nidx<=0)continue;
            render_draw_gpumesh(a->gpu+i);m->scene_draws++;
        }
    }
    *r->p=saved;rear_mirror_finish(m);return m->scene_draws;
}
int rear_mirror_draw(RearMirror *m,int w,int h) {
    RhiStateSnapshot saved;float rect[4];
    if(!m || !m->ready || m->failed || w<=0 || h<=0)return 0;
    rear_mirror_rect(w,h,rect);rhi_cmd_save_state(&saved);
    rhi_cmd_set_viewport((int)rect[0],(int)(h-rect[1]-rect[3]),(int)rect[2],(int)rect[3]);
    rhi_cmd_bind_pipeline(m->pipeline);rhi_cmd_bind_vertex_buffer(0,m->vertices,0);
    rhi_cmd_bind_texture(0,m->color);rhi_cmd_draw(6,0);
    rhi_cmd_restore_state(&saved);m->panel_draws++;return 1;
}
