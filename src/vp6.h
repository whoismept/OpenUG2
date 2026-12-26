
#ifndef VP6_H
#define VP6_H

#include <stddef.h>
#include <stdint.h>

typedef struct vp6 vp6;

typedef struct {
    int key;            /* intra frame */
    int q;              /* quantizer index 0..63 */
    int multistream;    /* two partitions */
    int use_huffman;    /* second partition is huffman coded */
    int version;        /* 6, 7 or 8 (VP6.0 / 6.1 / 6.2) */
    int profile;        /* 0 simple, 3 advanced */
    int refresh_golden;
    int loop_filter;
    int auto_select;
    int bicubic;
    int mb_w, mb_h;
    int mb_intra, mb_inter, mb_4mv, mb_golden; /* macroblock mode counts of the last frame */
} vp6_frame_info;

vp6 *vp6_create(void);
void vp6_destroy(vp6 *d);

/* Decode one frame packet.  Returns 0 on success, negative on a corrupt / unsupported frame
 * (discard this decoder after an error).  The first frame must be an intra frame. */
int vp6_decode(vp6 *d, const uint8_t *data, size_t size);

int vp6_width(const vp6 *d);   /* coded width in pixels (multiple of 16), 0 before first frame */
int vp6_height(const vp6 *d);

/* plane 0 = Y, 1 = U, 2 = V of the most recently decoded frame. */
const uint8_t *vp6_plane(const vp6 *d, int plane, int *stride);

void vp6_get_info(const vp6 *d, vp6_frame_info *info);


#endif
