#ifndef GCSTATE_H
#define GCSTATE_H

#include <dolphin/os.h>

/* view over the sys/gc bss starting at gc_memoryCard_exi (0x801C13A0) */
typedef struct GcState {
    s32 exi; /*0x0*/
    s32 probeSize; /*0x4*/
    s32 pullFlag; /*0x8*/
    u8 padC[0x14014];
    s32 isDvdJob; /*0x14020*/
    u8 pad14024[0x2004];
    OSThread mcThread; /*0x16028*/
    s32 mcGameNo; /*0x16340*/
    s32 mcBuffer; /*0x16344*/
    s32 mcResult; /*0x16348*/
    s32 mcStarted; /*0x1634C*/
    u8 pad16350[0x2000];
    OSThread dvdThread; /*0x18350*/
    s32 dvdFirst; /*0x18668*/
    OSThread* dvdWaitThread; /*0x1866C*/
    s32 dvdPath; /*0x18670*/
    s32 dvdBuf; /*0x18674*/
    s32 dvdState; /*0x18678*/
    s32 dvdStarted; /*0x1867C*/
    s32 dvdOffset; /*0x18680*/
    s32 dvdLength; /*0x18684*/
    s32 allocCount; /*0x18688*/
    u8 pad1868C[0x2A8];
    void (*idleHook)(void); /*0x18934*/
    s32 dvdBufSize; /*0x18938*/
    u8 pad1893C[0x1320];
    s32 dvdDone; /*0x19C5C*/
    s32 dvdBusy; /*0x19C60*/
    u8 pad19C64[0x1C];
    u8 saveBuf[57344]; /*0x19C80*/
    s32 statusSize; /*0x27C80*/
    u8 statusBuf[8196]; /*0x27C84*/
    s32 slotCounter[5]; /*0x29C88*/
    u8 pad29C9C[0x4];
    s32 slotType[5]; /*0x29CA0*/
    s32 slotPick[3]; /*0x29CB4*/
    u8 pad29CC0[0x4];
    s32 slotValid[5]; /*0x29CC4*/
    s32 cardReads; /*0x29CD8*/
    s32 cardPrev[2]; /*0x29CDC*/
    u8 pad29CE4[0x4];
    OSAlarm dvdAlarm; /*0x29CE8*/
    OSThread* alarmThread; /*0x29D10*/
    u8 pad29D14[0x4];
    u8 errBuf[512]; /*0x29D18*/
    u8 pad29F18[0xA7E4];
    void* fileBuf[3]; /*0x346FC*/
    u8 pad34708[0x8];
    u64 fileSize[3]; /*0x34710*/
} GcState;

extern s32 gc_memoryCard_exi;
#define GCS ((GcState*)&gc_memoryCard_exi)

#endif
