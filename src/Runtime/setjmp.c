#include <types.h>

typedef int jmp_buf_t[0x40];

asm int __setjmp(register jmp_buf_t env) {
    nofralloc
    mflr r5
    mfcr r6
    stw r5, 0(r3)
    stw r6, 4(r3)
    stw r1, 8(r3)
    stw r2, 0xc(r3)
    stmw r13, 0x14(r3)
    mffs f0
    stfd f14, 0x60(r3)
    stfd f15, 0x68(r3)
    stfd f16, 0x70(r3)
    stfd f17, 0x78(r3)
    stfd f18, 0x80(r3)
    stfd f19, 0x88(r3)
    stfd f20, 0x90(r3)
    stfd f21, 0x98(r3)
    stfd f22, 0xa0(r3)
    stfd f23, 0xa8(r3)
    stfd f24, 0xb0(r3)
    stfd f25, 0xb8(r3)
    stfd f26, 0xc0(r3)
    stfd f27, 0xc8(r3)
    stfd f28, 0xd0(r3)
    stfd f29, 0xd8(r3)
    stfd f30, 0xe0(r3)
    stfd f31, 0xe8(r3)
    stfd f0, 0xf0(r3)
    li r3, 0
    blr
}

asm void gclongjmp(register jmp_buf_t env, register int val) {
    nofralloc
    lwz r5, 0(r3)
    lwz r6, 4(r3)
    mtlr r5
    mtcrf 255, r6
    lwz r1, 8(r3)
    lwz r2, 0xc(r3)
    lmw r13, 0x14(r3)
    lfd f14, 0x60(r3)
    lfd f15, 0x68(r3)
    lfd f16, 0x70(r3)
    lfd f17, 0x78(r3)
    lfd f18, 0x80(r3)
    lfd f19, 0x88(r3)
    lfd f20, 0x90(r3)
    lfd f21, 0x98(r3)
    lfd f22, 0xa0(r3)
    lfd f23, 0xa8(r3)
    lfd f24, 0xb0(r3)
    lfd f25, 0xb8(r3)
    lfd f26, 0xc0(r3)
    lfd f27, 0xc8(r3)
    lfd f28, 0xd0(r3)
    lfd f29, 0xd8(r3)
    lfd f30, 0xe0(r3)
    lfd f0, 0xf0(r3)
    lfd f31, 0xe8(r3)
    cmpwi r4, 0
    mr r3, r4
    mtfsf 255, f0
    bnelr
    li r3, 1
    blr
}
