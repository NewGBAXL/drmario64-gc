#ifndef _DOLPHIN_OSSEMAPHORE
#define _DOLPHIN_OSSEMAPHORE

#include "types.h"

#include "dolphin/os/OSThread.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct OSSemaphore {
    s32 count;
    OSThreadQueue queue;
} OSSemaphore;

void OSInitSemaphore(OSSemaphore* sem, s32 count);
s32 OSWaitSemaphore(OSSemaphore* sem);
s32 OSSignalSemaphore(OSSemaphore* sem);

#ifdef __cplusplus
}
#endif

#endif
