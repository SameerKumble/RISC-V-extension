#include <stdint.h>
#include "firmware.h"

#define MAC_CLR()       __asm__ volatile (".insn r 0x2B, 0, 0, x0, x0, x0")
#define MAC(a, b)       __extension__ ({ uint32_t _r; __asm__ volatile (".insn r 0x2B, 1, 0, %0, %1, %2" : "=r"(_r) : "r"(a), "r"(b)); _r; })
#define MAC_NORD(a, b)  __asm__ volatile (".insn r 0x2B, 1, 0, x0, %0, %1" : : "r"(a), "r"(b))
#define MAC_RDLO()      __extension__ ({ uint32_t _r; __asm__ volatile (".insn r 0x2B, 3, 0, %0, x0, x0" : "=r"(_r)); _r; })
#define MAC_RDHI()      __extension__ ({ uint32_t _r; __asm__ volatile (".insn r 0x2B, 4, 0, %0, x0, x0" : "=r"(_r)); _r; })
// real MUL instruction (funct7 = 1), even though this file is built for rv32i
#define MUL_HW(a, b)    __extension__ ({ uint32_t _r; __asm__ volatile (".insn r 0x33, 0, 1, %0, %1, %2" : "=r"(_r) : "r"(a), "r"(b)); _r; })

void mactest(void);

static uint32_t errors = 0;
static uint32_t rng = 0x12345678u;

static uint32_t rnd(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

// software reference: signed 32x32 -> 64, shift-add only (no multiply)
static uint64_t ref_mul(int32_t a, int32_t b)
{
    uint32_t ua = a < 0 ? -(uint32_t)a : (uint32_t)a;
    uint32_t ub = b < 0 ? -(uint32_t)b : (uint32_t)b;
    uint64_t x = ua, p = 0;
    while (ub) {
        if (ub & 1) p += x;
        x <<= 1;
        ub >>= 1;
    }
    if ((a < 0) != (b < 0)) p = -p;
    return p;
}

static void check(const char *what, uint32_t got, uint32_t exp)
{
    if (got != exp) {
        if (errors < 10) {
            print_str("\n  FAIL ");
            print_str(what);
            print_str(": got ");
            print_hex(got, 8);
            print_str(" expected ");
            print_hex(exp, 8);
        }
        errors++;
    }
}

static void check_acc(const char *what, uint64_t ref)
{
    check(what, MAC_RDLO(), (uint32_t)ref);
    check(what, MAC_RDHI(), (uint32_t)(ref >> 32));
}

void mactest(void)
{
    uint64_t ref;
    uint32_t r, a, b;
    int i;

    print_str("mac..");

    // 1. 0x80000000 * 0x80000000 = 2^62
    MAC_CLR();
    r = MAC(0x80000000u, 0x80000000u);
    check("min*min rd", r, 0);
    check_acc("min*min acc", 0x4000000000000000ull);

    // 2. carry out of bit 31 into ACC[63:32]
    MAC_CLR();
    MAC_NORD(0x7fffffffu, 2u);               // 0x00000000FFFFFFFE
    check_acc("carry before", 0xFFFFFFFEull);
    MAC_NORD(1u, 2u);                        // + 2 -> 0x0000000100000000
    check_acc("carry", 0x100000000ull);
    MAC_NORD(0xffffffffu, 1u);               // + (-1) -> 0x00000000FFFFFFFF
    check_acc("borrow", 0xFFFFFFFFull);

    // 3. rd = x0 (result discarded, ACC still updated)
    MAC_CLR();
    MAC_NORD(3u, 4u);
    check("rd=x0", MAC_RDLO(), 12u);

    // 4. back-to-back mac instructions
    MAC_CLR();
    uint32_t r1 = MAC(0x12345678u, 0x9abcdef0u);
    uint32_t r2 = MAC(0xdeadbeefu, 0x0badf00du);
    uint32_t r3 = MAC(0xffffffffu, 0xffffffffu);
    uint32_t r4 = MAC(0x80000000u, 1u);
    ref = ref_mul(0x12345678, (int32_t)0x9abcdef0u);
    check("b2b 1", r1, (uint32_t)ref);
    ref += ref_mul((int32_t)0xdeadbeefu, 0x0badf00d);
    check("b2b 2", r2, (uint32_t)ref);
    ref += ref_mul(-1, -1);
    check("b2b 3", r3, (uint32_t)ref);
    ref += ref_mul((int32_t)0x80000000u, 1);
    check("b2b 4", r4, (uint32_t)ref);
    check_acc("b2b acc", ref);

    // 5. mac directly followed by a real MUL
    MAC_CLR();
    r = MAC(123456u, 7u);
    uint32_t m = MUL_HW(1000u, 3000u);
    check("mac before mul", r, 864192u);
    check("mul after mac", m, 3000000u);
    check("acc after mul", MAC_RDLO(), 864192u);

    // 6. random operands, occasional clear
    MAC_CLR();
    ref = 0;
    for (i = 0; i < 64; i++) {
        a = rnd();
        b = rnd();
        if ((i & 7) == 1) a = 0x80000000u;
        if ((i & 7) == 3) b = 0xffffffffu;
        if ((i & 7) == 5) a = 0x7fffffffu;
        if ((rnd() & 15) == 0) {
            MAC_CLR();
            ref = 0;
        }
        r = MAC(a, b);
        ref += ref_mul((int32_t)a, (int32_t)b);
        check("rand rd", r, (uint32_t)ref);
        check("rand hi", MAC_RDHI(), (uint32_t)(ref >> 32));
    }

    if (errors) {
        print_str("\nmac..FAIL\n");
        for (;;) ;      // hang: the testbench reports TIMEOUT instead of PASSED
    }
    print_str("OK\n");
}
