/* Exercise the real parameter flush with recorded uniform writes, no context. */
#include "rhi_gl_state.h"
#include "render_params.h"
#include <assert.h>
#include <stdio.h>
#include <time.h>

static unsigned long compares, writes;
static GLint current = 1;
static unsigned char values[256][128];
static int measured_compare(const void *a, const void *b, size_t n) {
    compares++;
    return memcmp(a, b, n);
}
#define memcmp measured_compare
#ifndef RHI_PARAMS_SOURCE
#define RHI_PARAMS_SOURCE "../src/rhi_gl.c"
#endif
#include RHI_PARAMS_SOURCE
#undef memcmp

void gls_get_integerv(GLenum name, GLint *out) {
    assert(name == GL_CURRENT_PROGRAM); *out = current;
}
static void record(GLint loc, const void *v, size_t bytes) {
    assert(loc >= 0 && loc < 256 && bytes <= sizeof values[0]);
    memcpy(values[loc], v, bytes); writes++;
}
void glsUniform1i(GLint l, GLint v) { record(l, &v, sizeof v); }
void glsUniform1fv(GLint l, GLsizei n, const GLfloat *v) { record(l,v,(size_t)n*4); }
void glsUniform2fv(GLint l, GLsizei n, const GLfloat *v) { record(l,v,(size_t)n*8); }
void glsUniform3fv(GLint l, GLsizei n, const GLfloat *v) { record(l,v,(size_t)n*12); }
void glsUniform4fv(GLint l, GLsizei n, const GLfloat *v) { record(l,v,(size_t)n*16); }
void glsUniformMatrix4fv(GLint l, GLsizei n, GLboolean t, const GLfloat *v) {
    assert(t == GL_FALSE); record(l,v,(size_t)n*64);
}

/* The pre-change algorithm is the reference for upload values and timing. */
static void reference(void) {
    RhiGlParamBlock *pb = &g_shaders.block[current-1][0];
    const RhiParamLayout *l = pb->layout;
    for (uint32_t i=0; i<l->field_count; i++) {
        const RhiParamField *f = &l->fields[i];
        size_t off=f->offset, n=(size_t)param_size(f->type)*f->count;
        if (pb->location[i]<0 || !measured_compare(pb->data+off,pb->uploaded+off,n)) continue;
        param_upload(f,pb->location[i],pb->data+off);
        memcpy(pb->uploaded+off,pb->data+off,n);
    }
}
static void setup(int slot, const RhiParamLayout *layout) {
    RhiGlParamBlock *pb = &g_shaders.block[slot][0];
    g_shaders.program[slot]=(GLuint)slot+1;
    g_shaders.block_count[slot]=1;
    pb->layout=layout;
    pb->data=calloc(1,layout->size); pb->uploaded=calloc(1,layout->size);
    pb->location=malloc(layout->field_count*sizeof *pb->location);
    assert(pb->data && pb->uploaded && pb->location);
    for (uint32_t i=0;i<layout->field_count;i++) pb->location[i]=(GLint)i;
}
static void compare_uploads(void) {
    RhiGlParamBlock *pb=&g_shaders.block[current-1][0];
    unsigned char before[2048], expected[sizeof values];
    assert(pb->layout->size<=sizeof before);
    memcpy(before,pb->uploaded,pb->layout->size);
    memset(values,0,sizeof values); writes=0; reference();
    unsigned long count=writes;
    memcpy(expected,values,sizeof values);
    memcpy(pb->uploaded,before,pb->layout->size);
    memset(values,0,sizeof values); writes=0; rhi_gl_flush_params();
    assert(count==writes && !memcmp(expected,values,sizeof values));
}
static void bench(void (*flush)(void), int changing, const char *label) {
    UG2Params *p=(UG2Params *)g_shaders.block[0][0].data;
    const int loops=200000;
    current=1; flush(); compares=writes=0;
    clock_t start=clock();
    for(int i=0;i<loops;i++) {
        if(changing) p->uWetness=(float)(i&1);
        flush();
    }
    double ms=1000.0*(double)(clock()-start)/CLOCKS_PER_SEC;
    printf("%s %s: %.3f ms / %d flushes, %lu comparisons, %lu writes\n",
           label,changing?"changing":"unchanged",ms,loops,compares,writes);
}
int main(void) {
    setup(0,&ug2_params_layout);
    setup(1,&ug2_params_layout);
    /* Every declared type/array, including matrices and sampler integers. */
    for(current=1;current<=2;current++) {
        RhiGlParamBlock *pb=&g_shaders.block[current-1][0];
        for(uint32_t i=0;i<pb->layout->field_count;i++) {
            const RhiParamField *f=&pb->layout->fields[i];
            size_t n=(size_t)param_size(f->type)*f->count;
            memset(pb->data+f->offset,0x3f,n);
            compare_uploads();
        }
        /* An unused uniform must settle too, allowing later whole-block skips. */
        pb->location[0]=-1; pb->data[0]^=1; compare_uploads();
        compares=writes=0; rhi_gl_flush_params();
        assert(compares==1 && writes==0);
    }
    current=0; compares=0; rhi_gl_flush_params(); assert(compares==0);
    current=1; compare_uploads(); current=2; compare_uploads();
    /* Padding is not an upload, but must not prevent the next fast path. */
    static const RhiParamField field={"made_up",RHI_PARAM_FLOAT,0,1};
    static const RhiParamLayout padded={&field,1,16,"padded"};
    setup(2,&padded); current=3;
    g_shaders.block[2][0].data[15]=1;
    compare_uploads(); compares=0; rhi_gl_flush_params(); assert(compares==1);
    bench(reference,0,"reference"); bench(rhi_gl_flush_params,0,"current");
    bench(reference,1,"reference"); bench(rhi_gl_flush_params,1,"current");
    for(int i=0;i<3;i++) param_blocks_free(i);
    puts("rhi_params_test: PASS (identical uploads, inactive fields, padding, shader switches, fast path)");
    return 0;
}
