//NOTICE: DO NOT ADD TO THIS FILE, IT WILL BE LATER MERGED WITH GC.H AND DOUBLEY LINKED WITH DRMARIO

#include <types.h>
#include <dolphin.h>
#include "game/gcstate.h"

extern void GCHandover_write(s32 idx, s32 val);

int lbl_800BE198 = -300;



//void fn_800124A0(s32 /*SND_FXID*/ fid, u4 vol, u4 pan) {
//	sndFXStartEx(fix, vol, pan, 0);
//}

//prototype mismatch
void fn_800124A0(u16 fid, u32 vol, u32 pan) {
    sndFXStartEx(fid, vol, pan, 0);
    return;
}

void gc_soundSetOutputMode(u8 mode) {
    switch (mode) {
        case 0:
            sndOutputMode(0);
            OSSetSoundMode(0);
            GCHandover_write(9, 1);
            break;
        case 2:
            sndOutputMode(2);
            OSSetSoundMode(1);
            GCHandover_write(9, 2);
            break;
        case 1:
        default:
            sndOutputMode(1);
            OSSetSoundMode(1);
            GCHandover_write(9, 0);
            break;
	}
}

extern s32 lbl_801DAFFC;

s32 fn_80012568(s32 arg0) {
    lbl_800BE198 = arg0;
    lbl_801DAFFC = 1;
    return 0;
}

extern s32 fn_800199E4(void);
extern s32 fn_80019A58(void);
extern s32 gc_GetResetFlag(void);
extern void fn_8001610C(void);
extern void fn_80015E74(void);
extern u8 gc_GetDVDDrive(void);

/* open a file from the disc by path and read it into a 32-byte aligned buffer (allocated if arg1 == NULL);
   arg2 = start offset, arg3 = length override, *arg4 = error code, arg5 != 0 pumps fn_80015E74 each pass */
void* fn_80012584(char* path, void* arg1, s32 arg2, u32 arg3, u32* arg4, s32 arg5)
{
    GcState* gc = GCS;
    DVDFileInfo fi;
    u32 start;
    u32 len;
    u32 size;
    void* buf;
    u32 cancelled;
    u16 drive;

    cancelled = 0;
    buf = NULL;
    *arg4 = 0;
    lbl_800BE198 = -100;
    if (!DVDOpen(path, &fi)) {
        *arg4 = 0x13;
        goto done;
    }
    len = fi.length;
    start = (arg2 + 0x1f) & ~0x1f;
    if (len == 0) {
        *arg4 = 0x14;
    }
    else if (start + arg3 > len) {
        *arg4 = 0x15;
    }
    else {
        if (arg3 != 0) {
            len = arg3;
        }
        size = (len + 0x1f) & ~0x1f;
        if (arg1 == NULL) {
            buf = OSAllocFromHeap(__OSCurrHeap, size);
            if (buf != NULL) {
                gc->allocCount++;
            }
        }
        else {
            buf = arg1;
        }
        if (buf == NULL) {
            *arg4 = 0x16;
        }
        else {
            memset(buf, 0xe0, size);
            gc->dvdDone = 0;
            lbl_800BE198 = -200;
            DVDReadAsyncPrio(&fi, buf, size, start, (DVDCallback)fn_80012568, 2);
            do {
                drive = gc_GetDVDDrive();
                if (fn_800199E4()) {
                    cancelled = 1;
                    DVDCancelAll();
                }
                if (fn_80019A58()) {
                    cancelled = 2;
                    DVDCancelAll();
                }
                while (drive != 0) {
                    drive = gc_GetDVDDrive();
                    if (gc->idleHook != NULL) {
                        gc->idleHook();
                    }
                    else {
                        fn_8001610C();
                    }
                    if (drive == 0x18) {
                        while (1) {
                        }
                    }
                    if (gc_GetResetFlag() != 0) {
                        cancelled = 3;
                        DVDCancelAll();
                    }
                }
                if (arg5 != 0) {
                    fn_80015E74();
                }
            } while (gc->dvdDone == 0);
            if (lbl_800BE198 < 0 || cancelled != 0) {
                if (arg1 == NULL && buf != NULL) {
                    OSFreeToHeap(__OSCurrHeap, buf);
                    gc->allocCount--;
                }
                *arg4 = 0x17;
                gc->dvdBufSize = 0;
                buf = NULL;
                switch (cancelled) {
                case 1:
                    *arg4 = 0x27;
                    break;
                case 2:
                    *arg4 = 0x28;
                    break;
                case 3:
                    *arg4 = 0x29;
                    break;
                default:
                    *arg4 = 0x17;
                    break;
                }
            }
            else {
                gc->dvdBufSize = size;
            }
        }
    }
    DVDClose(&fi);
done:
    lbl_800BE198 = -300;
    gc->dvdBusy = 0;
    return buf;
}

u8 gc_GetDVDDrive(void) {
    u8 ret = 0;
    switch (DVDGetDriveStatus()) {
    case -1:
        ret = 0x18;
        break;
    case 4:
        ret = 0x1b;
        break;
    case 5:
        ret = 0x1c;
        break;
    case 6:
        ret = 0x1d;
        break;
    case 0xb:
        ret = 0x20;
        break;
    default:
        ret = 0x0;
        break;
    }
    return ret;
}

void gc_gcInit(void) {
    DVDInit();
    CARDInit();
}

extern s32 gc_memoryCardStatus_set(void* arg0);

#define SLOT_CHECK(n) \
    type[i - 1] = (n); \
    sum = 0; \
    for (k = off; k < off + 8190; k++) { \
        sum += gc->saveBuf[k]; \
    } \
    if (sum == blk[8190] + (blk[8191] << 8)) { \
        counter[i - 1] = blk[1]; \
        valid[i - 1] = 1; \
    }

/* verify the save image in saveBuf: the header must match the status block, then each of the 5 slot blocks
   (type byte, sequence byte, data, 16-bit byte-sum) is validated, type 2/3 slots are paired up by sequence
   number and the newest slot of each type is picked. returns 0, or -1 if the image is corrupt */
s32 fn_800128E8(void) {
    GcState* gc = GCS;
    s32* counter;
    s32* type;
    s32* valid;
    s32* pick;
    s32 i;
    s32 j;
    s32 k;
    s32 t;
    s32 off;
    s32 cnt;
    s32 best;
    u32 cur;
    u32 diff;
    u16 sum;
    u8* blk;

    if (gc->statusSize == 0) {
        gc->statusSize = gc_memoryCardStatus_set(gc->statusBuf);
    }
    if (memcmp(gc->saveBuf, gc->statusBuf, gc->statusSize) != 0) {
        return -1;
    }
    counter = gc->slotCounter;
    type = gc->slotType;
    valid = gc->slotValid;
    pick = gc->slotPick;
    for (i = 1; i < 6; i++) {
        off = i * 0x2000;
        blk = &gc->saveBuf[off];
        type[i - 1] = 0;
        valid[i - 1] = 0;
        if (blk[0] == 1) {
            SLOT_CHECK(1)
        }
        else if (blk[0] == 2) {
            SLOT_CHECK(2)
        }
        else if (blk[0] == 3) {
            SLOT_CHECK(3)
        }
    }
    for (i = 0; i < 5; i++) {
        if (valid[i] != 0 && type[i] == 2) {
            cnt = 0;
            for (j = 0; j < 5; j++) {
                if (valid[j] != 0 && type[j] == 3 && counter[j] == counter[i]) {
                    cnt++;
                }
            }
            if (cnt != 1) {
                valid[i] = 0;
            }
        }
    }
    for (i = 0; i < 5; i++) {
        if (valid[i] != 0 && type[i] == 3) {
            cnt = 0;
            for (j = 0; j < 5; j++) {
                if (valid[j] != 0 && type[j] == 2 && counter[j] == counter[i]) {
                    cnt++;
                }
            }
            if (cnt != 1) {
                valid[i] = 0;
            }
        }
    }
    for (t = 1; t < 4; t++) {
        pick[t - 1] = 0;
        best = -1;
        for (j = 0; j < 5; j++) {
            if (valid[j] != 0 && type[j] == t) {
                if (best == -1) {
                    best = counter[j];
                }
                else {
                    cur = counter[j];
                    if (cur < best) {
                        diff = best - cur;
                    }
                    else {
                        diff = cur - best;
                    }
                    if (diff != 1 && diff != 255) {
                        return -1;
                    }
                    if ((u8)(best + 1) == cur) {
                        best = cur;
                    }
                }
            }
        }
        if (best != -1) {
            for (j = 0; j < 5; j++) {
                if (type[j] == t) {
                    if (valid[j] != 0) {
                        if (best == counter[j]) {
                            pick[t - 1] = j + 1;
                        }
                        else {
                            valid[j] = 0;
                        }
                    }
                }
            }
        }
    }
    return 0;
}


s32 gc_memoryCard_errorCheck(int code, char* name);
s32 gc_memoryCard_errorCheck(int code, char* name) {
    switch (code) { //byte casting?
    case -128:
		return 0x3;
    case -2:
        return 0x6;
    case -3:
		return 0x2;
    case -1:
		return 0x12;
	case -5:
		return 0x11;
	case -6:
		return 0x5;
	case -13:
		return 0x4;
	case 0:
		return 0x0;
	case -10:
		return 0xa;
    case -11:
        return 0xb;
	case -14:
		return 0xc;
	case -4:
		return 0x9;
	case -7:
		return 0xd;
	case -8:
		return 0xe;
	case -9:
        return 0xf;
	case -12:
		return 0x10;
    default:
		return 0x1;
    }
}

extern s32 lbl_801C13A8;

s32 gc_memoryCard_pullFlag(void) {
    lbl_801C13A8 = 1;
    return 0;
}

s32 lbl_801C13A4;
extern u8 lbl_801C13C0[];

/* probe the memory card */
s32 fn_8001337C(s32 chan) {
    s32 rc;
    s32 memSize;

    do {
        rc = gc_memoryCard_errorCheck(CARDProbeEx(chan, &memSize, &lbl_801C13A4), "CARDProbeEx");
    } while (rc == 0x12);
    if (rc == 0 && lbl_801C13A4 != 0x2000) {
        rc = 8;
    }
    return rc;
}

/* mount the memory card in chan and check it */
s32 gc_memoryCard_mount(s32 chan) {
    s32 rc;
    u8* work;

    rc = fn_8001337C(chan);
    if (rc == 0) {
        work = lbl_801C13C0 + chan * 0xa000;
        do {
            rc = gc_memoryCard_errorCheck(CARDMount(chan, work, (CARDCallback)gc_memoryCard_pullFlag), "CARDMount");
        } while (rc == 0x12);
        if (rc == 0 || rc == 5 || rc == 4) {
            do {
                rc = gc_memoryCard_errorCheck(CARDCheck(chan), "CARDCheck");
            } while (rc == 0x12);
        }
    }
    return rc;
}

void gc_memoryCardChange_slot(s32 val) {
    gc_memoryCard_exi = val;
}

s32 gc_memoryCardFormat(s32 chan) {
    s32 rc;
    s32 rc2;

    GCS->pullFlag = 0;
    rc = gc_memoryCard_mount(chan);
    if (rc == 0 || (u32)(rc - 4) < 2) {
        do {
            rc = gc_memoryCard_errorCheck(CARDFormat(chan), "CARDFormat");
        } while (rc == 0x12);
    }
    do {
        rc2 = gc_memoryCard_errorCheck(CARDUnmount(chan), "CARDUnmount");
    } while (rc2 == 0x12);
    if (rc2 == 2) {
        rc2 = 0;
    }
    if (rc != 0) {
        rc2 = rc;
    }
    return rc2;
}

//check free space on the memory card
/* int fn_800134C4(u4 arg0,u4 arg1,uint arg2) {
}*/

extern s32 fn_80013DA0(s32 arg0, u8* arg1);

/* read file `name` (a card-block multiple long) into buf, then verify there is room left for a save */
s32 _gc_memoryCardRead(char* name, void* buf, s32 size)
{
    GcState* gc = GCS;
    CARDFileInfo fi;
    s32 bytesFree;
    s32 filesFree;
    s32 rc;
    s32 rc2;
    s32 rc3;
    s32 opened;

    gc->cardReads = 0;
    if (gc->pullFlag != 0) {
        return 2;
    }
    size = (size / 0x2000 * 0x2000 == size) ? size : (size / 0x2000 + 1) * 0x2000;
    if (gc->pullFlag == 0) {
        do {
            rc = gc_memoryCard_errorCheck(CARDOpen(gc->exi, name, &fi), "CARDOpen");
        } while (rc == 0x12);
    }
    else {
        rc = 2;
    }
    if (rc == 0) {
        gc->cardReads++;
        do {
            rc = gc_memoryCard_errorCheck(CARDRead(&fi, buf, size, 0), "CARDRead");
        } while (rc == 0x12);
        if (rc != 0) {
            return rc;
        }
    }
    opened = gc->cardReads;
    if (gc->pullFlag == 0) {
        do {
            rc2 = gc_memoryCard_errorCheck(CARDFreeBlocks(gc->exi, &bytesFree, &filesFree), "CARDFreeBlocks");
        } while (rc2 == 0x12);
        if (rc2 == 0) {
            if (filesFree + opened < 1) {
                rc2 = 7;
            }
            else if (bytesFree / 0x2000 + opened * 6 < 6) {
                rc2 = 7;
            }
            else {
                rc2 = 0;
            }
        }
    }
    else {
        rc2 = 2;
    }
    do {
        rc3 = gc_memoryCard_errorCheck(CARDClose(&fi), "CARDClose");
    } while (rc3 == 0x12);
    if (rc2 == 0 && (rc2 = rc) == 0) {
        rc2 = rc3;
    }
    return rc2;
}

extern s32* memoryCard_comment;
extern s32* TEX_banner;
extern s32* TLU_banner;
extern s32* TLU_banner;
extern s32* TEX_icon0;
extern s32* TEX_icon1;
extern s32* TEX_icon2;
extern s32* TLU_icon0;

s32 gc_memoryCardStatus_set(void* arg0) {
    u32 offsetBanner = 0x40;
    u32 offsetBannerTlut = 0xc40;
    u32 offsetIcon[8];
    u32 offsetIconTlut = 0x1a40;
    u32 offsetData = 0x1c40;
    offsetIcon[0] = 0xe40;
    offsetIcon[1] = 0x1240;
    offsetIcon[2] = 0x1640;
    
    memcpy(arg0, &memoryCard_comment, 0x40);
    memcpy((u8*)arg0 + offsetBanner, &TEX_banner, 0xc00);
    memcpy((u8*)arg0 + offsetBannerTlut, &TLU_banner, 0x200);
    memcpy((u8*)arg0 + offsetIcon[0], &TEX_icon0, 0x400);
    memcpy((u8*)arg0 + offsetIcon[1], &TEX_icon1, 0x400);
    memcpy((u8*)arg0 + offsetIcon[2], &TEX_icon2, 0x400);
    memcpy((u8*)arg0 + offsetIconTlut, &TLU_icon0, 0x200);

    return offsetData;
}

/* fill in the CARDStat banner/icon layout for the save file */
void gc_memoryCardGet_status(CARDStat* stat) {
    stat->commentAddr = 0;
    stat->iconAddr = 0x40;
    CARDSetBannerFormat(stat, CARD_STAT_BANNER_C8);
    CARDSetIconFormat(stat, 0, CARD_STAT_ICON_C8);
    CARDSetIconFormat(stat, 1, CARD_STAT_ICON_C8);
    CARDSetIconFormat(stat, 2, CARD_STAT_ICON_C8);
    CARDSetIconFormat(stat, 3, CARD_STAT_ICON_C8);
    CARDSetIconFormat(stat, 4, CARD_STAT_ICON_C8);
    CARDSetIconFormat(stat, 5, CARD_STAT_ICON_C8);
    CARDSetIconFormat(stat, 6, CARD_STAT_ICON_C8);
    CARDSetIconFormat(stat, 7, CARD_STAT_ICON_C8);
    CARDSetIconSpeed(stat, 0, CARD_STAT_SPEED_SLOW);
    CARDSetIconSpeed(stat, 1, CARD_STAT_SPEED_SLOW);
    CARDSetIconSpeed(stat, 2, CARD_STAT_SPEED_SLOW);
    CARDSetIconSpeed(stat, 3, CARD_STAT_SPEED_END);
    CARDSetIconSpeed(stat, 4, CARD_STAT_SPEED_END);
    CARDSetIconSpeed(stat, 5, CARD_STAT_SPEED_END);
    CARDSetIconSpeed(stat, 6, CARD_STAT_SPEED_END);
    CARDSetIconSpeed(stat, 7, CARD_STAT_SPEED_END);
    CARDSetIconAnim(stat, CARD_STAT_ANIM_LOOP);
}

/* write up to two buffers into file `name` (creating it if needed) and set its banner/icon status */
s32 _gc_memoryCardWrite(char* name, void* buf1, s32 size1, s32 off1, void* buf2, s32 size2, s32 off2) {
    GcState* gc = GCS;
    CARDFileInfo fi;
    CARDStat stat;
    s32 rc;
    s32 rc2;
    s32 fileNo;

    if (gc->pullFlag != 0) {
        return 2;
    }
    if (gc->pullFlag == 0) {
        do {
            rc = gc_memoryCard_errorCheck(CARDOpen(gc->exi, name, &fi), "CARDOpen");
        } while (rc == 0x12);
    }
    else {
        rc = 2;
    }
    if (rc == 9) {
        if (gc->pullFlag == 0) {
            do {
                rc = gc_memoryCard_errorCheck(CARDCreate(gc->exi, name, size1, &fi), "CARDCreate");
            } while (rc == 0x12);
        }
        else {
            rc = 2;
        }
        if (rc != 0) {
            return rc;
        }
    }
    if (rc == 0) {
        gc_memoryCardGet_status(&stat);
        fileNo = fi.fileNo;
        if (size1 != 0) {
            do {
                rc = gc_memoryCard_errorCheck(CARDWrite(&fi, buf1, size1, off1), "CARDWrite");
            } while (rc == 0x12);
            if (rc != 0) {
                goto close;
            }
        }
        if (size2 != 0) {
            do {
                rc = gc_memoryCard_errorCheck(CARDWrite(&fi, buf2, size2, off2), "CARDWrite");
            } while (rc == 0x12);
            if (rc != 0) {
                goto close;
            }
        }
        do {
            rc = gc_memoryCard_errorCheck(CARDSetStatus(gc->exi, fileNo, &stat), "CARDSetStatus");
        } while (rc == 0x12);
    }
close:
    do {
        rc2 = gc_memoryCard_errorCheck(CARDClose(&fi), "CARDClose");
    } while (rc2 == 0x12);
    if (rc == 0) {
        rc = rc2;
    }
    return rc;
}

/* mount the card, write the save file, unmount */
s32 gc_memoryCardCreate(char* name, void* buf1, s32 size1, s32 off1, void* buf2, s32 size2, s32 off2) {
    GcState* gc = GCS;
    s32 chan;
    s32 rc2;
    s32 rc;

    if (gc->pullFlag != 0) {
        return 2;
    }
    rc = gc_memoryCard_mount(gc->exi);
    if (rc == 0) {
        rc = _gc_memoryCardWrite(name, buf1, size1, off1, buf2, size2, off2);
    }
    chan = gc->exi;
    do {
        rc2 = gc_memoryCard_errorCheck(CARDUnmount(chan), "CARDUnmount");
    } while (rc2 == 0x12);
    if (rc2 == 2) {
        rc2 = 0;
    }
    if (rc != 0) {
        rc2 = rc;
    }
    return rc2;
}

extern void GCHandover_write(s32 idx, s32 val);

/* load the save file from the card and copy section `kind` (0: 512 bytes, 1: 16375 bytes, 2: 2048 bytes) of the
   newest valid slots into out. returns a gc error code (0x26 = corrupt save, 1 = bad kind) */
s32 fn_80013AEC(s32 kind, u8* out) {
    GcState* gc = GCS;
    s32 rc;
    s32 rc2;
    s32 chan;

    gc->pullFlag = 0;
    rc = gc_memoryCard_mount(gc->exi);
    if (rc == 0) {
        rc = _gc_memoryCardRead("ニンテンドーパズルコレクション", gc->saveBuf, 0xc000);
    }
    chan = gc->exi;
    do {
        rc2 = gc_memoryCard_errorCheck(CARDUnmount(chan), "CARDUnmount");
    } while (rc2 == 0x12);
    if (rc2 == 2) {
        rc2 = 0;
    }
    if (rc == 0) {
        rc = rc2;
    }
    if (rc != 0) {
        return rc;
    }
    if (fn_800128E8() != 0) {
        switch (kind) {
        case 0:
            memset(out, 0, 512);
            break;
        case 1:
            memset(out, 0, 16375);
            break;
        case 2:
            memset(out, 0, 2048);
            break;
        }
        return 0x26;
    }
    if (gc->slotPick[0] != 0) {
        GCHandover_write(10, gc->saveBuf[gc->slotPick[0] * 0x2000 + 65]);
        GCHandover_write(12, gc->saveBuf[gc->slotPick[0] * 0x2000 + 66]);
    }
    if (gc->slotPick[2] != 0) {
        GCHandover_write(11, gc->saveBuf[gc->slotPick[2] * 0x2000 + 8189]);
    }
    switch (kind) {
    case 0:
        if (gc->slotPick[0] != 0) {
            memcpy(out, &gc->saveBuf[gc->slotPick[0] * 0x2000 + 5630], 512);
        }
        else {
            memset(out, 0, 512);
        }
        break;
    case 1:
        if (gc->slotPick[1] != 0 && gc->slotPick[2] != 0) {
            memcpy(out, &gc->saveBuf[gc->slotPick[1] * 0x2000 + 2], 8188);
            memcpy(out + 8188, &gc->saveBuf[gc->slotPick[2] * 0x2000 + 2], 8187);
        }
        else {
            memset(out, 0, 16375);
        }
        break;
    case 2:
        if (gc->slotPick[0] != 0) {
            memcpy(out, &gc->saveBuf[gc->slotPick[0] * 0x2000 + 6142], 2048);
        }
        else {
            memset(out, 0, 2048);
        }
        break;
    case 3:
        break;
    default:
        return 1;
    }
    return rc;
}

extern u8 GCHandover_read(s32 idx);

/* sum the 8190 data bytes of the save block at saveBuf[base] and store the 16-bit checksum after them */
#define SAVE_BLOCK_SUM(base) \
    sum = 0; \
    k = (base); \
    for (j = 0; j < 8190; j++) { \
        sum += gc->saveBuf[k++]; \
    } \
    gc->saveBuf[(base) + 8190] = sum % 256; \
    gc->saveBuf[(base) + 8191] = sum / 256;

/* build the save image in saveBuf (header + type 1/2/3 slot blocks) from src for section `kind`;
   0: 512 bytes (slot type 1), 1: 16375 bytes (slot types 2+3), 2: 2048 bytes (slot type 1) */
s32 fn_80013DA0(s32 kind, u8* src) {
    GcState* gc = GCS;
    u8* buf;
    u8* blk;
    u16 sum;
    s32 k;
    s32 j;
    u32 offsetBanner = 0x40;
    u32 offsetBannerTlut = 0xc40;
    u32 offsetIcon[8];
    u32 offsetIconTlut = 0x1a40;

    offsetIcon[0] = 0xe40;
    offsetIcon[1] = 0x1240;
    offsetIcon[2] = 0x1640;
    memset(gc->saveBuf, 0, 0xc000);
    buf = gc->saveBuf;
    memcpy(buf, &memoryCard_comment, 0x40);
    memcpy(buf + offsetBanner, &TEX_banner, 0xc00);
    memcpy(buf + offsetBannerTlut, &TLU_banner, 0x200);
    memcpy(buf + offsetIcon[0], &TEX_icon0, 0x400);
    memcpy(buf + offsetIcon[1], &TEX_icon1, 0x400);
    memcpy(buf + offsetIcon[2], &TEX_icon2, 0x400);
    memcpy(buf + offsetIconTlut, &TLU_icon0, 0x200);
    blk = &gc->saveBuf[0x2000];
    memcpy(blk, &memoryCard_comment, 0x40);
    switch (kind) {
    case 0:
        if (src != NULL) {
            memcpy(&gc->saveBuf[0x2000 + 5630], src, 512);
        }
        *blk = 1;
        gc->saveBuf[0x2001] = 0;
        gc->saveBuf[0x2041] = GCHandover_read(10);
        SAVE_BLOCK_SUM(0x2000)
        break;
    case 1:
        if (src != NULL) {
            memcpy(&gc->saveBuf[0x4002], src, 8188);
        }
        gc->saveBuf[0x4000] = 2;
        gc->saveBuf[0x4001] = 0;
        SAVE_BLOCK_SUM(0x4000)
        if (src != NULL) {
            memcpy(&gc->saveBuf[0x6002], src + 8188, 8187);
        }
        gc->saveBuf[0x6000] = 3;
        gc->saveBuf[0x6001] = 0;
        gc->saveBuf[0x6000 + 8189] = GCHandover_read(11);
        SAVE_BLOCK_SUM(0x6000)
        break;
    case 2:
        if (src != NULL) {
            memcpy(&gc->saveBuf[0x2000 + 6142], src, 2048);
        }
        *blk = 1;
        gc->saveBuf[0x2001] = 0;
        gc->saveBuf[0x2042] = GCHandover_read(12);
        SAVE_BLOCK_SUM(0x2000)
        break;
    case 3:
        break;
    default:
        return 1;
    }
    return 0;
}

/* delete the save file from the memory card in the current slot; arg0 == 0 also clears the save-state cache */
s32 gc_memoryCardDelete(s32 arg0) {
    GcState* gc = GCS;
    s32 rc;
    s32 rc2;
    s32 chan;

    if (gc->pullFlag != 0) {
        return 2;
    }
    rc = gc_memoryCard_mount(gc->exi);
    if (rc == 0) {
        if (gc->pullFlag == 0) {
            do {
                rc = gc_memoryCard_errorCheck(CARDDelete(gc->exi, "ニンテンドーパズルコレクション"), "CARDDelete");
            } while (rc == 0x12);
        }
        else {
            rc = 2;
        }
        if (rc == 0 && arg0 == 0) {
            rc = fn_80013DA0(3, 0);
        }
    }
    chan = gc->exi;
    do {
        rc2 = gc_memoryCard_errorCheck(CARDUnmount(chan), "CARDUnmount");
    } while (rc2 == 0x12);
    if (rc2 == 2) {
        rc2 = 0;
    }
    if (rc != 0) {
        rc2 = rc;
    }
    return rc2;
}

extern s32 lbl_801EB07C[2];

/* result of polling a memory card slot: status, save-file timestamp, free space, and how many save files exist */
typedef struct CardSlotInfo {
    s32 result;
    s32 sec;
    s32 min;
    s32 hour;
    s32 mday;
    s32 mon;
    s32 year;
    s32 wday;
    s32 bytesFree;
    s32 filesFree;
    s32 count;
} CardSlotInfo;

/* probe card slot `chan`; when its state changed and it is usable, mount it and read the save file's timestamp
   and the free space into info */
void fn_800153F0(s32 chan, CardSlotInfo* info) {
    GcState* gc = GCS;
    CARDFileInfo fi;
    CARDStat stat;
    OSCalendarTime ct;
    s32 memSize;
    s32 rc;
    s32 rc2;
    s32 count;
    s32* prev;
    u32 time;
    s32 unmountChan;

    gc->pullFlag = 0;
    info->result = 1;
    do {
        gc->exi = chan;
        rc = gc_memoryCard_errorCheck(CARDProbeEx(chan, &memSize, &gc->probeSize), "CARDProbeEx");
    } while (rc == 0x12);
    if (rc == 0 && gc->probeSize != 0x2000) {
        rc = 8;
    }
    info->result = rc;
    prev = &gc->cardPrev[chan];
    if (info->result != *prev && info->result == 0) {
        info->count = 0;
        info->result = gc_memoryCard_mount(gc->exi);
        if (info->result == 0) {
            if (gc->pullFlag != 0) {
                rc = 2;
            }
            else {
                do {
                    rc = gc_memoryCard_errorCheck(CARDOpen(gc->exi, "ニンテンドーパズルコレクション", &fi), "CARDOpen");
                } while (rc == 0x12);
            }
            if (rc == 0) {
                s32 fileNo = fi.fileNo;
                do {
                    rc2 = gc_memoryCard_errorCheck(CARDGetStatus(gc->exi, fileNo, &stat), "CARDGetStatus");
                } while (rc2 == 0x12);
                do {
                    s32 rc3 = gc_memoryCard_errorCheck(CARDClose(&fi), "CARDClose");
                    if (rc3 != 0x12) {
                        break;
                    }
                } while (1);
                if (rc2 != 0) {
                    rc = rc2;
                }
            }
            time = stat.time;
            if (rc == 0) {
                info->count++;
            }
            count = info->count;
            if (gc->pullFlag != 0) {
                rc = 2;
            }
            else {
                do {
                    rc = gc_memoryCard_errorCheck(CARDFreeBlocks(gc->exi, &info->bytesFree, &info->filesFree), "CARDFreeBlocks");
                } while (rc == 0x12);
                if (rc == 0) {
                    if (info->filesFree + count < 1) {
                        rc = 7;
                    }
                    else if (info->bytesFree / 0x2000 + count * 6 < 6) {
                        rc = 7;
                    }
                    else {
                        rc = 0;
                    }
                }
            }
            info->result = rc;
            if (info->result == 0) {
                OSTicksToCalendarTime((s64)time * OS_TIMER_CLOCK, &ct);
                info->sec = ct.sec;
                info->min = ct.min;
                info->hour = ct.hour;
                info->mday = ct.mday;
                info->mon = ct.mon + 1;
                info->year = ct.year;
                info->wday = ct.wday;
            }
        }
        unmountChan = gc->exi;
        do {
            rc2 = gc_memoryCard_errorCheck(CARDUnmount(unmountChan), "CARDUnmount");
        } while (rc2 == 0x12);
        if (rc2 == 2) {
            rc2 = 0;
        }
        if (info->result == 0) {
            info->result = rc2;
        }
    }
    *prev = info->result;
}

/* reset a pair of "no owner" slots to -1 */
void fn_800153D8(void) {
    lbl_801EB07C[1] = -1;
    lbl_801EB07C[0] = -1;
}


/* run fn_800153F0 on the current card channel, report status 2 */
void fn_800156A4(CardSlotInfo* arg0, s32* status) {
    GcState* gc = GCS;
    s32 chan = gc->exi;
    fn_800153F0(0, arg0);
    *status = 2;
    gc->exi = chan;
}

s32 fn_80015700(s32 arg0) {
    switch (arg0) {
    case 0:
    case 3:
    case 4:
    case 5:
    case 7:
    case 8:
    case 9:
    case 10:
    case 0xb:
    case 0xd:
    case 0xe:
    case 0xf:
    case 0x10:
    case 0x11:
        return 0;
    default:
        return 1;
    }
}

extern s32 lbl_801D73C0[];
s32 lbl_800BE2EC = 1;

/* poll the card slot (unless the card thread is still running) and report 0 for a usable state, 1 otherwise */
s32 fn_80015730(void) {
    GcState* gc = GCS;
    s32 rc;
    s32 memSize;

    if (gc->mcStarted == 0 || (gc->mcStarted != 0 && OSIsThreadTerminated(&gc->mcThread) != 0)) {
        do {
            rc = gc_memoryCard_errorCheck(CARDProbeEx(0, &memSize, &gc->probeSize), "CARDProbeEx");
        } while (rc == 0x12);
        if (rc == 0 && gc->probeSize != 0x2000) {
            rc = 8;
        }
        lbl_800BE2EC = rc;
    }
    switch (lbl_800BE2EC) {
    case 0:
    case 3:
    case 4:
    case 5:
    case 7:
    case 8:
    case 9:
    case 10:
    case 0xb:
    case 0xd:
    case 0xe:
    case 0xf:
    case 0x10:
    case 0x11:
        return 0;
    default:
        return 1;
    }
}

void gc_resetSystem(void) {
    OSResetSystem(0, 0, 1);
    return;
}

void gc_resetHotreset(BOOL forceMenu) {
    OSResetSystem(1, 0, forceMenu);
}

void fn_8001585C(void) {
    GcState* gc = GCS;
    DVDCancelAll();
    OSCancelThread(&gc->dvdThread);
    while (OSIsThreadTerminated(&gc->dvdThread) == 0) {
    }
    lbl_800BE198 = -300;
    gc->dvdState = 0x25;
}

//..
