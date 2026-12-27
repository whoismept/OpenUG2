/* EA ADPCM R3 framing and coefficients: Electronic Arts ADPCM,
 * https://wiki.multimedia.cx/index.php/Electronic_Arts_ADPCM
 * Packet layout was checked using local files and a black-box decoder. */
#include "ea_adpcm.h"

#include <string.h>

static const int ea_adpcm_table[20] = {
    0, 240, 460, 392,          /* c1 for high nibble 0,1,2,3 */
    0, 0, -208, -220,          /* c2 for high nibble 0,1,2,3 */
    0, 1, 3, 4, 7, 8, 10, 11,  /* unused (other banks) */
    0, -1, -3, -4              /* unused */
};



void ea_adpcm_r3_reset(ea_adpcm_state *st, int channels)
{
    if (!st)
        return;
    memset(st, 0, sizeof(*st));
    st->channels = (channels == 1) ? 1 : 2;
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static int16_t be16s(const uint8_t *p)
{
    return (int16_t)(((uint32_t)p[0] << 8) | (uint32_t)p[1]);
}

static int32_t clamp16(int32_t v)
{
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return v;
}

/* Decode one channel's block stream into dst[0..dst_cap).
 * start: offset of the block stream inside [pkt, pkt+len).
 * Returns samples produced (may be < nsamples on under-run), persisting the
 * predictor through curp and prevp.  Writes at most dst_cap samples into dst
 * (dst may be NULL to count only). */
static int decode_channel(const uint8_t *pkt, size_t len, size_t start,
                          int nsamples, int32_t *curp, int32_t *prevp,
                          int16_t *dst, size_t dst_cap)
{
    size_t pos = start;
    int produced = 0;
    int32_t cur = *curp, prev = *prevp;

    while (produced < nsamples) {
        uint8_t ctrl;
        int shift, c1, c2, k;

        if (pos >= len)
            break;
        ctrl = pkt[pos];

        /* A block that does not fit in the packet is padding and is not decoded. */
        if ((size_t)(ctrl == 0xEE ? 61 : 15) > len - pos)
            break;

        if (ctrl == 0xEE) {
            cur = be16s(pkt + pos + 1);
            prev = be16s(pkt + pos + 3);
            pos += 5;
            for (k = 0; k < 28; k++) {
                int16_t v = be16s(pkt + pos);
                pos += 2;
                if (dst && (size_t)produced < dst_cap)
                    dst[produced] = v;
                produced++;
            }
            continue;
        }

        c1 = ea_adpcm_table[ctrl >> 4];
        c2 = ea_adpcm_table[(ctrl >> 4) + 4];
        shift = 20 - (ctrl & 0x0F);
        pos += 1;

        for (k = 0; k < 28; k++) {
            unsigned nib;
            int32_t sacc, acc;

            if (k & 1) {
                /* low nibble of the byte that supplied the preceding high nibble,
                 * i.e. the data byte just consumed (at pos-1). */
                nib = (unsigned)(pkt[pos - 1] & 0x0F);
            } else {
                nib = (unsigned)(pkt[pos] >> 4);
                pos++;
            }

            sacc = (int32_t)(nib >= 8 ? (int)nib - 16 : (int)nib);
            acc = (int32_t)(((uint32_t)sacc << shift) +
                            (uint32_t)(cur * c1) + (uint32_t)(prev * c2));
            acc >>= 8;
            acc = clamp16(acc);
            prev = cur;
            cur = acc;
            if (dst && (size_t)produced < dst_cap)
                dst[produced] = (int16_t)acc;
            produced++;
        }
    }

    *curp = cur;
    *prevp = prev;
    return produced;
}

int ea_adpcm_r3_decode(ea_adpcm_state *st, const uint8_t *pkt, size_t len,
                       int16_t *out, size_t max_samples)
{
    uint32_t n_raw;
    int nsamples;
    size_t offA, offB;
    int nA, nB, i;
    int16_t *bufA, *bufB;
    int16_t scratch[2 * EA_ADPCM_MAX_SAMPLES_PER_PACKET];

    if (!st || !pkt || len < 12)
        return -1;

    n_raw = be32(pkt);
    if (n_raw > EA_ADPCM_MAX_SAMPLES_PER_PACKET) return -1;
    nsamples = (int)(n_raw - (n_raw % 28u)); /* floor(n/28) whole blocks */
    if (nsamples <= 0 || nsamples > EA_ADPCM_MAX_SAMPLES_PER_PACKET)
        return -1;

    offA = be32(pkt + 4);
    offB = be32(pkt + 8);

    if (st->channels == 2) {
        if (offA > len - 12 || offB > len - 12)
            return -1;
        if (out && max_samples < (size_t)nsamples * 2u)
            return -1; /* buffer must hold the whole packet (state advances fully) */

        bufA = scratch;
        bufB = scratch + EA_ADPCM_MAX_SAMPLES_PER_PACKET;

        nA = decode_channel(pkt, len, 12 + offA, nsamples, &st->cur[0], &st->prev[0],
                            bufA, (size_t)nsamples);
        nB = decode_channel(pkt, len, 12 + offB, nsamples, &st->cur[1], &st->prev[1],
                            bufB, (size_t)nsamples);
        if (nA != nsamples || nB != nsamples)
            return -1;

        if (out) {
            for (i = 0; i < nA && i < nB; i++) {
                out[2 * i] = bufA[i];
                out[2 * i + 1] = bufB[i];
            }
        }
        return (nA < nB) ? nA : nB;
    }

    /* mono */
    if (out && max_samples < (size_t)nsamples) return -1;
    if (offA > len - 12)
        return -1;
    nA = decode_channel(pkt, len, 12 + offA, nsamples, &st->cur[0], &st->prev[0],
                        out, max_samples);
    return nA == nsamples ? nA : -1;
}
