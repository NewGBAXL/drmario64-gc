#include <types.h>
#include <dolphin/os.h>

//START FILE 1

//start some thread

/* reset-button / disc-eject watcher state: the whole 0x801F9C10 bss block of this file */
typedef struct Gc2State {
    /* 0x0000 */ s32 resetFlag;       /* 0 none, 2 reset system, 3 hot reset */
    /* 0x0004 */ u8 pad4[4];
    /* 0x0008 */ u8 thread[0x318];    /* OSThread */
    /* 0x0320 */ u8 stack[0x4000];    /* thread stack (top at 0x4320) */
    /* 0x4320 */ s32 held[4];         /* per pad: expected-controller-present latch */
    /* 0x4330 */ s64 heldSince[4];    /* OSTime when the latch was set */
    /* 0x4350 */ s32 resetButtonPrev;
    /* 0x4354 */ s32 pad4354;
} Gc2State;

typedef struct Gc2Pad {
    u8 pad0[4];
    u16 id;
    u8 pad6[18];
} Gc2Pad;

Gc2State gc2State;

void* fn_80019774(void* arg);
s32 fn_800199E4(void);
s32 fn_80019C1C(void);

void fn_8001970C(void) {
    Gc2State* st = &gc2State;
    if (OSIsThreadTerminated((OSThread*)st->thread) != 0) {
        OSCreateThread((OSThread*)st->thread, fn_80019774, 0, &st->held[0], 0x1000, 0x1e, 1);
        OSResumeThread((OSThread*)st->thread);
    }
    return;
}

/* thread: watch the four pads for the soft-reset combo (held 500ms) and the reset button */
void* fn_80019774(void* arg) {
    Gc2State* st = &gc2State;
    Gc2Pad pads[4];
    u16 expect[4];
    s32 i;
    s32* held = st->held;
    s64* heldSince = st->heldSince;

    for (i = 0; i < 4; i++) {
        st->held[i] = 0;
        st->heldSince[i] = 0;
    }
    st->resetFlag = 0;
    while (1) {
        for (i = 0; i < 4; i++) {
            pads[i].id = 0;
            fn_800179D8(&pads[i], i);
            if (SIProbe(i) == 0x40000) {
                expect[i] = 0x1310;
            } else {
                expect[i] = 0x1600;
            }
            if ((pads[i].id & 0xfff0) == expect[i] && fn_80019C1C() != 0) {
                if (held[i] != 0) {
                    if ((u32)OSTicksToMilliseconds((u32)OSGetTime() - (u32)heldSince[i]) >= 500) {
                        st->resetFlag = 3;
                        held[i] = 0;
                        heldSince[i] = OSGetTime();
                    }
                } else {
                    held[i] = 1;
                    heldSince[i] = OSGetTime();
                }
            } else {
                held[i] = 0;
                heldSince[i] = 0;
            }
            if (st->resetFlag != 0) {
                held[i] = 0;
            }
        }
        if (fn_800199E4() != 0) {
            st->resetFlag = 2;
        }
    }
}

void fn_800198F8(void) {
    if (gc2State.resetFlag == 2) {
        do {
            do {
            } while (CARDCheck(0) == -1);
        } while (CARDCheck(1) == -1);
        VISetBlack(1);
        VIFlush();
        GXAbortFrame();
        GXDrawDone();
        VIWaitForRetrace();
        gc_resetSystem();
    }
    return;
}

void fn_80019960(void) {
    VISetBlack(1);
    VIFlush();
    GXAbortFrame();
    GXDrawDone();
    VIWaitForRetrace();
    return;
}

s32 gc_GetResetFlag(void) {
    return gc2State.resetFlag;
}

void gc_PutResetNone(void) {
    Gc2State* st = &gc2State;
    s32 i;

    st->resetFlag = 0;
    for (i = 0; i < 4; i++) {
        st->held[i] = 0;
        st->heldSince[i] = 0;
    }
}

s32 fn_800199E4(void) {
    Gc2State* st = &gc2State;
    int iVar1;

    iVar1 = OSGetResetButtonState();
    if ((st->resetButtonPrev != 0) && (iVar1 == 0)) {
        st->resetButtonPrev = 0;
        if (gc_GetDVDDrive() != 0x18) {
            return 1;
        }
    }
    st->resetButtonPrev = iVar1;
    return 0;
}

/* single-pad (pad 0) variant of the watcher; returns 1 when the 500ms hold completes */
u32 fn_80019A58(void) {
    Gc2State* st = &gc2State;
    Gc2Pad padBuf;
    u16 expectBuf;
    Gc2Pad* pad = &padBuf;
    u16* expect = &expectBuf;
    s32* held = st->held;
    s64* heldSince = st->heldSince;

    pad->id = 0;
    fn_800179D8(pad, 0);
    if (SIProbe(0) == 0x40000) {
        *expect = 0x1310;
    } else {
        *expect = 0x1600;
    }
    if ((pad->id & 0xfff0) == *expect && fn_80019C1C() != 0) {
        if (held[0] != 0) {
            if ((u32)OSTicksToMilliseconds((u32)OSGetTime() - (u32)heldSince[0]) >= 500) {
                held[0] = 0;
                heldSince[0] = OSGetTime();
                if (gc_GetDVDDrive() != 0x18) {
                    return 1;
                }
            }
        } else {
            held[0] = 1;
            heldSince[0] = OSGetTime();
        }
    } else {
        held[0] = 0;
        heldSince[0] = 0;
    }
    if (st->resetFlag != 0) {
        held[0] = 0;
    }
    return 0;
}

void fn_80019B88(void) {
    if (DVDCheckDisk() == 0) {
        VISetBlack(1);
        VIFlush();
        GXAbortFrame();
        GXDrawDone();
        VIWaitForRetrace();
        gc_resetHotreset(0);
    }
    return;
}

//umm is this what this is??
void gc_WaitForReset(void) {
    do {
    } while (PADRecalibrate(0xf0000000) == 0);
    do {
        do {
        } while (CARDCheck(0) == -1);
    } while (CARDCheck(1) == -1);
    return;
}

//START FILE 2?

s32 lbl_800BE590[1] = {0}; //data

s32 fn_80019C1C(void) {
    if (lbl_800BE590[0] != 0) {
        return 1;
    }
    else {
        if (gc_GetDVDDrive() != 0) {
            return 1;
        }
        else {
            return 0;
        }
    }
}

void fn_80019C68(void) {
    lbl_800BE590[0] = 0;
    return;
}

void fn_80019C78(void) {
    Gc2State* st = &gc2State;
    s32 i;

    lbl_800BE590[0] = 1;
    st->resetFlag = 0;
    for (i = 0; i < 4; i++) {
        st->held[i] = 0;
        st->heldSince[i] = 0;
    }
    return;
}

//probably part of file 2
s32 fn_80019CC8(u8 arg0, u16* arg1) {
    s32* puVar1 = (s32*)fn_800179C4();
    *arg1 = *(s16*)(puVar1 + 1);
    return *puVar1;
}


