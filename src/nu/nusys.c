#include <types.h>

#include <dolphin/os/OSAlloc.h>
#include <dolphin/gx/GXEnum.h>
#include <dolphin/gx/GXStruct.h>
#include <dolphin/gx/GXLighting.h>
#include <dolphin/gx/GXTev.h>
/* GXVert.h only needs dolphin/types.h (already pulled in above); its own
 * #include "dolphin/os.h" drags in the full dolphin/gx.h stack, which
 * redefines Mtx as a float[3][4] and collides with libultra/gbi.h's N64
 * fixed-point Mtx union below. Block that one transitive include. */
#define _DOLPHIN_OS
#include <dolphin/gx/GXVert.h>
#undef _DOLPHIN_OS
#include "libultra.h"
#include "libultra/gbi.h"
#include "nu/nusys.h"

/* the DEMOInit-style startup code below (formerly game/texture.c) */
#include <dolphin/gx/GXFrameBuffer.h>
#include <dolphin/gx/GXManage.h>
#include <dolphin/gx/GXCull.h>
#include <dolphin/os/OSArena.h>
#include <dolphin/vi.h>
#include <dolphin/dvd.h>
#include <dolphin/pad.h>
extern void OSInit(void);
extern void GXSetPixelFmt(u32 pix_fmt, u32 z_fmt); /* GXPixel.h would drag in the colliding Mtx */
extern void GXSetViewport(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz);
extern void GXSetViewportJitter(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz, u32 field);

typedef f32 Mtx44[4][4];

/* libultra/gbi.h's Mtx (a union over the N64 RSP's s15.16 fixed-point
 * format, real size 64 bytes, still needed elsewhere in this file for
 * actual N64 display-list data) shadows dolphin's real Mtx (f32[3][4],
 * 48 bytes - what PSMTX-family and GXLoad-Mtx-Imm functions actually
 * take). Rather than fight
 * over the name, follow the same precedent as the Animal Crossing GC
 * decomp (include/dolphin/mtx.h there): give the GC-side affine matrix
 * type its own name instead of touching libultra's Mtx at all. */
typedef f32 GC_Mtx[3][4];

/* Confirmed as one aggregate, not five independent globals: fn_8000CBEC's
 * target asm takes &lbl_800BDDC0 ONCE at function entry and keeps it live
 * in r20 for the whole function, then reaches every field below through
 * r20+offset (light table at +0, lbl_800BDDE0 at +0x20, fog/fill/prim
 * colors at +0x24/+0x28/+0x2C, the blend-mode pointer at +0x30) - a
 * pattern MWCC only produces for one shared base address, never for
 * several independently-relocated symbols. Bytes 0x18-0x23 aren't
 * touched by fn_8000CBEC (lbl_800BDDD8 lives at +0x18 per symbols.txt,
 * confirmed by size but not by any access in this function), so they're
 * left as opaque padding pending a caller that does touch them. */
typedef struct {
    u8 lightColors[6][4];    /* 0x00 - per-light RGBA, indexed by light idx 1-5 */
    f32 field18;             /* 0x18 - lbl_800BDDD8 (initialised to 1.0f) */
    f32 field1C;             /* 0x1C - initialised to 10000.0f */
    f32 field20;             /* 0x20 - lbl_800BDDE0 */
    GXColor fogColor;        /* 0x24 */
    GXColor fillColor;       /* 0x28 - packed 5-bit source */
    GXColor primColor;       /* 0x2C - also used by G_TEXRECT/G_FILLRECT */
    void* blendModeTarget;   /* 0x30 */
} NuGfxColorState;

/* 0x800BDDC0-0x800BDE30: this file's own contiguous .data (see
 * config/GPZJ01/splits.txt). NuGfxColorState (0x34 bytes) runs past what
 * splits.txt previously credited to this file (it only claimed through
 * lbl_800BDDD8); the 0xC-byte gap after it and the following lbl_800BDE00
 * table are contiguous with it per symbols.txt, so all three are declared
 * together here as this file's real definitions, same reasoning as the
 * 0x800F30C0 block above. */
extern u8 lbl_800F3FB0[];

/* light colors + fog/fill/prim colors + blend-mode ptr, see typedef above.
 * Initialised data (lives in .data, not .bss); fn_8000BF24 re-establishes these same values. */
NuGfxColorState lbl_800BDDC0 = {
    { {0, 0, 0, 0}, {255, 255, 255, 255}, {255, 255, 255, 255}, {255, 255, 255, 255}, {255, 255, 255, 255}, {0, 0, 0, 0} },
    1.0f, 10000.0f, 4096.0f,
    {255, 0, 0, 255}, {0, 0, 60, 255}, {0, 0, 60, 255},
    lbl_800F3FB0
};
s32  lbl_800BDDF4 = 1; /* re-set by fn_8000BF24; not read by fn_8000CBEC */
u32  lbl_800BDDF8 = 0x7FFFFFFF;
s32  lbl_800BDDFC = 0x7FFFFFFF;
u32  lbl_800BDE00[12] = { /* RDP command words (base table, 0x30 bytes) - the +0x8 (idx 2) and +0x10
                             * (idx 4) offsets used to be separately declared as
                             * lbl_800BDE08/lbl_800BDE10; both are just indices into
                             * this same array, not independent globals */
    0xE3000A01, 0x00000000, 0xE200001C, 0x0F0A4000,
    0xFCFFFFFF, 0xFFFCF3FF, 0xD7000000, 0x80008000,
    0x00800000, 0x00000000, 0x00001001, 0x00001001
};

int lbl_801BCAD8 = 0;

extern f32 lbl_8006A8F0;
extern f32 lbl_8006A8F4;
extern f32 lbl_8006A8F8;
//extern lbl_8006A8C0;
extern f32 lbl_8006A8FC;

extern void fn_80010628(u32 texSlot, u32 flag); /* still needs its own real name/decomp pass */
extern void fn_8000824C(u32 geoMode); /* our geometry-mode sync translation, cross-check vs real source */
extern void fn_80009898(void* ptr);
extern void fn_80010910(void);
extern void fn_80010818(void);
extern void fn_80007D34(void* a, void* b);
extern void fn_800080D0(void* ptr);
extern void fn_8000A3A8(void);  /* still needs its own decomp pass - was "BlockN_8000a3a8" in Ghidra */
extern void GXInitTlutObj(GXTlutObj* tlut_obj, void* lut, GXTlutFmt fmt, u16 n_entries);
extern void GXLoadTlut(GXTlutObj* tlut_obj, u32 tlut_name);

extern GC_Mtx lbl_801BCA94;      /* CONFIRMED via nusys.c - real extern, not part of this file's own .bss */
extern f32  lbl_8006A8BC;        /* CONFIRMED-shape float constant from earlier AI/GX session work */
extern f32  lbl_8006A8C0;        /* CONFIRMED-shape constant from earlier AI/GX session work */
extern f32  lbl_8006A8D0;        /* unsigned-conversion bias constant, distinct from lbl_8006A8C8 */
extern u8   lbl_800F49E0[];      /* TLUT staging buffer */
extern u32  lbl_801BC9E0;        /* TLUT write cursor */

/* Staged G_SETCIMG command - the same 8-byte packet shape gSetImage()
 * produces for any of the SETxIMG family (gbi.h:3005): cmd byte, fmt(3
 * bits)/siz(2 bits) packed into the next byte, width-1 as a 12-bit field
 * in the low bits of the next u16, then a 4-byte image address. */
typedef struct {
    u8 cmd;
    u8 fmtSiz;
    u16 width;
    void* addr;
} NuGfxImageCmd;

/* CONFIRMED via nusys.c: wd at +0x4, ht at +0x6. Bytes 0x0-0x3 unconfirmed. */
typedef struct {
    u8 unk0[4];
    u16 wd;
    u16 ht;
} NuViewportDims;

/* Vertex-cache record - confirmed as ONE 16-byte array-of-structs, not
 * five parallel arrays: target's per-vertex asm loads x/y/z/s/t (as
 * signed lha, not lhz - real fields are s16) and r/g/b/a all off a
 * SINGLE base pointer at offsets +0/+2/+4/+8/+0xA/+0xC/+0xD/+0xE/+0xF,
 * exactly matching lbl_800F3BB8's existing "*0x10 stride" comment and
 * the lbl_800F3BBA/BBC/BC0/BC2/BC4-7 addresses (0x800F3BB8 + those same
 * offsets). +6/+7 unconfirmed - not accessed by fn_8000CBEC. */
typedef struct {
    s16 x, y, z;
    s16 unk6;
    s16 s, t;
    u8 r, g, b, a;
} NuVtx;

/* ------------------------------------------------------------------------
 * 0x800F30C0 - 0x800F3FD4: this file's own contiguous .bss (see
 * config/GPZJ01/splits.txt). Was previously ~50 separate scattered/
 * duplicated `extern` declarations pointing at addresses inside one real
 * symbols.txt object (lbl_800F31E8, size 0xDC8) plus its two immediately
 * -adjacent neighbors (lbl_800F30C0 size 0x14, lbl_800F30D4 size 0x114) -
 * together one contiguous 3860-byte block. Declared here as this file's
 * real, address-ordered definitions instead, so MWCC can address them off
 * one base the way target's build does, rather than relocating each
 * separately. Do NOT reorder - declaration order fixes their relative
 * offsets. `unkXXXXXXXX` gaps are bytes nothing in this file reads, not
 * confirmed-empty memory - a future pass may find real fields/names there. */
OSHeapHandle lbl_800F30C0;
OSHeapHandle lbl_800F30C4;
s32  lbl_800F30C8;
s32  lbl_800F30CC;
u32  lbl_800F30D0;
u32  lbl_800F30D4;   /* numLights - confirmed via FUN_8000824c behavior, name unconfirmed */
void* lbl_800F30D8;  /* TEXTLUT-mode command ptr (G_SetOtherMode_H target) */
u32* lbl_800F30DC;   /* set by G_SetOtherMode_H sub-case 0x8000e8ec */
u32  lbl_800F30E0;
u32  lbl_800F30E4;
GXLightObj lbl_800F30E8[4]; /* the four scene lights, stride 0x40 */

f32  lbl_800F31E8;
u32* lbl_800F31EC;   /* scissor object ptr, puVar16 in Ghidra */
short* lbl_800F31F0; /* light-adjacent obj ptr, psVar17 in Ghidra */
GC_Mtx lbl_800F31F4; /* CONFIRMED via nusys.c */
u8   unk800F3224[0x10]; /* TODO: unaccounted */
f32  lbl_800F3234[16];  /* ortho projection matrix used for overlay draws */
GC_Mtx lbl_800F3274;
u8   unk800F32A4[0x10]; /* TODO: unaccounted */
Mtx44 lbl_800F32B4[8];  /* projMtx-adjacent, DAT_800f32b4 */
f32  lbl_800F32DC;      /* backing global for local_ec alias */
f32  lbl_800F32E0;
f32  lbl_800F32F0;      /* projFlag-compared constant - float, not u32 (corrected) */
f32  lbl_800F32F4[4][4]; /* camMtx - spans 16 floats per original offsets (0x2f4-0x330), NOT
                          GX's 3x4 Mtx type (12 floats) - cast to (Mtx*) at GX call sites */
f32  lbl_800F3338[512]; /* matrix stack base, stride 0x40 per entry, 32 entries */
Mtx  lbl_800F3B38[8];   /* 8-word matrix copy target */
Mtx  lbl_800F3B78[8];   /* guMtxIdent target */
NuVtx lbl_800F3BB8[32]; /* vertex cache */
u32  lbl_800F3DB8;      /* matrix stack depth */
u32  lbl_800F3DBC[16];  /* segment table */
u32  lbl_800F3DFC;      /* G_TRI1 draw counter */
u32  lbl_800F3E00;      /* G_TRI2 draw counter */
s32  lbl_800F3E04;      /* staged G_SETTIMG command ptr */
u8   lbl_800F3E08[8];   /* real backing buffer for local_a8 alias, staged G_SETTIMG cmd */
GXTexObj lbl_800F3E10;
u8   unk800F3E30[0x20]; /* TODO: unaccounted */
GXTlutObj lbl_800F3E50;
u32  lbl_800F3E5C;      /* tex width  (post tile-bounds calc) */
u32  lbl_800F3E60;      /* tex height (post tile-bounds calc) */
s32  lbl_800F3E64;      /* tileLoadKind: 1=LOADBLOCK, 2=LOADTILE */
u32  lbl_800F3E68;
u8   lbl_800F3E6C[8];
u32  lbl_800F3E74;      /* curTexSlot */
void* lbl_800F3E78[8];  /* G_SETTILE slot table (was texSlotsA) */
void* lbl_800F3E98[8];  /* G_SETTILESIZE slot table */
u8   lbl_800F3EB8[0x20]; /* G_TEXTURE per-slot descriptor ptr table */
u8   lbl_800F3ED8[0x40]; /* G_SETTILE staged cmd storage */
u8   lbl_800F3F18[0x40]; /* G_SETTILESIZE staged cmd storage */
u8   lbl_800F3F58[0x40]; /* G_TEXTURE staged 8-byte cmd storage, indexed slot*8 */
u16  lbl_800F3F98;
u16  lbl_800F3F9A;
u16  lbl_800F3F9C;
u8   unk800F3F9E[2];    /* alignment padding */
u32  lbl_800F3FA0;      /* tile ULS */
u32  lbl_800F3FA4;      /* tile ULT */
u32  lbl_800F3FA8;      /* tile LRS */
u32  lbl_800F3FAC;      /* tile LRT */
u8   lbl_800F3FB0[4];   /* blend-mode target, address stored in lbl_800BDDC0.blendModeTarget */
s32  lbl_800F3FB4;
NuGfxImageCmd* lbl_800F3FB8; /* pointer global - gets assigned local_ac's address on first G_SETCIMG */
u8   lbl_800F3FBC[8];   /* the real backing buffer local_ac points at */
void* lbl_800F3FC4;     /* LOD-mode command ptr (G_SetOtherMode_H target) */
u32  lbl_800F3FC8;      /* geometryMode */
u8   lbl_800F3FCC;
u8   unk800F3FCD[3];    /* TODO: unaccounted */
NuViewportDims* lbl_800F3FD0;

/* ------------------------------------------------------------------------
 * Formerly game/texture.c. It was split off by address, but it's the top of
 * this same translation unit: its target asm addresses this file's .bss
 * (0x800F30C0...) and .data (0x800BDDC0...) off the same section bases.
 * ------------------------------------------------------------------------ */
s8 tightFlag;
s32 lbl_801BCA08;
s32 lbl_801BCA0C;

extern void* DemoFrameBuffer1;
extern void* DemoFrameBuffer2;
extern void* DemoCurrentBuffer;
extern void* lbl_801BCA10;      /* GX fifo buffer */
extern GXFifoObj* lbl_801BCA14; /* GX fifo obj */
extern s32 lbl_801BCA90;
extern u8 lbl_800BE100[7];      /* copy filter coefficients */
extern f32 lbl_8006A8E8;        /* 10000.0f */
extern f32 lbl_8006A8EC;        /* 4096.0f */
extern GXColor lbl_8006A8B0;    /* black */
extern GXColor lbl_8006A8E4;    /* white */
extern void guS2DEmuSetScissor(u32, u32, u32, u32, u8);

//type mismatch idk
s8 StretchTexBlock_SetTightFlag(u8 arg0) {
	tightFlag = arg0;
	return tightFlag;
}

s8 StretchTexBlock_ReadTightFlag(void) {
	return tightFlag;
}

void fn_8000BA60(s32 arg0) {
	lbl_801BCA08 = arg0;
	return;
}

s32 fn_8000BA6C(void) {
	return lbl_801BCA08;
}

void GlobalSubCycleType_SetFlag(s32 arg0) {
	lbl_801BCA0C = arg0;
	return;
}

s32 GlobalSubCycleType_ReadFlag(void) {
	return lbl_801BCA0C;
}

/* DEMOInit with the static init helpers inlined: heaps, GX and VI setup */
void fn_8000BA98(GXRenderModeObj* rm, int maxHeaps) {
	void* arenaLo;
	void* arenaHi;
	u32 fbSize;
	u16 xfbHeight;

	OSInit();
	DVDInit();
	VIInit();
	PADSetSpec(5);
	PADInit();

	arenaLo = OSGetArenaLo();
	arenaHi = OSGetArenaHi();
	fbSize = ((u16)(rm->fbWidth + 15) & 0xFFF0) * rm->xfbHeight * 2;
	DemoFrameBuffer1 = (void*)(((u32)arenaLo + 0x1F) & ~0x1F);
	DemoFrameBuffer2 = (void*)(((u32)DemoFrameBuffer1 + fbSize + 0x1F) & ~0x1F);
	DemoCurrentBuffer = DemoFrameBuffer2;
	arenaLo = (void*)(((u32)DemoFrameBuffer2 + fbSize + 0x1F) & ~0x1F);
	OSSetArenaLo(arenaLo);

	arenaLo = OSGetArenaLo();
	arenaHi = OSGetArenaHi();
	arenaLo = OSInitAlloc(arenaLo, arenaHi, maxHeaps);
	OSSetArenaLo(arenaLo);
	arenaLo = (void*)(((u32)arenaLo + 0x1F) & ~0x1F);
	arenaHi = (void*)((u32)arenaHi & ~0x1F);
	lbl_800F30C0 = OSCreateHeap(arenaLo, arenaHi);
	lbl_800F30C4 = lbl_800F30C0;
	OSSetCurrentHeap(lbl_800F30C0);
	__OSCurrHeap = lbl_800F30C0;
	arenaLo = arenaHi;
	OSSetArenaLo(arenaLo);

	VIConfigure(rm);
	lbl_801BCA10 = OSAllocFromHeap(__OSCurrHeap, 0x40000);
	lbl_801BCA14 = GXInit(lbl_801BCA10, 0x40000);

	GXSetViewport(lbl_8006A8BC, lbl_8006A8BC, rm->fbWidth, rm->efbHeight, lbl_8006A8BC, lbl_8006A8C0);
	GXSetScissor(0, 0, rm->fbWidth, rm->efbHeight);
	xfbHeight = GXSetDispCopyYScale(GXGetYScaleFactor(rm->efbHeight, rm->xfbHeight));
	GXSetDispCopySrc(0, 0, rm->fbWidth, rm->efbHeight);
	GXSetDispCopyDst(rm->fbWidth, xfbHeight);
	GXSetCopyFilter(0, NULL, 1, lbl_800BE100);
	if (rm->aa != 0) {
		GXSetPixelFmt(2, 0);
	}
	else {
		GXSetPixelFmt(0, 0);
	}
	GXCopyDisp(DemoCurrentBuffer, 1);
	GXSetDispCopyGamma(0);

	VISetNextFrameBuffer(DemoFrameBuffer1);
	DemoCurrentBuffer = DemoFrameBuffer2;
	VIFlush();
	VIWaitForRetrace();
	if (rm->viTVmode & 1) {
		VIWaitForRetrace();
	}
}

/* set up the scene: clear colour, one channel, four white point lights at the origin */
void fn_8000BD10(void) {
	GXSetCopyClear(lbl_8006A8B0, 0xFFFFFF);
	GXSetNumChans(1);
	GXSetNumTexGens(1);

	GXInitLightPos(&lbl_800F30E8[0], lbl_8006A8BC, lbl_8006A8BC, lbl_8006A8BC);
	GXInitLightPos(&lbl_800F30E8[1], lbl_8006A8BC, lbl_8006A8BC, lbl_8006A8BC);
	GXInitLightPos(&lbl_800F30E8[2], lbl_8006A8BC, lbl_8006A8BC, lbl_8006A8BC);
	GXInitLightPos(&lbl_800F30E8[3], lbl_8006A8BC, lbl_8006A8BC, lbl_8006A8BC);

	GXInitLightColor(&lbl_800F30E8[0], *(GXColor*)lbl_800BDDC0.lightColors[1]);
	GXInitLightColor(&lbl_800F30E8[1], *(GXColor*)lbl_800BDDC0.lightColors[2]);
	GXInitLightColor(&lbl_800F30E8[2], *(GXColor*)lbl_800BDDC0.lightColors[3]);
	GXInitLightColor(&lbl_800F30E8[3], *(GXColor*)lbl_800BDDC0.lightColors[4]);

	GXInitLightSpot(&lbl_800F30E8[0], lbl_8006A8BC, 0);
	GXInitLightSpot(&lbl_800F30E8[1], lbl_8006A8BC, 0);
	GXInitLightSpot(&lbl_800F30E8[2], lbl_8006A8BC, 0);
	GXInitLightSpot(&lbl_800F30E8[3], lbl_8006A8BC, 0);

	GXInitLightDistAttn(&lbl_800F30E8[0], lbl_8006A8C0, lbl_8006A8C0, 0);
	GXInitLightDistAttn(&lbl_800F30E8[1], lbl_8006A8C0, lbl_8006A8C0, 0);
	GXInitLightDistAttn(&lbl_800F30E8[2], lbl_8006A8C0, lbl_8006A8C0, 0);
	GXInitLightDistAttn(&lbl_800F30E8[3], lbl_8006A8C0, lbl_8006A8C0, 0);

	GXLoadLightObjImm(&lbl_800F30E8[0], 1);
	GXLoadLightObjImm(&lbl_800F30E8[1], 2);
	GXLoadLightObjImm(&lbl_800F30E8[2], 4);
	GXLoadLightObjImm(&lbl_800F30E8[3], 8);

	GXSetChanAmbColor(0, lbl_8006A8B0);
	GXSetChanMatColor(0, lbl_8006A8E4);
}

/* A view of the state block at 0x800F30C0 as the single object the target treats it as: it addresses
 * the globals above, the TLUT cursor, and the texture/GX-fifo globals ~0xC9000 bytes further on
 * (lbl_801BC9E0.. - same .bss) all as base + offset. The individual globals stay until their
 * fields get real names; only the offsets used by fn_8000BF24 are listed. */
/* texture cache slot: intrusive doubly linked LRU list node (head = most recent) */
typedef struct NuTexSlot {
    struct NuTexSlot* prev;
    struct NuTexSlot* next;
    u32 key;   /* 0 = free */
    u32 val;   /* cache buffer */
    u16 w;
    u16 h;
} NuTexSlot;

typedef struct NuSysStateView {
    /* 0x00000 */ OSHeapHandle heap0;
    /* 0x00004 */ u32 heap4;
    /* 0x00008 */ s32 lbl_800F30C8;
    /* 0x0000C */ s32 lbl_800F30CC;
    /* 0x00010 */ u32 lbl_800F30D0;
    /* 0x00014 */ u8 pad14[4];
    /* 0x00018 */ void* lbl_800F30D8;
    /* 0x0001C */ u32* lbl_800F30DC;
    /* 0x00020 */ u32 lbl_800F30E0;
    /* 0x00024 */ u32 lbl_800F30E4;
    /* 0x00028 */ u8 pad28[0x100];
    /* 0x00128 */ f32 lbl_800F31E8;
    /* 0x0012C */ u32* lbl_800F31EC;
    /* 0x00130 */ short* lbl_800F31F0;
    /* 0x00134 */ GC_Mtx lbl_800F31F4;
    /* 0x00164 */ u8 pad164[0x174 - 0x164];
    /* 0x00174 */ f32 lbl_800F3234[4][4];
    /* 0x001B4 */ GC_Mtx lbl_800F3274;
    /* 0x001E4 */ u8 pad1E4[0x278 - 0x1E4];
    /* 0x00278 */ f32 lbl_800F3338[512];
    /* 0x00A78 */ Mtx lbl_800F3B38;
    /* 0x00AB8 */ Mtx lbl_800F3B78;
    /* 0x00AF8 */ u8 padAF8[0xCF8 - 0xAF8];
    /* 0x00CF8 */ u32 lbl_800F3DB8;
    /* 0x00CFC */ u32 lbl_800F3DBC[16];
    /* 0x00D3C */ u32 lbl_800F3DFC;
    /* 0x00D40 */ u32 lbl_800F3E00;
    /* 0x00D44 */ s32 lbl_800F3E04;
    /* 0x00D48 */ u8 padD48[0xD70 - 0xD48];
    /* 0x00D70 */ GXTexObj lbl_800F3E30;
    /* 0x00D90 */ u8 padD90[0xD9C - 0xD90];
    /* 0x00D9C */ u32 lbl_800F3E5C;
    /* 0x00DA0 */ u32 lbl_800F3E60;
    /* 0x00DA4 */ s32 lbl_800F3E64;
    /* 0x00DA8 */ u32 lbl_800F3E68;
    /* 0x00DAC */ u8 padDAC[8];
    /* 0x00DB4 */ u32 lbl_800F3E74;
    /* 0x00DB8 */ void* lbl_800F3E78[8];
    /* 0x00DD8 */ void* lbl_800F3E98[8];
    /* 0x00DF8 */ u8 padDF8[0xED8 - 0xDF8];
    /* 0x00ED8 */ u16 lbl_800F3F98;
    /* 0x00EDA */ u16 lbl_800F3F9A;
    /* 0x00EDC */ u16 lbl_800F3F9C;
    /* 0x00EDE */ u8 padEDE[2];
    /* 0x00EE0 */ u32 lbl_800F3FA0;
    /* 0x00EE4 */ u32 lbl_800F3FA4;
    /* 0x00EE8 */ u32 lbl_800F3FA8;
    /* 0x00EEC */ u32 lbl_800F3FAC;
    /* 0x00EF0 */ u8 lbl_800F3FB0[4];
    /* 0x00EF4 */ s32 lbl_800F3FB4;
    /* 0x00EF8 */ NuGfxImageCmd* lbl_800F3FB8;
    /* 0x00EFC */ u8 padEFC[8];
    /* 0x00F04 */ void* lbl_800F3FC4;
    /* 0x00F08 */ u32 lbl_800F3FC8;
    /* 0x00F0C */ u8 lbl_800F3FCC;
    /* 0x00F0D */ u8 padF0D[3];
    /* 0x00F10 */ GXRenderModeObj* rmode; /* = lbl_800F3FD0 */
    /* 0x00F14 */ u8 padF14[0xF64 - 0xF14];
    /* 0x00F64 */ u32 lbl_800F4024[618];
    /* 0x0190C */ u8 pad190C[0xC9920 - 0x190C];
    /* 0xC9920 */ u32 lbl_801BC9E0;
    /* 0xC9924 */ u8 padC9924[0x20];
    /* 0xC9944 */ s8 tightFlag;
    /* 0xC9945 */ u8 padC9945[3];
    /* 0xC9948 */ s32 lbl_801BCA08;
    /* 0xC994C */ s32 lbl_801BCA0C;
    /* 0xC9950 */ u8 padC9950[4];
    /* 0xC9954 */ GXFifoObj* lbl_801BCA14;
    /* 0xC9958 */ GXRenderModeObj rmCopy;
    /* 0xC9994 */ GXRenderModeObj rmCopy2;
    /* 0xC99D0 */ s32 lbl_801BCA90;
    /* 0xC99D4 */ GC_Mtx lbl_801BCA94;
    /* 0xC9A04 */ u8 padC9A04[0xC9A1C - 0xC9A04];
    /* 0xC9A1C */ s32 lbl_801BCADC;
    /* 0xC9A20 */ u8 padC9A20[0xC9A30 - 0xC9A20];
    /* 0xC9A30 */ s32 slotCount;
    /* 0xC9A34 */ NuTexSlot* slotTail;
    /* 0xC9A38 */ NuTexSlot* slotHead;
    /* 0xC9A3C */ NuTexSlot slot[618];
} NuSysStateView;

/* reset the renderer state: light colours, fog/fill/prim colours, tile and vertex-state globals */
void fn_8000BF24(void) {
	NuSysStateView* st = (NuSysStateView*)&lbl_800F30C0;

	st->lbl_801BC9E0 = 0;
	lbl_800BDDF4 = 1;
	lbl_800BDDF8 = 0x7FFFFFFF;
	lbl_800BDDFC = 0x7FFFFFFF;
	st->lbl_801BCA90 = 0;
	st->lbl_800F30D0 = 0;
	st->lbl_800F30D8 = 0;
	st->lbl_800F30DC = 0;
	st->lbl_800F30E0 = 0;
	st->lbl_800F30E4 = 0;
	st->lbl_800F31EC = 0;
	st->lbl_800F31F0 = 0;
	lbl_800BDDC0.lightColors[4][3] = 255;
	lbl_800BDDC0.lightColors[4][2] = 255;
	lbl_800BDDC0.lightColors[4][1] = 255;
	lbl_800BDDC0.lightColors[4][0] = 255;
	lbl_800BDDC0.lightColors[3][3] = 255;
	lbl_800BDDC0.lightColors[3][2] = 255;
	lbl_800BDDC0.lightColors[3][1] = 255;
	lbl_800BDDC0.lightColors[3][0] = 255;
	lbl_800BDDC0.lightColors[2][3] = 255;
	lbl_800BDDC0.lightColors[2][2] = 255;
	lbl_800BDDC0.lightColors[2][1] = 255;
	lbl_800BDDC0.lightColors[2][0] = 255;
	lbl_800BDDC0.lightColors[1][3] = 255;
	lbl_800BDDC0.lightColors[1][2] = 255;
	lbl_800BDDC0.lightColors[1][1] = 255;
	lbl_800BDDC0.lightColors[1][0] = 255;
	lbl_800BDDC0.lightColors[5][3] = 0;
	lbl_800BDDC0.lightColors[5][2] = 0;
	lbl_800BDDC0.lightColors[5][1] = 0;
	lbl_800BDDC0.lightColors[5][0] = 0;
	lbl_800BDDC0.field18 = lbl_8006A8C0;
	lbl_800BDDC0.field1C = lbl_8006A8E8;
	st->lbl_800F31E8 = lbl_8006A8BC;
	lbl_800BDDC0.field20 = lbl_8006A8EC;
	lbl_800BDDC0.fogColor.r = 255;
	lbl_800BDDC0.fogColor.g = 0;
	lbl_800BDDC0.fogColor.b = 0;
	lbl_800BDDC0.fogColor.a = 255;
	lbl_800BDDC0.fillColor.r = 0;
	lbl_800BDDC0.fillColor.g = 0;
	lbl_800BDDC0.fillColor.b = 60;
	lbl_800BDDC0.fillColor.a = 255;
	lbl_800BDDC0.primColor.r = 0;
	lbl_800BDDC0.primColor.g = 0;
	lbl_800BDDC0.primColor.b = 60;
	lbl_800BDDC0.primColor.a = 255;
	st->lbl_800F3E64 = 0;
	st->lbl_800F3E68 = 0;
	lbl_800BDDC0.blendModeTarget = st->lbl_800F3FB0;
	st->lbl_800F3FB4 = 0;
	st->lbl_800F3E74 = 0;
	st->lbl_800F3E5C = 0;
	st->lbl_800F3E60 = 0;
	st->lbl_800F3FB8 = 0;
	st->lbl_800F3FC4 = 0;
	st->lbl_800F3FC8 = 0;
	st->tightFlag = 0;
	st->lbl_801BCA08 = 0;
	st->lbl_801BCA0C = 0;
	st->lbl_800F3FCC = 0;
	guS2DEmuSetScissor(0, 0, 320, 240, 0);
}


static inline NuVtx* nuVtxAt(u32 byteOffset) {
    return (NuVtx*)((u8*)lbl_800F3BB8 + byteOffset);
}

/* Color-only view of a NuVtx's trailing r/g/b/a bytes - lets callers pass
 * either a direct alias into a live NuVtx (per-vertex color, no copy) or a
 * small standalone cached snapshot (flat-shaded color, reused across
 * multiple vertices) through the same pointer type. */
typedef struct {
    u8 r, g, b, a;
} NuColor;

/* CLR0 (3-comp u8) is a constant mid-gray on every vertex here - not a
 * normal, despite the value; CLR1 (4-comp u8) carries the real vertex
 * color/alpha. */
static inline void nuEmitTriVtxFmt1(NuVtx* v, NuColor* c) {
    GXPosition3s16(v->x, v->y, v->z);
    GXColor3u8(100, 100, 100);
    GXColor4u8(c->r, c->g, c->b, c->a);
    GXTexCoord2s16(v->s, v->t);
}
static inline void nuEmitTriVtxFmt0(NuVtx* v, NuColor* c) {
    GXPosition3s16(v->x, v->y, v->z);
    GXColor3u8(c->r, c->g, c->b);
    GXColor4u8(0xff, 0xff, 0xff, 0xff);
    GXTexCoord2s16(v->s, v->t);
}
static inline void nuEmitRectVtx(s16 x, s16 y, s16 z, s16 s, s16 t) {
    GXPosition3s16(x, y, z);
    GXColor3u8(100, 100, 100);
    GXColor4u8(0xff, 0xff, 0xff, 0xff);
    GXTexCoord2s16(s, t);
}

extern GXRenderModeObj lbl_800C670C;
extern void fn_800161D0();
extern void fn_80016DE8(void);
extern void fn_80016F08(void);
extern void fn_800077A0(void);

/* init for the first (NTSC480IntDf) video mode: DEMOInit, 640x480 pan, identity matrices, 2D ortho and lights */
void fn_8000C0B8(void) {
    NuSysStateView* st = (NuSysStateView*)&lbl_800F30C0;

    fn_8000BF24();
    st->rmCopy = GXNtsc480IntDf;
    st->rmCopy2 = lbl_800C670C;
    st->rmode = &st->rmCopy;
    fn_8000BA98(st->rmode, 10);
    GXSetDispCopyGamma(0);
    VIConfigurePan(32, 0, 576, 480);
    VIFlush();
    fn_80016DE8();
    fn_80016F08();
    PSMTXIdentity(&st->lbl_801BCA94);
    PSMTXIdentity(&st->lbl_800F31F4);
    PSMTXIdentity(&st->lbl_800F3274);
    C_MTXOrtho(lbl_8006A8F0, lbl_8006A8F4, lbl_8006A8F0, lbl_8006A8F8, lbl_8006A8C0, lbl_8006A8FC, st->lbl_800F3234);
    fn_8000BD10();
    st->lbl_800F30DC = lbl_800BDE00;
    fn_80010910();
    fn_800077A0();
}

/* same as fn_8000C0B8 but selects the second video mode copy (lbl_800C670C) */
void fn_8000C298(void) {
    NuSysStateView* st = (NuSysStateView*)&lbl_800F30C0;

    fn_8000BF24();
    st->rmCopy = GXNtsc480IntDf;
    st->rmCopy2 = lbl_800C670C;
    st->rmode = &st->rmCopy2;
    fn_8000BA98(st->rmode, 10);
    GXSetDispCopyGamma(0);
    VIConfigurePan(32, 0, 576, 480);
    VIFlush();
    fn_80016DE8();
    fn_80016F08();
    PSMTXIdentity(&st->lbl_801BCA94);
    PSMTXIdentity(&st->lbl_800F31F4);
    PSMTXIdentity(&st->lbl_800F3274);
    C_MTXOrtho(lbl_8006A8F0, lbl_8006A8F4, lbl_8006A8F0, lbl_8006A8F8, lbl_8006A8C0, lbl_8006A8FC, st->lbl_800F3234);
    fn_8000BD10();
    st->lbl_800F30DC = lbl_800BDE00;
    fn_80010910();
    fn_800077A0();
}

/* nusys init: reset state, check the heap, then identity matrices, 2D ortho, lights, texture cache */
void GCNIS_nuGfxInit_relocate(void) {
    NuSysStateView* st = (NuSysStateView*)&lbl_800F30C0;

    fn_8000BF24();
    OSSetCurrentHeap(st->heap0);
    if (OSCheckHeap(st->heap0) == -1) {
        fn_800161D0(0, "nusys.c", 0x18ab, "Heap Error", 0, 0, 0);
    }
    if (st->heap4 != st->heap0) {
        fn_800161D0(0, "nusys.c", 0x18ac, "Break! hCurrentHeap", 0, 0, 0);
    }
    PSMTXIdentity(&st->lbl_801BCA94);
    PSMTXIdentity(&st->lbl_800F31F4);
    PSMTXIdentity(&st->lbl_800F3274);
    C_MTXOrtho(lbl_8006A8F0, lbl_8006A8F4, lbl_8006A8F0, lbl_8006A8F8, lbl_8006A8C0, lbl_8006A8FC, st->lbl_800F3234);
    fn_8000BD10();
    st->lbl_800F30DC = lbl_800BDE00;
    fn_80010910();
    fn_800077A0();
}

int nuContInit(void) {
    fn_80017528();
    return 0;
}

void nuGfxFuncExit(void) {
    lbl_801BCAD8 = 0;
}

void nuGfxFuncSet(void(*arg0)(s32)) {
    lbl_801BCAD8 = 1;
    while (lbl_801BCAD8 != 0) {
        arg0(0);
    }
}

void fn_8000C61C(u32* src, u32* dst) {
    dst[0x0] = src[0x0];
    dst[0x1] = src[0x4];
    dst[0x2] = src[0x8];
    dst[0x3] = src[0xc];
    dst[0x4] = src[0x1];
    dst[0x5] = src[0x5];
    dst[0x6] = src[0x9];
    dst[0x7] = src[0xd];
    dst[0x8] = src[0x2];
    dst[0x9] = src[0x6];
    dst[0xa] = src[0xa];
    dst[0xb] = src[0xe];
    dst[0xc] = src[0x3];
    dst[0xd] = src[0x7];
    dst[0xe] = src[0xb];
    dst[0xf] = src[0xf];
    return;
}

void fn_8000C618(int* arg0, int* arg1) {
    return;
}

//void fn_8000c61c(int *arg0,int *arg1)

int fn_8000CA60(void) {
    u32 uVar1;
    u32 uVar2;
    u8 bVar3;
    u8 bVar4;
    int iVar5;

    uVar2 = lbl_800F3FA0 >> 2;
    uVar1 = lbl_800F3FA4 >> 2;
    if ((uVar2 == 0) && (uVar1 == 0)) {
        return 0;
    }
    iVar5 = (*(u16*)(lbl_800F3E04 + 2) & 0xfff) + 1;
    if (iVar5 == 1) {
        iVar5 = (lbl_800F3FA8 - lbl_800F3FA0 >> 2) + 1;
    }
    bVar4 = *((u8*)lbl_800F3E78[lbl_800F3E74] + 1) >> 3 & 3;
    bVar3 = *((u8*)lbl_800F3E78[lbl_800F3E74] + 1) >> 5;
    if ((bVar4 == 1) && (bVar3 == 2)) {
        return uVar2 + uVar1 * iVar5;
    }
    if ((bVar4 == 0) && (bVar3 == 2)) {
        return uVar2 + uVar1 * iVar5;
    }
    if ((bVar4 == 0) && (bVar3 == 4)) {
        return uVar2 + uVar1 * iVar5;
    }
    if ((bVar4 == 0) && (bVar3 == 3)) {
        return uVar2 + uVar1 * iVar5;
    }
    if ((bVar4 == 1) && (bVar3 == 4)) {
        return uVar2 + uVar1 * iVar5;
    }
    if ((bVar4 == 1) && (bVar3 == 3)) {
        return uVar2 + uVar1 * iVar5;
    }
    if ((bVar4 == 2) && (bVar3 == 3)) {
        return (uVar2 + uVar1 * iVar5) * 2;
    }
    if ((bVar4 == 2) && (bVar3 == 0)) {
        return (uVar2 + uVar1 * iVar5) * 2;
    }
    if ((bVar4 == 3) && (bVar3 == 0)) {
        return (uVar2 + uVar1 * iVar5) * 2;
    }
    return 0;
}

//int fn_8000ca60(void)

extern f32 lbl_8006A8C8;

static inline void nuMtxTranspose(f32 dst[4][4], f32 src[4][4]) {
    dst[0][0] = src[0][0]; dst[0][1] = src[1][0]; dst[0][2] = src[2][0]; dst[0][3] = src[3][0];
    dst[1][0] = src[0][1]; dst[1][1] = src[1][1]; dst[1][2] = src[2][1]; dst[1][3] = src[3][1];
    dst[2][0] = src[0][2]; dst[2][1] = src[1][2]; dst[2][2] = src[2][2]; dst[2][3] = src[3][2];
    dst[3][0] = src[0][3]; dst[3][1] = src[1][3]; dst[3][2] = src[2][3]; dst[3][3] = src[3][3];
}

/* Copied 8 bytes at a time (as raw f64 pairs, not field-by-field) -
 * confirmed against target asm: MWCC never auto-coalesces 16 separate
 * float assignments into lfd/stfd pairs on its own (verified via an
 * isolated standalone compile), but target's G_MTX copy of this exact
 * matrix uses lfd/stfd throughout. */
static inline void nuMtxCopy(f32 dst[4][4], f32 src[4][4]) {
    ((f64*)dst)[0] = ((f64*)src)[0];
    ((f64*)dst)[1] = ((f64*)src)[1];
    ((f64*)dst)[2] = ((f64*)src)[2];
    ((f64*)dst)[3] = ((f64*)src)[3];
    ((f64*)dst)[4] = ((f64*)src)[4];
    ((f64*)dst)[5] = ((f64*)src)[5];
    ((f64*)dst)[6] = ((f64*)src)[6];
    ((f64*)dst)[7] = ((f64*)src)[7];
}

/* half/quarter/refW/refH are passed in from the caller's top-level locals
 * (see fn_8000CBEC) rather than written as literals here - confirmed via
 * target asm that these 4 constants (0.5f/0.25f/320.0f/240.0f, at
 * lbl_8006A8B4/D8/DC/E0) are loaded ONCE in the function prologue and kept
 * live in registers across every case that reaches them (G_MOVEMEM,
 * G_MTX, G_FILLRECT, G_TEXRECT - this helper is inlined into 3 of those),
 * instead of being re-materialized fresh at each inline site. */
static inline void nuSetViewportFromMovePtr(u32* scissorObjPtr, f32 half, f32 quarter, f32 refW, f32 refH) {
    if (lbl_800F31F0 != 0) {
        short* p = lbl_800F31F0;
        f32 scaleX = (f32)lbl_800F3FD0->wd / refW;
        f32 scaleY = (f32)lbl_800F3FD0->ht / refH;
        f32 dx = (f32)(s16)(p[4] - p[0]);
        f32 dy = (f32)(s16)(p[5] - p[1]);
        f32 x0 = (f32)(s16)p[0];
        f32 y0 = (f32)(s16)p[1];
        GXSetViewport(quarter * dx * scaleX, quarter * dy * scaleY,
            half * x0 * scaleX, half * y0 * scaleY,
            0.0f, 1.0f);
        fn_80007D34(lbl_800F31F0, scissorObjPtr);
    }
}

//the big microcode handler
/* G_MOVEMEM lookat: transform the two (signed-byte) light directions by the current modelview and load
 * them as a 2-row texgen matrix for environment mapping */
extern f32 lbl_8006A900;
extern f32 lbl_8006A8B4;
extern f64 lbl_8006A908;

#pragma fp_contract off
void fn_8000C6A0(u32* arg0) {
    NuSysStateView* st = (NuSysStateView*)&lbl_800F30C0;
    f32 mtxB[4][4];
    f32 tm[4][4];
    f32 mtxA[4][4];
    u32 l0;
    u32 l1;
    f32 x0, y0, z0;
    f32 x1, y1, z1;

    if (arg0 != 0) {
        guMtxL2F(mtxA, (Mtx*)((u8*)st->lbl_800F3338 + st->lbl_800F3DB8 * 0x40));
        nuMtxTranspose(mtxB, mtxA);
        PSMTXConcat(st->lbl_801BCA94, (Mtx*)mtxB, (Mtx*)mtxB);
        l0 = arg0[1];
        if ((l0 >> 28) != 8) {
            l0 = (l0 & 0xffffff) + st->lbl_800F3DBC[(l0 >> 24) & 0xf] | 0x80000000;
        }
        x0 = ((s8*)l0)[8] * lbl_8006A900;
        y0 = ((s8*)l0)[9] * lbl_8006A900;
        z0 = ((s8*)l0)[10] * lbl_8006A900;
        tm[0][0] = mtxB[0][0] * x0 + mtxB[0][1] * y0 + mtxB[0][2] * z0;
        tm[0][1] = mtxB[1][0] * x0 + mtxB[1][1] * y0 + mtxB[1][2] * z0;
        tm[0][2] = mtxB[2][0] * x0 + mtxB[2][1] * y0 + mtxB[2][2] * z0;
        tm[0][3] = lbl_8006A8B4;
        l1 = arg0[3];
        if ((l1 >> 28) != 8) {
            l1 = (l1 & 0xffffff) + st->lbl_800F3DBC[(l1 >> 24) & 0xf] | 0x80000000;
        }
        x1 = ((s8*)l1)[8] * lbl_8006A900;
        y1 = ((s8*)l1)[9] * lbl_8006A900;
        z1 = ((s8*)l1)[10] * lbl_8006A900;
        tm[1][0] = mtxB[0][0] * x1 + mtxB[0][1] * y1 + mtxB[0][2] * z1;
        tm[1][1] = mtxB[1][0] * x1 + mtxB[1][1] * y1 + mtxB[1][2] * z1;
        tm[1][2] = mtxB[2][0] * x1 + mtxB[2][1] * y1 + mtxB[2][2] * z1;
        tm[1][3] = lbl_8006A8B4;
        tm[0][0] *= lbl_8006A908;
        tm[0][1] *= lbl_8006A908;
        tm[0][2] *= lbl_8006A908;
        tm[1][0] *= lbl_8006A908;
        tm[1][1] *= lbl_8006A908;
        tm[1][2] *= lbl_8006A908;
        GXLoadTexMtxImm(tm, 36, 1);
    }
}
#pragma fp_contract reset

void fn_8000CBEC(u32* arg0) {
    u8 bVar2;
    u32* puVar50;

    /* 0x00-0x07 cluster locals */
    int iVar23, iVar39, iVar45;
    NuVtx* puVar41, * puVar37, * puVar42, * puVar47, * puVar48, * puVar36;
    u32 uVar19, uVar51;
    u8* puVar25, * puVar29;

    /* CORRECTION to an earlier assumption in this file's history: target's
     * real prologue (before the first case dispatch) DOES unconditionally
     * compute and stack-cache ~20 values every single call - confirmed by
     * tracing every store in the prologue forward to its one/few read
     * site(s) elsewhere in the function. The four below are the clearest,
     * highest-confidence subset: verified by dumping the actual rodata
     * bytes at lbl_8006A8B4/D8/DC/E0 (0x3f000000/0x3e800000/0x43a00000/
     * 0x43700000 = 0.5f/0.25f/320.0f/240.0f) and tracing their reads to
     * nuSetViewportFromMovePtr's body (inlined into G_MOVEMEM, G_FILLRECT,
     * G_TEXRECT) plus G_MTX's own two direct *0.5f uses. Declared here,
     * in this order, so they get hoisted the same way target's does
     * instead of being re-materialized at each of the 4 use sites. */
    f32 half = 0.5f;
    f32 quarter = 0.25f;
    f32 refW = 320.0f;
    f32 refH = 240.0f;
    f32 sentinelLo = 65534.0f;   /* G_MOVEWORD subop 8 degenerate-range fallback */
    f32 sentinelHi = 65535.0f;   /* ditto */
    f32 lightScale = 100000000.0f; /* G_MOVEMEM subop 0xa light-position scale */
    u32* otherModeLParam = &lbl_800BDE00[2];
    u32* combineParam = &lbl_800BDE00[4];

    /* true stack locals used as staging/alias buffers across several
     * cases (GXSetTevKColor calls, G_SETCIMG's local_ac). Matches the
     * original function's init block - see annotated reference.
     *
     * The rest of the Ghidra-style pointer aliases that used to sit here
     * (local_dc, local_cc, local_a4, ...) are still gone pending the same
     * verification the four above got - see comment above. Don't assume
     * they were wrongly removed without re-checking each one the same way. */
    GXColor local_41c;
    u32* puVar16; /* set from lbl_800F31EC at top of each loop iteration */

    do {
        puVar16 = lbl_800F31EC;
        bVar2 = *(u8*)arg0;
        puVar50 = arg0;

        /* ---- 0x00-0x07 cluster (confirmed opcode identities) ----
         * Real switch on purpose - MWCC lowers a switch with this sparse
         * a case distribution into a binary-search compare tree, same
         * shape as the if/else cascade the decompiler showed us. Only
         * opcodes that had a DISTINCT comparison in the disassembly get
         * a case label here - G_CULLDL/G_BRANCH_Z fell through the whole
         * original cascade with no comparison isolating them at all, so
         * they're deliberately left OUT of the switch (relying on
         * "no case matched" behavior) rather than given an empty case -
         * an empty case would feed the compiler a different value set
         * than the original had, and could change the lowering shape. */
         /* ---- FULL OPCODE SCAFFOLD ----
          * Every case below had a DISTINCT comparison isolating it in the
          * original disassembly (confirmed during opcode-table tracing
          * earlier this session). Opcodes NOT listed here fell through
          * the entire original cascade with no comparison ever isolating
          * them - they're deliberately OMITTED from the switch rather
          * than given an empty case, so the compiler sees the same value
          * set the original did. Omitted (confirmed silent no-ops):
          *   G_CULLDL (0x03), G_BRANCH_Z (0x04), G_DMA_IO (0xD6),
          *   G_RDPHALF_1 (0xE1), G_RDPSetOtherMode (0xEF), G_SETZIMG (0xFE)
          * Also never referenced at all (no branch, no fallthrough note -
          * genuinely absent from the whole cascade): G_QUAD (0x07),
          * G_LINE3D (0x08), G_SPECIAL_1/2/3 (0xD3-D5), G_RDPLOADSYNC
          * through G_SETCONVERT (0xE6-0xEC, except G_SETSCISSOR at 0xED).
          *
          * Bodies filled in so far: G_NOOP, G_ENDDL, G_VTX, G_MODIFYVTX.
          * G_TRI1/G_TRI2 have setup done, vertex-push TODO (see earlier
          * message re: transcription risk on the GXWGFifo blocks).
          * Everything else is a TODO stub - fill in cluster by cluster.
          */
        switch (bVar2) {
        case G_MOVEWORD: {
            u8 subop = *(u8*)((int)arg0 + 1);
            switch (subop) {
            case 0x08:
                lbl_800F31E8 = (float)(int)(short)(arg0[1] >> 0x10);
                lbl_800BDDC0.field20 = (float)(int)(short)arg0[1];
                if (lbl_800F31E8 == lbl_800BDDC0.field20) {
                    lbl_800F31E8 = sentinelLo;
                    lbl_800BDDC0.field20 = sentinelHi;
                }
                fn_8000824C(lbl_800F3FC8);
                break;
            case 0x02:
                lbl_800F30D4 = arg0[1] / 20;
                fn_8000824C(lbl_800F3FC8);
                if (arg0[1] / 20 < 5) {
                    GXSetChanAmbColor(0, *(GXColor*)((u8*)&lbl_800BDDC0 + 4 + (arg0[1] / 20) * 4));
                }
                break;
            case 0x06:
                lbl_800F3DBC[(int)(u32) * (u16*)((int)arg0 + 2) >> 2] = arg0[1];
                break;
            }
            break;
        }

        case G_DL: {
            u8 subop = *(u8*)((int)arg0 + 1);
            switch (subop) {
                case 0: {
                    u32 target = arg0[1];
                    if (target >> 0x1c != 8) {
                        target = (target & 0xffffff) +
                            lbl_800F3DBC[target >> 0x18 & 0xf] | 0x80000000;
                    }
                    fn_8000CBEC((u32*)target);
                    break;
                }
                case 1: {
                    u32 target = arg0[1];
                    if (target >> 0x1c != 8) {
                        target = (target & 0xffffff) +
                            lbl_800F3DBC[target >> 0x18 & 0xf] | 0x80000000;
                    }
                    puVar50 = (u32*)(target - 8);
                    break;
                }
            }
            break;
        }

        case G_MOVEMEM: {
            u8 subop = *(u8*)((int)arg0 + 3);
            switch (subop) {
            case 0xe: {
                Mtx* tgt = (Mtx*)((void**)arg0)[1];
                f32 mtxSrc[4][4], mtxDst[4][4];
                u8 auStack_19c[48];
                if ((u32)tgt >> 0x1c != 8) {
                    tgt = (Mtx*)(((u32)tgt & 0xffffff) + lbl_800F3DBC[(u32)tgt >> 0x18 & 0xf] | 0x80000000);
                }
                guMtxL2F(mtxSrc, tgt);
                nuMtxTranspose(mtxDst, mtxSrc);
                GXSetProjection((Mtx44*)mtxDst, 0.0f != mtxSrc[3][3]);
                PSMTXIdentity((Mtx*)mtxDst);
                GXLoadPosMtxImm((Mtx*)mtxDst, 0);
                PSMTXInverse((Mtx*)mtxDst, auStack_19c);
                PSMTXTranspose(auStack_19c, auStack_19c);
                GXLoadNrmMtxImm(auStack_19c, 0);
                puVar50 = arg0 + 2;
                break;
            }
            case 0xa: {
                u32 lightPtr = arg0[1];
                s32 idx;
                if (lightPtr >> 0x1c != 8) {
                    lightPtr = (lightPtr & 0xffffff) +
                        lbl_800F3DBC[lightPtr >> 0x18 & 0xf] | 0x80000000;
                }
                /* local_c0 = 0x55555556, the standard magic constant for
                 * signed division by 3 - write the plain division and
                 * trust MWCC's strength reduction to reproduce the
                 * multiply-shift, per the same philosophy used for the
                 * /12 case in G_MOVEWORD */
                idx = ((s32)(*(u8*)((int)arg0 + 2)) - 3) / 3;
                if (idx == -1) {
                    puVar50 = arg0 + 2;
                    lbl_800F30D0 = (u32)arg0;
                }
                else if (idx >= 1 && idx <= 5) {
                    lbl_800BDDC0.lightColors[idx][0] = *(u8*)(lightPtr + 4);
                    lbl_800BDDC0.lightColors[idx][1] = *(u8*)(lightPtr + 5);
                    lbl_800BDDC0.lightColors[idx][2] = *(u8*)(lightPtr + 6);
                    lbl_800BDDC0.lightColors[idx][3] = 0xff;
                    if (idx <= 4) {
                        u8* lightObj = (u8*)lbl_800F30E8 + (idx - 1) * 0x40;
                        /* volatile forces MWCC to fully materialize the
                         * transposed matrix (16 discrete float stores) the
                         * same way target's build does, rather than proving
                         * only the 9 fields GXInitLightPos reads are live
                         * and folding the rest away. Target's asm shows the
                         * full 16-store materialization even though only 9
                         * fields are ever read, so *something* in the
                         * original defeated MWCC's dead-store elimination
                         * here - this reproduces that byte-for-byte, but
                         * the real structural cause (a non-stack matrix?
                         * a call boundary we're missing?) is still unknown. */
                        volatile f32 mtxSrc[4][4], mtxDst[4][4];
                        f32 dR, dG, dB;
                        GXInitLightColor((GXLightObj*)lightObj, *(GXColor*)lbl_800BDDC0.lightColors[idx]);
                        /* signed-char -> float bias-trick conversions -
                         * trust MWCC to reproduce the CONCAT44/XOR pattern
                         * from these plain casts, same as elsewhere */
                        dB = (f32)(s32)(s8) * (char*)(lightPtr + 8);
                        dG = (f32)(s32)(s8) * (char*)(lightPtr + 9);
                        dR = (f32)(s32)(s8) * (char*)(lightPtr + 10);
                        /* FLAGGED: original Ghidra shows this guMtxL2F
                         * call with 5 args including two that look like
                         * leftover FPR values (CONCAT44(...), DAT_...) -
                         * almost certainly a decompiler artifact, same
                         * class of issue as fn_8000C61C above. Using the
                         * sane 2-arg form matching every other guMtxL2F
                         * call in this file - verify against real
                         * disassembly before trusting. */
                        guMtxL2F((f32(*)[4])mtxSrc, (Mtx*)((u8*)lbl_800F3338 + lbl_800F3DB8 * 0x40));
                        nuMtxTranspose((f32(*)[4])mtxDst, (f32(*)[4])mtxSrc);
                        /* FLAGGED: GXInitLightPos reconstructed with obj
                         * first per real GX API - Ghidra showed obj as
                         * the last arg, same reordering artifact class */
                        GXInitLightPos((GXLightObj*)lightObj,
                            lightScale * (mtxDst[2][0] * dR + mtxDst[0][0] * dB + mtxDst[1][0] * dG),
                            lightScale * (mtxDst[2][1] * dR + mtxDst[0][1] * dB + mtxDst[1][1] * dG),
                            lightScale * (mtxDst[2][2] * dR + mtxDst[0][2] * dB + mtxDst[1][2] * dG));
                        DCFlushRange(lightObj, 0x40);
                        {
                            //bit-shifting exists...
                            u32 mask;
                            switch (idx) {
                            case 1:
                                mask = 1;
                                break;
                            case 2:
                                mask = 2;
                                break;
                            case 3:
                                mask = 4;
                                break;
                            default:
                                mask = 8;
                                break;
                            }
                            GXLoadLightObjImm((GXLightObj*)lightObj, (GXLightID)mask);
                        }
                    }
                    if (lbl_800F30D4 == (u32)(idx - 1)) {
                        GXSetChanAmbColor(0, *(GXColor*)lbl_800BDDC0.lightColors[idx]);
                    }
                }
                break;
            }
            case 0x8: {
                u32 tgt = arg0[1];
                if (tgt >> 0x1c != 8) {
                    tgt = (tgt & 0xffffff) + lbl_800F3DBC[tgt >> 0x18 & 0xf] | 0x80000000;
                }
                lbl_800F31F0 = (short*)tgt;
                nuSetViewportFromMovePtr(puVar16, half, quarter, refW, refH);
                break;
            }
        }
            break;
        }

        case G_MTX: {
            f32 auStack_25c[4][4];
            f32 auStack_35c[4][4];
            f32 auStack_31c[4][4];
            f32 auStack_4ac[4][4];
            f32 auStack_46c[4][4];
            Mtx* mtx = (Mtx*)arg0[1];
            if ((u32)mtx >> 0x1c != 8) {
                mtx = (Mtx*)(((u32)mtx & 0xffffff) +
                    lbl_800F3DBC[(u32)mtx >> 0x18 & 0xf] | 0x80000000);
            }
            guMtxL2F(auStack_25c, mtx);
            iVar23 = lbl_800F3DB8;
            bVar2 = *(u8*)((int)arg0 + 3);
            if ((bVar2 & 4) == 0) {
                if ((bVar2 & 1) == 0) {
                    lbl_800F3DB8 += 1;
                }
                if ((*(u8*)((int)arg0 + 3) & 2) == 0) {
                    guMtxCatL(mtx, (Mtx*)lbl_800F3338 + iVar23 * 0x40,
                        (Mtx*)lbl_800F3338 + lbl_800F3DB8 * 0x40);
                }
                else {
                    nuMtxCopy((f32(*)[4])lbl_800F3B38, (f32(*)[4])mtx->m);
                }
                DCFlushRange((u8*)lbl_800F3338 + lbl_800F3DB8 * 0x40, 0x40);
            }
            else {
                if ((bVar2 & 2) != 0) {
                    PSMTXIdentity((Mtx*)lbl_800F32B4);
                    PSMTXIdentity(&lbl_801BCA94);
                    PSMTXIdentity(&lbl_800F31F4);
                    guMtxIdent(lbl_800F3B78);
                }
                /* Ghidra mislabeled this as a fresh "local_220" - it's
                 * really a re-read of auStack_25c[3][3], the guMtxL2F
                 * output from the top of this case (confirmed via target
                 * asm: guMtxL2F writes 884(r1), this read is 944(r1) =
                 * +60 = row 3 col 3 of that same 4x4 matrix). */
                if (0.0f == auStack_25c[3][3]) {
                    nuMtxCopy((f32(*)[4])lbl_800F3B38, (f32(*)[4])mtx->m);
                }
                else if ((*(u8*)((int)arg0 + 3) & 2) == 0) {
                    f32 mtxA[4][4];
                    f32 mtxDst[4][4];
                    guMtxL2F(mtxA, mtx);
                    nuMtxTranspose(mtxDst, mtxA);
                    PSMTXConcat(&lbl_801BCA94, (Mtx*)mtxDst, &lbl_801BCA94);
                }
                else {
                    guMtxCatL(lbl_800F3B78, mtx, lbl_800F3B78);
                }
                guMtxL2F(auStack_35c, lbl_800F3B78);
                guMtxL2F(auStack_31c, lbl_800F3B38);
                guMtxCatF(auStack_31c, auStack_35c, auStack_31c);
                /* fn_8000C61C(u32* src, u32* dst) transposes a 4x4 matrix
                 * one u32 (not byte) at a time - a bit-preserving integer
                 * shuffle that skips the FP unit entirely. Confirmed
                 * against target asm: this call site and the one below
                 * both pass full 64-byte f32[4][4] buffers. */
                fn_8000C61C((u32*)auStack_31c, (u32*)lbl_800F32B4);
                if (0.0f == lbl_800F32F0) {
                    lbl_800F32DC = (1.0f + lbl_800F32DC) * half;
                    lbl_800F32E0 *= half;
                }
            }
            guMtxL2F(auStack_4ac, (Mtx*)lbl_800F3338 + lbl_800F3DB8 * 0x40);
            fn_8000C61C((u32*)auStack_4ac, (u32*)lbl_800F32F4);
            PSMTXInverse(lbl_800F32F4, auStack_46c);
            PSMTXTranspose(auStack_46c, auStack_46c);
            GXLoadNrmMtxImm(auStack_46c, 0);
            PSMTXConcat(&lbl_801BCA94, (Mtx*)lbl_800F32F4, (Mtx*)lbl_800F32F4);
            PSMTXConcat(&lbl_800F31F4, (Mtx*)lbl_800F32F4, (Mtx*)lbl_800F32F4);
            GXLoadPosMtxImm((Mtx*)lbl_800F32F4, 0);
            fn_8000C6A0((void*)lbl_800F30D0);
            GXSetProjection((Mtx44*)lbl_800F32B4, 0.0f != lbl_800F32F0);
            break;
        }

        case G_POPMTX: {
            f32 popMtxSrc[4][4];
            GC_Mtx auStack_3d0;
            lbl_800F3DB8 -= 1;
            guMtxL2F(popMtxSrc, (Mtx*)((u8*)lbl_800F3338 + lbl_800F3DB8 * 0x40));
            nuMtxTranspose(lbl_800F32F4, popMtxSrc);
            PSMTXInverse(lbl_800F32F4, auStack_3d0);
            PSMTXTranspose(auStack_3d0, auStack_3d0);
            GXLoadNrmMtxImm(auStack_3d0, 0);
            PSMTXConcat(&lbl_801BCA94, lbl_800F32F4, lbl_800F32F4);
            PSMTXConcat(&lbl_800F31F4, lbl_800F32F4, lbl_800F32F4);
            GXLoadPosMtxImm(lbl_800F32F4, 0);
            break;
        }

        case G_MODIFYVTX:
            iVar23 = (int)(u32) * (u16*)((int)arg0 + 2) / 2;
            if (*(s8*)((int)arg0 + 1) == 0x18) {
                NuVtx* vtx = nuVtxAt(iVar23 * 0x10);
                vtx->x = *(u16*)(arg0 + 1);
                vtx->y = *(u16*)((int)arg0 + 6);
            }
            break;

        case G_VTX:
            puVar25 = (u8*)arg0[1];
            uVar19 = *arg0 >> 0xc & 0xff;
            puVar29 = (u8*)(lbl_800F3BB8 +
                (((u32) * (u8*)((int)arg0 + 3) >> 1) - uVar19));
            if ((u32)puVar25 >> 0x1c != 8) {
                puVar25 = (u8*)(((u32)puVar25 & 0xffffff) +
                    lbl_800F3DBC[(u32)puVar25 >> 0x18 & 0xf] | 0x80000000);
            }
            uVar51 = uVar19 << 4;
            if ((s32)uVar51 <= 0) {
                break;
            }
            uVar19 = uVar51 >> 3;
            for (; uVar19 != 0; uVar19--) {
                puVar29[0] = puVar25[0];
                puVar29[1] = puVar25[1];
                puVar29[2] = puVar25[2];
                puVar29[3] = puVar25[3];
                puVar29[4] = puVar25[4];
                puVar29[5] = puVar25[5];
                puVar29[6] = puVar25[6];
                puVar29[7] = puVar25[7];
                puVar25 += 8;
                puVar29 += 8;
            }
            uVar51 &= 7;
            for (; uVar51 != 0; uVar51--) {
                *puVar29++ = *puVar25++;
            }
            break;

        case G_TRI2:
            fn_80010628(lbl_800F3E74, 0);
            lbl_800F3E00 += 1;
            puVar41 = nuVtxAt(((int)(u32) * (u8*)((int)arg0 + 1) >> 1) * 0x10);
            puVar37 = nuVtxAt(((int)(u32) * (u8*)((int)arg0 + 2) >> 1) * 0x10);
            puVar42 = nuVtxAt(((int)(u32) * (u8*)((int)arg0 + 3) >> 1) * 0x10);
            puVar47 = nuVtxAt(((int)(u32) * (u8*)((int)arg0 + 5) >> 1) * 0x10);
            puVar48 = nuVtxAt(((int)(u32) * (u8*)((int)arg0 + 6) >> 1) * 0x10);
            puVar36 = nuVtxAt(((int)(u32) * (u8*)((int)arg0 + 7) >> 1) * 0x10);
            if ((lbl_800F3FC8 & 0x20000) == 0) {
                GXBegin(GX_TRIANGLES, GX_VTXFMT1, 6);
                if ((lbl_800F3FC8 & 0x200000) == 0) {
                    /* two flat-shaded triangles: (23,45,39) colored from
                     * vertex 23; (11,13,12) colored from vertex 11 */
                    NuColor colorSrc1 = *(NuColor*)&puVar41->r;
                    NuColor colorSrc2 = *(NuColor*)&puVar47->r;
                    nuEmitTriVtxFmt1(puVar41, &colorSrc1);
                    nuEmitTriVtxFmt1(puVar42, &colorSrc1);
                    nuEmitTriVtxFmt1(puVar37, &colorSrc1);
                    nuEmitTriVtxFmt1(puVar47, &colorSrc2);
                    nuEmitTriVtxFmt1(puVar36, &colorSrc2);
                    nuEmitTriVtxFmt1(puVar48, &colorSrc2);
                }
                else {
                    /* per-vertex color, all 6 verts computed fresh */
                    nuEmitTriVtxFmt1(puVar41, (NuColor*)&puVar41->r);
                    nuEmitTriVtxFmt1(puVar42, (NuColor*)&puVar42->r);
                    nuEmitTriVtxFmt1(puVar37, (NuColor*)&puVar37->r);
                    nuEmitTriVtxFmt1(puVar47, (NuColor*)&puVar47->r);
                    nuEmitTriVtxFmt1(puVar36, (NuColor*)&puVar36->r);
                    nuEmitTriVtxFmt1(puVar48, (NuColor*)&puVar48->r);
                }
            }
            else {
                GXBegin(GX_TRIANGLES, GX_VTXFMT0, 6);
                if ((lbl_800F3FC8 & 0x200000) == 0) {
                    NuColor colorSrc1 = *(NuColor*)&puVar41->r;
                    NuColor colorSrc2 = *(NuColor*)&puVar47->r;
                    nuEmitTriVtxFmt0(puVar41, &colorSrc1);
                    nuEmitTriVtxFmt0(puVar42, &colorSrc1);
                    nuEmitTriVtxFmt0(puVar37, &colorSrc1);
                    nuEmitTriVtxFmt0(puVar47, &colorSrc2);
                    nuEmitTriVtxFmt0(puVar36, &colorSrc2);
                    nuEmitTriVtxFmt0(puVar48, &colorSrc2);
                }
                else {
                    nuEmitTriVtxFmt0(puVar41, (NuColor*)&puVar41->r);
                    nuEmitTriVtxFmt0(puVar42, (NuColor*)&puVar42->r);
                    nuEmitTriVtxFmt0(puVar37, (NuColor*)&puVar37->r);
                    nuEmitTriVtxFmt0(puVar47, (NuColor*)&puVar47->r);
                    nuEmitTriVtxFmt0(puVar36, (NuColor*)&puVar36->r);
                    nuEmitTriVtxFmt0(puVar48, (NuColor*)&puVar48->r);
                }
            }
            break;

        case G_TRI1:
            fn_80010628(lbl_800F3E74, 0);
            lbl_800F3DFC += 1;
            puVar48 = nuVtxAt(((int)(u32) * (u8*)((int)arg0 + 1) >> 1) * 0x10);
            puVar37 = nuVtxAt(((int)(u32) * (u8*)((int)arg0 + 2) >> 1) * 0x10);
            puVar42 = nuVtxAt(((int)(u32) * (u8*)((int)arg0 + 3) >> 1) * 0x10);
            if ((lbl_800F3FC8 & 0x20000) == 0) {
                GXBegin(GX_TRIANGLES, GX_VTXFMT1, 3);
                if ((lbl_800F3FC8 & 0x200000) == 0) {
                    /* flat-shaded: color computed once from vertex 1
                     * (puVar48), reused for all 3 vertices */
                    NuColor colorSrc = *(NuColor*)&puVar48->r;
                    nuEmitTriVtxFmt1(puVar48, &colorSrc);
                    nuEmitTriVtxFmt1(puVar42, &colorSrc);
                    nuEmitTriVtxFmt1(puVar37, &colorSrc);
                }
                else {
                    /* per-vertex color, computed fresh each time */
                    nuEmitTriVtxFmt1(puVar48, (NuColor*)&puVar48->r);
                    nuEmitTriVtxFmt1(puVar42, (NuColor*)&puVar42->r);
                    nuEmitTriVtxFmt1(puVar37, (NuColor*)&puVar37->r);
                }
            }
            else {
                GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
                if ((lbl_800F3FC8 & 0x200000) == 0) {
                    /* flat-shaded: no normal slot in this format, 3-comp
                     * color reused across all 3 vertices, second color
                     * slot forced opaque white */
                    NuColor colorSrc = *(NuColor*)&puVar48->r;
                    nuEmitTriVtxFmt0(puVar48, &colorSrc);
                    nuEmitTriVtxFmt0(puVar42, &colorSrc);
                    nuEmitTriVtxFmt0(puVar37, &colorSrc);
                }
                else {
                    /* per-vertex, 3-comp color, second color slot forced
                     * opaque white */
                    nuEmitTriVtxFmt0(puVar48, (NuColor*)&puVar48->r);
                    nuEmitTriVtxFmt0(puVar42, (NuColor*)&puVar42->r);
                    nuEmitTriVtxFmt0(puVar37, (NuColor*)&puVar37->r);
                }
            }
            break;

        case G_GEOMETRYMODE:
            lbl_800F3FC8 = lbl_800F3FC8 & (*arg0 & 0xffffff);
            lbl_800F3FC8 = arg0[1] | lbl_800F3FC8;
            fn_8000824C(lbl_800F3FC8);
            break;

        case G_TEXTURE: {
            u8* dst;
            void** slot;
            lbl_800F3E74 = *(u8*)((int)arg0 + 2) & 7;
            slot = &((void**)lbl_800F3EB8)[lbl_800F3E74];
            *slot = lbl_800F3F58 + lbl_800F3E74 * 8;
            dst = *slot;
            dst[0] = *(u8*)arg0;
            dst[1] = *(u8*)((int)arg0 + 1);
            dst[2] = *(u8*)((int)arg0 + 2);
            dst[3] = *(u8*)((int)arg0 + 3);
            dst[4] = *(u8*)(arg0 + 1);
            dst[5] = *(u8*)((int)arg0 + 5);
            dst[6] = *(u8*)((int)arg0 + 6);
            dst[7] = *(u8*)((int)arg0 + 7);
            fn_800105C4(lbl_800F3E74, 0);
            break;
        }

        case G_SETOTHERMODE_L: {
            s32 len = (0x20 - (s8) * (u8*)((int)arg0 + 2)) - ((s8) * (u8*)((int)arg0 + 3) + 1);
            if (len == 3) {
                u32 texMode = lbl_800F30DC[1];
                switch (texMode) {
                case 0x200000:
                case 0x300000:
                    lbl_800F30E0 = (u32)otherModeLParam;
                    break;
                case 0:
                case 0x100000:
                default:
                    lbl_800F30E0 = (u32)arg0;
                    break;
                }
                fn_800080D0((void*)lbl_800F30E0);
            }
            break;
        }

        case G_SETOTHERMODE_H: {
            s32 idx = (0x20 - (s8) * (u8*)((int)arg0 + 2)) - ((s8) * (u8*)((int)arg0 + 3) + 1);
            switch (idx) {
            case 6: break;
            case 7: break;
            case 8: break;
            case 9: break;
            case 10: break;
            case 11: break;
            case 13: break;
            case 15: break;
            case 16: break;
            case 17: break;
            case 18: break;
            case 19: break;

            case 20:
                lbl_800F30DC = arg0;
                break;

            case 12:
                lbl_800F3FC4 = arg0;
                if (arg0 != 0) {
                    u32 lodMode = arg0[1];
                    /* TODO: GXInitTexObjLOD parameter order below is
                     * reconstructed from general GX API knowledge,
                     * NOT verified against Ghidra's call (which
                     * showed obj as the 4th arg - almost certainly a
                     * decompiler FPR/GPR reordering artifact, same
                     * class of issue as the guMtxL2F call flagged in
                     * G_MOVEMEM). Verify against the real GX header
                     * before trusting this. */
                    if (lodMode == 0x2000 || lodMode == 0x3000) {
                        GXInitTexObjLOD(&lbl_800F3E10, 0.0f, 0.0f,
                            0.0f, GX_ENABLE, GX_ENABLE, GX_FALSE,
                            GX_LINEAR, GX_LINEAR);
                    }
                    else if (lodMode == 0) {
                        GXInitTexObjLOD(&lbl_800F3E10, 0.0f, 0.0f,
                            0.0f, GX_DISABLE, GX_DISABLE, GX_FALSE,
                            GX_LINEAR, GX_LINEAR);
                    }
                }
                GXLoadTexObj(&lbl_800F3E10, GX_TEXMAP0);
                break;

            case 14:
                lbl_800F30D8 = arg0;
                if (arg0[1] == 0xc000) {
                    for (;;) {
                        /* confirmed infinite loop in original -
                         * "WARNING: Do nothing block with infinite
                         * loop" per Ghidra */
                    }
                }
                break;
            }
            break;
        }

        case G_SETCOMBINE: {
            u32 texMode = lbl_800F30DC[1];
            switch (texMode) {
            case 0x200000:
            case 0x300000:
                lbl_800F30E4 = (u32)combineParam;
                break;
            case 0:
            case 0x100000:
            default:
                lbl_800F30E4 = (u32)arg0;
                break;
            }
            fn_80009898((void*)lbl_800F30E4);
            break;
        }

        case G_SETPRIMCOLOR:
            lbl_800BDDC0.primColor.r = *(u8*)(arg0 + 1);
            lbl_800BDDC0.primColor.g = *(u8*)((int)arg0 + 5);
            lbl_800BDDC0.primColor.b = *(u8*)((int)arg0 + 6);
            lbl_800BDDC0.primColor.a = *(u8*)((int)arg0 + 7);
            GXSetTevKColor(1, lbl_800BDDC0.primColor);
            break;

        case G_SETENVCOLOR:
            local_41c.r = *(u8*)(arg0 + 1);
            local_41c.g = *(u8*)((int)arg0 + 5);
            local_41c.b = *(u8*)((int)arg0 + 6);
            local_41c.a = *(u8*)((int)arg0 + 7);
            GXSetTevKColor(2, local_41c);
            break;

        case G_SETFOGCOLOR:
            lbl_800BDDC0.fogColor.r = *(u8*)(arg0 + 1);
            lbl_800BDDC0.fogColor.g = *(u8*)((int)arg0 + 5);
            lbl_800BDDC0.fogColor.b = *(u8*)((int)arg0 + 6);
            lbl_800BDDC0.fogColor.a = 0xff;
            fn_8000824C(lbl_800F3FC8);
            break;

        case G_SETCIMG:
            lbl_800F3FB8 = (NuGfxImageCmd*)lbl_800F3FBC;
            lbl_800F3FB8->fmtSiz = (*(u8*)((int)arg0 + 1) & 0xe0) | (lbl_800F3FB8->fmtSiz & 0x1f);
            lbl_800F3FB8->fmtSiz = ((*(u8*)((int)arg0 + 1) >> 3 & 3) << 3) |
                (lbl_800F3FB8->fmtSiz & 0xe7);
            lbl_800F3FB8->width = (*(u16*)((int)arg0 + 2) & 0xfff) |
                (lbl_800F3FB8->width & 0xf000);
            lbl_800F3FB8->addr = (void*)arg0[1];
            break;

        case G_SETTIMG:
            fn_80010628(lbl_800F3E74, 0);
            lbl_800F3E04 = (s32)arg0;
            lbl_800F3E08[0] = *(u8*)arg0;
            lbl_800F3E08[1] = *(u8*)((int)arg0 + 1);
            lbl_800F3E08[2] = *(u8*)((int)arg0 + 2);
            lbl_800F3E08[3] = *(u8*)((int)arg0 + 3);
            lbl_800F3E08[4] = *(u8*)(arg0 + 1);
            lbl_800F3E08[5] = *(u8*)((int)arg0 + 5);
            lbl_800F3E08[6] = *(u8*)((int)arg0 + 6);
            lbl_800F3E08[7] = *(u8*)((int)arg0 + 7);
            break;

        case G_SETTILE: {
            u8* dst;
            void** slot;
            lbl_800F3E74 = *(u8*)(arg0 + 1) & 7;
            slot = &((void**)lbl_800F3E78)[lbl_800F3E74];
            *slot = lbl_800F3ED8 + lbl_800F3E74 * 8;
            dst = *slot;
            dst[0] = *(u8*)arg0;
            dst[1] = *(u8*)((int)arg0 + 1);
            dst[2] = *(u8*)((int)arg0 + 2);
            dst[3] = *(u8*)((int)arg0 + 3);
            dst[4] = *(u8*)(arg0 + 1);
            dst[5] = *(u8*)((int)arg0 + 5);
            dst[6] = *(u8*)((int)arg0 + 6);
            dst[7] = *(u8*)((int)arg0 + 7);
            break;
        }

        case G_LOADBLOCK:
            lbl_800F3E64 = 1;
            lbl_800F3E68 = 0;
            lbl_800F3E6C[0] = *(u8*)arg0;
            lbl_800F3E6C[1] = *(u8*)((int)arg0 + 1);
            lbl_800F3E6C[2] = *(u8*)((int)arg0 + 2);
            lbl_800F3E6C[3] = *(u8*)((int)arg0 + 3);
            lbl_800F3E6C[4] = *(u8*)(arg0 + 1);
            lbl_800F3E6C[5] = *(u8*)((int)arg0 + 5);
            lbl_800F3E6C[6] = *(u8*)((int)arg0 + 6);
            lbl_800F3E6C[7] = *(u8*)((int)arg0 + 7);
            lbl_800F3F9A = 1;
            lbl_800F3F9C = *(u16*)((u8*)((void**)lbl_800F3E78)[*(u8*)(arg0 + 1) & 7] + 2) & 0x1ff;
            break;

        case G_LOADTILE:
            lbl_800F3E64 = 2;
            lbl_800F3E68 = 1;
            lbl_800F3E6C[0] = *(u8*)arg0;
            lbl_800F3E6C[1] = *(u8*)((int)arg0 + 1);
            lbl_800F3E6C[2] = *(u8*)((int)arg0 + 2);
            lbl_800F3E6C[3] = *(u8*)((int)arg0 + 3);
            lbl_800F3E6C[4] = *(u8*)(arg0 + 1);
            lbl_800F3E6C[5] = *(u8*)((int)arg0 + 5);
            lbl_800F3E6C[6] = *(u8*)((int)arg0 + 6);
            lbl_800F3E6C[7] = *(u8*)((int)arg0 + 7);
            lbl_800F3F9C = *(u16*)((u8*)((void**)lbl_800F3E78)[*(u8*)(arg0 + 1) & 7] + 2) & 0x1ff;
            lbl_800F3FA0 = *arg0 >> 0xc & 0xfff;
            lbl_800F3FA4 = *(u16*)((int)arg0 + 2) & 0xfff;
            lbl_800F3FA8 = arg0[1] >> 0xc & 0xfff;
            lbl_800F3FAC = *(u16*)((int)arg0 + 6) & 0xfff;
            break;

        case G_SETTILESIZE: {
            u8* dst;
            void** slot;
            lbl_800F3E74 = *(u8*)(arg0 + 1) & 7;
            slot = &((void**)lbl_800F3E98)[lbl_800F3E74];
            *slot = lbl_800F3F18 + lbl_800F3E74 * 8;
            dst = *slot;
            dst[0] = *(u8*)arg0;
            dst[1] = *(u8*)((int)arg0 + 1);
            dst[2] = *(u8*)((int)arg0 + 2);
            dst[3] = *(u8*)((int)arg0 + 3);
            dst[4] = *(u8*)(arg0 + 1);
            dst[5] = *(u8*)((int)arg0 + 5);
            dst[6] = *(u8*)((int)arg0 + 6);
            dst[7] = *(u8*)((int)arg0 + 7);
            lbl_800F3FA0 = *arg0 >> 0xc & 0xfff;
            lbl_800F3FA4 = *(u16*)((int)arg0 + 2) & 0xfff;
            lbl_800F3FA8 = arg0[1] >> 0xc & 0xfff;
            lbl_800F3FAC = *(u16*)((int)arg0 + 6) & 0xfff;
            if (lbl_800F3F9A != 0) {
                lbl_800F3F98 = (lbl_800F3FA8 - lbl_800F3FA0 >> 2) + 1;
            }
            lbl_800F3F9A = 0;
            break;
        }

        case G_LOADTLUT: {
            u16* src = *(u16**)((u8*)lbl_800F3E04 + 4);
            u32 count = arg0[1] >> 0xe & 0x3ff;
            s32 remaining = count + 1;
            s32 wordCount = (s32)(count + 0x10) / 16;
            u16* dst = (u16*)(lbl_800F49E0 + lbl_801BC9E0 * 0x20);
            if ((u32)src >> 0x1c != 8) {
                src = (u16*)(((u32)src & 0xffffff) +
                    lbl_800F3DBC[(u32)src >> 0x18 & 0xf] | 0x80000000);
            }
            if (0x63ff < lbl_801BC9E0 + wordCount) {
                lbl_801BC9E0 = 0;
            }
            for (; remaining != 0; remaining--, src++, dst++) {
                u16 texel = *src;
                if ((texel & 1) == 0) {
                    *dst = (texel >> 4 & 0xf00) | (texel >> 3 & 0xf0) | (texel >> 2 & 0xf);
                }
                else {
                    *dst = (texel >> 1) | 0x8000;
                }
            }
            DCFlushRange(lbl_800F49E0 + lbl_801BC9E0 * 0x20, 0x800);
            GXInitTlutObj(&lbl_800F3E50, lbl_800F49E0 + lbl_801BC9E0 * 0x20, 2, 0x100);
            lbl_801BC9E0 += wordCount;
            GXLoadTlut(&lbl_800F3E50, 0);
            break;
        }

        case G_SETSCISSOR:
            lbl_800F31EC = arg0;
            fn_80007D34(lbl_800F31F0, lbl_800F31EC);
            break;

        case G_SETFILLCOLOR: {
            /* RGB555-style bit-expand: each 5-bit channel -> 8-bit via
             * (v<<3)|(v>>2), matching the standard 5->8 bit replication
             * idiom - write it that way and trust MWCC to reproduce the
             * shift/or pattern rather than hand-coding the asm shape. */
            u32 word = arg0[1];
            u32 r5 = (word >> 11) & 0x1f;
            u32 g5 = (word >> 6) & 0x1f;
            u32 b5 = (word >> 1) & 0x1f;
            lbl_800BDDC0.fillColor.a = (word & 1) ? 0xff : 0;
            lbl_800BDDC0.fillColor.r = (u8)((r5 << 3) | (r5 >> 2));
            lbl_800BDDC0.fillColor.g = (u8)((g5 << 3) | (g5 >> 2));
            lbl_800BDDC0.fillColor.b = (u8)((b5 << 3) | (b5 >> 2));
            break;
        }

        case G_FILLRECT: {
            u32 texMode = lbl_800F30DC[1];
            s16 x0, y0, x1, y1;

            /* NOTE: coordinate extraction preserved literally rather than
             * simplified - the exact bit-manipulation (sign-extend via
             * <<0x14>>0x10 then >>0xf>>0xc pattern) isn't fully
             * understood semantically, only mechanically. Don't
             * "simplify" this without verifying against target. */
            x0 = (s16)(arg0[1] >> 8) >> 6 & 0x3ff;
            y0 = (s16)((u16)((u32)((s16) * (s16*)((int)arg0 + 6) << 0x14) >> 0x10) |
                (u16)(*(s16*)((int)arg0 + 6) >> 0xf) >> 0xc) >> 6 & 0x3ff;
            x1 = (s16)(*arg0 >> 8) >> 6 & 0x3ff;
            y1 = (s16)((u16)((u32)((s16) * (s16*)((int)arg0 + 2) << 0x14) >> 0x10) |
                (u16)(*(s16*)((int)arg0 + 2) >> 0xf) >> 0xc) >> 6 & 0x3ff;

            switch (texMode) {
            case 0:
            case 0x100000:
            case 0x200000:
                break;
            case 0x300000:
                x1 += 1;
                y1 += 1;
                break;
            }

            GXSetCurrentMtx(3);
            GXSetProjection((Mtx44*)lbl_800F3234, 1);
            GXLoadPosMtxImm(lbl_800F3274, 3);
            GXLoadNrmMtxImm(lbl_800F3274, 3);
            GXSetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, 0, GX_DF_NONE, GX_AF_NONE);
            fn_8000A3A8();
            if (lbl_800F3FB8->addr == lbl_800BDDC0.blendModeTarget) {
                GXSetBlendMode(GX_BM_BLEND, GX_BL_ONE, GX_BL_ONE, GX_LO_CLEAR);
                GXSetZMode(GX_ENABLE, GX_ALWAYS, GX_TRUE);
            }
            else {
                GXSetZMode(GX_ENABLE, GX_ALWAYS, GX_FALSE);
            }
            GXSetCullMode(GX_CULL_NONE);
            GXSetViewport(0.0f, 0.0f,
                (f32)lbl_800F3FD0->wd,
                (f32)lbl_800F3FD0->ht,
                0.0f, 1.0f);
            GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT2, 4);

            nuEmitRectVtx(x0, y0, (s16)0xfc18, 0, 0);
            nuEmitRectVtx(x1, y0, (s16)0xfc18, 0, 0);
            nuEmitRectVtx(x1, y1, (s16)0xfc18, 0, 0);
            nuEmitRectVtx(x0, y1, (s16)0xfc18, 0, 0);

            GXSetCurrentMtx(0);
            GXSetProjection((Mtx44*)lbl_800F32B4, 0.0f != lbl_800F32F0);
            fn_80009898((void*)lbl_800F30E4);
            GXSetTevKColor(1, lbl_800BDDC0.primColor);
            fn_8000824C(lbl_800F3FC8);
            fn_800080D0((void*)lbl_800F30E0);
            puVar16 = lbl_800F31EC;
            nuSetViewportFromMovePtr(puVar16, half, quarter, refW, refH);
            break;
        }

        case G_TEXRECT: {
            u16 lrs, ults, ulty, lrt;
            u32 sMax, tMax, sMin, tMin;
            u32 sCoordRaw, dtdyRaw;
            s32 dsdx, dtdy;
            s32 sCoord, tCoord;
            s32 x0i, x1i, y0i, y1i;
            s16 sLeft, sRight, tTop, tBot;
            u32 texMode;

            lrt = *(u16*)((int)arg0 + 6);
            ults = *arg0;
            ulty = *(u16*)((int)arg0 + 2);
            dtdyRaw = arg0[1] >> 0xc;
            sMin = dtdyRaw & 0xfff;
            tMin = lrt & 0xfff;
            sMax = ults >> 0xc & 0xfff;
            tMax = ulty & 0xfff;
            puVar50 = arg0 + 4;
            fn_80010628(lbl_800F3E74, 1);
            lbl_800F3E74 = *(u8*)(arg0 + 1) & 7;

            if (sMin <= sMax && tMin <= tMax && sMin < 0x501 && tMin < 0x501) {
                dsdx = (s32) * (s16*)(arg0 + 5);       /* DSDX slope */
                dtdy = (s32) * (s16*)((int)arg0 + 0x16); /* DTDY slope */
                sCoord = (s32) * (s16*)(arg0 + 3);      /* S coordinate */
                tCoord = (s32) * (s16*)((int)arg0 + 0xe); /* T coordinate */
                texMode = lbl_800F30DC[1];

                if (dsdx < 0) {
                    if (texMode == 0x200000) {
                        s32 t = sCoord / 0x20;
                        sCoord = (((t + 3U & 0xfffffffc) - (t - 1U & 3)) + 4) * 0x20;
                    }
                    else if ((dtdyRaw & 3) == 0) {
                        sCoord += 0x20;
                    }
                }
                switch (texMode) {
                case 0:
                case 0x100000:
                case 0x300000:
                    break;
                case 0x200000:
                    sMin = dtdyRaw & 0xffc;
                    tMin = lrt & 0xffc;
                    sMax = ults >> 0xc & 0xffc;
                    tMax = ulty & 0xffc;
                    dsdx = dsdx / 4;
                    break;
                }
                if (sMin == 0) {
                    switch (texMode) {
                    case 0:
                    case 0x100000:
                    case 0x300000:
                        break;
                    case 0x200000:
                        sCoord = sCoord / 4;
                        break;
                    }
                }
                switch (texMode) {
                case 0:
                case 0x100000:
                case 0x300000:
                    break;
                case 0x200000:
                    sMax += 4;
                    tMax += 4;
                    break;
                }

                GXSetCurrentMtx(3);
                GXSetProjection((Mtx44*)lbl_800F3234, 1);
                GXLoadPosMtxImm(lbl_800F3274, 3);
                GXLoadNrmMtxImm(lbl_800F3274, 3);
                GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX1, GX_FALSE, GX_PTIDENTITY);
                GXSetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, 0, GX_DF_NONE, GX_AF_NONE);
                GXSetCullMode(GX_CULL_NONE);
                GXSetViewport(0.0f, 0.0f,
                    (f32)lbl_800F3FD0->wd,
                    (f32)lbl_800F3FD0->ht,
                    0.0f, 1.0f);

                x0i = (s32)(sMin + 3) >> 2;
                x1i = (s32)(sMax + 3) >> 2;
                y0i = (s32)(tMin + 3) >> 2;
                y1i = (s32)(tMax + 3) >> 2;
                GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT2, 4);

                sLeft = (s16)sCoord;
                sRight = sLeft + (s16)((dsdx * (x1i - x0i)) >> 5);
                tTop = (s16)tCoord;
                tBot = tTop + (s16)((dtdy * (y1i - y0i)) >> 5);

                nuEmitRectVtx((s16)x0i, (s16)y0i, (s16)0xff9c, sLeft, tTop);
                nuEmitRectVtx((s16)x1i, (s16)y0i, (s16)0xff9c, sRight, tTop);
                nuEmitRectVtx((s16)x1i, (s16)y1i, (s16)0xff9c, sRight, tBot);
                nuEmitRectVtx((s16)x0i, (s16)y1i, (s16)0xff9c, sLeft, tBot);

                GXSetCurrentMtx(0);
                GXSetProjection((Mtx44*)lbl_800F32B4, 0.0f != lbl_800F32F0);
                GXSetTevKColor(1, lbl_800BDDC0.primColor);
                fn_8000824C(lbl_800F3FC8);
                puVar16 = lbl_800F31EC;
                nuSetViewportFromMovePtr(puVar16, half, quarter, refW, refH);
            }
            break;
        }

        case G_NOOP:
            break;

        case G_TEXRECTFLIP:
            /* confirmed no-op - unused by this port */
            break;

        case G_LOAD_UCODE:
            /* confirmed no-op - no RSP to reload under GX */
            break;

        case G_RDPHALF_2:
            /* confirmed no-op standalone (paired data folded into G_TEXRECT) */
            break;

        case G_SETPRIMDEPTH:
            /* confirmed no-op */
            break;

        case G_SETBLENDCOLOR:
            /* confirmed no-op - handled via GXSetBlendMode elsewhere */
            break;

        case G_ENDDL:
            return;
        }
        /* ---- end full opcode scaffold ---- */

        arg0 = puVar50 + 2;
    } while (1);
}

/* rebuild the GX/VI state after a stalled frame: swap to a temporary fifo, re-run GXInit and the DEMOInit display setup on an NTSC480IntDf copy */
void fn_8000F858(void) {
    NuSysStateView* st = (NuSysStateView*)&lbl_800F30C0;
    void* tmpBuf;
    GXFifoObj* cpuFifo;
    void* fifoBase;
    u32 fifoSize;
    GXFifoObj tmpFifo;
    u16 xfbHeight;

    tmpBuf = OSAllocFromHeap(__OSCurrHeap, 0x10000);
    cpuFifo = GXGetCPUFifo();
    fifoBase = GXGetFifoBase(cpuFifo);
    fifoSize = GXGetFifoSize(cpuFifo);
    GXAbortFrame();
    GXInitFifoBase(&tmpFifo, tmpBuf, 0x10000);
    GXSetCPUFifo(&tmpFifo);
    GXSetGPFifo(&tmpFifo);
    st->rmCopy = GXNtsc480IntDf;
    st->rmode = &st->rmCopy;
    st->lbl_801BCA14 = GXInit(fifoBase, fifoSize);

    GXSetViewport(lbl_8006A8BC, lbl_8006A8BC, st->rmode->fbWidth, st->rmode->efbHeight, lbl_8006A8BC, lbl_8006A8C0);
    GXSetScissor(0, 0, st->rmode->fbWidth, st->rmode->efbHeight);
    xfbHeight = GXSetDispCopyYScale(GXGetYScaleFactor(st->rmode->efbHeight, st->rmode->xfbHeight));
    GXSetDispCopySrc(0, 0, st->rmode->fbWidth, st->rmode->efbHeight);
    GXSetDispCopyDst(st->rmode->fbWidth, xfbHeight);
    GXSetCopyFilter(0, NULL, 1, lbl_800BE100);
    if (st->rmode->aa != 0) {
        GXSetPixelFmt(2, 0);
    } else {
        GXSetPixelFmt(0, 0);
    }
    GXCopyDisp(DemoCurrentBuffer, 1);
    GXSetDispCopyGamma(0);

    VIConfigure(st->rmode);
    VISetNextFrameBuffer(DemoFrameBuffer1);
    DemoCurrentBuffer = DemoFrameBuffer2;
    VIFlush();
    VIWaitForRetrace();
    if (st->rmode->viTVmode & 1) {
        VIWaitForRetrace();
    }
    OSFreeToHeap(__OSCurrHeap, tmpBuf);
}

void fn_8000FAE4(void) {
    u32* auStack_c[4];
    u32* auStack_14;
    u32* auStack_8[2];
    u32* auStack_10[4];

    GXBool overhi;
    GXBool underlow;
    GXBool readIdle;
    GXBool cmdIdle;
    GXBool brkpt;
    u32* auStack_24;
    u32* auStack_20;
    u32* auStack_1c;
    u32* auStack_18;

    GXReadXfRasMetric(auStack_c, auStack_8, auStack_14, auStack_10);
    GXReadXfRasMetric(auStack_1c, auStack_18, auStack_24, auStack_20);
    GXGetGPStatus(&overhi, &underlow, &readIdle, &cmdIdle, &brkpt);
    return;
}

extern s8 lbl_801BCAE8; //local

void fn_8000FB40(s32 arg0) {
    lbl_801BCAE8 = arg0;
    return;
}

extern s32 lbl_801BCADC; //local
extern s32 lbl_8022DB10;
extern s32 lbl_801BCAE0;
extern s32 lbl_801BCAE4;
//extern s32 lbl_800F3FD0;

void fn_8000FB50(void* arg0) {
    bool bVar1;
    
    if (lbl_801BCADC != 0) {
        bVar1 = false;
        GXCopyDisp(DemoCurrentBuffer, 1);
        GXSetDrawSync(0xb00b);
        lbl_801BCAE0 = 0;
        while ((GXReadDrawSync() != -0x4ff5) && (!bVar1)) {
            if (lbl_801BCAE4 <= lbl_801BCAE0) {
                bVar1 = true;
                fn_8000FAE4();
                fn_8000F858();
                fn_80054CD0(1);
            }
        }
        SwapBuffers();
    }
    else {
        if (lbl_8022DB10 != 0) {
            GXDrawDone();
            DEMOUpdateStats(1);
            DEMOPrintStats();
            GXDrawDone();
            DEMOUpdateStats(0);
        }
        GXSetZMode(1, 3, 1);
        GXSetColorUpdate(1);
        /*if (arg0 != (void*)0x0) {
            (*arg0)();
        }*/
        if (lbl_801BCAE8 == 0) {
            GXCopyDisp(DemoCurrentBuffer, 0);
        }
        else {
            GXCopyDisp(DemoCurrentBuffer, 1);
        }
        lbl_801BCAE8 = 0;
        GXDrawDone();
        SwapBuffers();
    }
    return;
}

/* G_ENDDL-time frame setup: GP metric sync, full-screen viewport (jittered in field mode), cache invalidates */
void fn_8000FCBC(void) {
    GXRenderModeObj* rm;

    if (lbl_801BCADC != 0) {
        GXSetDrawSync(0xfeeb);
        GXClearGPMetric();
    }
    rm = (GXRenderModeObj*)lbl_800F3FD0;
    if (rm->field_rendering != 0) {
        GXSetViewportJitter(lbl_8006A8BC, lbl_8006A8BC, rm->fbWidth, rm->efbHeight, lbl_8006A8BC, lbl_8006A8C0, VIGetNextField());
    } else {
        GXSetViewport(lbl_8006A8BC, lbl_8006A8BC, rm->fbWidth, rm->efbHeight, lbl_8006A8BC, lbl_8006A8C0);
    }
    GXInvalidateVtxCache();
    GXInvalidateTexAll();
}

extern u32 lbl_801BCAEC;

/* start a frame: the same viewport setup as fn_8000FCBC, then GX vertex format / TEV defaults and the display list run */
void nuGfxTaskStart2(u32* arg0, s32 arg1, s32 arg2, s32 arg3, void* arg4) {
    NuSysStateView* st = (NuSysStateView*)&lbl_800F30C0;
    GXRenderModeObj* rm;

    if (lbl_800BDDF4 == 1) {
        lbl_800BDDF4 = 0;
        lbl_800BDDF8 = lbl_801BCAEC;
    } else if (lbl_800BDDF8 < lbl_801BCAEC) {
        lbl_800BDDF8++;
        if (lbl_800BDDF8 < lbl_801BCAEC) {
            return;
        }
    }
    st->lbl_800F30C8 = 0;
    st->lbl_800F30CC = 0;
    if (st->lbl_801BCADC != 0) {
        GXSetDrawSync(0xfeeb);
        GXClearGPMetric();
    }
    rm = st->rmode;
    if (rm->field_rendering != 0) {
        GXSetViewportJitter(lbl_8006A8BC, lbl_8006A8BC, rm->fbWidth, rm->efbHeight, lbl_8006A8BC, lbl_8006A8C0, VIGetNextField());
    } else {
        GXSetViewport(lbl_8006A8BC, lbl_8006A8BC, rm->fbWidth, rm->efbHeight, lbl_8006A8BC, lbl_8006A8C0);
    }
    GXInvalidateVtxCache();
    GXInvalidateTexAll();
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_NRM, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_NRM_XYZ, GX_S8, 7);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 5);
    GXSetVtxAttrFmt(GX_VTXFMT1, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT1, GX_VA_NRM, GX_NRM_XYZ, GX_S8, 7);
    GXSetVtxAttrFmt(GX_VTXFMT1, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetVtxAttrFmt(GX_VTXFMT1, GX_VA_TEX0, GX_TEX_ST, GX_F32, 5);
    GXSetVtxAttrFmt(GX_VTXFMT2, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT2, GX_VA_NRM, GX_NRM_XYZ, GX_S8, 7);
    GXSetVtxAttrFmt(GX_VTXFMT2, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetVtxAttrFmt(GX_VTXFMT2, GX_VA_TEX0, GX_TEX_ST, GX_F32, 5);
    GXSetCullMode(GX_CULL_NONE);
    GXInitTexObj(&st->lbl_800F3E30, 0, 1, 1, GX_TF_I4, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&st->lbl_800F3E30, GX_NEAR, GX_NEAR, lbl_8006A8BC, lbl_8006A8BC, lbl_8006A8BC, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&st->lbl_800F3E30, GX_TEXMAP0);
    GXLoadTexObj(&st->lbl_800F3E30, GX_TEXMAP1);
    st->lbl_800F3DB8 = 0;
    guMtxIdent((Mtx*)st->lbl_800F3338);
    guMtxIdent(&st->lbl_800F3B38);
    st->lbl_800F31EC = (u32*)((u8*)&lbl_800BDDC0 + 0x3B0);
    fn_80007D34(0, st->lbl_800F31EC);
    st->lbl_800F3E00 = 0;
    st->lbl_800F3DFC = 0;
    fn_8000CBEC(arg0);
    GXSetNumChans(1);
    GXSetNumTexGens(1);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_FALSE, GX_PTIDENTITY);
    fn_8000FB50(arg4);
    st->lbl_801BC9E0 = 0;
    fn_80017528();
    st->lbl_801BCA90++;
    st->lbl_800F3FCC = 0;
}

void nuGfxTaskStart(s32 arg0, s32 arg1, s32 arg2, s32 arg3) {
    nuGfxTaskStart2((u32*)arg0, arg1, arg2, arg3, 0);
    return;
}

void nuGfxRetraceWait(void) {
    VIRetraceCallback uVar1;
    VIRetraceCallback uVar2;

    uVar1 = VISetPreRetraceCallback(0);
    uVar2 = VISetPostRetraceCallback(0);
    VIWaitForRetrace();
    VISetPreRetraceCallback(uVar1);
    VISetPostRetraceCallback(uVar2);
    return;
}

//PADtoN64, tentative, it converts the GameCube controller
//pad input to N64 controller input format
//todo: use defs to make the buttons readable
u32 fn_80010228(u16 arg0) {
    u32 uVar1;

    uVar1 = 0;
    if ((arg0 & 1) != 0) {
        uVar1 = uVar1 | 0x200;
    }
    if ((arg0 & 2) != 0) {
        uVar1 = uVar1 | 0x100;
    }
    if ((arg0 & 4) != 0) {
        uVar1 = uVar1 | 0x400;
    }
    if ((arg0 & 8) != 0) {
        uVar1 = uVar1 | 0x800;
    }
    if ((arg0 & 0x10) != 0) {
        uVar1 = uVar1 | 0x2000;
    }
    if ((arg0 & 0x20) != 0) {
        uVar1 = uVar1 | 0x10;
    }
    if ((arg0 & 0x40) != 0) {
        uVar1 = uVar1 | 0x20;
    }
    if ((arg0 & 0x100) != 0) {
        uVar1 = uVar1 | 0x8000;
    }
    if ((arg0 & 0x200) != 0) {
        uVar1 = uVar1 | 0x4000;
    }
    if ((arg0 & 0x400) != 0) {
        uVar1 = uVar1 | 0x1;
    }
    if ((arg0 & 0x800) != 0) {
        uVar1 = uVar1 | 0x8;
    }
    if ((arg0 & 0x1000) != 0) {
		uVar1 = uVar1 | 0x1000;
    }
    return uVar1;
}


void nuContDataGetExAll(NUContData* contdata) {
    u32 iVar1;
    u8 uVar2;

    iVar1 = NPC_GetPad(0);
    /*uVar2 = 0;NPC_PADtoN64(*(undefined2*)(iVar1 + 4));
    *contdata = uVar2;
    *(undefined*)(contdata + 1) = *(undefined*)(iVar1 + 10);
    *(undefined*)((int)contdata + 3) = *(undefined*)(iVar1 + 0xb);
    *(undefined*)(contdata + 2) = 0;
    uVar2 = NPC_PADtoN64(*(undefined2*)(iVar1 + 6));
    contdata[3] = uVar2;*/
    /*iVar1 = NPC_GetPad(1);
    uVar2 = NPC_PADtoN64(*(undefined2*)(iVar1 + 4));
    contdata[4] = uVar2;
    *(undefined*)(contdata + 5) = *(undefined*)(iVar1 + 10);
    *(undefined*)((int)contdata + 0xb) = *(undefined*)(iVar1 + 0xb);
    *(undefined*)(contdata + 6) = 0;
    uVar2 = NPC_PADtoN64(*(undefined2*)(iVar1 + 6));
    contdata[7] = uVar2;
    iVar1 = NPC_GetPad(2);
    uVar2 = NPC_PADtoN64(*(undefined2*)(iVar1 + 4));
    contdata[8] = uVar2;
    *(undefined*)(contdata + 9) = *(undefined*)(iVar1 + 10);
    *(undefined*)((int)contdata + 0x13) = *(undefined*)(iVar1 + 0xb);
    *(undefined*)(contdata + 10) = 0;
    uVar2 = NPC_PADtoN64(*(undefined2*)(iVar1 + 6));
    contdata[0xb] = uVar2;
    iVar1 = NPC_GetPad(3);
    uVar2 = NPC_PADtoN64(*(undefined2*)(iVar1 + 4));
    contdata[0xc] = uVar2;
    *(undefined*)(contdata + 0xd) = *(undefined*)(iVar1 + 10);
    *(undefined*)((int)contdata + 0x1b) = *(undefined*)(iVar1 + 0xb);
    *(undefined*)(contdata + 0xe) = 0;
    uVar2 = NPC_PADtoN64(*(undefined2*)(iVar1 + 6));
    contdata[0xf] = uVar2;*/
    return;
}

void nuContQueryRead(u16* arg0) {
    int* piVar1;
    int iVar2;

    iVar2 = 0;
    do {
        piVar1 = (int*)fn_800179C4(iVar2); //GetPad
        if (*piVar1 == 1) {
            *arg0 = 5;
            *(u8*)(arg0 + 1) = 0;
            *(u8*)((int)arg0 + 3) = 0;
        }
        else {
            *arg0 = 0;
            *(u8*)(arg0 + 1) = 0;
            *(u8*)((int)arg0 + 3) = 0;
        }
        ++iVar2;
        arg0 += 2;
    } while (iVar2 < 4); //todo: swap with MAX_CONTROLLERS
    return;
}

void osWritebackDCacheAll() {
    return;
}

void bzero(s8* arg0, u32 arg1) {
    u32 uVar1;

    if (arg1 == 0) {
        return;
    }
    uVar1 = arg1 >> 3;
    if (uVar1 != 0) {
        do {
            arg0[0] = 0;
            arg0[1] = 0;
            arg0[2] = 0;
            arg0[3] = 0;
            arg0[4] = 0;
            arg0[5] = 0;
            arg0[6] = 0;
            arg0[7] = 0;
            arg0 += 8;
            --uVar1;
        } while (uVar1 != 0);
        arg1 &= 7;
        if (arg1 == 0) {
            return;
        }
    }
    do {
        *arg0 = 0;
        ++arg0;
        --arg1;
    } while (arg1 != 0);
    return;
}


void bcopy(s32* arg0, s32* arg1, u32 arg2) {
    s32* puVar1;
    u8 uVar2;
    u32 uVar3;

    if (arg2 == 0) {
        return;
    }
    uVar3 = arg2 >> 3;
    if (uVar3 != 0) {
        do {
            arg1[0] = arg0[0];
            arg1[1] = arg0[1];
            arg1[2] = arg0[2];
            arg1[3] = arg0[3];
            arg1[4] = arg0[4];
            arg1[5] = arg0[5];
            arg1[6] = arg0[6];
            puVar1 = arg0 + 7;
            arg0 += 8;
            arg1[7] = *puVar1;
            arg1 += 8;
            uVar3 -= 1;
        } while (uVar3 != 0);
        arg2 &= 7;
        if (arg2 == 0) {
            return;
        }
    }
    do {
        uVar2 = *arg0;
        arg0 += 1;
        *arg1 = uVar2;
        arg1 += 1;
        arg2 -= 1;
    } while (arg2 != 0);
    return;
}

void osViSetSpecialFeatures(u32 func) {
    return;
}

int osGetCount(void) {
    s32 extraout_r4;
    s64 lVar1 = OSGetTime();
    __div2i((int)((u64)(lVar1 * 0x2cb4178) >> 0x20), (int)(lVar1 * 0x2cb4178), 0, 40500000);
    return extraout_r4;
}

int fn_800105B8(void) {
    return;
}

int fn_800105BC(void) {
    return 0;
}

//whatever this does..
int fn_800105C4(s32 arg0, s32 arg1) {
    lbl_800F3E5C = ((u32)(lbl_800F3FA8 - lbl_800F3FA0) >> 2) + 1;
    lbl_800F3E60 = ((u32)(lbl_800F3FAC - lbl_800F3FA4) >> 2) + 1;
    fn_80007ACC(arg0, lbl_800F3E5C, lbl_800F3E60, arg1);
    return 0;
}

//...

extern void fn_8000B7EC(u32 addr, u32 fmt, u32 siz, u32 line, u32 uls, u32 ult, u32 w, u32 h, u32 a8, u32 a9, u32 a10);

/* flush a pending G_LOADBLOCK/G_LOADTILE: translate the staged texture image and hand it to the loader */
void fn_80010628(u32 texSlot, u32 flag) {
    NuSysStateView* st = (NuSysStateView*)&lbl_800F30C0;
    u8* tile;
    u8* tileSize;
    u8* fmtp;
    s32 line;
    u32 w;
    u32 h;
    u32 uls;
    u32 ult;

    if (st->lbl_800F3E64 != 0) {
        u32 imgAddr;
        imgAddr = *(u32*)(st->lbl_800F3E04 + 4);
        if ((imgAddr >> 28) != 8) {
            imgAddr = (imgAddr & 0xffffff) + st->lbl_800F3DBC[(imgAddr >> 24) & 0xf] | 0x80000000;
        }
        imgAddr += fn_8000CA60();
        tile = (u8*)st->lbl_800F3E78[st->lbl_800F3E74];
        uls = st->lbl_800F3FA0 >> 2;
        ult = st->lbl_800F3FA4 >> 2;
        w = ((st->lbl_800F3FA8 - st->lbl_800F3FA0) >> 2) + 1;
        h = ((st->lbl_800F3FAC - st->lbl_800F3FA4) >> 2) + 1;
        line = (*(u16*)(st->lbl_800F3E04 + 2) & 0xfff) + 1;
        if (line == 1) {
            line = st->lbl_800F3F98;
        } else if (((tile[1] >> 3) & 3) == 0) {
            line <<= 1;
        }
        tileSize = (u8*)st->lbl_800F3E98[st->lbl_800F3E74];
        fmtp = tile + 1;
        fn_8000B7EC(imgAddr + ((*(u16*)(tile + 2) & 0x1ff) - st->lbl_800F3F9C) * 8, (*fmtp >> 5) & 7, (*fmtp >> 3) & 3, line, uls, ult, w, h,
            (tile[6] >> 1) & 1 ? 0 : tile[6] & 1 ? 2 : 1,
            (tile[5] >> 3) & 1 ? 0 : (tile[5] >> 2) & 1 ? 2 : 1, tileSize[4] & 7);
        st->lbl_800F3E5C = ((st->lbl_800F3FA8 - st->lbl_800F3FA0) >> 2) + 1;
        st->lbl_800F3E60 = ((st->lbl_800F3FAC - st->lbl_800F3FA4) >> 2) + 1;
        fn_80007ACC(texSlot, st->lbl_800F3E5C, st->lbl_800F3E60, flag);
        st->lbl_800F3E64 = 0;
    }
}

/* clear the 618-entry (0x26A) texture slot table and reload each slot's value from the saved table */
void fn_80010818(void) {
    NuSysStateView* st = (NuSysStateView*)&lbl_800F30C0;
    s32 i;
    u32* src;
    NuTexSlot* dst;

    st->slotHead = 0;
    st->slotTail = 0;
    st->slotCount = 0;
    dst = st->slot;
    src = st->lbl_800F4024;
    for (i = 0; i < 618; i++) {
        dst->key = 0;
        dst->val = *src++;
        dst++;
    }
}

/* (re)allocate the 618 0x1400-byte texture cache buffers, then reset the slot table */
void fn_80010910(void) {
    NuSysStateView* st = (NuSysStateView*)&lbl_800F30C0;
    s32 i;
    u32* p;
    u32 buf;

    p = st->lbl_800F4024;
    for (i = 0; i < 618; i++) {
        if (*p != 0) {
            OSFreeToHeap(__OSCurrHeap, (void*)*p);
        }
        buf = (u32)OSAllocFromHeap(__OSCurrHeap, 0x1400);
        if (buf == 0) {
            while (1) {}
        }
        *p = buf;
        p++;
    }
    fn_80010818();
}

/* HEAD is how the caller names the list head (a cached local or st->slotHead) */
#define NuTexSlot_unlinkH(st, n, HEAD)     do {         if ((st)->slotTail != 0) {             if ((n) == (st)->slotTail) {                 if ((st)->slotTail == (HEAD)) {                     (st)->slotHead = 0;                     (st)->slotTail = 0;                 } else {                     (st)->slotTail = (n)->prev;                     (st)->slotTail->next = 0;                 }             } else if ((n) == (HEAD)) {                 (st)->slotHead = (n)->next;                 (st)->slotHead->prev = 0;             } else {                 (n)->prev->next = (n)->next;                 (n)->next->prev = (n)->prev;             }         }     } while (0)
#define NuTexSlot_unlink(st, n) NuTexSlot_unlinkH(st, n, (st)->slotHead)

static inline void NuTexSlot_pushFront(NuSysStateView* st, NuTexSlot* n) {
    n->next = 0;
    n->prev = 0;
    if (st->slotTail == 0) {
        st->slotHead = n;
        st->slotTail = n;
    } else {
        n->next = st->slotHead;
        st->slotHead->prev = n;
        st->slotHead = n;
    }
}

/* look up a cached texture by key/size; a hit is moved to the front of the LRU list. returns its buffer or 0 */
u32 fn_80010A74(u32 key, s32 w, s32 h) {
    NuSysStateView* st = (NuSysStateView*)&lbl_800F30C0;
    NuTexSlot* n;
    NuTexSlot* head = st->slotHead;

    for (n = head; n != 0; n = n->next) {
        if (n->key == key && n->w == w && n->h == h) {
            NuTexSlot_unlinkH(st, n, head);
            NuTexSlot_pushFront(st, n);
            return n->val;
        }
    }
    return 0;
}

/* claim a slot for key/size (a free one, else evict the LRU tail) and return its buffer */
u32 fn_80010B88(u32 key, s32 w, s32 h) {
    NuSysStateView* st = (NuSysStateView*)&lbl_800F30C0;
    NuTexSlot* n;
    NuTexSlot* p;
    s32 i;

    if (st->slotCount < 618) {
        p = st->slot;
        for (i = 0; i < 618; i++, p++) {
            if (p->key == 0) {
                n = &st->slot[i];
                goto found;
            }
        }
        while (1) {}
found:
        NuTexSlot_pushFront(st, n);
        st->slotCount++;
    } else {
        n = st->slotTail;
        NuTexSlot_unlink(st, n);
        NuTexSlot_pushFront(st, n);
    }
    n->key = key;
    n->w = w;
    n->h = h;
    return n->val;
}

int fn_80010D00(s32 arg0, s32 arg1, s32 arg2, s32 arg3,
    s32 arg4, s32 arg5, s32 arg6, s32 arg7,
    s32 arg8, s32 arg9) {
    NuSysStateView* st = (NuSysStateView*)&lbl_800F30C0;
    int iVar1;

    iVar1 = fn_80010A74(arg0, arg6, arg7);
    if (iVar1 != 0) {
        st->lbl_800F30CC++;
    }
    else {
        iVar1 = fn_80010B88(arg0, arg6, arg7);
        fn_8000A618(iVar1, arg0, arg1, arg2, arg3, arg6, arg7, arg8, arg9);
        DCFlushRange(iVar1, 0x1400);
        st->lbl_800F30C8++;
    }
    return iVar1;
}

extern void* lbl_800F4024; //todo

/* drop every cached texture whose key lies in [start, start+len) */
void fn_80010DCC(u32 start, u32 len) {
    NuSysStateView* st = (NuSysStateView*)&lbl_800F30C0;
    NuTexSlot* n;
    NuTexSlot* next;
    u32 end;

    n = st->slotHead;
    for (;; n = next) {
        end = start + len;
        if (n == 0) {
            return;
        }
        next = n->next;
        if (start <= n->key && n->key < end) {
            n->key = 0;
            NuTexSlot_unlink(st, n);
            st->slotCount--;
            if (st->slotCount < 0) {
                while (1) {}
            }
        }
    }
}

void fn_80010EA8(void) {
    s32 iVar1;
    u32* puVar2;

    iVar1 = 0;
    puVar2 = (u32*)lbl_800F4024;
    do {
        OSFreeToHeap(__OSCurrHeap, puVar2);
        ++iVar1;
        *puVar2 = 0;
        ++puVar2;
    } while (iVar1 < 0x26a);
    return;
}
