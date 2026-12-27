#ifndef NIS_BANK_H
#define NIS_BANK_H
#include <stddef.h>
#include <stdint.h>

/* An EAGL bank (ELF32 relocatable): a relocated copy of .data; offsets below are .data offsets.
 * Implemented in nis_anim.c and shared with the skeleton loader. */
typedef struct { unsigned char *data; size_t size; uint32_t bank; } NisBank;

/* Opens the ELF at p (or after 8 bytes of 0x11 filler) and finds the first symbol starting with `prefix`
 * ("__AnimationBank:::", "__Skeleton:::"). b->bank is its offset (at least 0x18 bytes are inside .data);
 * the text after the prefix is copied to `name` when not NULL. The caller frees b->data. */
int nis_bank_open(const unsigned char *p, size_t n, const char *prefix, NisBank *b, char *name, size_t name_cap);
#endif
