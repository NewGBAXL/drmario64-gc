#include <types.h>
#include "libultra.h"
#include "libultra/gbi.h"

//void fn_80019D00(void)

//void fn_8001A004(void* arg0)

extern void nuGfxTaskStart(Gfx* list, u32 size, u32 ucode, u32 flag);
void fn_8001A004(void (*draw)(Gfx**));
void fn_8001A22C(void) {
    fn_8001A004(0);
    return;
}

void fn_8001A250(void) {
    GCNIS_nuGfxInit_relocate();
    return;
}

void fn_8001A270(void) {
    fn_80010EA8();
    return;
}

/* gc3.c bss: unknown data up to 0x80202078, then the screen-fade state */
typedef struct FadeState {
    Gfx dlBuf[2][0x410]; /* two 0x2080-byte display list buffers (0x80 of matrices, then commands) */
    Gfx* glistp;
    s32 bufIdx;
    u8 pad4108[8];
    s32 mode;  /* 1 = settled, 2 = fading */
    s32 hold;
    s32 r, g, b;
    s32 alpha; /* overlay opacity 0..255 */
    s32 wait;
    void (*onDone)(void);
} FadeState;
FadeState lbl_801FDF68;

extern s32 lbl_800F3FB4;
extern Gfx lbl_800BDD40[];
extern u8 gc_GetDVDDrive(void);
extern f32 lbl_8006F7C0, lbl_8006F7C4, lbl_8006F7C8, lbl_8006F7CC, lbl_8006F7D0, lbl_8006F7D4, lbl_8006F7D8, lbl_8006F7DC, lbl_8006F7E0;
extern void fn_800074A4(Gfx** glistp, s32 w, s32 h, f32 x, f32 y, f32 dx, f32 dy, void* img0, void* img1);
extern u8 lbl_8008D500[], lbl_80089F00[], lbl_80084C20[], lbl_80082E20[], lbl_80082E00[], lbl_80080880[];
extern u8 lbl_80087940[], lbl_80084C40[], lbl_80089EE0[], lbl_80087960[];

/* build and submit one frame showing the disc/drive status message picture for the current drive state */
void fn_80019D00(void) {
    FadeState* f = &lbl_801FDF68;
    u8* buf;

    buf = (u8*)f->dlBuf + f->bufIdx * 0x2080;
    f->glistp = (Gfx*)(buf + 0x80);
    gDPSetCycleType(f->glistp++, G_CYC_FILL);
    gDPSetColorImage(f->glistp++, G_IM_FMT_RGBA, G_IM_SIZ_16b, 320, lbl_800F3FB4);
    gDPSetFillColor(f->glistp++, 0x00010001);
    gDPFillRectangle(f->glistp++, 0, 0, 319, 239);
    gDPPipeSync(f->glistp++);
    gDPSetCycleType(f->glistp++, G_CYC_1CYCLE);
    gSPDisplayList(f->glistp++, lbl_800BDD40);
    gDPSetTextureLUT(f->glistp++, G_TT_RGBA16);
    switch (gc_GetDVDDrive()) {
    case 24:
        fn_800074A4((Gfx**)((u8*)f + 0x4100), 288, 96, lbl_8006F7C0, lbl_8006F7C4, lbl_8006F7C8, lbl_8006F7CC, lbl_8008D500, lbl_80089F00);
        break;
    case 27:
        fn_800074A4((Gfx**)((u8*)f + 0x4100), 240, 64, lbl_8006F7D0, lbl_8006F7D4, lbl_8006F7D8, lbl_8006F7DC, lbl_80084C20, lbl_80082E20);
        break;
    case 28:
        fn_800074A4((Gfx**)((u8*)f + 0x4100), 240, 80, lbl_8006F7D0, lbl_8006F7E0, lbl_8006F7D8, lbl_8006F7E0, lbl_80082E00, lbl_80080880);
        break;
    case 29:
        fn_800074A4((Gfx**)((u8*)f + 0x4100), 240, 96, lbl_8006F7D0, lbl_8006F7C4, lbl_8006F7D8, lbl_8006F7CC, lbl_80087940, lbl_80084C40);
        break;
    case 32:
        fn_800074A4((Gfx**)((u8*)f + 0x4100), 240, 80, lbl_8006F7D0, lbl_8006F7E0, lbl_8006F7D8, lbl_8006F7E0, lbl_80089EE0, lbl_80087960);
        break;
    }
    gDPFullSync(f->glistp++);
    gSPEndDisplayList(f->glistp++);
    nuGfxTaskStart((Gfx*)(buf + 0x80), (s32)(f->glistp - (Gfx*)(buf + 0x80)) * sizeof(Gfx), 0, 1);
    f->bufIdx ^= 1;
}

extern Gfx lbl_800BE600[];
extern Gfx lbl_800BE628[];
extern void fn_8000FB40(void);
extern void fn_8001A500(Gfx** glistp);

/* build and submit one frame's display list: clear the screen, run the draw callback, then the fade overlay */
void fn_8001A004(void (*draw)(Gfx**)) {
    FadeState* f = &lbl_801FDF68;
    Gfx* dlStart;
    u8* buf;

    buf = (u8*)f->dlBuf + f->bufIdx * 0x2080;
    dlStart = (Gfx*)(buf + 0x80);
    f->glistp = dlStart;
    gSPDisplayList(f->glistp++, lbl_800BE628);
    gSPDisplayList(f->glistp++, lbl_800BE600);
    gSPMatrix(f->glistp++, buf, G_MTX_PROJECTION | G_MTX_LOAD | G_MTX_PUSH);
    gSPMatrix(f->glistp++, buf + 0x40, G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_PUSH);
    gDPSetRenderMode(f->glistp++, G_RM_NOOP, G_RM_NOOP2);
    gDPSetCycleType(f->glistp++, G_CYC_FILL);
    gDPSetColorImage(f->glistp++, G_IM_FMT_RGBA, G_IM_SIZ_16b, 320, lbl_800F3FB4);
    gDPSetFillColor(f->glistp++, 0x00010001);
    gDPFillRectangle(f->glistp++, 0, 0, 319, 239);
    fn_8000FB40();
    gDPPipeSync(f->glistp++);
    if (draw != NULL) {
        draw((Gfx**)((u8*)f + 0x4100));
    }
    gDPSetCycleType(f->glistp++, G_CYC_FILL);
    fn_8001A500((Gfx**)((u8*)f + 0x4100));
    gDPFullSync(f->glistp++);
    gSPEndDisplayList(f->glistp++);
    nuGfxTaskStart(dlStart, (s32)(f->glistp - dlStart) * sizeof(Gfx), 0, 1);
    f->bufIdx ^= 1;
}

void fn_8001A290(void) {
    lbl_801FDF68.mode = 0;
    lbl_801FDF68.alpha = 0;
    lbl_801FDF68.wait = 0;
    lbl_801FDF68.onDone = 0;
}

void fn_8001A2B0(u32 color) {
    lbl_801FDF68.r = color >> 8 & 0xf8;
    lbl_801FDF68.g = color >> 3 & 0xf8;
    lbl_801FDF68.b = (color & 0x3e) << 2;
    lbl_801FDF68.alpha = 0xff;
    lbl_801FDF68.mode = 2;
}

s32 fn_8001A2E4(void) {
    FadeState* f = &lbl_801FDF68;
    s32 done = 0;
    if (f->alpha > 0) {
        f->alpha = f->alpha - 8;
        if (f->alpha < 0) {
            f->alpha = 0;
        }
    }
    else {
        f->alpha = 0;
        done = 1;
    }
    return done;
}

/* fade-out step: alpha up to 255, then run onDone once and count down wait; returns 1 when finished */
s32 fn_8001A32C(void) {
    FadeState* f = &lbl_801FDF68;
    s32 done = 0;
    if (f->alpha < 0xff) {
        f->alpha = f->alpha + 8;
        if (f->alpha > 0xff) {
            f->alpha = 0xff;
        }
    }
    else {
        f->alpha = 0xff;
        if (f->onDone != NULL) {
            f->onDone();
            f->onDone = NULL;
        }
        if (f->wait > 0) {
            f->wait = f->wait - 1;
        }
        else {
            done = 1;
        }
    }
    return done;
}

void fn_8001A3D4(void) {
    if (lbl_801FDF68.wait < 0) {
        lbl_801FDF68.mode = 1;
    }
    else {
        lbl_801FDF68.hold = 1;
    }
}

#pragma scheduling off
/* start a fade-out to color; wait = frames to hold at full, onDone = callback at full */
void fn_8001A400(u32 color, s32 wait, void (*onDone)(void)) {
    lbl_801FDF68.hold = 0;
    lbl_801FDF68.mode = 2;
    lbl_801FDF68.r = color >> 8 & 0xf8;
    lbl_801FDF68.g = color >> 3 & 0xf8;
    lbl_801FDF68.b = (color & 0x3e) << 2;
    lbl_801FDF68.wait = wait;
    lbl_801FDF68.onDone = onDone;
}

/* fn_8001A400 + fn_8001A3D4 combined: start the fade and settle immediately if wait < 0 */
void fn_8001A43C(u32 color, s32 wait, void (*onDone)(void)) {
    FadeState* f = &lbl_801FDF68;
    f->hold = 0;
    f->mode = 2;
    f->r = color >> 8 & 0xf8;
    f->g = color >> 3 & 0xf8;
    f->b = (color & 0x3e) << 2;
    f->wait = wait;
    f->onDone = onDone;
    if (wait < 0) {
        f->mode = 1;
    }
    else {
        f->hold = 1;
    }
}

#pragma scheduling reset

/* 1 when the fade has settled */
u32 fn_8001A494(void) {
    FadeState* f = &lbl_801FDF68;
    u32 settled = 1;
    if (f->mode == 1) {
        if (f->alpha != 0) {
            settled = 0;
        }
    }
    else if (f->mode == 2 && f->hold == 0) {
        settled = f->alpha == 0xff;
    }
    return settled;
}

s32 fn_8001A4F0(void) {
    return lbl_801FDF68.mode;
}
