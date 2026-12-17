#include <stdint.h>
#include "firmware.h"

void dotprod(void);

#define N 64u

#define MAC_CLR()       __asm__ volatile (".insn r 0x2B, 0, 0, x0, x0, x0")
#define MAC_NORD(a, b)  __asm__ volatile (".insn r 0x2B, 1, 0, x0, %0, %1" : : "r"(a), "r"(b))
#define MAC_RDLO()      __extension__ ({ uint32_t _r; __asm__ volatile (".insn r 0x2B, 3, 0, %0, x0, x0" : "=r"(_r)); _r; })
#define MUL_HW(a, b)    __extension__ ({ uint32_t _r; __asm__ volatile (".insn r 0x33, 0, 1, %0, %1, %2" : "=r"(_r) : "r"(a), "r"(b)); _r; })

typedef struct { uint32_t cycles, instret, result; } meas_t;

static inline uint32_t rd_cycle(void)
{
    uint32_t c;
    __asm__ volatile ("rdcycle %0" : "=r"(c));
    return c;
}

static inline uint32_t rd_instret(void)
{
    uint32_t c;
    __asm__ volatile ("rdinstret %0" : "=r"(c));
    return c;
}

// maskirq (custom-0): rd = old mask, mask = rs1 (a set bit disables that IRQ)
static inline uint32_t irq_set_mask(uint32_t m)
{
    uint32_t old;
    __asm__ volatile (".insn r 0x0B, 6, 3, %0, %1, x0" : "=r"(old) : "r"(m));
    return old;
}

static uint32_t rng = 0x2468ace1u;

static uint32_t rnd(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

// shift-add multiply, low 32 bits (same for signed and unsigned); no M extension needed
static uint32_t soft_mul(uint32_t x, uint32_t y)
{
    uint32_t p = 0;
    while (y) {
        if (y & 1)
            p += x;
        x <<= 1;
        y >>= 1;
    }
    return p;
}

static meas_t run_empty(void)
{
    meas_t m;
    uint32_t c0, i0, c1, i1, dummy = 0;
    c0 = rd_cycle();
    i0 = rd_instret();
    __asm__ volatile ("" : "+r"(dummy));
    c1 = rd_cycle();
    i1 = rd_instret();
    m.cycles = c1 - c0;
    m.instret = i1 - i0;
    m.result = 0;
    return m;
}

static meas_t run_soft(const int32_t *a, const int32_t *b)
{
    meas_t m;
    uint32_t sum = 0, c0, i0, c1, i1;
    unsigned int i;
    c0 = rd_cycle();
    i0 = rd_instret();
    for (i = 0; i < N; i++)
        sum += soft_mul((uint32_t)a[i], (uint32_t)b[i]);
    __asm__ volatile ("" : "+r"(sum));
    c1 = rd_cycle();
    i1 = rd_instret();
    m.cycles = c1 - c0;
    m.instret = i1 - i0;
    m.result = sum;
    return m;
}

static meas_t run_mul(const int32_t *a, const int32_t *b)
{
    meas_t m;
    uint32_t sum = 0, c0, i0, c1, i1;
    unsigned int i;
    c0 = rd_cycle();
    i0 = rd_instret();
    for (i = 0; i < N; i++)
        sum += MUL_HW(a[i], b[i]);
    __asm__ volatile ("" : "+r"(sum));
    c1 = rd_cycle();
    i1 = rd_instret();
    m.cycles = c1 - c0;
    m.instret = i1 - i0;
    m.result = sum;
    return m;
}

static meas_t run_mac(const int32_t *a, const int32_t *b)
{
    meas_t m;
    uint32_t sum, c0, i0, c1, i1;
    unsigned int i;
    c0 = rd_cycle();
    i0 = rd_instret();
    MAC_CLR();
    for (i = 0; i < N; i++)
        MAC_NORD(a[i], b[i]);
    sum = MAC_RDLO();
    __asm__ volatile ("" : "+r"(sum));
    c1 = rd_cycle();
    i1 = rd_instret();
    m.cycles = c1 - c0;
    m.instret = i1 - i0;
    m.result = sum;
    return m;
}

#define R8(x) x x x x x x x x
#define R32(x) R8(x) R8(x) R8(x) R8(x)

static meas_t run_mac_seq(uint32_t p, uint32_t q)
{
    meas_t m;
    uint32_t c0, i0, c1, i1;
    c0 = rd_cycle();
    i0 = rd_instret();
    R32(MAC_NORD(p, q);)
    c1 = rd_cycle();
    i1 = rd_instret();
    m.cycles = c1 - c0;
    m.instret = i1 - i0;
    m.result = 0;
    return m;
}

static meas_t run_mac_seq16(uint32_t p, uint32_t q)
{
    meas_t m;
    uint32_t c0, i0, c1, i1;
    c0 = rd_cycle();
    i0 = rd_instret();
    R8(MAC_NORD(p, q);) R8(MAC_NORD(p, q);)
    c1 = rd_cycle();
    i1 = rd_instret();
    m.cycles = c1 - c0;
    m.instret = i1 - i0;
    m.result = 0;
    return m;
}

static void report(const char *name, meas_t m, meas_t ovh)
{
    print_str("DOT ");
    print_str(name);
    print_str(" cycles ");
    print_dec(m.cycles - ovh.cycles);
    print_str(" instret ");
    print_dec(m.instret - ovh.instret);
    print_str("\n");
}

void dotprod(void)
{
    int32_t a[N], b[N];
    meas_t ovh, ms, mm, mc, mq, mq16;
    uint32_t old_mask;
    unsigned int i;

    for (i = 0; i < N; i++) {
        a[i] = (int32_t)rnd();
        b[i] = (int32_t)rnd();
    }

    old_mask = irq_set_mask(0xffffffffu);   // no interrupts inside the measurement
    ovh = run_empty();
    ms = run_soft(a, b);
    mm = run_mul(a, b);
    mc = run_mac(a, b);
    mq = run_mac_seq(a[0], b[0]);
    mq16 = run_mac_seq16(a[0], b[0]);
    irq_set_mask(old_mask);

    report("soft", ms, ovh);
    report("mul", mm, ovh);
    report("mac", mc, ovh);
    report("macseq32", mq, ovh);
    report("macseq16", mq16, ovh);

    if (ms.result == mm.result && mm.result == mc.result)
        print_str("DOT check OK\n");
    else
        print_str("DOT check MISMATCH\n");
}
