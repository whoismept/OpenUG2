#include "rear_mirror.h"
#include "generated_shaders.h"

static RhiTexture actor_texture(const RearMirrorActor *a, const GpuMesh *mesh,
                                int *alpha, int *mode) {
    *alpha=0;*mode=N2_DRAW_OPAQUE;
    for(int j=0;j<a->ntextures;j++)if(a->tex_keys[j]==mesh->texkey) {
        *alpha=a->alpha[j];*mode=a->mode[j];return a->textures[j];
    }
    return (RhiTexture){0};
}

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
        for(int step=0;step<2*a->scene->count;step++) {
            int i=step%a->scene->count;
            const N2Mesh *mesh=a->scene->meshes+i;
            const GpuMesh *gpu=a->gpu+i;int c=gpu->cat;
            if(mesh->car_mount!=N2_MOUNT_BODY || c==N2_CAR_GLASS || gpu->nidx<=0 ||
               n2_lamp_clear_cover(c,gpu->car_material) ||
               n2_car_blended_decal(c,gpu->car_material)!=(step>=a->scene->count))continue;
            int alpha,mode;RhiTexture tex=actor_texture(a,gpu,&alpha,&mode);
            uint32_t material=gpu->car_material;
            int dark=n2_car_dark_trim(material),metal=n2_car_metal_trim(material);
            int head=c==N2_CAR_LIGHT && a->night && n2_headlight_emitter(a->scene,i);
            r->p->uVColor=mesh->vcol?2.f:0.f;r->p->uSpec=a->body_spec;r->p->uGloss=20;
            r->p->uEnv=0;r->p->uClearcoat=0;
            r->p->uDecal=0;r->p->uUnlit=0;r->p->uTextureAlpha=0;
            ug2_vec3(r->p->uEmissive,0,0,0);ug2_copy(r->p->uColor,a->color,3);
            if((dark||metal)&&(c==N2_CAR_BODY||c==N2_CAR_MISC||
                               ((c==N2_CAR_LIGHT||c==N2_CAR_BRAKELIGHT)&&!head))) {
                ug2_vec3(r->p->uColor,dark?.030f:.38f,dark?.032f:.40f,dark?.035f:.42f);
                r->p->uSpec=dark?.06f:.35f;r->p->uGloss=dark?12.f:25.f;
            } else if(c==N2_CAR_LIGHT) {
                ug2_vec3(r->p->uColor,head?.10f:.65f,head?.098f:.65f,head?.09f:.65f);
                if(head)ug2_vec3(r->p->uEmissive,a->head_gain,a->head_gain*.94f,a->head_gain*.82f);
            } else if(c==N2_CAR_BRAKELIGHT && n2_car_tail_lens(a->scene,i)) {
                render_tail_lamp(r,tex,a->night,a->braking,0,a->tail_gain);
            } else if((c==N2_CAR_BODY||c==N2_CAR_MISC) && tex.id && alpha && material!=N2_MAT_DECAL) {
                r->p->uDecal=1;
            } else if(!tex.id && c!=N2_CAR_BODY && c!=N2_CAR_MISC) {
                ug2_vec3(r->p->uColor,.055f,.055f,.058f);
            }
            r->p->uUseTex=tex.id!=0;rhi_cmd_bind_texture(0,tex);
            int blended=step>=a->scene->count && tex.id;
            r->p->uTextureAlpha=blended;
            r->p->uAlphaTest=!blended && tex.id && n2_car_cutout(c,mode,material);
            rhi_cmd_bind_pipeline(blended?cp->glass:cp->opaque[RHI_CULL_NONE]);
            render_draw_gpumesh(a->gpu+i);m->scene_draws++;
        }
        r->p->uTextureAlpha=0;r->p->uAlphaTest=0;r->p->uDecal=0;
        r->p->uVColor=0;r->p->uSpec=0;r->p->uEnv=0;r->p->uClearcoat=0;
        ug2_vec3(r->p->uEmissive,0,0,0);
        if(a->wheels) {
            int authored=a->stock_wheel>=0 && a->stock_wheel<a->scene->count;
            for(int i=0;authored && i<a->scene->count;i++) {
                const N2Mesh *mesh=a->scene->meshes+i;
                if(mesh->car_mount!=N2_MOUNT_WHEEL || mesh->tierid!=a->scene->meshes[a->stock_wheel].tierid)continue;
                int alpha,mode;RhiTexture tex=actor_texture(a,a->gpu+i,&alpha,&mode);
                if(a->gpu[i].cbo.id)ug2_vec3(r->p->uColor,1,1,1);
                else ug2_vec3(r->p->uColor,.05f,.05f,.06f);
                for(int w=0;w<4;w++) {
                    float wmvp[16];mat_mul(matrix,a->wheel_world[w],wmvp);
                    ug2_copy(r->p->uMVP,wmvp,16);render_model(r,a->wheel_world[w]);
                    render_wheel_mesh(r,(GpuMesh *)(a->gpu+i),tex,mode);m->scene_draws++;
                }
            }
            if(!authored && a->fallback_wheel) {
                ug2_vec3(r->p->uColor,1,1,1);
                r->p->uUseTex=1;rhi_cmd_bind_texture(0,a->fallback_texture);
                rhi_cmd_bind_pipeline(cp->opaque[RHI_CULL_NONE]);
                for(int w=0;w<4;w++) {
                    float wmvp[16];mat_mul(matrix,a->wheel_world[w],wmvp);
                    ug2_copy(r->p->uMVP,wmvp,16);render_model(r,a->wheel_world[w]);
                    render_draw_gpumesh(a->fallback_wheel);m->scene_draws++;
                }
            }
        }
        if(a->scene->count>0) {
            int order[a->scene->count],n=render_car_glass_order(a->scene,mvp,order);
            ug2_copy(r->p->uMVP,mvp,16);render_model(r,model);
            rhi_cmd_bind_pipeline(cp->glass);
            r->p->uUseTex=0;r->p->uVColor=0;r->p->uFresnel=1;r->p->uGloss=90;
            for(int j=0;j<n;j++) {
                int i=order[j],window=a->gpu[i].cat==N2_CAR_GLASS;
                r->p->uSpec=window?.85f:.70f;r->p->uEnv=window?.95f:.65f;
                r->p->uAlpha=window?.46f:.5f;
                if(window)ug2_vec3(r->p->uColor,.020f,.024f,.032f);
                else ug2_vec3(r->p->uColor,.30f,.32f,.34f);
                render_draw_gpumesh(a->gpu+i);m->scene_draws++;
            }
            r->p->uAlpha=1;r->p->uFresnel=0;r->p->uEnv=0;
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
