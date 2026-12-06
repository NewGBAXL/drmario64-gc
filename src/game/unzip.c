#include <types.h>
#include "unzip.h"

// NOTE: the existing declarations of DoMalloc in this repo (include/gc.h,
// include/game/memory.h) say `void DoMalloc(int size)`, but the actual
// disassembly of DoMalloc (0x800123FC) shows it returns the pointer from
// OSAllocFromHeap in r3 -- the existing declarations appear to be wrong.
// Declaring it correctly here rather than silently editing those files.
extern void* DoMalloc(s32 size);

#define READ32(v, p) v = (u16)(*(p)++ << 8); v += *(p)++; v <<= 8; v += *(p)++; v <<= 8; v += *(p)++
#define rd32(p) ((((((u16)((p)[0] << 8)) + (p)[1]) << 8) + (p)[2]) << 8) + (p)[3]

// expand_gzip
// Read the big-endian u32 outputLength field at blob offset +4.
u32 expand_gzip(void* src) {
    u8* p = (u8*) src + 4;
    return rd32(p);
}

// fn_8001A780
// LZSS-style decompressor. See unzip.h for the format description.
void* fn_8001A780(void* srcParam, void* dst) {
    u8* src = (u8*)srcParam;
    u8* hdr;
    u32 outputLength, matchOff, literalOff;
    u8* literalStream;
    u8* matchStream;
    u8* outEnd;
    u8* out;
    u8* bitstream;
    u32 bitsRemaining;
    u32 controlWord;

    if (dst == NULL) {
        dst = DoMalloc(rd32(src + 4));
    }
    if (dst == NULL) {
        return NULL;
    }

    hdr = src + 4;
    READ32(outputLength, hdr);
    READ32(matchOff, hdr);
    READ32(literalOff, hdr);

    literalStream = src + literalOff;
    matchStream = src + matchOff;
    out = (u8*)dst;
    outEnd = out + outputLength;
    bitstream = src + 16;
    bitsRemaining = 0;
    controlWord = outputLength;

    do {
        if (bitsRemaining == 0) {
            READ32(controlWord, bitstream);
            bitsRemaining = 32;
        }
        if (controlWord & 0x80000000) {
            *out++ = *literalStream++;
        } else {
            u16 raw = (u16)(matchStream[0] << 8);
            u8* matchSrc;
            u16 len;
            s32 i;
            u32 nib;

            raw += matchStream[1];
            matchStream += 2;
            matchSrc = out - (raw & 0xFFF) - 1;
            nib = raw >> 12;
            if (nib != 0) {
                len = nib + 2;
            } else {
                len = *literalStream++ + 18;
            }
            for (i = 0; i < len; i++) {
                *out++ = *matchSrc++;
            }
        }
        controlWord <<= 1;
        bitsRemaining--;
    } while (out < outEnd);

    return out;
}
