/*
 * enc.c: A64 encoder for the assembler, over the operands parse.c produced (include/arch/a64/a64.h).
 *
 * A sorted mnemonic table maps each mnemonic to an encoder class and its
 * base opcode; the class function checks the operand shapes and fills the
 * fields.  Aliases (mov, cmp, tst, lsl, cset, ...) map to their canonical
 * instruction the way LLVM's AArch64AsmParser chooses them, so the
 * encodings are the ones clang produces.
 */
#include "arch/a64/a64.h"
#include "arch/a64/isa.h"
#include "arch/a64/forms.h"
#include <string.h>
#include <strings.h>
#include <pthread.h>
#include "common/span.h"

struct SysReg {
    const char *name;
    uint16_t enc;
    uint8_t rw;
};
static const SysReg sysregs[] = {
#include "../a64sysreg.inc"
};

static int lc_cmp(const char *a, size_t n, const char *b)
{
    for (size_t i = 0; i < n; i++) {
        int ca;
        if (a[i] >= 'A' && a[i] <= 'Z') {
            ca = a[i] + 32;
        } else {
            ca = a[i];
        }
        int cb = static_cast<unsigned char>(b[i]);
        if (!cb)
            return 1;
        if (ca != cb)
            return ca - cb;
    }
    if (b[n]) {
        return -1;
    } else {
        return 0;
    }
}

static int cinum(const char *s, size_t n, int max)
{
    if (!n || n > 2)
        return -1;
    int v = 0;
    for (auto entry : common::vspan(s, n)) {
        if (entry < '0' || entry > '9')
            return -1;
        v = v * 10 + entry - '0';
    }
    if (v <= max) {
        return v;
    } else {
        return -1;
    }
}

/* case-insensitive FNV-1a, for the lookup tables built once below */
static uint32_t lc_hash(const char *s, size_t n)
{
    uint32_t h = 2166136261u;
    for (auto entry : common::vspan(s, n))
        h = (h ^ (static_cast<uint8_t>(entry) | 32)) * 16777619u;
    return h ^ h >> 15;
}

constexpr auto SRH = 4096;
static uint16_t srh[SRH]; /* sysregs index + 1, 0 = empty */
static pthread_once_t srh_once = PTHREAD_ONCE_INIT;

static void srh_build(void)
{
    for (size_t i = 0; i < sizeof sysregs / sizeof sysregs[0]; i++) {
        uint32_t j =
            lc_hash(sysregs[i].name, strlen(sysregs[i].name)) & (SRH - 1);
        while (srh[j])
            j = (j + 1) & (SRH - 1);
        srh[j] = static_cast<uint16_t>(i + 1);
    }
}

int a64_sysreg(const char *name, size_t len, int write)
{
    (void)write;
    pthread_once(&srh_once, srh_build);
    for (uint32_t j = lc_hash(name, len) & (SRH - 1); srh[j];
         j = (j + 1) & (SRH - 1)) {
        const SysReg *r = &sysregs[srh[j] - 1];
        if (!lc_cmp(name, len, r->name))
            return r->enc;
    }
    /* generic S<op0>_<op1>_C<n>_C<m>_<op2> */
    if (len >= 11 && (name[0] == 's' || name[0] == 'S')) {
        int f[5], k = 0;
        const char *p = name + 1, *e = name + len;
        while (p < e && k < 5) {
            if (k == 2 || k == 3) {
                if (*p != 'c' && *p != 'C')
                    return -1;
                p++;
            }
            const char *s = p;
            while (p < e && *p != '_')
                p++;
            f[k] = cinum(s, static_cast<size_t>(p - s), 15);
            if (f[k] < 0)
                return -1;
            k++;
            if (p < e)
                p++;
        }
        if (k != 5 || f[0] > 3 || f[1] > 7 || f[4] > 7)
            return -1;
        return f[0] << 14 | f[1] << 11 | f[2] << 7 | f[3] << 3 | f[4];
    }
    return -1;
}

static const char *conds[] = {"eq", "ne", "hs", "lo", "mi", "pl", "vs", "vc",
                              "hi", "ls", "ge", "lt", "gt", "le", "al", "nv"};

int a64_cond(const char *s, size_t n)
{
    if (n != 2)
        return -1;
    char a = static_cast<char>(s[0] | 32), b = static_cast<char>(s[1] | 32);
    for (int i = 0; i < 16; i++)
        if (conds[i][0] == a && conds[i][1] == b)
            return i;
    if (a == 'c' && b == 's')
        return A64_HS;
    if (a == 'c' && b == 'c')
        return A64_LO;
    return -1;
}

/* bitmask immediate: LLVM's processLogicalImmediate */
static int shifted_mask(uint64_t v)
{
    return v && (((v | (v - 1)) + 1) & (v | (v - 1))) == 0;
}

int a64_logimm(uint64_t imm, int is64)
{
    unsigned regsize;
    if (is64) {
        regsize = 64;
    } else {
        regsize = 32;
    }
    if (imm == 0 || imm == ~0ull ||
        (regsize != 64 && (imm >> regsize || imm == (~0ull >> (64 - regsize)))))
        return -1;
    unsigned size = regsize;
    do {
        size /= 2;
        uint64_t mask = (1ull << size) - 1;
        if ((imm & mask) != ((imm >> size) & mask)) {
            size *= 2;
            break;
        }
    } while (size > 2);
    uint64_t mask = ~0ull >> (64 - size);
    unsigned cto, i;
    imm &= mask;
    if (shifted_mask(imm)) {
        i = static_cast<unsigned>(__builtin_ctzll(imm));
        cto = static_cast<unsigned>(__builtin_ctzll(~(imm >> i)));
    } else {
        imm |= ~mask;
        if (!shifted_mask(~imm))
            return -1;
        unsigned clo = static_cast<unsigned>(__builtin_clzll(~imm));
        i = 64 - clo;
        cto = clo + static_cast<unsigned>(__builtin_ctzll(~imm)) - (64 - size);
    }
    unsigned immr = (size - i) & (size - 1);
    uint64_t nimms = ~static_cast<uint64_t>(size - 1) << 1;
    nimms |= cto - 1;
    unsigned n = ((nimms >> 6) & 1) ^ 1;
    return static_cast<int>(n << 12 | immr << 6 | (nimms & 0x3f));
}

/* ---------------------------------------------------------------- helpers */

struct Ctx {
    const A64Op *op;
    int n;
    uint32_t *out;
    A64Fix *fix;
    const char **err;
    const char *mn;
};

#define FAIL(msg)                                                              \
    do {                                                                       \
        *c->err = (msg);                                                       \
        return -1;                                                             \
    } while (0)
#define BADOPS FAIL("invalid operand for instruction")

static int isreg(const A64Op *o)
{
    return o->kind == A64O_REG;
}
static int isgpr(const A64Op *o)
{
    return o->kind == A64O_REG && (o->cls == A64_X || o->cls == A64_W);
}
static int isx(const A64Op *o)
{
    return o->kind == A64O_REG && o->cls == A64_X;
}
static int isw(const A64Op *o)
{
    return o->kind == A64O_REG && o->cls == A64_W;
}
static int issp(const A64Op *o)
{
    return isgpr(o) && o->sp;
}
static int iszr(const A64Op *o)
{
    return isgpr(o) && o->reg == 31 && !o->sp;
}
static int isimm(const A64Op *o)
{
    return o->kind == A64O_IMM;
}
static int iscimm(const A64Op *o)
{
    return o->kind == A64O_IMM && !o->hassym && !o->mod;
}
static unsigned R(const A64Op *o)
{
    return o->reg;
}

static int setfix(Ctx *c, uint32_t type, const A64Op *o)
{
    c->fix->type = type;
    c->fix->v = o->v;
    return 0;
}

/* register-number checks: no SP where ZR is meant and vice versa */
static int gpr_nosp(const A64Op *o)
{
    return isgpr(o) && !o->sp;
}

static unsigned arr_q(unsigned arr)
{
    return arr == A64_16B || arr == A64_8H || arr == A64_4S || arr == A64_2D ||
           arr == A64_1Q;
}
static int arr_size(unsigned arr)
{
    switch (arr) {
    case A64_8B:
    case A64_16B:
    case A64_ELB:
        return 0;
    case A64_4H:
    case A64_8H:
    case A64_ELH:
        return 1;
    case A64_2S:
    case A64_4S:
    case A64_ELS:
        return 2;
    case A64_1D:
    case A64_2D:
    case A64_ELD:
        return 3;
    case A64_1Q:
    case A64_ELQ:
        return 4;
    }
    return -1;
}
static int arr_bits(unsigned arr)
{
    if (arr_q(arr)) {
        return 128;
    } else {
        return 64;
    }
}

/* ---------------------------------------------------------------- classes */

enum {
    K_ADDSUB,
    K_CMP,
    K_NEG,
    K_LOGIC,
    K_TST,
    K_MOV,
    K_MOVW,
    K_SHIFT,
    K_BFX,
    K_BFM,
    K_BFI,
    K_ADR,
    K_B,
    K_BCOND,
    K_CBZ,
    K_TBZ,
    K_BR,
    K_RET,
    K_LDST,
    K_LDSTU,
    K_LDSTT,
    K_LDP,
    K_LDX,
    K_STX,
    K_PRFM,
    K_FIXED,
    K_HINT,
    K_BTI,
    K_EXC,
    K_BARRIER,
    K_MSR,
    K_MRS,
    K_DC,
    K_IC,
    K_TLBI,
    K_SYS,
    K_CSEL,
    K_CSET,
    K_CNEG,
    K_CCMP,
    K_DP1,
    K_MUL,
    K_CRC,
    K_DP2,
    K_EXTR,
    K_VLD1,
    K_VREV,
    K_DUP,
    K_EXT,
    K_MOVI,
    K_VSHIFT,
    K_VPERM,
    K_PMULL,
    K_FMOV,
    K_SHA3,
    K_SHA2,
    K_CPY,
    K_SET,
    K_V3,
    K_UMOV,
    K_AT,
    K_RDVL,
    K_PREG,
    K_V2,
    K_TBL,
    K_SHA512,
    K_LDR_REP,
    K_INS,
    K_MTE,
    K_MTEM,
    K_VNOT,
    K_SMOV,
    K_ACROSS,
    K_VMISC,
    K_ADDP,
    K_IALIAS,
    K_PAC,
    K_FP,
};

struct Mn {
    a64_op op;
    uint8_t k;
    uint32_t base;
    uint32_t x;
};

/* sorted by name */
static const Mn mns[] = {
    {a64_op::abs, K_IALIAS, 0x5ac02000, 3},
    {a64_op::adc, K_DP2, 0x1a000000, 0},
    {a64_op::adcs, K_DP2, 0x3a000000, 0},
    {a64_op::add, K_ADDSUB, 0, 0},
    {a64_op::addg, K_PAC, 0x91800000, 17},
    {a64_op::addp, K_ADDP, 0x0e20bc00, 0},
    {a64_op::adds, K_ADDSUB, 1, 0},
    {a64_op::addv, K_ACROSS, 0x0e31b800, 0},
    {a64_op::adr, K_ADR, 0x10000000, 0},
    {a64_op::adrp, K_ADR, 0x90000000, 1},
    {a64_op::aesd, K_V2, 0x4e285800, 0},
    {a64_op::aese, K_V2, 0x4e284800, 0},
    {a64_op::aesimc, K_V2, 0x4e287800, 0},
    {a64_op::aesmc, K_V2, 0x4e286800, 0},
    {a64_op::and_, K_LOGIC, 0, 0},
    {a64_op::ands, K_LOGIC, 3, 0},
    {a64_op::asr, K_SHIFT, 2, 0},
    {a64_op::at, K_AT, 0, 0},
    {a64_op::autda, K_PAC, 0xdac11800, 3},
    {a64_op::autdb, K_PAC, 0xdac11c00, 3},
    {a64_op::autdza, K_PAC, 0xdac13be0, 1},
    {a64_op::autdzb, K_PAC, 0xdac13fe0, 1},
    {a64_op::autia, K_PAC, 0xdac11000, 3},
    {a64_op::autia1716, K_FIXED, 0xd503219f, 0},
    {a64_op::autiasp, K_FIXED, 0xd50323bf, 0},
    {a64_op::autiaz, K_FIXED, 0xd503239f, 0},
    {a64_op::autib, K_PAC, 0xdac11400, 3},
    {a64_op::autib1716, K_FIXED, 0xd50321df, 0},
    {a64_op::autibsp, K_FIXED, 0xd50323ff, 0},
    {a64_op::autibz, K_FIXED, 0xd50323df, 0},
    {a64_op::autiza, K_PAC, 0xdac133e0, 1},
    {a64_op::autizb, K_PAC, 0xdac137e0, 1},
    {a64_op::b, K_B, 0x14000000, R_AARCH64_JUMP26},
    {a64_op::bcax, K_SHA512, 0xce200000, 3},
    {a64_op::bfc, K_IALIAS, 0, 5},
    {a64_op::bfi, K_BFI, 1, 0},
    {a64_op::bfm, K_BFM, 1, 0},
    {a64_op::bfxil, K_BFX, 1, 0},
    {a64_op::bic, K_LOGIC, 0, 1},
    {a64_op::bics, K_LOGIC, 3, 1},
    {a64_op::bif, K_V3, 0x2ee01c00, 0},
    {a64_op::bit, K_V3, 0x2ea01c00, 0},
    {a64_op::bl, K_B, 0x94000000, R_AARCH64_CALL26},
    {a64_op::blr, K_BR, 0xd63f0000, 0},
    {a64_op::blraa, K_PAC, 0xd73f0800, 4},
    {a64_op::blraaz, K_PAC, 0xd63f081f, 2},
    {a64_op::blrab, K_PAC, 0xd73f0c00, 4},
    {a64_op::blrabz, K_PAC, 0xd63f0c1f, 2},
    {a64_op::br, K_BR, 0xd61f0000, 0},
    {a64_op::braa, K_PAC, 0xd71f0800, 4},
    {a64_op::braaz, K_PAC, 0xd61f081f, 2},
    {a64_op::brab, K_PAC, 0xd71f0c00, 4},
    {a64_op::brabz, K_PAC, 0xd61f0c1f, 2},
    {a64_op::brk, K_EXC, 0xd4200000, 0},
    {a64_op::bsl, K_V3, 0x2e601c00, 0},
    {a64_op::bti, K_BTI, 0xd503241f, 0},
    {a64_op::cbnz, K_CBZ, 0x35000000, 0},
    {a64_op::cbz, K_CBZ, 0x34000000, 0},
    {a64_op::ccmn, K_CCMP, 0x3a400000, 0},
    {a64_op::ccmp, K_CCMP, 0x7a400000, 0},
    {a64_op::chkfeat, K_PAC, 0xd503251f, 8},
    {a64_op::cinc, K_CNEG, 0x1a800400, 0},
    {a64_op::cinv, K_CNEG, 0x5a800000, 0},
    {a64_op::clrbhb, K_FIXED, 0xd50322df, 0},
    {a64_op::clrex, K_FIXED, 0xd5033f5f, 0},
    {a64_op::cls, K_DP1, 0x5ac01400, 0},
    {a64_op::clz, K_DP1, 0x5ac01000, 0},
    {a64_op::cmeq, K_VPERM, 0x2e208c00, 0},
    {a64_op::cmge, K_VPERM, 0x0e203c00, 0},
    {a64_op::cmgt, K_VPERM, 0x0e203400, 0},
    {a64_op::cmhi, K_VPERM, 0x2e203400, 0},
    {a64_op::cmhs, K_VPERM, 0x2e203c00, 0},
    {a64_op::cmn, K_CMP, 1, 0},
    {a64_op::cmp, K_CMP, 3, 0},
    {a64_op::cmpp, K_PAC, 0xbac0001f, 20},
    {a64_op::cmtst, K_VPERM, 0x0e208c00, 0},
    {a64_op::cneg, K_CNEG, 0x5a800400, 0},
    {a64_op::cnt, K_IALIAS, 0x5ac01c00, 3},
    {a64_op::cpye, K_CPY, 0x1d800400, 0},
    {a64_op::cpyen, K_CPY, 0x1d800400, 12},
    {a64_op::cpyern, K_CPY, 0x1d800400, 8},
    {a64_op::cpyert, K_CPY, 0x1d800400, 2},
    {a64_op::cpyewn, K_CPY, 0x1d800400, 4},
    {a64_op::cpyewt, K_CPY, 0x1d800400, 1},
    {a64_op::cpyfe, K_CPY, 0x19800400, 0},
    {a64_op::cpyfen, K_CPY, 0x19800400, 12},
    {a64_op::cpyfern, K_CPY, 0x19800400, 8},
    {a64_op::cpyfert, K_CPY, 0x19800400, 2},
    {a64_op::cpyfewn, K_CPY, 0x19800400, 4},
    {a64_op::cpyfewt, K_CPY, 0x19800400, 1},
    {a64_op::cpyfm, K_CPY, 0x19400400, 0},
    {a64_op::cpyfmn, K_CPY, 0x19400400, 12},
    {a64_op::cpyfmrn, K_CPY, 0x19400400, 8},
    {a64_op::cpyfmrt, K_CPY, 0x19400400, 2},
    {a64_op::cpyfmwn, K_CPY, 0x19400400, 4},
    {a64_op::cpyfmwt, K_CPY, 0x19400400, 1},
    {a64_op::cpyfp, K_CPY, 0x19000400, 0},
    {a64_op::cpyfpn, K_CPY, 0x19000400, 12},
    {a64_op::cpyfprn, K_CPY, 0x19000400, 8},
    {a64_op::cpyfprt, K_CPY, 0x19000400, 2},
    {a64_op::cpyfpwn, K_CPY, 0x19000400, 4},
    {a64_op::cpyfpwt, K_CPY, 0x19000400, 1},
    {a64_op::cpym, K_CPY, 0x1d400400, 0},
    {a64_op::cpymn, K_CPY, 0x1d400400, 12},
    {a64_op::cpymrn, K_CPY, 0x1d400400, 8},
    {a64_op::cpymrt, K_CPY, 0x1d400400, 2},
    {a64_op::cpymwn, K_CPY, 0x1d400400, 4},
    {a64_op::cpymwt, K_CPY, 0x1d400400, 1},
    {a64_op::cpyp, K_CPY, 0x1d000400, 0},
    {a64_op::cpypn, K_CPY, 0x1d000400, 12},
    {a64_op::cpyprn, K_CPY, 0x1d000400, 8},
    {a64_op::cpyprt, K_CPY, 0x1d000400, 2},
    {a64_op::cpypwn, K_CPY, 0x1d000400, 4},
    {a64_op::cpypwt, K_CPY, 0x1d000400, 1},
    {a64_op::crc32b, K_CRC, 0x1ac04000, 0},
    {a64_op::crc32cb, K_CRC, 0x1ac05000, 0},
    {a64_op::crc32ch, K_CRC, 0x1ac05400, 0},
    {a64_op::crc32cw, K_CRC, 0x1ac05800, 0},
    {a64_op::crc32cx, K_CRC, 0x9ac05c00, 1},
    {a64_op::crc32h, K_CRC, 0x1ac04400, 0},
    {a64_op::crc32w, K_CRC, 0x1ac04800, 0},
    {a64_op::crc32x, K_CRC, 0x9ac04c00, 1},
    {a64_op::csdb, K_FIXED, 0xd503229f, 0},
    {a64_op::csel, K_CSEL, 0x1a800000, 0},
    {a64_op::cset, K_CSET, 0x1a9f07e0, 0},
    {a64_op::csetm, K_CSET, 0x5a9f03e0, 0},
    {a64_op::csinc, K_CSEL, 0x1a800400, 0},
    {a64_op::csinv, K_CSEL, 0x5a800000, 0},
    {a64_op::csneg, K_CSEL, 0x5a800400, 0},
    {a64_op::ctz, K_IALIAS, 0x5ac01800, 3},
    {a64_op::dc, K_DC, 0, 0},
    {a64_op::dgh, K_FIXED, 0xd50320df, 0},
    {a64_op::dmb, K_BARRIER, 0xd50330bf, 0},
    {a64_op::dsb, K_BARRIER, 0xd503309f, 0},
    {a64_op::dup, K_DUP, 0, 0},
    {a64_op::eon, K_LOGIC, 2, 1},
    {a64_op::eor, K_LOGIC, 2, 0},
    {a64_op::eor3, K_SHA512, 0xce000000, 3},
    {a64_op::eret, K_FIXED, 0xd69f03e0, 0},
    {a64_op::eretaa, K_FIXED, 0xd69f0bff, 0},
    {a64_op::eretab, K_FIXED, 0xd69f0fff, 0},
    {a64_op::esb, K_FIXED, 0xd503221f, 0},
    {a64_op::ext, K_EXT, 0x2e000000, 0},
    {a64_op::extr, K_EXTR, 0x13800000, 0},
    {a64_op::fabs, K_FP, 0x1e20c000, 2},
    {a64_op::fadd, K_FP, 0x1e202800, 1},
    {a64_op::fccmp, K_FP, 0x1e200400, 5},
    {a64_op::fccmpe, K_FP, 0x1e200410, 5},
    {a64_op::fcmp, K_FP, 0x1e202000, 4},
    {a64_op::fcmpe, K_FP, 0x1e202010, 4},
    {a64_op::fcsel, K_FP, 0x1e200c00, 6},
    {a64_op::fcvt, K_FP, 0x1e224000, 9},
    {a64_op::fcvtas, K_FP, 0x1e240000, 7},
    {a64_op::fcvtau, K_FP, 0x1e250000, 7},
    {a64_op::fcvtms, K_FP, 0x1e300000, 7},
    {a64_op::fcvtmu, K_FP, 0x1e310000, 7},
    {a64_op::fcvtns, K_FP, 0x1e200000, 7},
    {a64_op::fcvtnu, K_FP, 0x1e210000, 7},
    {a64_op::fcvtps, K_FP, 0x1e280000, 7},
    {a64_op::fcvtpu, K_FP, 0x1e290000, 7},
    {a64_op::fcvtzs, K_FP, 0x1e380000, 7},
    {a64_op::fcvtzu, K_FP, 0x1e390000, 7},
    {a64_op::fdiv, K_FP, 0x1e201800, 1},
    {a64_op::fmadd, K_FP, 0x1f000000, 3},
    {a64_op::fmax, K_FP, 0x1e204800, 1},
    {a64_op::fmaxnm, K_FP, 0x1e206800, 1},
    {a64_op::fmin, K_FP, 0x1e205800, 1},
    {a64_op::fminnm, K_FP, 0x1e207800, 1},
    {a64_op::fmov, K_FMOV, 0, 0},
    {a64_op::fmsub, K_FP, 0x1f008000, 3},
    {a64_op::fmul, K_FP, 0x1e200800, 1},
    {a64_op::fneg, K_FP, 0x1e214000, 2},
    {a64_op::fnmadd, K_FP, 0x1f200000, 3},
    {a64_op::fnmsub, K_FP, 0x1f208000, 3},
    {a64_op::fnmul, K_FP, 0x1e208800, 1},
    {a64_op::frinta, K_FP, 0x1e264000, 2},
    {a64_op::frinti, K_FP, 0x1e27c000, 2},
    {a64_op::frintm, K_FP, 0x1e254000, 2},
    {a64_op::frintn, K_FP, 0x1e244000, 2},
    {a64_op::frintp, K_FP, 0x1e24c000, 2},
    {a64_op::frintx, K_FP, 0x1e274000, 2},
    {a64_op::frintz, K_FP, 0x1e25c000, 2},
    {a64_op::fsqrt, K_FP, 0x1e21c000, 2},
    {a64_op::fsub, K_FP, 0x1e203800, 1},
    {a64_op::gmi, K_PAC, 0x9ac01400, 5},
    {a64_op::hint, K_HINT, 0xd503201f, 0},
    {a64_op::hlt, K_EXC, 0xd4400000, 0},
    {a64_op::hvc, K_EXC, 0xd4000002, 0},
    {a64_op::ic, K_IC, 0, 0},
    {a64_op::ins, K_INS, 0, 0},
    {a64_op::irg, K_PAC, 0x9ac01000, 16},
    {a64_op::isb, K_BARRIER, 0xd50330df, 1},
    {a64_op::ld1, K_VLD1, 0x0c400000, 0},
    {a64_op::ld1r, K_LDR_REP, 0x0d40c000, 1},
    {a64_op::ld2, K_VLD1, 0x0c400000, 2},
    {a64_op::ld2r, K_LDR_REP, 0x0d60c000, 2},
    {a64_op::ld3, K_VLD1, 0x0c400000, 3},
    {a64_op::ld3r, K_LDR_REP, 0x0d40e000, 3},
    {a64_op::ld4, K_VLD1, 0x0c400000, 4},
    {a64_op::ld4r, K_LDR_REP, 0x0d60e000, 4},
    {a64_op::ldapur, K_PAC, 0x99400000, 12},
    {a64_op::ldapurb, K_PAC, 0x19400000, 11},
    {a64_op::ldapurh, K_PAC, 0x59400000, 11},
    {a64_op::ldapursb, K_PAC, 0x19800000, 13},
    {a64_op::ldapursh, K_PAC, 0x59800000, 13},
    {a64_op::ldapursw, K_PAC, 0x99800000, 14},
    {a64_op::ldaxr, K_LDX, 0x085ffc00, 0},
    {a64_op::ldg, K_MTE, 0xd9600000, 1},
    {a64_op::ldgm, K_MTEM, 0xd9e00000, 0},
    {a64_op::ldnp, K_LDP, 0, 1 | 2},
    {a64_op::ldp, K_LDP, 0, 1},
    {a64_op::ldpsw, K_LDP, 0, 1 | 4},
    {a64_op::ldr, K_LDST, 0x01, 0xff},
    {a64_op::ldraa, K_PAC, 0xf8200400, 6},
    {a64_op::ldrab, K_PAC, 0xf8a00400, 6},
    {a64_op::ldrb, K_LDST, 0x01, 0},
    {a64_op::ldrh, K_LDST, 0x01, 1},
    {a64_op::ldrsb, K_LDST, 0x02, 0},
    {a64_op::ldrsh, K_LDST, 0x02, 1},
    {a64_op::ldrsw, K_LDST, 0x02, 2},
    {a64_op::ldtr, K_LDSTT, 0x01, 0xff},
    {a64_op::ldtrb, K_LDSTT, 0x01, 0},
    {a64_op::ldtrh, K_LDSTT, 0x01, 1},
    {a64_op::ldur, K_LDSTU, 0x01, 0xff},
    {a64_op::ldurb, K_LDSTU, 0x01, 0},
    {a64_op::ldurh, K_LDSTU, 0x01, 1},
    {a64_op::ldursb, K_LDSTU, 0x02, 0},
    {a64_op::ldursh, K_LDSTU, 0x02, 1},
    {a64_op::ldursw, K_LDSTU, 0x02, 2},
    {a64_op::ldxr, K_LDX, 0x085f7c00, 0},
    {a64_op::lsl, K_SHIFT, 0, 0},
    {a64_op::lsr, K_SHIFT, 1, 0},
    {a64_op::madd, K_MUL, 0x1b000000, 1},
    {a64_op::mneg, K_MUL, 0x1b00fc00, 0},
    {a64_op::mov, K_MOV, 0, 0},
    {a64_op::movi, K_MOVI, 0, 0},
    {a64_op::movk, K_MOVW, 0x72800000, 0},
    {a64_op::movn, K_MOVW, 0x12800000, 0},
    {a64_op::movz, K_MOVW, 0x52800000, 0},
    {a64_op::mrs, K_MRS, 0xd5300000, 0},
    {a64_op::msr, K_MSR, 0xd5100000, 0},
    {a64_op::msub, K_MUL, 0x1b008000, 1},
    {a64_op::mul, K_MUL, 0x1b007c00, 0},
    {a64_op::mvn, K_NEG, 0x2a2003e0, 1},
    {a64_op::mvni, K_MOVI, 0x00000000, 1},
    {a64_op::neg, K_NEG, 0x4b0003e0, 0},
    {a64_op::negs, K_NEG, 0x6b0003e0, 0},
    {a64_op::ngc, K_IALIAS, 0x5a0003e0, 2},
    {a64_op::ngcs, K_IALIAS, 0x7a0003e0, 2},
    {a64_op::nop, K_FIXED, 0xd503201f, 0},
    {a64_op::not_, K_VNOT, 0x2e205800, 0},
    {a64_op::orn, K_LOGIC, 1, 1},
    {a64_op::orr, K_LOGIC, 1, 0},
    {a64_op::pacda, K_PAC, 0xdac10800, 3},
    {a64_op::pacdb, K_PAC, 0xdac10c00, 3},
    {a64_op::pacdza, K_PAC, 0xdac12be0, 1},
    {a64_op::pacdzb, K_PAC, 0xdac12fe0, 1},
    {a64_op::pacga, K_PAC, 0x9ac03000, 5},
    {a64_op::pacia, K_PAC, 0xdac10000, 3},
    {a64_op::pacia1716, K_FIXED, 0xd503211f, 0},
    {a64_op::paciasp, K_FIXED, 0xd503233f, 0},
    {a64_op::paciaz, K_FIXED, 0xd503231f, 0},
    {a64_op::pacib, K_PAC, 0xdac10400, 3},
    {a64_op::pacib1716, K_FIXED, 0xd503215f, 0},
    {a64_op::pacibsp, K_FIXED, 0xd503237f, 0},
    {a64_op::pacibz, K_FIXED, 0xd503235f, 0},
    {a64_op::paciza, K_PAC, 0xdac123e0, 1},
    {a64_op::pacizb, K_PAC, 0xdac127e0, 1},
    {a64_op::pfalse, K_PREG, 0x2518e400, 0},
    {a64_op::pmul, K_V3, 0x2e209c00, 1},
    {a64_op::pmull, K_PMULL, 0x0e20e000, 0},
    {a64_op::pmull2, K_PMULL, 0x4e20e000, 0},
    {a64_op::prfm, K_PRFM, 0, 0},
    {a64_op::prfum, K_PAC, 0xf8800000, 15},
    {a64_op::psb, K_PAC, 0xd503223f, 7},
    {a64_op::pssbb, K_FIXED, 0xd503349f, 0},
    {a64_op::rbit, K_DP1, 0x5ac00000, 0},
    {a64_op::rdffr, K_PREG, 0x2519f000, 0},
    {a64_op::rdsvl, K_RDVL, 0x04bf5800, 0},
    {a64_op::rdvl, K_RDVL, 0x04bf5000, 0},
    {a64_op::ret, K_RET, 0xd65f0000, 0},
    {a64_op::retaa, K_FIXED, 0xd65f0bff, 0},
    {a64_op::retab, K_FIXED, 0xd65f0fff, 0},
    {a64_op::rev, K_DP1, 0x5ac00800, 1},
    {a64_op::rev16, K_VREV, 0x0e201800, 0x5ac00400},
    {a64_op::rev32, K_VREV, 0x2e200800, 0xdac00800},
    {a64_op::rev64, K_VREV, 0x0e200800, 0xdac00c00},
    {a64_op::ror, K_SHIFT, 3, 0},
    {a64_op::saddlv, K_ACROSS, 0x0e303800, 1},
    {a64_op::sb, K_FIXED, 0xd50330ff, 0},
    {a64_op::sbc, K_DP2, 0x5a000000, 0},
    {a64_op::sbcs, K_DP2, 0x7a000000, 0},
    {a64_op::sbfiz, K_BFI, 0, 0},
    {a64_op::sbfm, K_BFM, 0, 0},
    {a64_op::sbfx, K_BFX, 0, 0},
    {a64_op::scvtf, K_FP, 0x1e220000, 8},
    {a64_op::sdiv, K_DP2, 0x1ac00c00, 0},
    {a64_op::sete, K_SET, 0x19c08400, 0},
    {a64_op::seten, K_SET, 0x19c08400, 2},
    {a64_op::setet, K_SET, 0x19c08400, 1},
    {a64_op::setetn, K_SET, 0x19c08400, 3},
    {a64_op::setffr, K_FIXED, 0x252c9000, 0},
    {a64_op::setm, K_SET, 0x19c04400, 0},
    {a64_op::setmn, K_SET, 0x19c04400, 2},
    {a64_op::setmt, K_SET, 0x19c04400, 1},
    {a64_op::setmtn, K_SET, 0x19c04400, 3},
    {a64_op::setp, K_SET, 0x19c00400, 0},
    {a64_op::setpn, K_SET, 0x19c00400, 2},
    {a64_op::setpt, K_SET, 0x19c00400, 1},
    {a64_op::setptn, K_SET, 0x19c00400, 3},
    {a64_op::sev, K_FIXED, 0xd503209f, 0},
    {a64_op::sevl, K_FIXED, 0xd50320bf, 0},
    {a64_op::sha1c, K_SHA3, 0x5e000000, 0},
    {a64_op::sha1h, K_SHA2, 0x5e280800, 0},
    {a64_op::sha1m, K_SHA3, 0x5e002000, 0},
    {a64_op::sha1p, K_SHA3, 0x5e001000, 0},
    {a64_op::sha1su0, K_SHA3, 0x5e003000, 1},
    {a64_op::sha1su1, K_SHA2, 0x5e281800, 1},
    {a64_op::sha256h, K_SHA3, 0x5e004000, 2},
    {a64_op::sha256h2, K_SHA3, 0x5e005000, 2},
    {a64_op::sha256su0, K_SHA2, 0x5e282800, 1},
    {a64_op::sha256su1, K_SHA3, 0x5e006000, 1},
    {a64_op::sha512h, K_SHA512, 0xce608000, 0},
    {a64_op::sha512h2, K_SHA512, 0xce608400, 0},
    {a64_op::sha512su0, K_SHA512, 0xcec08000, 1},
    {a64_op::sha512su1, K_SHA512, 0xce608800, 2},
    {a64_op::shl, K_VSHIFT, 0x0f005400, 0},
    {a64_op::sli, K_VSHIFT, 0x2f005400, 0},
    {a64_op::smaddl, K_MUL, 0x9b200000, 3},
    {a64_op::smax, K_IALIAS, 0x1ac06000, 4},
    {a64_op::smaxv, K_ACROSS, 0x0e30a800, 0},
    {a64_op::smc, K_EXC, 0xd4000003, 0},
    {a64_op::smin, K_IALIAS, 0x1ac06800, 4},
    {a64_op::sminv, K_ACROSS, 0x0e31a800, 0},
    {a64_op::smnegl, K_MUL, 0x9b20fc00, 2},
    {a64_op::smov, K_SMOV, 0x0e002c00, 0},
    {a64_op::smsubl, K_MUL, 0x9b208000, 3},
    {a64_op::smulh, K_DP2, 0x9b407c00, 1},
    {a64_op::smull, K_MUL, 0x9b207c00, 2},
    {a64_op::sri, K_VSHIFT, 0x2f004400, 1},
    {a64_op::srshr, K_VSHIFT, 0x0f002400, 1},
    {a64_op::srsra, K_VSHIFT, 0x0f003400, 1},
    {a64_op::ssbb, K_FIXED, 0xd503309f, 0},
    {a64_op::sshr, K_VSHIFT, 0x0f000400, 1},
    {a64_op::ssra, K_VSHIFT, 0x0f001400, 1},
    {a64_op::st1, K_VLD1, 0x0c000000, 0},
    {a64_op::st2, K_VLD1, 0x0c000000, 2},
    {a64_op::st2g, K_MTE, 0xd9a00000, 0},
    {a64_op::st3, K_VLD1, 0x0c000000, 3},
    {a64_op::st4, K_VLD1, 0x0c000000, 4},
    {a64_op::stg, K_MTE, 0xd9200000, 0},
    {a64_op::stgm, K_MTEM, 0xd9a00000, 0},
    {a64_op::stgp, K_PAC, 0x69000000, 21},
    {a64_op::stlur, K_PAC, 0x99000000, 12},
    {a64_op::stlurb, K_PAC, 0x19000000, 11},
    {a64_op::stlurh, K_PAC, 0x59000000, 11},
    {a64_op::stlxr, K_STX, 0x0800fc00, 0},
    {a64_op::stnp, K_LDP, 0, 2},
    {a64_op::stp, K_LDP, 0, 0},
    {a64_op::str, K_LDST, 0x00, 0xff},
    {a64_op::strb, K_LDST, 0x00, 0},
    {a64_op::strh, K_LDST, 0x00, 1},
    {a64_op::sttr, K_LDSTT, 0x00, 0xff},
    {a64_op::sttrb, K_LDSTT, 0x00, 0},
    {a64_op::sttrh, K_LDSTT, 0x00, 1},
    {a64_op::stur, K_LDSTU, 0x00, 0xff},
    {a64_op::sturb, K_LDSTU, 0x00, 0},
    {a64_op::sturh, K_LDSTU, 0x00, 1},
    {a64_op::stxr, K_STX, 0x08007c00, 0},
    {a64_op::stz2g, K_MTE, 0xd9e00000, 0},
    {a64_op::stzg, K_MTE, 0xd9600000, 0},
    {a64_op::stzgm, K_MTEM, 0xd9200000, 0},
    {a64_op::sub, K_ADDSUB, 2, 0},
    {a64_op::subg, K_PAC, 0xd1800000, 17},
    {a64_op::subp, K_PAC, 0x9ac00000, 5},
    {a64_op::subps, K_PAC, 0xbac00000, 5},
    {a64_op::subs, K_ADDSUB, 3, 0},
    {a64_op::svc, K_EXC, 0xd4000001, 0},
    {a64_op::sxtb, K_IALIAS, 0, 0x07},
    {a64_op::sxth, K_IALIAS, 0, 0x0f},
    {a64_op::sxtw, K_IALIAS, 0, 0x1f},
    {a64_op::sys, K_SYS, 0xd5080000, 0},
    {a64_op::sysl, K_PAC, 0xd5280000, 10},
    {a64_op::tbl, K_TBL, 0x0e000000, 0},
    {a64_op::tbnz, K_TBZ, 0x37000000, 0},
    {a64_op::tbx, K_TBL, 0x0e001000, 0},
    {a64_op::tbz, K_TBZ, 0x36000000, 0},
    {a64_op::tlbi, K_TLBI, 0, 0},
    {a64_op::trn1, K_VPERM, 0x0e002800, 0},
    {a64_op::trn2, K_VPERM, 0x0e006800, 0},
    {a64_op::tsb, K_PAC, 0xd503225f, 7},
    {a64_op::tst, K_TST, 0, 0},
    {a64_op::uadalp, K_VMISC, 0x2e206800, 1},
    {a64_op::uaddlp, K_VMISC, 0x2e202800, 1},
    {a64_op::uaddlv, K_ACROSS, 0x2e303800, 1},
    {a64_op::ubfiz, K_BFI, 2, 0},
    {a64_op::ubfm, K_BFM, 2, 0},
    {a64_op::ubfx, K_BFX, 2, 0},
    {a64_op::ucvtf, K_FP, 0x1e230000, 8},
    {a64_op::udiv, K_DP2, 0x1ac00800, 0},
    {a64_op::umaddl, K_MUL, 0x9ba00000, 3},
    {a64_op::umax, K_IALIAS, 0x1ac06400, 4},
    {a64_op::umaxv, K_ACROSS, 0x2e30a800, 0},
    {a64_op::umin, K_IALIAS, 0x1ac06c00, 4},
    {a64_op::uminv, K_ACROSS, 0x2e31a800, 0},
    {a64_op::umnegl, K_MUL, 0x9ba0fc00, 2},
    {a64_op::umov, K_UMOV, 0, 0},
    {a64_op::umsubl, K_MUL, 0x9ba08000, 3},
    {a64_op::umulh, K_DP2, 0x9bc07c00, 1},
    {a64_op::umull, K_MUL, 0x9ba07c00, 2},
    {a64_op::uqsub, K_VPERM, 0x2e202c00, 0},
    {a64_op::urshr, K_VSHIFT, 0x2f002400, 1},
    {a64_op::ursra, K_VSHIFT, 0x2f003400, 1},
    {a64_op::ushr, K_VSHIFT, 0x2f000400, 1},
    {a64_op::usra, K_VSHIFT, 0x2f001400, 1},
    {a64_op::uxtb, K_IALIAS, 2, 0x07},
    {a64_op::uxth, K_IALIAS, 2, 0x0f},
    {a64_op::uxtw, K_IALIAS, 2, 0x1f},
    {a64_op::uzp1, K_VPERM, 0x0e001800, 0},
    {a64_op::uzp2, K_VPERM, 0x0e005800, 0},
    {a64_op::wfe, K_FIXED, 0xd503205f, 0},
    {a64_op::wfet, K_PAC, 0xd5031000, 1},
    {a64_op::wfi, K_FIXED, 0xd503207f, 0},
    {a64_op::wfit, K_PAC, 0xd5031020, 1},
    {a64_op::wrffr, K_PREG, 0x25289000, 5},
    {a64_op::xpacd, K_PAC, 0xdac147e0, 1},
    {a64_op::xpaci, K_PAC, 0xdac143e0, 1},
    {a64_op::xpaclri, K_FIXED, 0xd50320ff, 0},
    {a64_op::yield, K_FIXED, 0xd503203f, 0},
    {a64_op::zip1, K_VPERM, 0x0e003800, 0},
    {a64_op::zip2, K_VPERM, 0x0e007800, 0},
};

/* the table's row of each op (text becomes an op once, in lookup) */
static uint16_t mn_row[a64_op_count]; /* row + 1, 0 = none */
static pthread_once_t mn_once = PTHREAD_ONCE_INIT;

static void mn_build(void)
{
    for (size_t i = 0; i < sizeof mns / sizeof mns[0]; i++)
        mn_row[static_cast<size_t>(mns[i].op)] = static_cast<uint16_t>(i + 1);
}

static const Mn *lookup(const char *s, size_t n)
{
    pthread_once(&mn_once, mn_build);
    char lower[32];
    if (n >= sizeof lower)
        return nullptr;
    for (size_t i = 0; i < n; i++) {
        lower[i] = s[i];
        if (s[i] >= 'A' && s[i] <= 'Z')
            lower[i] = static_cast<char>(s[i] | 32);
    }
    a64_op op;
    if (!a64_op_find(std::string_view(lower, n), op))
        return nullptr;
    unsigned row = mn_row[static_cast<size_t>(op)];
    if (!row)
        return nullptr;
    return &mns[row - 1];
}

/* ---------------------------------------------------------------- integer data processing */

static int addsub_imm(Ctx *c, int sf, int op, int s, unsigned rd, unsigned rn,
                      const A64Op *im, const A64Op *sh)
{
    int lsl12 = 0;
    if (sh) {
        if (sh->kind != A64O_SHIFT || sh->shift != A64_LSL ||
            (sh->imm != 0 && sh->imm != 12))
            BADOPS;
        lsl12 = sh->imm == 12;
    }
    if (im->hassym || im->mod) {
        uint32_t r;
        switch (im->mod) {
        case A64_MOD_LO12:
            r = R_AARCH64_ADD_ABS_LO12_NC;
            break;
        case A64_MOD_TLSDESC_LO12:
            r = R_AARCH64_TLSDESC_ADD_LO12;
            break;
        case A64_MOD_TPREL_HI12:
            r = R_AARCH64_TLSLE_ADD_TPREL_HI12;
            lsl12 = 1;
            break;
        case A64_MOD_TPREL_LO12:
            r = R_AARCH64_TLSLE_ADD_TPREL_LO12;
            break;
        case A64_MOD_TPREL_LO12_NC:
            r = R_AARCH64_TLSLE_ADD_TPREL_LO12_NC;
            break;
        case A64_MOD_DTPREL_HI12:
            r = R_AARCH64_TLSLD_ADD_DTPREL_HI12;
            lsl12 = 1;
            break;
        case A64_MOD_DTPREL_LO12:
            r = R_AARCH64_TLSLD_ADD_DTPREL_LO12;
            break;
        case A64_MOD_DTPREL_LO12_NC:
            r = R_AARCH64_TLSLD_ADD_DTPREL_LO12_NC;
            break;
        default:
            FAIL("invalid immediate");
        }
        *c->out = a64_addsub_imm(sf, op, s, rd, rn, 0, lsl12);
        return setfix(c, r, im);
    }
    int64_t v = im->imm;
    if (!sh && v < 0 && v > -4096 * 4096LL) {
        v = -v;
        op ^= 1;
    }
    if (!sh && v > 0xfff && !(v & 0xfff) && v <= 0xfff000) {
        v >>= 12;
        lsl12 = 1;
    }
    if (v < 0 || v > 0xfff)
        FAIL("expected compatible register, symbol or integer in range [0, "
             "4095]");
    *c->out =
        a64_addsub_imm(sf, op, s, rd, rn, static_cast<unsigned>(v), lsl12);
    return 0;
}

static int ext_option(const A64Op *sh, int sf, unsigned *opt, unsigned *amt,
                      int rm_w)
{
    unsigned o, a = 0;
    if (!sh) {
        if (rm_w) {
            o = 2;
        } else if (sf) {
            o = 3;
        } else {
            o = 2;
        }
    } else if (sh->kind != A64O_SHIFT)
        return -1;
    else {
        switch (sh->shift) {
        case A64_LSL: {
            if (sf) {
                o = 3;
            } else {
                o = 2;
            }
        } break;
        case A64_UXTB:
            o = 0;
            break;
        case A64_UXTH:
            o = 1;
            break;
        case A64_UXTW:
            o = 2;
            break;
        case A64_UXTX:
            o = 3;
            break;
        case A64_SXTB:
            o = 4;
            break;
        case A64_SXTH:
            o = 5;
            break;
        case A64_SXTW:
            o = 6;
            break;
        case A64_SXTX:
            o = 7;
            break;
        default:
            return -1;
        }
        if (sh->hasamt) {
            a = static_cast<unsigned>(sh->imm);
        } else {
            a = 0;
        }
        if (a > 4)
            return -1;
    }
    *opt = o;
    *amt = a;
    return 0;
}

static int addsub_reg(Ctx *c, int sf, int op, int s, const A64Op *d,
                      const A64Op *n, const A64Op *m, const A64Op *sh)
{
    /* "add x0, x1, w2" needs an extend: clang rejects it without one */
    if (sf && isw(m) && !sh)
        BADOPS;
    int ext =
        issp(d) || issp(n) || (sf && isw(m)) || (sh && sh->shift >= A64_UXTB);
    if (ext) {
        unsigned opt, amt;
        if (ext_option(sh, sf, &opt, &amt, isw(m)))
            BADOPS;
        *c->out = 0x0b200000u | static_cast<uint32_t>(sf) << 31 |
                  static_cast<uint32_t>(op) << 30 |
                  static_cast<uint32_t>(s) << 29 | R(m) << 16 | opt << 13 |
                  amt << 10 | R(n) << 5 | R(d);
        return 0;
    }
    unsigned st = 0, amt = 0;
    if (sh) {
        if (sh->kind != A64O_SHIFT || sh->shift > A64_ASR)
            BADOPS;
        st = sh->shift;
        amt = static_cast<unsigned>(sh->imm);
        unsigned int selected;
        if (sf) {
            selected = 64u;
        } else {
            selected = 32u;
        }
        if (amt >= selected)
            BADOPS;
    }
    *c->out = a64_addsub_reg(sf, op, s, R(d), R(n), R(m), st, amt);
    return 0;
}

static int vec3(Ctx *c, uint32_t base, int sized)
{
    const A64Op *o = c->op;
    if (c->n != 3 || o[0].kind != A64O_VREG || o[1].kind != A64O_VREG ||
        o[2].kind != A64O_VREG)
        BADOPS;
    int sz = arr_size(o[0].arr);
    if (sz < 0 || sz > 3)
        BADOPS;
    *c->out = base | arr_q(o[0].arr) << 30 |
              (sized ? static_cast<uint32_t>(sz) << 22 : 0) | R(&o[2]) << 16 |
              R(&o[1]) << 5 | R(&o[0]);
    return 0;
}

static int k_addsub(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    int op = static_cast<int>(m->base >> 1), s = static_cast<int>(m->base & 1);
    if (c->n == 3 && o[0].kind == A64O_VREG) {
        uint32_t base_2;
        if (op) {
            base_2 = 0x2e208400;
        } else {
            base_2 = 0x0e208400;
        }
        return vec3(c, base_2, 1);
    }
    if (c->n == 3 && isreg(&o[0]) && o[0].cls == A64_D) {
        *c->out = (op ? 0x7ee08400u : 0x5ee08400u) | R(&o[2]) << 16 |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    if (c->n < 3 || c->n > 4 || !isgpr(&o[0]) || !isgpr(&o[1]))
        BADOPS;
    int sf = isx(&o[0]);
    if (isx(&o[1]) != sf)
        BADOPS;
    if (isimm(&o[2])) {
        if ((s && issp(&o[0])) || (!s && iszr(&o[0])) || iszr(&o[1]))
            BADOPS;
        return addsub_imm(c, sf, op, s, R(&o[0]), R(&o[1]), &o[2],
                          c->n == 4 ? &o[3] : nullptr);
    }
    if (!isgpr(&o[2]))
        BADOPS;
    const A64Op *selected;
    if (c->n == 4) {
        selected = &o[3];
    } else {
        selected = nullptr;
    }
    return addsub_reg(c, sf, op, s, &o[0], &o[1], &o[2], selected);
}

static int k_cmp(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    int op = m->base == 3; /* cmp = subs, cmn = adds */
    if (c->n < 2 || c->n > 3 || !isgpr(&o[0]))
        BADOPS;
    int sf = isx(&o[0]);
    A64Op zr = o[0];
    zr.reg = 31;
    zr.sp = 0;
    if (isimm(&o[1]))
        return addsub_imm(c, sf, op, 1, 31, R(&o[0]), &o[1],
                          c->n == 3 ? &o[2] : nullptr);
    if (!isgpr(&o[1]))
        BADOPS;
    const A64Op *selected;
    if (c->n == 3) {
        selected = &o[2];
    } else {
        selected = nullptr;
    }
    return addsub_reg(c, sf, op, 1, &zr, &o[0], &o[1], selected);
}

static int k_vnot(Ctx *c, const Mn *m);

static int k_neg(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (m->x && c->n == 2 &&
        o[0].kind == A64O_VREG) { /* mvn Vd.T, Vn.T = not */
        static const Mn vnot = {a64_op::not_, K_VNOT, 0x2e205800, 0};
        return k_vnot(c, &vnot);
    }
    if (c->n < 2 || c->n > 3 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]))
        BADOPS;
    int sf = isx(&o[0]);
    unsigned st = 0, amt = 0;
    if (c->n == 3) {
        if (o[2].kind != A64O_SHIFT || o[2].shift > (m->x ? A64_ROR : A64_ASR))
            BADOPS;
        st = o[2].shift;
        amt = static_cast<unsigned>(o[2].imm);
    }
    *c->out = m->base | static_cast<uint32_t>(sf) << 31 | st << 22 |
              R(&o[1]) << 16 | amt << 10 | R(&o[0]);
    return 0;
}

static int logic_reg(Ctx *c, int sf, unsigned opc, int n, unsigned rd,
                     unsigned rn, const A64Op *rm, const A64Op *sh)
{
    unsigned st = 0, amt = 0;
    if (sh) {
        if (sh->kind != A64O_SHIFT || sh->shift > A64_ROR)
            BADOPS;
        st = sh->shift;
        amt = static_cast<unsigned>(sh->imm);
        unsigned int selected;
        if (sf) {
            selected = 64u;
        } else {
            selected = 32u;
        }
        if (amt >= selected)
            BADOPS;
    }
    *c->out = a64_logic_reg(sf, opc, n, rd, rn, R(rm), st, amt);
    return 0;
}

static int k_logic(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    unsigned opc = m->base;
    int inv = static_cast<int>(m->x);
    if (o[0].kind == A64O_VREG && c->n >= 2 && iscimm(&o[1]) &&
        (opc == 1 && !inv ? 1 : opc == 0 && inv)) {
        /* orr/bic Vd.T, #imm8{, lsl #n}: modified immediate */
        int sz = arr_size(o[0].arr);
        unsigned sh = 0, cmode;
        uint64_t v = static_cast<uint64_t>(o[1].imm);
        if (c->n == 3) {
            if (o[2].kind != A64O_SHIFT || o[2].shift != A64_LSL)
                BADOPS;
            sh = static_cast<unsigned>(o[2].imm);
        } else if (c->n != 2)
            BADOPS;
        if (v > 0xff)
            FAIL("immediate out of range");
        if (sz == 1) {
            if (sh != 0 && sh != 8)
                BADOPS;
            cmode = 9 | (sh / 8) << 1;
        } else if (sz == 2) {
            if (sh & 7 || sh > 24)
                BADOPS;
            cmode = 1 | (sh / 8) << 1;
        } else
            BADOPS;
        *c->out = 0x0f000400u | arr_q(o[0].arr) << 30 |
                  static_cast<unsigned>(inv) << 29 |
                  static_cast<unsigned>(v >> 5 & 7) << 16 | cmode << 12 |
                  static_cast<unsigned>(v & 31) << 5 | R(&o[0]);
        return 0;
    }
    if (c->n == 3 && o[0].kind == A64O_VREG) {
        static const uint32_t vb[4][2] = {{0x0e201c00, 0x0e601c00},
                                          {0x0ea01c00, 0x0ee01c00},
                                          {0x2e201c00, 0},
                                          {0, 0}};
        uint32_t b = vb[opc][inv];
        if (!b)
            BADOPS;
        if (o[1].kind != A64O_VREG || o[2].kind != A64O_VREG)
            BADOPS;
        *c->out = b | arr_q(o[0].arr) << 30 | R(&o[2]) << 16 | R(&o[1]) << 5 |
                  R(&o[0]);
        return 0;
    }
    if (c->n < 3 || c->n > 4 || !isgpr(&o[0]) || !gpr_nosp(&o[1]))
        BADOPS;
    int sf = isx(&o[0]);
    if (isimm(&o[2])) {
        if (!iscimm(&o[2]) || c->n != 3)
            BADOPS;
        if (opc == 3 ? issp(&o[0]) : iszr(&o[0]))
            BADOPS;
        uint64_t v = static_cast<uint64_t>(o[2].imm);
        if (inv)
            v = ~v;
        if (!sf)
            v &= 0xffffffffu;
        int e = a64_logimm(v, sf);
        if (e < 0)
            FAIL("expected compatible register or logical immediate");
        *c->out = a64_logic_imm(sf, opc, R(&o[0]), R(&o[1]),
                                static_cast<unsigned>(e));
        return 0;
    }
    if (!gpr_nosp(&o[0]) || !gpr_nosp(&o[2]))
        BADOPS;
    return logic_reg(c, sf, opc, inv, R(&o[0]), R(&o[1]), &o[2],
                     c->n == 4 ? &o[3] : nullptr);
}

static int k_tst(Ctx *c, const Mn *m)
{
    (void)m;
    const A64Op *o = c->op;
    if (c->n < 2 || c->n > 3 || !gpr_nosp(&o[0]))
        BADOPS;
    int sf = isx(&o[0]);
    if (isimm(&o[1])) {
        if (!iscimm(&o[1]))
            BADOPS;
        uint64_t v = static_cast<uint64_t>(o[1].imm);
        if (!sf)
            v &= 0xffffffffu;
        int e = a64_logimm(v, sf);
        if (e < 0)
            FAIL("expected compatible register or logical immediate");
        *c->out = a64_logic_imm(sf, 3, 31, R(&o[0]), static_cast<unsigned>(e));
        return 0;
    }
    return logic_reg(c, sf, 3, 0, 31, R(&o[0]), &o[1],
                     c->n == 3 ? &o[2] : nullptr);
}

static int movz_fits(uint64_t v, int sf, unsigned *imm, unsigned *hw)
{
    for (unsigned s = 0; s < (sf ? 4u : 2u); s++)
        if (!(v & ~(0xffffull << 16 * s))) {
            *imm = static_cast<unsigned>(v >> 16 * s) & 0xffff;
            *hw = s;
            return 1;
        }
    return 0;
}

static int mov_imm(Ctx *c, int sf, unsigned rd, int64_t val, int rd_sp)
{
    uint64_t v = static_cast<uint64_t>(val), mask = sf ? ~0ull : 0xffffffffull;
    if (!sf) {
        if ((v >> 32) && (v >> 32) != 0xffffffffu)
            FAIL("expected compatible register or logical immediate");
        v &= mask;
    }
    unsigned imm, hw;
    if (!rd_sp) {
        if (movz_fits(v, sf, &imm, &hw)) {
            *c->out = a64_movz(sf, rd, imm, hw);
            return 0;
        }
        if (movz_fits(~v & mask, sf, &imm, &hw)) {
            /* MOVN: for W, LLVM refuses when the value is 0xffffxxxx form that movz covers */
            *c->out = a64_movn(sf, rd, imm, hw);
            return 0;
        }
    }
    int e = a64_logimm(v, sf);
    if (e < 0)
        FAIL("expected compatible register or logical immediate");
    *c->out = a64_logic_imm(sf, 1, rd, 31, static_cast<unsigned>(e));
    return 0;
}

static int velem_imm5(const A64Op *o, unsigned *imm5)
{
    int sz = arr_size(o->arr);
    if (sz < 0 || sz > 3)
        return -1;
    *imm5 = (static_cast<unsigned>(o->idx) << (sz + 1) | 1u << sz) & 31;
    return sz;
}

static int k_umov(Ctx *c, const Mn *m)
{
    (void)m;
    const A64Op *o = c->op;
    unsigned imm5;
    if (c->n != 2 || !gpr_nosp(&o[0]) || o[1].kind != A64O_VELEM)
        BADOPS;
    int sz = velem_imm5(&o[1], &imm5);
    if (sz < 0)
        BADOPS;
    *c->out = 0x0e003c00u | static_cast<uint32_t>(sz == 3) << 30 | imm5 << 16 |
              R(&o[1]) << 5 | R(&o[0]);
    return 0;
}

static int k_mov(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2)
        BADOPS;
    if (o[0].kind == A64O_VREG && o[1].kind == A64O_VREG) {
        *c->out = 0x0ea01c00u | arr_q(o[0].arr) << 30 | R(&o[1]) << 16 |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    if (o[0].kind == A64O_VELEM) {
        unsigned imm5;
        int sz = velem_imm5(&o[0], &imm5);
        if (sz < 0)
            BADOPS;
        if (isgpr(&o[1])) {
            *c->out = 0x4e001c00u | imm5 << 16 | R(&o[1]) << 5 | R(&o[0]);
            return 0;
        }
        if (o[1].kind == A64O_VELEM) {
            unsigned imm4 = (static_cast<unsigned>(o[1].idx) << sz) & 15;
            *c->out = 0x6e000400u | imm5 << 16 | imm4 << 11 | R(&o[1]) << 5 |
                      R(&o[0]);
            return 0;
        }
        BADOPS;
    }
    if (o[1].kind == A64O_VELEM) {
        if (isgpr(&o[0]))
            return k_umov(c, m);
        if (isreg(&o[0])) { /* dup scalar */
            unsigned imm5;
            if (velem_imm5(&o[1], &imm5) < 0)
                BADOPS;
            *c->out = 0x5e000400u | imm5 << 16 | R(&o[1]) << 5 | R(&o[0]);
            return 0;
        }
        BADOPS;
    }
    if (!isgpr(&o[0]))
        BADOPS;
    int sf = isx(&o[0]);
    if (isimm(&o[1])) {
        if (!iscimm(&o[1])) {
            if (o[1].mod) { /* mov with :abs_gN: behaves like movz */
                Ctx d = *c;
                (void)d;
            }
            FAIL("expected compatible register or logical immediate");
        }
        return mov_imm(c, sf, R(&o[0]), o[1].imm, issp(&o[0]));
    }
    if (!isgpr(&o[1]) || isx(&o[1]) != sf)
        BADOPS;
    if (issp(&o[0]) || issp(&o[1])) {
        *c->out = a64_addsub_imm(sf, 0, 0, R(&o[0]), R(&o[1]), 0, 0);
        return 0;
    }
    *c->out = a64_logic_reg(sf, 1, 0, R(&o[0]), 31, R(&o[1]), 0, 0);
    return 0;
}

static int k_movw(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n < 2 || c->n > 3 || !gpr_nosp(&o[0]) || !isimm(&o[1]))
        BADOPS;
    int sf = isx(&o[0]);
    unsigned hw = 0;
    if (c->n == 3) {
        if (o[2].kind != A64O_SHIFT || o[2].shift != A64_LSL ||
            (o[2].imm & 15) || o[2].imm > (sf ? 48 : 16))
            BADOPS;
        hw = static_cast<unsigned>(o[2].imm) / 16;
    }
    uint32_t base = m->base | static_cast<uint32_t>(sf) << 31;
    if (o[1].mod) {
        static const struct {
            uint8_t hw;
            uint8_t sgn;
            uint32_t r;
        } g[] = {
            [A64_MOD_ABS_G0] = {0, 0, R_AARCH64_MOVW_UABS_G0},
            [A64_MOD_ABS_G0_NC] = {0, 0, R_AARCH64_MOVW_UABS_G0_NC},
            [A64_MOD_ABS_G1] = {1, 0, R_AARCH64_MOVW_UABS_G1},
            [A64_MOD_ABS_G1_NC] = {1, 0, R_AARCH64_MOVW_UABS_G1_NC},
            [A64_MOD_ABS_G2] = {2, 0, R_AARCH64_MOVW_UABS_G2},
            [A64_MOD_ABS_G2_NC] = {2, 0, R_AARCH64_MOVW_UABS_G2_NC},
            [A64_MOD_ABS_G3] = {3, 0, R_AARCH64_MOVW_UABS_G3},
            [A64_MOD_ABS_G0_S] = {0, 1, R_AARCH64_MOVW_SABS_G0},
            [A64_MOD_ABS_G1_S] = {1, 1, R_AARCH64_MOVW_SABS_G1},
            [A64_MOD_ABS_G2_S] = {2, 1, R_AARCH64_MOVW_SABS_G2},
            [A64_MOD_GOTTPREL_G1] = {1, 0, R_AARCH64_TLSIE_MOVW_GOTTPREL_G1},
            [A64_MOD_GOTTPREL_G0_NC] = {0, 0,
                                        R_AARCH64_TLSIE_MOVW_GOTTPREL_G0_NC},
            [A64_MOD_TPREL_G2] = {2, 0, R_AARCH64_TLSLE_MOVW_TPREL_G2},
            [A64_MOD_TPREL_G1] = {1, 0, R_AARCH64_TLSLE_MOVW_TPREL_G1},
            [A64_MOD_TPREL_G1_NC] = {1, 0, R_AARCH64_TLSLE_MOVW_TPREL_G1_NC},
            [A64_MOD_TPREL_G0] = {0, 0, R_AARCH64_TLSLE_MOVW_TPREL_G0},
            [A64_MOD_TPREL_G0_NC] = {0, 0, R_AARCH64_TLSLE_MOVW_TPREL_G0_NC},
            [A64_MOD_DTPREL_G2] = {2, 0, R_AARCH64_TLSLD_MOVW_DTPREL_G2},
            [A64_MOD_DTPREL_G1] = {1, 0, R_AARCH64_TLSLD_MOVW_DTPREL_G1},
            [A64_MOD_DTPREL_G1_NC] = {1, 0, R_AARCH64_TLSLD_MOVW_DTPREL_G1_NC},
            [A64_MOD_DTPREL_G0] = {0, 0, R_AARCH64_TLSLD_MOVW_DTPREL_G0},
            [A64_MOD_DTPREL_G0_NC] = {0, 0, R_AARCH64_TLSLD_MOVW_DTPREL_G0_NC},
            [A64_MOD_PREL_G3] = {3, 0, R_AARCH64_MOVW_PREL_G3},
            [A64_MOD_PREL_G2] = {2, 0, R_AARCH64_MOVW_PREL_G2},
            [A64_MOD_PREL_G2_NC] = {2, 0, R_AARCH64_MOVW_PREL_G2_NC},
            [A64_MOD_PREL_G1] = {1, 0, R_AARCH64_MOVW_PREL_G1},
            [A64_MOD_PREL_G1_NC] = {1, 0, R_AARCH64_MOVW_PREL_G1_NC},
            [A64_MOD_PREL_G0] = {0, 0, R_AARCH64_MOVW_PREL_G0},
            [A64_MOD_PREL_G0_NC] = {0, 0, R_AARCH64_MOVW_PREL_G0_NC},
        };
        if (o[1].mod >= sizeof g / sizeof g[0] || !g[o[1].mod].r || c->n == 3)
            FAIL("invalid relocation specifier");
        hw = g[o[1].mod].hw;
        base |= hw << 21;
        if (!o[1].hassym) { /* resolved now, as the backend would */
            int64_t v = o[1].imm;
            if (g[o[1].mod].sgn && v < 0) {
                v = ~v;
                base &= ~(1u << 30);
            }
            *c->out = base |
                      static_cast<uint32_t>(
                          static_cast<uint64_t>(v) >> 16 * hw & 0xffff)
                          << 5 |
                      R(&o[0]);
            return 0;
        }
        *c->out = base | R(&o[0]);
        switch (
            o[1].mod) { /* MC: a checked TLS group in movz is written as movn */
        case A64_MOD_GOTTPREL_G1:
        case A64_MOD_TPREL_G2:
        case A64_MOD_TPREL_G1:
        case A64_MOD_TPREL_G0:
        case A64_MOD_DTPREL_G2:
        case A64_MOD_DTPREL_G1:
        case A64_MOD_DTPREL_G0:
            if ((*c->out & 0x60000000u) == 0x40000000u)
                *c->out &= ~0x40000000u;
            break;
        }
        return setfix(c, g[o[1].mod].r, &o[1]);
    }
    if (o[1].hassym)
        FAIL("expected relocated symbol or integer");
    int64_t v = o[1].imm;
    if (v < 0 || v > 0xffff) {
        /* movz Rd, #imm with an implied shift */
        unsigned imm, h;
        if (c->n == 2 &&
            movz_fits(static_cast<uint64_t>(v) & (sf ? ~0ull : 0xffffffffull),
                      sf, &imm, &h) &&
            m->base != 0x72800000) {
            *c->out = base | h << 21 | imm << 5 | R(&o[0]);
            return 0;
        }
        FAIL("immediate out of range");
    }
    *c->out = base | hw << 21 | static_cast<uint32_t>(v) << 5 | R(&o[0]);
    return 0;
}

static int k_shift(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]))
        BADOPS;
    int sf = isx(&o[0]);
    unsigned size;
    if (sf) {
        size = 64;
    } else {
        size = 32;
    }
    if (isgpr(&o[2])) {
        *c->out = a64_dp2(sf, 8 + m->base, R(&o[0]), R(&o[1]), R(&o[2]));
        return 0;
    }
    if (!iscimm(&o[2]))
        BADOPS;
    unsigned s = static_cast<unsigned>(o[2].imm);
    if (s >= size)
        FAIL("immediate out of range");
    switch (m->base) {
    case 0:
        *c->out = a64_bfm(sf, 2, R(&o[0]), R(&o[1]), (size - s) & (size - 1),
                          size - 1 - s);
        return 0;
    case 1:
        *c->out = a64_bfm(sf, 2, R(&o[0]), R(&o[1]), s, size - 1);
        return 0;
    case 2:
        *c->out = a64_bfm(sf, 0, R(&o[0]), R(&o[1]), s, size - 1);
        return 0;
    default:
        *c->out = 0x13800000u | static_cast<uint32_t>(sf) << 31 |
                  static_cast<uint32_t>(sf) << 22 | R(&o[1]) << 16 | s << 10 |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
}

static int bf_ops(Ctx *c, int *sf, unsigned *a, unsigned *b)
{
    const A64Op *o = c->op;
    if (c->n != 4 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]) || !iscimm(&o[2]) ||
        !iscimm(&o[3]))
        return -1;
    *sf = isx(&o[0]);
    *a = static_cast<unsigned>(o[2].imm);
    *b = static_cast<unsigned>(o[3].imm);
    return 0;
}

static int k_bfm(Ctx *c, const Mn *m)
{
    int sf;
    unsigned r, s;
    if (bf_ops(c, &sf, &r, &s))
        BADOPS;
    *c->out = a64_bfm(sf, m->base, R(&c->op[0]), R(&c->op[1]), r, s);
    return 0;
}

static int k_bfx(Ctx *c, const Mn *m)
{
    int sf;
    unsigned lsb, w;
    if (bf_ops(c, &sf, &lsb, &w))
        BADOPS;
    unsigned size;
    if (sf) {
        size = 64;
    } else {
        size = 32;
    }
    if (!w || lsb + w > size)
        FAIL("requested extract overflows register");
    *c->out =
        a64_bfm(sf, m->base, R(&c->op[0]), R(&c->op[1]), lsb, lsb + w - 1);
    return 0;
}

static int k_bfi(Ctx *c, const Mn *m)
{
    int sf;
    unsigned lsb, w;
    if (bf_ops(c, &sf, &lsb, &w))
        BADOPS;
    unsigned size;
    if (sf) {
        size = 64;
    } else {
        size = 32;
    }
    if (!w || lsb + w > size)
        FAIL("requested insert overflows register");
    *c->out = a64_bfm(sf, m->base, R(&c->op[0]), R(&c->op[1]),
                      (size - lsb) & (size - 1), w - 1);
    return 0;
}

static int k_extr(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 4 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]) || !gpr_nosp(&o[2]) ||
        !iscimm(&o[3]))
        BADOPS;
    int sf = isx(&o[0]);
    *c->out = m->base | static_cast<uint32_t>(sf) << 31 |
              static_cast<uint32_t>(sf) << 22 | R(&o[2]) << 16 |
              static_cast<unsigned>(o[3].imm) << 10 | R(&o[1]) << 5 | R(&o[0]);
    return 0;
}

static int k_vnot(Ctx *c, const Mn *m);

static int k_dp1(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n == 2 && o[0].kind == A64O_VREG &&
        m->base == 0x5ac00000) { /* rbit Vd.8b|16b, Vn */
        static const Mn vrbit = {a64_op::rbit, K_VNOT, 0x2e605800, 0};
        return k_vnot(c, &vrbit);
    }
    if (c->n != 2 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]))
        BADOPS;
    int sf = isx(&o[0]);
    uint32_t b = m->base | static_cast<uint32_t>(sf) << 31;
    if (m->x && sf)
        b |= 0x400; /* rev: X form is opc 11 */
    *c->out = b | R(&o[1]) << 5 | R(&o[0]);
    return 0;
}

static int k_dp2(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]) || !gpr_nosp(&o[2]))
        BADOPS;
    if (m->x && (!isx(&o[0]) || !isx(&o[1]) || !isx(&o[2])))
        BADOPS;
    const a64_form *form = a64_find_form(m->op, m->base);
    if (!form)
        BADOPS;
    *c->out = m->base | static_cast<uint32_t>(isx(&o[0])) << 31 |
              a64_put(*form, a64_operand::Rm, R(&o[2])) |
              a64_put(*form, a64_operand::Rn, R(&o[1])) |
              a64_put(*form, a64_operand::Rd, R(&o[0]));
    return 0;
}

static int k_mul(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    int n;
    if (m->x == 1 || m->x == 3) {
        n = 4;
    } else {
        n = 3;
    }
    if (c->n != n)
        BADOPS;
    for (int i = 0; i < n; i++)
        if (!gpr_nosp(&o[i]))
            BADOPS;
    if (m->x >= 2) {
        if (!isx(&o[0]) || !isw(&o[1]) || !isw(&o[2]) ||
            (n == 4 && !isx(&o[3])))
            BADOPS;
        *c->out = m->base | R(&o[2]) << 16 | (n == 4 ? R(&o[3]) << 10 : 0) |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    *c->out = m->base | static_cast<uint32_t>(isx(&o[0])) << 31 |
              R(&o[2]) << 16 | (n == 4 ? R(&o[3]) << 10 : 0) | R(&o[1]) << 5 |
              R(&o[0]);
    return 0;
}

static int k_crc(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || !isw(&o[0]) || !isw(&o[1]) || !gpr_nosp(&o[2]) ||
        isx(&o[2]) != static_cast<int>(m->x))
        BADOPS;
    *c->out = m->base | R(&o[2]) << 16 | R(&o[1]) << 5 | R(&o[0]);
    return 0;
}

static int getcond(const A64Op *o)
{
    if (o->kind != A64O_NAME)
        return -1;
    return a64_cond(o->name, o->nlen);
}

static int k_csel(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 4 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]) || !gpr_nosp(&o[2]))
        BADOPS;
    int cc = getcond(&o[3]);
    if (cc < 0)
        FAIL("expected AArch64 condition code");
    *c->out = m->base | static_cast<uint32_t>(isx(&o[0])) << 31 |
              R(&o[2]) << 16 | static_cast<unsigned>(cc) << 12 | R(&o[1]) << 5 |
              R(&o[0]);
    return 0;
}

static int k_cset(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || !gpr_nosp(&o[0]))
        BADOPS;
    int cc = getcond(&o[1]);
    if (cc < 0 || cc >= 14)
        FAIL("expected AArch64 condition code");
    *c->out = m->base | static_cast<uint32_t>(isx(&o[0])) << 31 |
              static_cast<unsigned>(cc ^ 1) << 12 | R(&o[0]);
    return 0;
}

static int k_cneg(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]))
        BADOPS;
    int cc = getcond(&o[2]);
    if (cc < 0 || cc >= 14)
        FAIL("expected AArch64 condition code");
    *c->out = m->base | static_cast<uint32_t>(isx(&o[0])) << 31 |
              R(&o[1]) << 16 | static_cast<unsigned>(cc ^ 1) << 12 |
              R(&o[1]) << 5 | R(&o[0]);
    return 0;
}

static int k_ccmp(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 4 || !gpr_nosp(&o[0]) || !iscimm(&o[2]))
        BADOPS;
    int cc = getcond(&o[3]);
    if (cc < 0)
        FAIL("expected AArch64 condition code");
    uint32_t w = m->base | static_cast<uint32_t>(isx(&o[0])) << 31 |
                 static_cast<unsigned>(cc) << 12 | R(&o[0]) << 5 |
                 (static_cast<unsigned>(o[2].imm) & 15);
    if (iscimm(&o[1])) {
        int64_t v = o[1].imm;
        if (v < 0 && v >= -31) {
            v = -v;
            w ^= 0x40000000;
        } /* ccmp #-n -> ccmn #n */
        if (v < 0 || v > 31)
            FAIL("immediate out of range");
        w |= 0x800 | static_cast<unsigned>(v) << 16;
    } else if (gpr_nosp(&o[1]))
        w |= R(&o[1]) << 16;
    else
        BADOPS;
    *c->out = w;
    return 0;
}

/* ---------------------------------------------------------------- branches */

static int k_adr(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || !isx(&o[0]) || o[0].sp || !isimm(&o[1]))
        BADOPS;
    *c->out = m->base | R(&o[0]);
    if (!o[1].hassym) { /* a constant is the pc-relative offset (adrp: in pages) */
        if (o[1].mod)
            FAIL("invalid relocation specifier");
        int64_t v = o[1].imm;
        if (m->x) {
            if (v & 0xfff)
                FAIL("fixup not sufficiently aligned");
            v >>= 12;
        }
        if (v < -(1 << 20) || v >= (1 << 20))
            FAIL("fixup value out of range");
        *c->out |= static_cast<uint32_t>(v & 3) << 29 |
                   static_cast<uint32_t>((v >> 2) & 0x7ffff) << 5;
        return 0;
    }
    if (m->x) {
        if (o[1].mod == A64_MOD_GOT)
            return setfix(c, R_AARCH64_ADR_GOT_PAGE, &o[1]);
        if (o[1].mod == A64_MOD_TLVP)
            return setfix(c, R_VCC_TLVP_PAGE21, &o[1]);
        if (o[1].mod == A64_MOD_TLSDESC)
            return setfix(c, R_AARCH64_TLSDESC_ADR_PAGE21, &o[1]);
        if (o[1].mod == A64_MOD_GOTTPREL)
            return setfix(c, R_AARCH64_TLSIE_ADR_GOTTPREL_PAGE21, &o[1]);
        if (o[1].mod == A64_MOD_PG_HI21_NC)
            return setfix(c, R_AARCH64_ADR_PREL_PG_HI21_NC, &o[1]);
        if (o[1].mod && o[1].mod != A64_MOD_PG_HI21)
            FAIL("invalid relocation specifier");
        return setfix(c, R_AARCH64_ADR_PREL_PG_HI21, &o[1]);
    }
    if (o[1].mod)
        FAIL("invalid relocation specifier");
    return setfix(c, R_AARCH64_ADR_PREL_LO21, &o[1]);
}

static int k_b(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 1 || !isimm(&o[0]) || o[0].mod)
        BADOPS;
    *c->out = m->base;
    return setfix(c, m->x, &o[0]);
}

static int bcond(Ctx *c, int cc)
{
    const A64Op *o = c->op;
    if (c->n != 1 || !isimm(&o[0]) || o[0].mod)
        BADOPS;
    *c->out = 0x54000000u | static_cast<unsigned>(cc);
    return setfix(c, R_AARCH64_CONDBR19, &o[0]);
}

static int k_cbz(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || !gpr_nosp(&o[0]) || !isimm(&o[1]))
        BADOPS;
    *c->out = m->base | static_cast<uint32_t>(isx(&o[0])) << 31 | R(&o[0]);
    return setfix(c, R_AARCH64_CONDBR19, &o[1]);
}

static int k_tbz(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || !gpr_nosp(&o[0]) || !iscimm(&o[1]) || !isimm(&o[2]))
        BADOPS;
    unsigned bit = static_cast<unsigned>(o[1].imm);
    if (bit >= (isx(&o[0]) ? 64u : 32u))
        FAIL("immediate out of range");
    *c->out = m->base | (bit >> 5) << 31 | (bit & 31) << 19 | R(&o[0]);
    return setfix(c, R_AARCH64_TSTBR14, &o[2]);
}

static int k_br(Ctx *c, const Mn *m)
{
    if (c->n != 1 || !isx(&c->op[0]) || c->op[0].sp)
        BADOPS;
    *c->out = m->base | R(&c->op[0]) << 5;
    return 0;
}

static int k_ret(Ctx *c, const Mn *m)
{
    unsigned r = 30;
    if (c->n == 1) {
        if (!isx(&c->op[0]) || c->op[0].sp)
            BADOPS;
        r = R(&c->op[0]);
    } else if (c->n)
        BADOPS;
    *c->out = m->base | r << 5;
    return 0;
}

/* ---------------------------------------------------------------- loads and stores */

/* size (log2 bytes), V, and opc for a register operand of ldr/str */
static int ldst_reg(const A64Op *r, int load, unsigned *size, unsigned *v,
                    unsigned *opc)
{
    if (!isreg(r) || (isgpr(r) && r->sp))
        return -1;
    *v = 0;
    *opc = static_cast<unsigned>(load);
    switch (r->cls) {
    case A64_X:
        *size = 3;
        break;
    case A64_W:
        *size = 2;
        break;
    case A64_B:
        *size = 0;
        *v = 1;
        break;
    case A64_H:
        *size = 1;
        *v = 1;
        break;
    case A64_S:
        *size = 2;
        *v = 1;
        break;
    case A64_D:
        *size = 3;
        *v = 1;
        break;
    case A64_Q:
        *size = 0;
        *v = 1;
        *opc = 2 | static_cast<unsigned>(load);
        return 4;
    default:
        return -1;
    }
    return static_cast<int>(*size);
}

static const uint32_t lo12_reloc[] = {
    R_AARCH64_LDST8_ABS_LO12_NC,   R_AARCH64_LDST16_ABS_LO12_NC,
    R_AARCH64_LDST32_ABS_LO12_NC,  R_AARCH64_LDST64_ABS_LO12_NC,
    R_AARCH64_LDST128_ABS_LO12_NC,
};

static int ldst_common(Ctx *c, unsigned size, unsigned v, unsigned opc,
                       int scale, unsigned rt, const A64Op *mem,
                       const A64Op *post, int unscaled_only)
{
    unsigned rn = mem->reg;
    if (post) {
        if (mem->mode != A64M_OFF || mem->hasamt || !iscimm(post))
            return -1;
        int64_t off = post->imm;
        if (off < -256 || off > 255) {
            *c->err = "index must be an integer in range [-256, 255].";
            return -2;
        }
        *c->out = a64_ldst_imm9(size, static_cast<int>(v), opc, 1, rt, rn,
                                static_cast<int>(off));
        return 0;
    }
    if (mem->mode == A64M_REG) {
        if (unscaled_only)
            return -1;
        unsigned option, s = 0;
        switch (mem->shift) {
        case A64_LSL:
            option = 3;
            if (mem->idxcls != A64_X)
                return -1;
            break;
        case A64_UXTW:
            option = 2;
            if (mem->idxcls != A64_W)
                return -1;
            break;
        case A64_SXTW:
            option = 6;
            if (mem->idxcls != A64_W)
                return -1;
            break;
        case A64_SXTX:
            option = 7;
            if (mem->idxcls != A64_X)
                return -1;
            break;
        default:
            return -1;
        }
        if (mem->hasamt == 3) {
            if (mem->imm == scale)
                s = 1;
            else if (mem->imm != 0)
                return -1;
            else
                s = 0;
            if (mem->shift == A64_LSL && mem->imm == 0)
                s = 0;
        }
        *c->out = 0x38200800u | size << 30 | v << 26 | opc << 22 |
                  static_cast<unsigned>(mem->index) << 16 | option << 13 |
                  s << 12 | rn << 5 | rt;
        return 0;
    }
    if ((mem->mod == A64_MOD_GOT_LO12 || mem->mod == A64_MOD_TLVP_LO12) &&
        scale == 3 && opc == 1 && !v && mem->mode == A64M_OFF &&
        !unscaled_only) {
        *c->out = a64_ldst_uoff(size, 0, opc, rt, rn, 0);
        if (mem->mod == A64_MOD_TLVP_LO12) {
            c->fix->type = R_VCC_TLVP_PAGEOFF12;
        } else {
            c->fix->type = R_AARCH64_LD64_GOT_LO12_NC;
        }
        c->fix->v = mem->v;
        return 0;
    }
    if ((mem->mod == A64_MOD_GOTTPREL_LO12_NC ||
         mem->mod == A64_MOD_TLSDESC_LO12) &&
        scale == 3 && opc == 1 && !v && mem->mode == A64M_OFF &&
        !unscaled_only) {
        *c->out = a64_ldst_uoff(size, 0, opc, rt, rn, 0);
        if (mem->mod == A64_MOD_TLSDESC_LO12) {
            c->fix->type = R_AARCH64_TLSDESC_LD64_LO12;
        } else {
            c->fix->type = R_AARCH64_TLSIE_LD64_GOTTPREL_LO12_NC;
        }
        c->fix->v = mem->v;
        return 0;
    }
    if (mem->mod >= A64_MOD_TPREL_LO12 && mem->mod <= A64_MOD_DTPREL_LO12_NC &&
        mem->mod != A64_MOD_DTPREL_G2 &&
        (mem->mod == A64_MOD_TPREL_LO12 || mem->mod == A64_MOD_TPREL_LO12_NC ||
         mem->mod == A64_MOD_DTPREL_LO12 ||
         mem->mod == A64_MOD_DTPREL_LO12_NC)) {
        if (mem->mode != A64M_OFF || unscaled_only)
            return -1;
        int nc = mem->mod == A64_MOD_TPREL_LO12_NC ||
                 mem->mod == A64_MOD_DTPREL_LO12_NC;
        int tp =
            mem->mod == A64_MOD_TPREL_LO12 || mem->mod == A64_MOD_TPREL_LO12_NC;
        uint32_t r;
        if (scale == 4) {
            if (tp) {
                r = 570u;
            } else {
                r = 572u;
            }
        } else {
            r = (tp ? R_AARCH64_TLSLE_LDST8_TPREL_LO12
                    : R_AARCH64_TLSLD_LDST8_DTPREL_LO12) +
                2u * static_cast<unsigned>(scale);
        }
        *c->out = a64_ldst_uoff(size, static_cast<int>(v), opc, rt, rn, 0);
        c->fix->type = r + static_cast<unsigned>(nc);
        c->fix->v = mem->v;
        return 0;
    }
    if (mem->hassym || mem->mod) {
        if (mem->mod != A64_MOD_LO12 || mem->mode != A64M_OFF || unscaled_only)
            return -1;
        *c->out = a64_ldst_uoff(size, static_cast<int>(v), opc, rt, rn, 0);
        c->fix->type = lo12_reloc[scale];
        c->fix->v = mem->v;
        return 0;
    }
    int64_t off = mem->imm;
    if (mem->mode == A64M_PRE) {
        if (off < -256 || off > 255) {
            *c->err = "index must be an integer in range [-256, 255].";
            return -2;
        }
        *c->out = a64_ldst_imm9(size, static_cast<int>(v), opc, 3, rt, rn,
                                static_cast<int>(off));
        return 0;
    }
    int64_t unit = static_cast<int64_t>(1) << scale;
    if (!unscaled_only && off >= 0 && !(off & (unit - 1)) &&
        off / unit < 4096) {
        *c->out = a64_ldst_uoff(size, static_cast<int>(v), opc, rt, rn,
                                static_cast<unsigned>(off / unit));
        return 0;
    }
    if (off >= -256 && off <= 255) {
        *c->out = a64_ldst_imm9(size, static_cast<int>(v), opc, 0, rt, rn,
                                static_cast<int>(off));
        return 0;
    }
    *c->err = "index must be a multiple of the access size in range";
    return -2;
}

static int k_ldst(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    int load = static_cast<int>(m->base & 1), sgn = m->base == 2;
    unsigned size, v, opc;
    int scale;
    if (c->n < 2 || c->n > 3)
        BADOPS;
    if (m->x == 0xff && c->n == 2 && isreg(&o[0]) &&
        (o[0].cls == A64_Z || o[0].cls == A64_P)) {
        /* SVE ldr/str Zt|Pt, [Xn{, #imm, mul vl}] */
        const A64Op *mm = &o[1];
        if (o[0].arr || mm->kind != A64O_MEM || mm->mode != A64M_OFF ||
            mm->hassym || mm->mod || (mm->imm && !mm->mulvl) ||
            mm->imm < -256 || mm->imm > 255)
            BADOPS;
        uint32_t i9 = static_cast<uint32_t>(mm->imm) & 0x1ff;
        *c->out = (load ? 0x85800000u : 0xe5800000u) |
                  (o[0].cls == A64_Z ? 0x4000u : 0) | (i9 >> 3) << 16 |
                  (i9 & 7) << 10 | static_cast<unsigned>(mm->reg) << 5 |
                  R(&o[0]);
        return 0;
    }
    if (m->x == 0xff) {
        /* ldr literal */
        if (load && c->n == 2 && isimm(&o[1])) {
            if (!isreg(&o[0]) || (isgpr(&o[0]) && o[0].sp))
                BADOPS;
            uint32_t b;
            switch (o[0].cls) {
            case A64_W:
                b = 0x18000000;
                break;
            case A64_X:
                b = 0x58000000;
                break;
            case A64_S:
                b = 0x1c000000;
                break;
            case A64_D:
                b = 0x5c000000;
                break;
            case A64_Q:
                b = 0x9c000000;
                break;
            default:
                BADOPS;
            }
            *c->out = b | R(&o[0]);
            if (!o[1].hassym) { /* a constant is the pc-relative offset */
                int64_t v2 = o[1].imm;
                if (o[1].mod || (v2 & 3) || v2 < -(1 << 20) || v2 >= (1 << 20))
                    FAIL("fixup value out of range");
                *c->out |= static_cast<uint32_t>((v2 >> 2) & 0x7ffff) << 5;
                return 0;
            }
            if (o[1].mod == A64_MOD_GOT)
                return setfix(c, R_AARCH64_GOT_LD_PREL19, &o[1]);
            if (o[1].mod == A64_MOD_GOTTPREL)
                return setfix(c, R_AARCH64_TLSIE_LD_GOTTPREL_PREL19, &o[1]);
            if (o[1].mod == A64_MOD_TLSDESC)
                return setfix(c, R_AARCH64_LD_PREL_LO19, &o[1]); /* as MC */
            if (o[1].mod)
                FAIL("unsupported literal");
            return setfix(c, R_AARCH64_LD_PREL_LO19, &o[1]);
        }
        scale = ldst_reg(&o[0], load, &size, &v, &opc);
        if (scale < 0)
            BADOPS;
    } else {
        if (!gpr_nosp(&o[0]))
            BADOPS;
        size = m->x;
        v = 0;
        scale = static_cast<int>(size);
        if (sgn) {
            if (isx(&o[0])) {
                opc = 2;
            } else {
                opc = 3;
            }
            if (m->x == 2 && !isx(&o[0]))
                BADOPS;
        } else {
            if (!isw(&o[0]))
                BADOPS;
            opc = static_cast<unsigned>(load);
        }
    }
    if (o[1].kind != A64O_MEM)
        BADOPS;
    int r = ldst_common(c, size, v, opc, scale, R(&o[0]), &o[1],
                        c->n == 3 ? &o[2] : nullptr, 0);
    if (r == -1)
        BADOPS;
    if (r < 0) {
        return -1;
    } else {
        return 0;
    }
}

static int k_ldstu(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    int load = static_cast<int>(m->base & 1);
    unsigned size, v, opc;
    int scale;
    if (c->n != 2 || o[1].kind != A64O_MEM || o[1].mode != A64M_OFF)
        BADOPS;
    if (m->x == 0xff) {
        scale = ldst_reg(&o[0], load, &size, &v, &opc);
        if (scale < 0)
            BADOPS;
    } else if (m->base == 2) { /* ldurs[bhw] */
        if (!gpr_nosp(&o[0]) || (m->x == 2 && !isx(&o[0])))
            BADOPS;
        size = m->x;
        v = 0;
        if (isx(&o[0])) {
            opc = 2;
        } else {
            opc = 3;
        }
        scale = static_cast<int>(size);
    } else {
        if (!isw(&o[0]))
            BADOPS;
        size = m->x;
        v = 0;
        opc = static_cast<unsigned>(load);
        scale = static_cast<int>(size);
    }
    int r = ldst_common(c, size, v, opc, scale, R(&o[0]), &o[1], nullptr, 1);
    if (r == -1)
        BADOPS;
    if (r < 0) {
        return -1;
    } else {
        return 0;
    }
}

static int k_ldstt(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    unsigned size;
    if (c->n != 2 || o[1].kind != A64O_MEM || o[1].mode != A64M_OFF ||
        o[1].hassym || !gpr_nosp(&o[0]))
        BADOPS;
    if (m->x == 0xff) {
        if (isx(&o[0])) {
            size = 3;
        } else {
            size = 2;
        }
    } else {
        if (!isw(&o[0]))
            BADOPS;
        size = m->x;
    }
    int64_t off = o[1].imm;
    if (off < -256 || off > 255)
        FAIL("index must be an integer in range [-256, 255].");
    *c->out = 0x38000800u | size << 30 | (m->base & 1) << 22 |
              (static_cast<uint32_t>(off) & 0x1ff) << 12 |
              static_cast<unsigned>(o[1].reg) << 5 | R(&o[0]);
    return 0;
}

static int k_ldp(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    int load = m->x & 1, nt = (m->x & 2) != 0;
    if (c->n < 3 || c->n > 4 || !isreg(&o[0]) || !isreg(&o[1]) ||
        o[0].cls != o[1].cls || o[2].kind != A64O_MEM)
        BADOPS;
    unsigned opc, v = 0, scale;
    switch (o[0].cls) {
    case A64_W:
        opc = 0;
        scale = 2;
        break;
    case A64_X:
        opc = 2;
        scale = 3;
        break;
    case A64_S:
        opc = 0;
        v = 1;
        scale = 2;
        break;
    case A64_D:
        opc = 1;
        v = 1;
        scale = 3;
        break;
    case A64_Q:
        opc = 2;
        v = 1;
        scale = 4;
        break;
    default:
        BADOPS;
    }
    if (m->x & 4) {
        if (o[0].cls != A64_X)
            BADOPS;
        opc = 1;
        scale = 2;
    } /* ldpsw */
    if (isgpr(&o[0]) && (o[0].sp || o[1].sp))
        BADOPS;
    const A64Op *mem = &o[2];
    unsigned mode;
    int64_t off;
    if (c->n == 4) {
        if (mem->mode != A64M_OFF || mem->hasamt || !iscimm(&o[3]) || nt)
            BADOPS;
        mode = 1;
        off = o[3].imm;
    } else {
        if (mem->mode == A64M_REG || mem->hassym)
            BADOPS;
        if (mem->mode == A64M_PRE) {
            mode = 3;
        } else {
            mode = 2;
        }
        if (nt && mode != 2)
            BADOPS;
        off = mem->imm;
    }
    if (nt)
        mode = 0;
    int64_t unit = static_cast<int64_t>(1) << scale;
    if (off & (unit - 1) || off / unit < -64 || off / unit > 63)
        FAIL("index must be a multiple of the register size in range");
    *c->out = a64_ldstp(opc, static_cast<int>(v), mode, load, R(&o[0]),
                        R(&o[1]), mem->reg, static_cast<int>(off / unit));
    return 0;
}

static int k_ldx(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || !gpr_nosp(&o[0]) || o[1].kind != A64O_MEM ||
        o[1].mode != A64M_OFF || o[1].imm || o[1].hassym)
        BADOPS;
    *c->out = m->base | (isx(&o[0]) ? 0xc0000000u : 0x80000000u) |
              static_cast<unsigned>(o[1].reg) << 5 | R(&o[0]);
    return 0;
}

static int k_stx(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || !isw(&o[0]) || o[0].sp || !gpr_nosp(&o[1]) ||
        o[2].kind != A64O_MEM || o[2].mode != A64M_OFF || o[2].imm)
        BADOPS;
    *c->out = m->base | (isx(&o[1]) ? 0xc0000000u : 0x80000000u) |
              R(&o[0]) << 16 | static_cast<unsigned>(o[2].reg) << 5 | R(&o[1]);
    return 0;
}

static int prfop(const char *s, size_t n)
{
    static const char *t[] = {"pld", "pli", "pst"};
    static const char *tg[] = {"l1", "l2", "l3"};
    if (n != 9)
        return -1;
    int ty = -1, lv = -1, pol;
    for (int i = 0; i < 3; i++)
        if (!strncasecmp(s, t[i], 3))
            ty = i;
    for (int i = 0; i < 3; i++)
        if (!strncasecmp(s + 3, tg[i], 2))
            lv = i;
    if (!strncasecmp(s + 5, "keep", 4))
        pol = 0;
    else if (!strncasecmp(s + 5, "strm", 4))
        pol = 1;
    else
        return -1;
    if (ty < 0 || lv < 0)
        return -1;
    return ty << 3 | lv << 1 | pol;
}

static int k_prfm(Ctx *c, const Mn *m)
{
    (void)m;
    const A64Op *o = c->op;
    if (c->n != 2 || o[1].kind != A64O_MEM)
        BADOPS;
    int op;
    if (o[0].kind == A64O_NAME)
        op = prfop(o[0].name, o[0].nlen);
    else if (iscimm(&o[0]))
        op = static_cast<int>(o[0].imm);
    else
        BADOPS;
    if (op < 0 || op > 31)
        FAIL("prefetch hint expected");
    /* prfm = ldr x-sized with opc 2 */
    int r = ldst_common(c, 3, 0, 2, 3, static_cast<unsigned>(op), &o[1],
                        nullptr, 0);
    if (r == -1)
        BADOPS;
    if (r < 0) {
        return -1;
    } else {
        return 0;
    }
}

/* ld1/st1 (multiple structures) */
static int k_vld1(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n < 2 || c->n > 3 || o[0].kind != A64O_LIST ||
        o[1].kind != A64O_MEM || o[1].mode != A64M_OFF || o[1].hasamt)
        BADOPS;
    static const uint32_t opcode[5] = {0, 0x7000, 0xa000, 0x6000, 0x2000};
    unsigned nr = o[0].nregs,
             ns = m->x ? m->x : 1; /* ld1: 1-4 registers; ldN: N */
    if (nr < 1 || nr > 4 || (m->x && nr != m->x))
        BADOPS;
    int sz = arr_size(o[0].arr);
    uint32_t w;
    if (o[0].hasidx) { /* one lane: {Vt.T, ...}[i] (element arrangement) */
        unsigned i = o[0].idx, qs, op3, sb;
        switch (o[0].arr) {
        case A64_ELB:
            if (i > 15)
                BADOPS;
            op3 = 0;
            qs = i >> 2;
            sb = i & 3;
            break;
        case A64_ELH:
            if (i > 7)
                BADOPS;
            op3 = 2;
            qs = i >> 1;
            sb = (i & 1) << 1;
            break;
        case A64_ELS:
            if (i > 3)
                BADOPS;
            op3 = 4;
            qs = i;
            sb = 0;
            break;
        case A64_ELD:
            if (i > 1)
                BADOPS;
            op3 = 4;
            qs = i << 1;
            sb = 1;
            break;
        default:
            BADOPS;
        }
        if (ns == 3 || ns == 4)
            op3 |= 1;
        w = 0x0d000000u | (m->base & 0x00400000u) | (qs >> 1) << 30 |
            static_cast<uint32_t>(ns == 2 || ns == 4) << 21 | op3 << 13 |
            (qs & 1) << 12 | sb << 10 | static_cast<unsigned>(o[1].reg) << 5 |
            R(&o[0]);
        if (c->n == 3) {
            w |= 0x00800000;
            if (iscimm(&o[2])) {
                if (o[2].imm != static_cast<int64_t>(ns) << sz)
                    FAIL("invalid post-increment");
                w |= 31u << 16;
            } else if (gpr_nosp(&o[2]) && isx(&o[2]) && o[2].reg != 31)
                w |= R(&o[2]) << 16;
            else
                BADOPS;
        }
        *c->out = w;
        return 0;
    }
    if (sz < 0 || sz > 3 || (m->x && sz == 3 && !arr_q(o[0].arr)))
        BADOPS;
    static const uint32_t sop[5] = {0, 0, 0x8000, 0x4000, 0x0000};
    w = m->base | arr_q(o[0].arr) << 30 | (m->x ? sop[nr] : opcode[nr]) |
        static_cast<unsigned>(sz) << 10 | static_cast<unsigned>(o[1].reg) << 5 |
        R(&o[0]);
    if (c->n == 3) {
        w |= 0x00800000;
        if (iscimm(&o[2])) {
            if (o[2].imm != static_cast<int64_t>(nr) * arr_bits(o[0].arr) / 8)
                FAIL("invalid post-increment");
            w |= 31u << 16;
        } else if (gpr_nosp(&o[2]) && isx(&o[2]) && o[2].reg != 31)
            w |= R(&o[2]) << 16;
        else
            BADOPS;
    }
    *c->out = w;
    return 0;
}

/* ---------------------------------------------------------------- system */

static int k_fixed(Ctx *c, const Mn *m)
{
    if (c->n)
        BADOPS;
    *c->out = m->base;
    return 0;
}

static int k_hint(Ctx *c, const Mn *m)
{
    if (c->n != 1 || !iscimm(&c->op[0]) || c->op[0].imm < 0 ||
        c->op[0].imm > 127)
        BADOPS;
    *c->out = m->base | static_cast<unsigned>(c->op[0].imm) << 5;
    return 0;
}

static int k_bti(Ctx *c, const Mn *m)
{
    unsigned t = 0;
    if (c->n == 1) {
        const A64Op *o = c->op;
        if (o->kind != A64O_NAME)
            BADOPS;
        if (o->nlen == 1 && (o->name[0] | 32) == 'c')
            t = 1;
        else if (o->nlen == 1 && (o->name[0] | 32) == 'j')
            t = 2;
        else if (o->nlen == 2 && !strncasecmp(o->name, "jc", 2))
            t = 3;
        else
            FAIL("invalid BTI target");
    } else if (c->n)
        BADOPS;
    *c->out = m->base | t << 6;
    return 0;
}

static int k_exc(Ctx *c, const Mn *m)
{
    unsigned v = 0;
    if (c->n == 1) {
        if (!iscimm(&c->op[0]) || c->op[0].imm < 0 || c->op[0].imm > 0xffff)
            BADOPS;
        v = static_cast<unsigned>(c->op[0].imm);
    } else if (c->n)
        BADOPS;
    *c->out = m->base | v << 5;
    return 0;
}

static int barrier_opt(const A64Op *o)
{
    static const char *t[16] = {
        nullptr, "oshld", "oshst", "osh", nullptr, "nshld", "nshst", "nsh",
        nullptr, "ishld", "ishst", "ish", nullptr, "ld",    "st",    "sy"};
    if (o->kind == A64O_NAME) {
        for (int i = 0; i < 16; i++)
            if (t[i] && strlen(t[i]) == o->nlen &&
                !strncasecmp(o->name, t[i], o->nlen))
                return i;
        return -1;
    }
    if (iscimm(o) && o->imm >= 0 && o->imm < 16)
        return static_cast<int>(o->imm);
    return -1;
}

static int k_barrier(Ctx *c, const Mn *m)
{
    int op = 15;
    if (c->n == 1) {
        op = barrier_opt(&c->op[0]);
        if (op < 0)
            FAIL("invalid barrier option");
        if (m->x && op != 15 && c->op[0].kind == A64O_NAME)
            FAIL("'sy' or #imm operand expected");
    } else if (c->n || !m->x)
        BADOPS;
    *c->out = (m->base & ~0xf00u) | static_cast<unsigned>(op) << 8;
    return 0;
}

static const struct {
    const char *n;
    uint8_t op1, crn, crm, op2, reg;
} pstate[] = {
    {"spsel", 0, 4, 0, 5, 0},   {"daifset", 3, 4, 0, 6, 0},
    {"daifclr", 3, 4, 0, 7, 0}, {"uao", 0, 4, 0, 3, 0},
    {"pan", 0, 4, 0, 4, 0},     {"dit", 3, 4, 0, 2, 0},
    {"ssbs", 3, 4, 0, 1, 0},    {"tco", 3, 4, 0, 4, 0},
};

static int k_msr(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || o[0].kind != A64O_NAME)
        BADOPS;
    if (iscimm(&o[1])) {
        for (auto entry : pstate) {
            if (strlen(entry.n) != o[0].nlen ||
                strncasecmp(o[0].name, entry.n, o[0].nlen))
                continue;
            int64_t v = o[1].imm;
            if (v < 0 || v > 15)
                FAIL("immediate must be an integer in range [0, 15].");
            *c->out = 0xd500401fu | static_cast<unsigned>(entry.op1) << 16 |
                      static_cast<unsigned>(v) << 8 |
                      static_cast<unsigned>(entry.op2) << 5;
            return 0;
        }
        FAIL("expected writable system register or pstate");
    }
    if (!gpr_nosp(&o[1]) || !isx(&o[1]))
        BADOPS;
    int r = a64_sysreg(o[0].name, o[0].nlen, 1);
    if (r < 0)
        FAIL("expected writable system register or pstate");
    *c->out = (m->base & 0xffe7ffffu) |
              (static_cast<unsigned>(r) & 0xffff) << 5 | R(&o[1]);
    return 0;
}

static int k_mrs(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || !isx(&o[0]) || o[0].sp || o[1].kind != A64O_NAME)
        BADOPS;
    int r = a64_sysreg(o[1].name, o[1].nlen, 0);
    if (r < 0)
        FAIL("expected readable system register");
    *c->out = (m->base & 0xffe7ffffu) |
              (static_cast<unsigned>(r) & 0xffff) << 5 | R(&o[0]);
    return 0;
}

struct SysOp {
    const char *n;
    uint8_t op1, crn, crm, op2, needreg;
};

static const SysOp dcops[] = {
    {"zva", 3, 7, 4, 1, 1},    {"ivac", 0, 7, 6, 1, 1},
    {"isw", 0, 7, 6, 2, 1},    {"cvac", 3, 7, 10, 1, 1},
    {"csw", 0, 7, 10, 2, 1},   {"cvau", 3, 7, 11, 1, 1},
    {"civac", 3, 7, 14, 1, 1}, {"cisw", 0, 7, 14, 2, 1},
    {"cvap", 3, 7, 12, 1, 1},  {"cvadp", 3, 7, 13, 1, 1},
    {"gva", 3, 7, 4, 3, 1},    {"gzva", 3, 7, 4, 4, 1},
};
static const SysOp icops[] = {
    {"ialluis", 0, 7, 1, 0, 0},
    {"iallu", 0, 7, 5, 0, 0},
    {"ivau", 3, 7, 5, 1, 1},
};
static const SysOp tlbiops[] = {
    {"vmalle1is", 0, 8, 3, 0, 0},    {"vmalle1", 0, 8, 7, 0, 0},
    {"vmalle1os", 0, 8, 1, 0, 0},    {"vae1is", 0, 8, 3, 1, 1},
    {"vae1", 0, 8, 7, 1, 1},         {"vae1os", 0, 8, 1, 1, 1},
    {"aside1is", 0, 8, 3, 2, 1},     {"aside1", 0, 8, 7, 2, 1},
    {"aside1os", 0, 8, 1, 2, 1},     {"vaae1is", 0, 8, 3, 3, 1},
    {"vaae1", 0, 8, 7, 3, 1},        {"vaae1os", 0, 8, 1, 3, 1},
    {"vale1is", 0, 8, 3, 5, 1},      {"vale1", 0, 8, 7, 5, 1},
    {"vale1os", 0, 8, 1, 5, 1},      {"vaale1is", 0, 8, 3, 7, 1},
    {"vaale1", 0, 8, 7, 7, 1},       {"vaale1os", 0, 8, 1, 7, 1},
    {"alle2", 4, 8, 7, 0, 0},        {"alle2is", 4, 8, 3, 0, 0},
    {"alle1", 4, 8, 7, 4, 0},        {"alle1is", 4, 8, 3, 4, 0},
    {"vmalls12e1", 4, 8, 7, 6, 0},   {"vmalls12e1is", 4, 8, 3, 6, 0},
    {"ipas2e1is", 4, 8, 0, 1, 1},    {"ipas2le1is", 4, 8, 0, 5, 1},
    {"ipas2e1", 4, 8, 4, 1, 1},      {"vae2is", 4, 8, 3, 1, 1},
    {"vale2is", 4, 8, 3, 5, 1},      {"rvae1is", 0, 8, 2, 1, 1},
    {"rvale1is", 0, 8, 2, 5, 1},     {"rvaae1is", 0, 8, 2, 3, 1},
    {"rvaale1is", 0, 8, 2, 7, 1},    {"rvae1", 0, 8, 6, 1, 1},
    {"rvale1", 0, 8, 6, 5, 1},       {"rvaae1", 0, 8, 6, 3, 1},
    {"rvaale1", 0, 8, 6, 7, 1},      {"rvae1os", 0, 8, 5, 1, 1},
    {"rvale1os", 0, 8, 5, 5, 1},     {"ripas2e1is", 4, 8, 0, 2, 1},
    {"ripas2le1is", 4, 8, 0, 6, 1},  {"ripas2e1", 4, 8, 4, 2, 1},
    {"ripas2le1", 4, 8, 4, 6, 1},    {"ripas2e1os", 4, 8, 4, 3, 1},
    {"ripas2le1os", 4, 8, 4, 7, 1},  {"ipas2e1os", 4, 8, 4, 0, 1},
    {"ipas2le1os", 4, 8, 4, 4, 1},   {"ipas2le1", 4, 8, 4, 5, 1},
    {"vmalls12e1os", 4, 8, 1, 6, 0}, {"alle1os", 4, 8, 1, 4, 0},
    {"alle2os", 4, 8, 1, 0, 0},      {"vae2", 4, 8, 7, 1, 1},
    {"vale2", 4, 8, 7, 5, 1},        {"vae2os", 4, 8, 1, 1, 1},
    {"vale2os", 4, 8, 1, 5, 1},      {"rvaae1os", 0, 8, 5, 3, 1},
    {"rvaale1os", 0, 8, 5, 7, 1},
};

static int sysop(Ctx *c, common::vspan_range<const SysOp> t)
{
    const A64Op *o = c->op;
    if (c->n < 1 || c->n > 2 || o[0].kind != A64O_NAME)
        BADOPS;
    for (auto &entry : t) {
        if (strlen(entry.n) != o[0].nlen ||
            strncasecmp(o[0].name, entry.n, o[0].nlen))
            continue;
        unsigned rt = 31;
        if (entry.needreg) {
            if (c->n != 2 || !isx(&o[1]) || o[1].sp)
                FAIL("specified op requires a register");
            rt = R(&o[1]);
        } else if (c->n != 1)
            FAIL("specified op does not use a register");
        *c->out = 0xd5080000u | static_cast<unsigned>(entry.op1) << 16 |
                  static_cast<unsigned>(entry.crn) << 12 |
                  static_cast<unsigned>(entry.crm) << 8 |
                  static_cast<unsigned>(entry.op2) << 5 | rt;
        return 0;
    }
    FAIL("invalid operand for system instruction");
}

static const SysOp atops[] = {
    {"s1e1r", 0, 7, 8, 0, 1},  {"s1e1w", 0, 7, 8, 1, 1},
    {"s1e0r", 0, 7, 8, 2, 1},  {"s1e0w", 0, 7, 8, 3, 1},
    {"s1e1rp", 0, 7, 9, 0, 1}, {"s1e1wp", 0, 7, 9, 1, 1},
    {"s1e2r", 4, 7, 8, 0, 1},  {"s1e2w", 4, 7, 8, 1, 1},
    {"s12e1r", 4, 7, 8, 4, 1}, {"s12e1w", 4, 7, 8, 5, 1},
    {"s12e0r", 4, 7, 8, 6, 1}, {"s12e0w", 4, 7, 8, 7, 1},
};
static int k_at(Ctx *c, const Mn *m)
{
    (void)m;
    return sysop(c, atops);
}
static int k_rdvl(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || !isx(&o[0]) || o[0].sp || !iscimm(&o[1]) ||
        o[1].imm < -32 || o[1].imm > 31)
        BADOPS;
    *c->out =
        m->base | (static_cast<unsigned>(o[1].imm) & 0x3f) << 5 | R(&o[0]);
    return 0;
}
/* SVE predicate ops with one Pn.b operand: x = bit position of the register */
static int k_preg(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 1 || !isreg(&o[0]) || o[0].cls != A64_P || o[0].arr != A64_ELB)
        BADOPS;
    *c->out = m->base | R(&o[0]) << m->x;
    return 0;
}
static int k_dc(Ctx *c, const Mn *m)
{
    (void)m;
    return sysop(c, dcops);
}
static int k_ic(Ctx *c, const Mn *m)
{
    (void)m;
    return sysop(c, icops);
}
static int k_tlbi(Ctx *c, const Mn *m)
{
    (void)m;
    return sysop(c, tlbiops);
}

static int cname(const A64Op *o)
{
    if (o->kind != A64O_NAME || o->nlen < 2 || (o->name[0] | 32) != 'c')
        return -1;
    return cinum(o->name + 1, o->nlen - 1, 15);
}

static int k_sys(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n < 4 || c->n > 5 || !iscimm(&o[0]) || !iscimm(&o[3]))
        BADOPS;
    int crn = cname(&o[1]), crm = cname(&o[2]);
    if (crn < 0 || crm < 0 || o[0].imm < 0 || o[0].imm > 7 || o[3].imm < 0 ||
        o[3].imm > 7)
        BADOPS;
    unsigned rt = 31;
    if (c->n == 5) {
        if (!isx(&o[4]) || o[4].sp)
            BADOPS;
        rt = R(&o[4]);
    }
    *c->out = m->base | static_cast<unsigned>(o[0].imm) << 16 |
              static_cast<unsigned>(crn) << 12 |
              static_cast<unsigned>(crm) << 8 |
              static_cast<unsigned>(o[3].imm) << 5 | rt;
    return 0;
}

/* MOPS */
static int k_cpy(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || o[0].kind != A64O_MEM || o[0].mode != A64M_PRE ||
        o[0].hasamt || o[1].kind != A64O_MEM || o[1].mode != A64M_PRE ||
        o[1].hasamt || !isx(&o[2]) || !o[2].wb || o[2].sp)
        BADOPS;
    unsigned d = o[0].reg, s = o[1].reg, n = o[2].reg;
    if (d == s || d == n || s == n || d == 31 || s == 31 || n == 31)
        FAIL("invalid CPY instruction registers");
    *c->out = m->base | m->x << 12 | s << 16 | n << 5 | d;
    return 0;
}

static int k_set(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || o[0].kind != A64O_MEM || o[0].mode != A64M_PRE ||
        o[0].hasamt || !isx(&o[1]) || !o[1].wb || !isx(&o[2]) || o[1].sp ||
        o[2].sp)
        BADOPS;
    *c->out = m->base | m->x << 12 | R(&o[2]) << 16 | R(&o[1]) << 5 | o[0].reg;
    return 0;
}

/* ---------------------------------------------------------------- SIMD */

static int k_vrev(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n == 2 && isgpr(&o[0]) && m->x) {
        if (!gpr_nosp(&o[0]) || !gpr_nosp(&o[1]))
            BADOPS;
        uint32_t b = m->x;
        if ((b == 0xdac00800 || b == 0xdac00c00) && !isx(&o[0]))
            BADOPS;
        if (b == 0x5ac00400)
            b |= static_cast<uint32_t>(isx(&o[0])) << 31;
        *c->out = b | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    if (c->n != 2 || o[0].kind != A64O_VREG || o[1].kind != A64O_VREG)
        BADOPS;
    int sz = arr_size(o[0].arr);
    if (sz < 0 || sz > 2)
        BADOPS;
    *c->out = m->base | arr_q(o[0].arr) << 30 |
              static_cast<unsigned>(sz) << 22 | R(&o[1]) << 5 | R(&o[0]);
    return 0;
}

static int k_dup(Ctx *c, const Mn *m)
{
    (void)m;
    const A64Op *o = c->op;
    if (c->n != 2 || o[0].kind != A64O_VREG)
        BADOPS;
    int sz = arr_size(o[0].arr);
    if (sz < 0 || sz > 3)
        BADOPS;
    unsigned imm5 = 1u << sz;
    if (gpr_nosp(&o[1])) {
        *c->out = 0x0e000c00u | arr_q(o[0].arr) << 30 | imm5 << 16 |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    if (o[1].kind == A64O_VELEM) {
        velem_imm5(&o[1], &imm5);
        *c->out = 0x0e000400u | arr_q(o[0].arr) << 30 | imm5 << 16 |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    BADOPS;
}

static int k_ext(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 4 || o[0].kind != A64O_VREG || o[1].kind != A64O_VREG ||
        o[2].kind != A64O_VREG || !iscimm(&o[3]))
        BADOPS;
    *c->out = m->base | arr_q(o[0].arr) << 30 | R(&o[2]) << 16 |
              (static_cast<unsigned>(o[3].imm) & 15) << 11 | R(&o[1]) << 5 |
              R(&o[0]);
    return 0;
}

/* AdvSIMD three-same, sized; x=1: no .2d (umin, umax) */
static int k_vperm(Ctx *c, const Mn *m)
{
    if (m->x && c->n == 3 && c->op[0].kind == A64O_VREG &&
        c->op[0].arr == A64_2D)
        BADOPS;
    return vec3(c, m->base, 1);
}

static int k_pmull(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || o[0].kind != A64O_VREG || o[1].kind != A64O_VREG ||
        o[2].kind != A64O_VREG)
        BADOPS;
    unsigned sz;
    if (o[0].arr == A64_1Q)
        sz = 3;
    else if (o[0].arr == A64_8H)
        sz = 0;
    else
        BADOPS;
    *c->out = m->base | sz << 22 | R(&o[2]) << 16 | R(&o[1]) << 5 | R(&o[0]);
    return 0;
}

static int k_vshift(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || o[0].kind != A64O_VREG || o[1].kind != A64O_VREG ||
        !iscimm(&o[2]))
        BADOPS;
    int sz = arr_size(o[0].arr);
    if (sz < 0 || sz > 3)
        BADOPS;
    unsigned esize = 8u << sz, sh = static_cast<unsigned>(o[2].imm), immhb;
    if (m->x) { /* right shifts: 1..esize */
        if (sh < 1 || sh > esize)
            FAIL("immediate out of range");
        immhb = 2 * esize - sh;
    } else {
        if (sh >= esize)
            FAIL("immediate out of range");
        immhb = esize + sh;
    }
    *c->out = m->base | arr_q(o[0].arr) << 30 | immhb << 16 | R(&o[1]) << 5 |
              R(&o[0]);
    return 0;
}

static int k_movi(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (!m->x && c->n == 2 && isreg(&o[0]) && o[0].cls == A64_D &&
        iscimm(&o[1])) { /* movi Dd, #bytemask */
        uint64_t v = static_cast<uint64_t>(o[1].imm), abc = 0;
        for (int i = 0; i < 8; i++) {
            unsigned b = static_cast<unsigned>(v >> 8 * i) & 0xff;
            if (b == 0xff)
                abc |= 1u << i;
            else if (b)
                FAIL("invalid immediate");
        }
        *c->out = 0x2f00e400u | static_cast<unsigned>(abc >> 5 & 7) << 16 |
                  static_cast<unsigned>(abc & 31) << 5 | R(&o[0]);
        return 0;
    }
    if (c->n < 2 || c->n > 3 || o[0].kind != A64O_VREG || !iscimm(&o[1]))
        BADOPS;
    if (m->x && (o[0].arr == A64_2D || arr_size(o[0].arr) == 0))
        BADOPS; /* mvni: H and S */
    uint64_t v = static_cast<uint64_t>(o[1].imm);
    unsigned q = arr_q(o[0].arr), op = m->x, cmode;
    uint64_t abc;
    int sz = arr_size(o[0].arr);
    if (o[0].arr == A64_2D) {
        /* each byte 0x00 or 0xff */
        abc = 0;
        for (int i = 0; i < 8; i++) {
            unsigned b = static_cast<unsigned>(v >> 8 * i) & 0xff;
            if (b == 0xff)
                abc |= 1u << i;
            else if (b)
                FAIL("invalid immediate");
        }
        op = 1;
        cmode = 14;
    } else if (sz == 0) {
        if (v > 0xff)
            FAIL("immediate out of range");
        abc = v;
        cmode = 14;
    } else {
        unsigned sh = 0, msl = 0;
        if (c->n == 3) {
            if (o[2].kind != A64O_SHIFT ||
                (o[2].shift != A64_LSL && o[2].shift != A64_MSL))
                BADOPS;
            sh = static_cast<unsigned>(o[2].imm);
            msl = o[2].shift == A64_MSL;
        }
        if (v > 0xff)
            FAIL("immediate out of range");
        abc = v;
        if (sz == 1) {
            if (sh != 0 && sh != 8)
                BADOPS;
            cmode = 8 | (sh / 8) << 1;
        } else if (sz == 2) {
            if (msl) {
                if (sh != 8 && sh != 16)
                    BADOPS;
                cmode = 12 | (sh == 16);
            } else {
                if (sh & 7 || sh > 24)
                    BADOPS;
                cmode = (sh / 8) << 1;
            }
        } else
            BADOPS;
    }
    *c->out = 0x0f000400u | q << 30 | op << 29 |
              static_cast<unsigned>(abc >> 5 & 7) << 16 | cmode << 12 |
              static_cast<unsigned>(abc & 31) << 5 | R(&o[0]);
    return 0;
}

/* scalar floating point: ftype S 00, D 01, H 11 at bit 22 */
static int ftype(const A64Op *o)
{
    if (!isreg(o))
        return -1;
    if (o->cls == A64_S) {
        return 0;
    } else if (o->cls == A64_D) {
        return 1;
    } else if (o->cls == A64_H) {
        return 3;
    } else {
        return -1;
    }
}

/* fmov #imm: +-(16..31)/16 * 2^(-3..4) as abcdefgh */
static int fp_imm8(double v, unsigned *imm8)
{
    unsigned sgn = v < 0;
    if (sgn)
        v = -v;
    for (int e = -3; e <= 4; e++)
        for (int f = 16; f < 32; f++)
            if (static_cast<double>(f) / 16 *
                    (e >= 0 ? static_cast<double>(1 << e)
                            : 1.0 / static_cast<double>(1 << -e)) ==
                v) {
                unsigned ex = static_cast<unsigned>(e + 3) ^
                              4; /* exponent bits b:cd with b = NOT(e7) */
                *imm8 =
                    sgn << 7 | (ex & 7) << 4 | static_cast<unsigned>(f - 16);
                return 0;
            }
    return -1;
}

static int k_fp(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    int t;
    if (c->n) {
        t = ftype(&o[0]);
    } else {
        t = -1;
    }
    uint32_t w;
    switch (m->x) {
    case 1: /* fadd d, d, d */
        if (c->n != 3 || t < 0 || ftype(&o[1]) != t || ftype(&o[2]) != t)
            BADOPS;
        *c->out = m->base | static_cast<uint32_t>(t) << 22 | R(&o[2]) << 16 |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    case 2: /* fneg d, d */
        if (c->n != 2 || t < 0 || ftype(&o[1]) != t)
            BADOPS;
        *c->out =
            m->base | static_cast<uint32_t>(t) << 22 | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    case 3: /* fmadd d, d, d, d */
        if (c->n != 4 || t < 0 || ftype(&o[1]) != t || ftype(&o[2]) != t ||
            ftype(&o[3]) != t)
            BADOPS;
        *c->out = m->base | static_cast<uint32_t>(t) << 22 | R(&o[2]) << 16 |
                  R(&o[3]) << 10 | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    case 4: /* fcmp d, d | #0.0 */
        if (c->n != 2 || t < 0)
            BADOPS;
        if (ftype(&o[1]) == t) {
            *c->out = m->base | static_cast<uint32_t>(t) << 22 |
                      R(&o[1]) << 16 | R(&o[0]) << 5;
            return 0;
        }
        if ((o[1].kind == A64O_FIMM && o[1].fimm == 0) ||
            (isimm(&o[1]) && !o[1].hassym && !o[1].imm)) {
            *c->out =
                m->base | 8 | static_cast<uint32_t>(t) << 22 | R(&o[0]) << 5;
            return 0;
        }
        FAIL("expected floating-point constant #0.0");
    case 5:
    case 6: { /* fccmp d, d, #nzcv, cond ; fcsel d, d, d, cond */
        if (c->n != 4 || t < 0 || ftype(&o[1]) != t)
            BADOPS;
        int cc = getcond(&o[3]);
        if (cc < 0)
            FAIL("expected AArch64 condition code");
        if (m->x == 5) {
            if (!isimm(&o[2]) || o[2].hassym || o[2].imm < 0 || o[2].imm > 15)
                BADOPS;
            *c->out = m->base | static_cast<uint32_t>(t) << 22 |
                      R(&o[1]) << 16 | static_cast<unsigned>(cc) << 12 |
                      R(&o[0]) << 5 | static_cast<uint32_t>(o[2].imm);
        } else {
            if (ftype(&o[2]) != t)
                BADOPS;
            *c->out = m->base | static_cast<uint32_t>(t) << 22 |
                      R(&o[2]) << 16 | static_cast<unsigned>(cc) << 12 |
                      R(&o[1]) << 5 | R(&o[0]);
        }
        return 0;
    }
    case 7:
    case 8: { /* fcvtzs x|w, d ; scvtf d, x|w [, #fbits] */
        const A64Op *g = m->x == 7 ? &o[0] : &o[1],
                    *f = m->x == 7 ? &o[1] : &o[0];
        if (c->n == 2 && t >= 0 && t < 2 &&
            ftype(&o[1]) == t) { /* AdvSIMD scalar: scvtf d0, d1 */
            static const struct {
                uint32_t fp;
                uint32_t simd;
            } sm[] = {
                {0x1e220000, 0x5e21d800},
                {0x1e230000, 0x7e21d800},
                {0x1e380000, 0x5ea1b800},
                {0x1e390000, 0x7ea1b800},
            };
            for (auto entry : sm)
                if (entry.fp == m->base) {
                    *c->out = entry.simd | static_cast<uint32_t>(t) << 22 |
                              R(&o[1]) << 5 | R(&o[0]);
                    return 0;
                }
            BADOPS;
        }
        if (c->n < 2 || c->n > 3 || !gpr_nosp(g))
            BADOPS;
        int ft = ftype(f);
        if (ft < 0)
            BADOPS;
        w = m->base | static_cast<uint32_t>(isx(g)) << 31 |
            static_cast<uint32_t>(ft) << 22 | R(&o[1]) << 5 | R(&o[0]);
        if (c->n == 3) { /* fixed point: bit 21 clear, scale = 64 - fbits */
            int64_t fb = o[2].imm;
            if (!isimm(&o[2]) || o[2].hassym || fb < 1 ||
                fb > (isx(g) ? 64 : 32))
                FAIL("invalid fixed-point scale");
            unsigned int selected;
            if (m->x == 7) {
                selected = 3u;
            } else {
                selected = 0u;
            }
            if ((m->base >> 19 & 3) != selected)
                BADOPS;
            w &= ~(1u << 21);
            w = (w & ~(3u << 19)) | (m->x == 7 ? 3u << 19 : 0);
            w |= static_cast<uint32_t>(64 - fb) << 10;
        }
        *c->out = w;
        return 0;
    }
    case 9: { /* fcvt s|d|h, s|d|h */
        int st;
        if (c->n == 2) {
            st = ftype(&o[1]);
        } else {
            st = -1;
        }
        if (c->n != 2 || t < 0 || st < 0 || st == t)
            BADOPS;
        unsigned opc;
        if (t == 0) {
            opc = 0;
        } else if (t == 1) {
            opc = 1;
        } else {
            opc = 3;
        }
        *c->out = 0x1e224000u | static_cast<uint32_t>(st) << 22 | opc << 15 |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    }
    BADOPS;
}

static int k_fmov(Ctx *c, const Mn *m)
{
    (void)m;
    const A64Op *o = c->op;
    if (c->n == 2 && ftype(&o[0]) >= 0 &&
        (o[1].kind == A64O_FIMM || (isimm(&o[1]) && !o[1].hassym))) {
        double v;
        if (o[1].kind == A64O_FIMM) {
            v = o[1].fimm;
        } else {
            v = static_cast<double>(o[1].imm);
        }
        unsigned imm8;
        if (fp_imm8(v, &imm8))
            FAIL("expected compatible register or floating-point constant");
        *c->out = 0x1e201000u | static_cast<uint32_t>(ftype(&o[0])) << 22 |
                  imm8 << 13 | R(&o[0]);
        return 0;
    }
    if (c->n != 2 || !isreg(&o[0]) || !isreg(&o[1]))
        BADOPS;
    if (o[0].cls == A64_H && (isw(&o[1]) || isx(&o[1]))) {
        *c->out = 0x1ee70000u | static_cast<uint32_t>(isx(&o[1])) << 31 |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    if ((isw(&o[0]) || isx(&o[0])) && o[1].cls == A64_H) {
        *c->out = 0x1ee60000u | static_cast<uint32_t>(isx(&o[0])) << 31 |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    if (o[0].cls == A64_H && o[1].cls == A64_H) {
        *c->out = 0x1ee04000u | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    if (o[0].cls == A64_D && isx(&o[1])) {
        *c->out = 0x9e670000u | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    if (isx(&o[0]) && o[1].cls == A64_D) {
        *c->out = 0x9e660000u | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    if (o[0].cls == A64_S && isw(&o[1])) {
        *c->out = 0x1e270000u | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    if (isw(&o[0]) && o[1].cls == A64_S) {
        *c->out = 0x1e260000u | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    if (o[0].cls == A64_D && o[1].cls == A64_D) {
        *c->out = 0x1e604000u | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    if (o[0].cls == A64_S && o[1].cls == A64_S) {
        *c->out = 0x1e204000u | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    BADOPS;
}

/* sha1c/p/m qd, sn, vm.4s ; sha256h qd, qn, vm.4s ; sha1su0/sha256su1 v.4s x3 */
static int k_sha3(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || o[2].kind != A64O_VREG || o[2].arr != A64_4S)
        BADOPS;
    if (m->x == 1) {
        if (o[0].kind != A64O_VREG || o[1].kind != A64O_VREG)
            BADOPS;
    } else if (m->x == 2) {
        if (!isreg(&o[0]) || o[0].cls != A64_Q || !isreg(&o[1]) ||
            o[1].cls != A64_Q)
            BADOPS;
    } else {
        if (!isreg(&o[0]) || o[0].cls != A64_Q || !isreg(&o[1]) ||
            o[1].cls != A64_S)
            BADOPS;
    }
    *c->out = m->base | R(&o[2]) << 16 | R(&o[1]) << 5 | R(&o[0]);
    return 0;
}

static int k_sha2(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2)
        BADOPS;
    if (m->x) {
        if (o[0].kind != A64O_VREG || o[1].kind != A64O_VREG)
            BADOPS;
    } else if (!isreg(&o[0]) || o[0].cls != A64_S || !isreg(&o[1]) ||
               o[1].cls != A64_S)
        BADOPS;
    *c->out = m->base | R(&o[1]) << 5 | R(&o[0]);
    return 0;
}

/* ---------------------------------------------------------------- atomics (parsed, not tabled) */

static int mem0(const A64Op *o)
{
    return o->kind == A64O_MEM && o->mode == A64M_OFF && !o->imm && !o->hassym;
}

/* size suffix b/h at s[0..n): -1 none, else size; *rest = chars consumed */
static int sfx(const char *s, size_t n, size_t *k)
{
    if (*k < n && (s[*k] | 32) == 'b') {
        (*k)++;
        return 0;
    }
    if (*k < n && (s[*k] | 32) == 'h') {
        (*k)++;
        return 1;
    }
    return -1;
}

static int pre(const char *s, size_t n, size_t *k, const char *p)
{
    size_t l = strlen(p);
    if (*k + l > n || lc_cmp(s + *k, l, p))
        return 0;
    *k += l;
    return 1;
}

/* LSE (cas, ld<op>, st<op>, swp), load-acquire/store-release and exclusives.
 * Returns 1 if mn is one of them (result in *r), 0 otherwise. */
static int k_atomic(Ctx *c, const char *mn, size_t n, int *r)
{
    static const char *const ops[] = {"add",  "clr",  "eor",  "set",
                                      "smax", "smin", "umax", "umin"};
    const A64Op *o = c->op;
    size_t k = 0;
    int a = 0, l = 0, sz,
        cls =
            -1; /* cls: 0 cas 1 ld<op> 2 st<op> 3 swp 4 ldar 5 stlr 6 ldapr 7 ldxr 8 ldaxr 9 stxr 10 stlxr */
    unsigned opc = 0;

    if (pre(mn, n, &k, "ldaxp"))
        cls = 12;
    else if (pre(mn, n, &k, "ldxp"))
        cls = 13;
    else if (pre(mn, n, &k, "stlxp"))
        cls = 14;
    else if (pre(mn, n, &k, "stxp"))
        cls = 15;
    else if (pre(mn, n, &k, "casp"))
        cls = 11;
    else if (pre(mn, n, &k, "cas"))
        cls = 0;
    else if (pre(mn, n, &k, "swp"))
        cls = 3;
    else if (pre(mn, n, &k, "ldapr"))
        cls = 6;
    else if (pre(mn, n, &k, "ldaxr"))
        cls = 8;
    else if (pre(mn, n, &k, "ldar"))
        cls = 4;
    else if (pre(mn, n, &k, "ldxr"))
        cls = 7;
    else if (pre(mn, n, &k, "stlxr"))
        cls = 10;
    else if (pre(mn, n, &k, "stlr"))
        cls = 5;
    else if (pre(mn, n, &k, "stxr"))
        cls = 9;
    else if (n > 2 && (pre(mn, n, &k, "ld") || pre(mn, n, &k, "st"))) {
        int st = (mn[0] | 32) == 's';
        for (opc = 0; opc < 8; opc++) {
            size_t k2 = k;
            if (pre(mn, n, &k2, ops[opc])) {
                k = k2;
                break;
            }
        }
        if (opc == 8)
            return 0;
        if (st) {
            cls = 2;
        } else {
            cls = 1;
        }
    } else
        return 0;
    if (cls <= 3 || cls == 11) {
        if (cls != 2 && k < n && (mn[k] | 32) == 'a') {
            a = 1;
            k++;
        }
        if (k < n && (mn[k] | 32) == 'l') {
            l = 1;
            k++;
        }
    }
    sz = sfx(mn, n, &k);
    if (k != n)
        return 0;
    *r = -1;
    *c->err = "invalid operand for instruction";
    switch (cls) {
    case 0:
    case 1:
    case 3: /* Rs, Rt, [Xn] */
        if (c->n != 3 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]) || !mem0(&o[2]))
            return 1;
        if (sz < 0) {
            if (isx(&o[1])) {
                sz = 3;
            } else {
                sz = 2;
            }
        } else if (!isw(&o[0]) || !isw(&o[1]))
            return 1;
        if (isx(&o[0]) != isx(&o[1]))
            return 1;
        if (cls == 0)
            *c->out = 0x08a07c00u | static_cast<uint32_t>(sz) << 30 |
                      static_cast<uint32_t>(a) << 22 | R(&o[0]) << 16 |
                      static_cast<uint32_t>(l) << 15 |
                      static_cast<unsigned>(o[2].reg) << 5 | R(&o[1]);
        else
            *c->out = 0x38200000u | static_cast<uint32_t>(sz) << 30 |
                      static_cast<uint32_t>(a) << 23 |
                      static_cast<uint32_t>(l) << 22 | R(&o[0]) << 16 |
                      (cls == 3 ? 0x8000u : opc << 12) |
                      static_cast<unsigned>(o[2].reg) << 5 | R(&o[1]);
        break;
    case 2: /* st<op>: Rs, [Xn] = ld<op> with Rt = zr */
        if (c->n != 2 || !gpr_nosp(&o[0]) || !mem0(&o[1]))
            return 1;
        if (sz < 0) {
            if (isx(&o[0])) {
                sz = 3;
            } else {
                sz = 2;
            }
        } else if (!isw(&o[0]))
            return 1;
        *c->out = 0x3820001fu | static_cast<uint32_t>(sz) << 30 |
                  static_cast<uint32_t>(l) << 22 | R(&o[0]) << 16 | opc << 12 |
                  static_cast<unsigned>(o[1].reg) << 5;
        break;
    case 4:
    case 5:
    case 6:
    case 7:
    case 8: { /* Rt, [Xn] */
        static const uint32_t base[] = {0,          0,          0,
                                        0,          0x08dffc00, 0x089ffc00,
                                        0x38bfc000, 0x085f7c00, 0x085ffc00};
        if (c->n != 2 || !gpr_nosp(&o[0]) || !mem0(&o[1]))
            return 1;
        if (sz < 0) {
            if (isx(&o[0])) {
                sz = 3;
            } else {
                sz = 2;
            }
        } else if (!isw(&o[0]))
            return 1;
        *c->out = base[cls] | static_cast<uint32_t>(sz) << 30 |
                  static_cast<unsigned>(o[1].reg) << 5 | R(&o[0]);
        break;
    }
    case 11: /* casp: Rs, Rs+1, Rt, Rt+1, [Xn] */
        if (sz >= 0 || c->n != 5 || !mem0(&o[4]))
            return 1;
        for (auto &a64op : common::vspan(o, 4))
            if (!gpr_nosp(&a64op) || isx(&a64op) != isx(&o[0]))
                return 1;
        if ((R(&o[0]) & 1) || R(&o[1]) != R(&o[0]) + 1 || (R(&o[2]) & 1) ||
            R(&o[3]) != R(&o[2]) + 1)
            return 1;
        *c->out = 0x08207c00u | static_cast<uint32_t>(isx(&o[0])) << 30 |
                  static_cast<uint32_t>(a) << 22 | R(&o[0]) << 16 |
                  static_cast<uint32_t>(l) << 15 |
                  static_cast<unsigned>(o[4].reg) << 5 | R(&o[2]);
        break;
    case 12:
    case 13: /* ldxp Rt, Rt2, [Xn] */
        if (sz >= 0 || c->n != 3 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]) ||
            isx(&o[0]) != isx(&o[1]) || !mem0(&o[2]))
            return 1;
        *c->out = 0x887f0000u | static_cast<uint32_t>(isx(&o[0])) << 30 |
                  (cls == 12 ? 0x8000u : 0) | R(&o[1]) << 10 |
                  static_cast<unsigned>(o[2].reg) << 5 | R(&o[0]);
        break;
    case 14:
    case 15: /* stxp Ws, Rt, Rt2, [Xn] */
        if (sz >= 0 || c->n != 4 || !isw(&o[0]) || !gpr_nosp(&o[1]) ||
            !gpr_nosp(&o[2]) || isx(&o[1]) != isx(&o[2]) || !mem0(&o[3]))
            return 1;
        *c->out = 0x88200000u | static_cast<uint32_t>(isx(&o[1])) << 30 |
                  R(&o[0]) << 16 | (cls == 14 ? 0x8000u : 0) | R(&o[2]) << 10 |
                  static_cast<unsigned>(o[3].reg) << 5 | R(&o[1]);
        break;
    default: /* stxr/stlxr: Ws, Rt, [Xn] */
        if (c->n != 3 || !isw(&o[0]) || !gpr_nosp(&o[1]) || !mem0(&o[2]))
            return 1;
        if (sz < 0) {
            if (isx(&o[1])) {
                sz = 3;
            } else {
                sz = 2;
            }
        } else if (!isw(&o[1]))
            return 1;
        *c->out = (cls == 10 ? 0x0800fc00u : 0x08007c00u) |
                  static_cast<uint32_t>(sz) << 30 | R(&o[0]) << 16 |
                  static_cast<unsigned>(o[2].reg) << 5 | R(&o[1]);
        break;
    }
    *c->err = nullptr;
    *r = 0;
    return 1;
}

/* smov Wd|Xd, Vn.T[i] (T: b, h; s only into Xd) */
static int k_smov(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    unsigned imm5;
    if (c->n != 2 || !gpr_nosp(&o[0]) || o[1].kind != A64O_VELEM)
        BADOPS;
    int sz = velem_imm5(&o[1], &imm5);
    if (sz < 0 || sz > 2 || (sz == 2 && !isx(&o[0])))
        BADOPS;
    *c->out = m->base | static_cast<uint32_t>(isx(&o[0])) << 30 | imm5 << 16 |
              R(&o[1]) << 5 | R(&o[0]);
    return 0;
}

/* across lanes: sminv/smaxv/uminv/umaxv/addv Bd|Hd|Sd, Vn.T */
static int k_across(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    static const uint8_t cls_of[3] = {A64_B, A64_H, A64_S};
    if (c->n != 2 || !isreg(&o[0]) || o[1].kind != A64O_VREG)
        BADOPS;
    int sz = arr_size(o[1].arr);
    static const uint8_t cls_long[3] = {A64_H, A64_S, A64_D};
    if (sz < 0 || sz > 2 || (sz == 2 && !arr_q(o[1].arr)) ||
        o[0].cls != (m->x ? cls_long : cls_of)[sz])
        BADOPS;
    *c->out = m->base | arr_q(o[1].arr) << 30 |
              static_cast<uint32_t>(sz) << 22 | R(&o[1]) << 5 | R(&o[0]);
    return 0;
}

/*
 * AdvSIMD two-register misc, size from the source: cnt Vd.T, Vn.T (8b/16b);
 * x=1, long pairwise (uaddlp, uadalp): Vd has elements twice Vn's, same Q.
 */
static int k_vmisc(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || o[0].kind != A64O_VREG || o[1].kind != A64O_VREG)
        BADOPS;
    int sz = arr_size(o[1].arr);
    if (!m->x) {
        if (o[0].arr != o[1].arr || (o[1].arr != A64_8B && o[1].arr != A64_16B))
            BADOPS;
    } else if (sz < 0 || sz > 2 || arr_size(o[0].arr) != sz + 1 ||
               arr_q(o[0].arr) != arr_q(o[1].arr)) {
        BADOPS;
    }
    *c->out = m->base | arr_q(o[1].arr) << 30 |
              static_cast<uint32_t>(sz) << 22 | R(&o[1]) << 5 | R(&o[0]);
    return 0;
}
/* pointer authentication, hints with operands, RCpc unscaled, MTE tags:
 * x is the operand shape (see the cases) */
static int pac_x(const A64Op *o, int sp)
{
    return isx(o) && (sp || !o->sp);
}
static int pac_mem9(Ctx *c, const A64Op *o) /* [Xn|sp{, #simm9}] */
{
    if (o->kind != A64O_MEM || o->mode != A64M_OFF || o->hassym)
        return -1;
    if (o->imm < -256 || o->imm > 255) {
        *c->err = "index must be an integer in range [-256, 255].";
        return -2;
    }
    return 0;
}
static int k_pac(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    uint32_t b = m->base;
    int r;

    switch (m->x) {
    case 1: /* Xd */
        if (c->n != 1 || !pac_x(&o[0], 0))
            BADOPS;
        *c->out = b | R(&o[0]);
        return 0;
    case 2: /* Xn */
        if (c->n != 1 || !pac_x(&o[0], 0))
            BADOPS;
        *c->out = b | R(&o[0]) << 5;
        return 0;
    case 3: /* Xd, Xn|sp */
        if (c->n != 2 || !pac_x(&o[0], 0) || !pac_x(&o[1], 1))
            BADOPS;
        *c->out = b | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    case 4: /* Xn, Xm|sp */
        if (c->n != 2 || !pac_x(&o[0], 0) || !pac_x(&o[1], 1))
            BADOPS;
        *c->out = b | R(&o[0]) << 5 | R(&o[1]);
        return 0;
    case 5: /* Xd, Xn, Xm (sp where the instruction takes it) */
        if (c->n != 3 || !pac_x(&o[0], 0) || !pac_x(&o[1], 1) ||
            !pac_x(&o[2], 1))
            BADOPS;
        *c->out = b | R(&o[2]) << 16 | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    case 6: { /* ldraa Xt, [Xn|sp{, #simm10*8}]{!} */
        if (c->n != 2 || !pac_x(&o[0], 0) || o[1].kind != A64O_MEM ||
            o[1].hassym || (o[1].mode != A64M_OFF && o[1].mode != A64M_PRE))
            BADOPS;
        int64_t v = o[1].imm;
        if (v & 7 || v < -4096 || v > 4088)
            FAIL("index must be a multiple of 8 in range [-4096, 4088].");
        unsigned u = static_cast<unsigned>(v / 8) & 0x3ff;
        *c->out = b | (u >> 9) << 22 | (u & 0x1ff) << 12 |
                  static_cast<unsigned>((o[1].mode == A64M_PRE) << 11) |
                  static_cast<unsigned>(o[1].reg) << 5 | R(&o[0]);
        return 0;
    }
    case 7: /* psb/tsb csync */
        if (c->n != 1 || o[0].kind != A64O_NAME || o[0].nlen != 5 ||
            strncasecmp(o[0].name, "csync", 5))
            BADOPS;
        *c->out = b;
        return 0;
    case 8: /* chkfeat x16 */
        if (c->n != 1 || !pac_x(&o[0], 0) || R(&o[0]) != 16)
            BADOPS;
        *c->out = b;
        return 0;
    case 10: { /* sysl Xt, #op1, Cn, Cm, #op2 */
        if (c->n != 5 || !pac_x(&o[0], 0) || !iscimm(&o[1]) || !iscimm(&o[4]))
            BADOPS;
        int crn = cname(&o[2]), crm = cname(&o[3]);
        if (crn < 0 || crm < 0 || o[1].imm < 0 || o[1].imm > 7 ||
            o[4].imm < 0 || o[4].imm > 7)
            BADOPS;
        *c->out = b | static_cast<unsigned>(o[1].imm) << 16 |
                  static_cast<unsigned>(crn) << 12 |
                  static_cast<unsigned>(crm) << 8 |
                  static_cast<unsigned>(o[4].imm) << 5 | R(&o[0]);
        return 0;
    }
    case 11:
    case 12:
    case 13:
    case 14: /* ldapur*, stlur*: 11 W, 14 X, 12 W|X (X: size 3), 13 X|W (W: opc 11) */
        if (c->n != 2 || !isgpr(&o[0]) || o[0].sp)
            BADOPS;
        if ((m->x == 11 && !isw(&o[0])) || (m->x == 14 && !isx(&o[0])))
            BADOPS;
        if (m->x == 12 && isx(&o[0]))
            b |= 0x40000000;
        if (m->x == 13 && isw(&o[0]))
            b |= 0x00400000;
        if ((r = pac_mem9(c, &o[1])) == -1)
            BADOPS;
        if (r < 0)
            return -1;
        *c->out = b | (static_cast<unsigned>(o[1].imm) & 0x1ff) << 12 |
                  static_cast<unsigned>(o[1].reg) << 5 | R(&o[0]);
        return 0;
    case 15: { /* prfum op, [Xn|sp{, #simm9}] */
        int op;
        if (c->n != 2)
            BADOPS;
        if (o[0].kind == A64O_NAME)
            op = prfop(o[0].name, o[0].nlen);
        else if (iscimm(&o[0]))
            op = static_cast<int>(o[0].imm);
        else
            BADOPS;
        if (op < 0 || op > 31)
            FAIL("prefetch hint expected");
        if ((r = pac_mem9(c, &o[1])) == -1)
            BADOPS;
        if (r < 0)
            return -1;
        *c->out = b | (static_cast<unsigned>(o[1].imm) & 0x1ff) << 12 |
                  static_cast<unsigned>(o[1].reg) << 5 |
                  static_cast<unsigned>(op);
        return 0;
    }
    case 16: /* irg Xd|sp, Xn|sp{, Xm} */
        if (c->n < 2 || c->n > 3 || !pac_x(&o[0], 1) || !pac_x(&o[1], 1) ||
            (c->n == 3 && !pac_x(&o[2], 0)))
            BADOPS;
        *c->out =
            b | (c->n == 3 ? R(&o[2]) : 31) << 16 | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    case 17: { /* addg/subg Xd|sp, Xn|sp, #uimm6*16, #uimm4 */
        if (c->n != 4 || !pac_x(&o[0], 1) || !pac_x(&o[1], 1) ||
            !iscimm(&o[2]) || !iscimm(&o[3]))
            BADOPS;
        if (o[2].imm & 15 || o[2].imm < 0 || o[2].imm > 1008)
            FAIL("index must be a multiple of 16 in range [0, 1008].");
        if (o[3].imm < 0 || o[3].imm > 15)
            FAIL("immediate must be an integer in range [0, 15].");
        *c->out = b | static_cast<unsigned>(o[2].imm / 16) << 16 |
                  static_cast<unsigned>(o[3].imm) << 10 | R(&o[1]) << 5 |
                  R(&o[0]);
        return 0;
    }
    case 20: /* cmpp Xn|sp, Xm|sp */
        if (c->n != 2 || !pac_x(&o[0], 1) || !pac_x(&o[1], 1))
            BADOPS;
        *c->out = b | R(&o[1]) << 16 | R(&o[0]) << 5;
        return 0;
    case 21: { /* stgp Xt1, Xt2, [Xn|sp{, #imm7*16}]{!} | [Xn|sp], #imm7*16 */
        if (c->n < 3 || c->n > 4 || !pac_x(&o[0], 0) || !pac_x(&o[1], 0) ||
            o[2].kind != A64O_MEM || o[2].hassym)
            BADOPS;
        int64_t v = o[2].imm;
        uint32_t mode = 0x01000000; /* signed offset */
        if (c->n == 4) {
            if (o[2].mode != A64M_OFF || v || !iscimm(&o[3]))
                BADOPS;
            v = o[3].imm, mode = 0x00800000;
        } else if (o[2].mode == A64M_PRE)
            mode = 0x01800000;
        else if (o[2].mode != A64M_OFF)
            BADOPS;
        if (v & 15 || v < -1024 || v > 1008)
            FAIL("index must be a multiple of 16 in range [-1024, 1008].");
        *c->out =
            0x68000000 | mode | (static_cast<unsigned>(v / 16) & 0x7f) << 15 |
            R(&o[1]) << 10 | static_cast<unsigned>(o[2].reg) << 5 | R(&o[0]);
        return 0;
    }
    }
    BADOPS;
}
/* integer aliases: x 0x07/0x0f/0x1f sxtb..uxth (base: SBFM 0, UBFM 2), 2 ngc(s),
 * 3 CSSC abs/cnt/ctz (vector cnt: VMISC), 4 CSSC smax.. (vector umax/umin: VPERM), 5 bfc */
static int k_ialias(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;

    if (c->n >= 2 && o[0].kind == A64O_VREG) {
        static const Mn vcnt = {a64_op::cnt, K_VMISC, 0x0e205800, 0},
                        vumax = {a64_op::umax, K_VPERM, 0x2e206400, 1},
                        vumin = {a64_op::umin, K_VPERM, 0x2e206c00, 1};

        if (m->x == 3 && m->base == 0x5ac01c00)
            return k_vmisc(c, &vcnt);
        if (m->x == 4 && m->base == 0x1ac06400)
            return k_vperm(c, &vumax);
        if (m->x == 4 && m->base == 0x1ac06c00)
            return k_vperm(c, &vumin);
        BADOPS;
    }
    if (m->x >= 0x07) { /* sxtb Wd|Xd, Wn; uxtb Wd, Wn; sxtw Xd, Wn */
        if (c->n != 2 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]) || !isw(&o[1]))
            BADOPS;
        int sf = isx(&o[0]);
        if (m->x == 0x1f && !sf)
            BADOPS;
        if (m->base == 2 && m->x != 0x1f)
            sf = 0; /* uxtb/uxth Xd: the W form (llvm-mc) */
        *c->out = a64_bfm(sf, m->base, R(&o[0]), R(&o[1]), 0, m->x);
        return 0;
    }
    switch (m->x) {
    case 2: /* ngc Rd, Rm = sbc Rd, zr, Rm */
        if (c->n != 2 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]) ||
            isx(&o[0]) != isx(&o[1]))
            BADOPS;
        *c->out = m->base | static_cast<uint32_t>(isx(&o[0])) << 31 |
                  R(&o[1]) << 16 | R(&o[0]);
        return 0;
    case 3:
        if (c->n != 2 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]) ||
            isx(&o[0]) != isx(&o[1]))
            BADOPS;
        *c->out = m->base | static_cast<uint32_t>(isx(&o[0])) << 31 |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    case 4: {
        if (c->n != 3 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]))
            BADOPS;
        int sf = isx(&o[0]);
        if (isx(&o[1]) != sf)
            BADOPS;
        if (iscimm(
                &o[2])) { /* imm8: signed for smax/smin, unsigned for umax/umin */
            int u = (m->base >> 10) & 1;
            int64_t v = o[2].imm;
            if (u ? v < 0 || v > 255 : v < -128 || v > 127)
                FAIL("immediate must be an integer in range");
            *c->out = 0x11c00000 | static_cast<uint32_t>(sf) << 31 |
                      ((m->base >> 10) & 3) << 18 |
                      (static_cast<uint32_t>(v) & 255) << 10 | R(&o[1]) << 5 |
                      R(&o[0]);
            return 0;
        }
        if (!gpr_nosp(&o[2]) || isx(&o[2]) != sf)
            BADOPS;
        *c->out = m->base | static_cast<uint32_t>(sf) << 31 | R(&o[2]) << 16 |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    case 5: { /* bfc Rd, #lsb, #width = bfm Rd, zr, #(-lsb % size), #(width - 1) */
        if (c->n != 3 || !gpr_nosp(&o[0]) || !iscimm(&o[1]) || !iscimm(&o[2]))
            BADOPS;
        int sf = isx(&o[0]);
        unsigned size = sf ? 64 : 32, lsb = static_cast<unsigned>(o[1].imm),
                 w = static_cast<unsigned>(o[2].imm);
        if (lsb >= size || !w || lsb + w > size)
            FAIL("requested insert overflows register");
        *c->out =
            a64_bfm(sf, 1, R(&o[0]), 31, (size - lsb) & (size - 1), w - 1);
        return 0;
    }
    }
    BADOPS;
}

/* addp: Vd.T, Vn.T, Vm.T, or the scalar Dd, Vn.2d */
static int k_addp(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n == 2 && isreg(&o[0]) && o[0].cls == A64_D &&
        o[1].kind == A64O_VREG && o[1].arr == A64_2D) {
        *c->out = 0x5ef1b800u | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    if (c->n == 3 && o[0].kind == A64O_VREG && o[0].arr == A64_1D)
        BADOPS;
    return vec3(c, m->base, 1);
}

/* not Vd.8b/16b, Vn.T (mvn's vector form) */
static int k_vnot(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || o[0].kind != A64O_VREG || o[1].kind != A64O_VREG ||
        (o[0].arr != A64_8B && o[0].arr != A64_16B) || o[1].arr != o[0].arr)
        BADOPS;
    *c->out = m->base | arr_q(o[0].arr) << 30 | R(&o[1]) << 5 | R(&o[0]);
    return 0;
}

/* AdvSIMD two-register (aese/aesd/aesmc/aesimc: .16b only) */
static int k_v2(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || o[0].kind != A64O_VREG || o[1].kind != A64O_VREG ||
        o[0].arr != A64_16B || o[1].arr != A64_16B)
        BADOPS;
    *c->out = m->base | R(&o[1]) << 5 | R(&o[0]);
    return 0;
}

/* AdvSIMD three-same without size (bsl/bit/bif: .8b/.16b) or byte-only sized (pmul) */
static int k_v3(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || o[0].kind != A64O_VREG || o[1].kind != A64O_VREG ||
        o[2].kind != A64O_VREG)
        BADOPS;
    if (o[0].arr != A64_8B && o[0].arr != A64_16B)
        BADOPS;
    if (o[1].arr != o[0].arr || o[2].arr != o[0].arr)
        BADOPS;
    *c->out = m->base | arr_q(o[0].arr) << 30 | R(&o[2]) << 16 | R(&o[1]) << 5 |
              R(&o[0]);
    return 0;
}

/* tbl/tbx Vd.T, {Vn.16b, ...}, Vm.T */
static int k_tbl(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || o[0].kind != A64O_VREG || o[1].kind != A64O_LIST ||
        o[2].kind != A64O_VREG)
        BADOPS;
    if ((o[0].arr != A64_8B && o[0].arr != A64_16B) || o[2].arr != o[0].arr ||
        o[1].arr != A64_16B || o[1].hasidx)
        BADOPS;
    if (o[1].nregs < 1 || o[1].nregs > 4)
        BADOPS;
    *c->out = m->base | arr_q(o[0].arr) << 30 | R(&o[2]) << 16 |
              static_cast<unsigned>(o[1].nregs - 1) << 13 |
              static_cast<unsigned>(o[1].reg) << 5 | R(&o[0]);
    return 0;
}

/* sha512h/h2 Qd, Qn, Vm.2d; sha512su0 Vd.2d, Vn.2d; sha512su1 Vd.2d, Vn.2d, Vm.2d */
static int k_sha512(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (m->x == 3) { /* eor3/bcax Vd.16b, Vn.16b, Vm.16b, Va.16b */
        if (c->n != 4)
            BADOPS;
        for (int i = 0; i < 4; i++)
            if (o[i].kind != A64O_VREG || o[i].arr != A64_16B)
                BADOPS;
        *c->out = m->base | R(&o[2]) << 16 | R(&o[3]) << 10 | R(&o[1]) << 5 |
                  R(&o[0]);
        return 0;
    }
    if (m->x == 1) {
        if (c->n != 2 || o[0].kind != A64O_VREG || o[1].kind != A64O_VREG ||
            o[0].arr != A64_2D || o[1].arr != A64_2D)
            BADOPS;
        *c->out = m->base | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    if (c->n != 3 || o[2].kind != A64O_VREG || o[2].arr != A64_2D)
        BADOPS;
    if (m->x == 2) {
        if (o[0].kind != A64O_VREG || o[1].kind != A64O_VREG ||
            o[0].arr != A64_2D || o[1].arr != A64_2D)
            BADOPS;
    } else if (!isreg(&o[0]) || o[0].cls != A64_Q || !isreg(&o[1]) ||
               o[1].cls != A64_Q)
        BADOPS;
    *c->out = m->base | R(&o[2]) << 16 | R(&o[1]) << 5 | R(&o[0]);
    return 0;
}

/* ld1r..ld4r {Vt.T, ...}, [Xn] / [Xn], #imm / [Xn], Xm */
static int k_ldr_rep(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n < 2 || c->n > 3 || o[0].kind != A64O_LIST || o[0].hasidx ||
        o[1].kind != A64O_MEM || o[1].mode != A64M_OFF || o[1].hasamt ||
        o[1].imm)
        BADOPS;
    unsigned nr = o[0].nregs;
    int sz = arr_size(o[0].arr);
    if (nr != m->x || sz < 0 || sz > 3)
        BADOPS;
    uint32_t w = m->base | arr_q(o[0].arr) << 30 |
                 static_cast<unsigned>(sz) << 10 |
                 static_cast<unsigned>(o[1].reg) << 5 | R(&o[0]);
    if (c->n == 3) {
        w |= 0x00800000;
        if (iscimm(&o[2])) {
            if (o[2].imm != static_cast<int64_t>(nr) << sz)
                FAIL("invalid post-increment");
            w |= 31u << 16;
        } else if (gpr_nosp(&o[2]) && isx(&o[2]) && o[2].reg != 31)
            w |= R(&o[2]) << 16;
        else
            BADOPS;
    }
    *c->out = w;
    return 0;
}

/* ins Vd.T[i], Rn / ins Vd.T[i], Vn.T[j]: the mov aliases */
static int k_ins(Ctx *c, const Mn *m)
{
    if (c->n != 2 || c->op[0].kind != A64O_VELEM)
        BADOPS;
    return k_mov(c, m);
}

/* MTE: stg/stzg/st2g/stz2g Xt|sp, [Xn|sp{, #simm}]{!} / [Xn], #simm; ldg Xt, [Xn{, #simm}] */
static int k_mte(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n < 2 || c->n > 3 || !isx(&o[0]) || o[1].kind != A64O_MEM ||
        o[1].mode == A64M_REG || o[1].hassym)
        BADOPS;
    int64_t off = o[1].imm;
    unsigned mode = 2; /* signed offset */
    if (c->n == 3) {
        if (o[1].mode != A64M_OFF || off || !iscimm(&o[2]))
            BADOPS;
        off = o[2].imm, mode = 1;
    } else if (o[1].mode == A64M_PRE)
        mode = 3;
    if (off & 15 || off < -4096 || off > 4080)
        FAIL("index must be a multiple of 16 in range [-4096, 4080]");
    if (m->x == 1 && mode != 2)
        BADOPS; /* ldg: offset form only */
    *c->out = m->base | (static_cast<unsigned>(off / 16) & 0x1ff) << 12 |
              (m->x == 1 ? 0 : mode << 10) |
              static_cast<unsigned>(o[1].reg) << 5 | R(&o[0]);
    return 0;
}

/* stgm/stzgm/ldgm Xt, [Xn|sp] */
static int k_mtem(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || !isx(&o[0]) || o[0].sp || o[1].kind != A64O_MEM ||
        o[1].mode != A64M_OFF || o[1].imm || o[1].hassym)
        BADOPS;
    *c->out = m->base | static_cast<unsigned>(o[1].reg) << 5 | R(&o[0]);
    return 0;
}

/* FEAT_LSUI: cas{a}{l}t, swp{a}{l}t, ldt<add|clr|set>{a}{l}, stt<add|clr|set>{l} */
static int k_lsui(Ctx *c, const char *mn, size_t n, int *r)
{
    static const char *const ops[] = {"add", "clr", nullptr, "set"};
    const A64Op *o = c->op;
    size_t k = 0;
    int cls = -1, a = 0, l = 0;
    unsigned opc = 0;

    if (pre(mn, n, &k, "cas"))
        cls = 0;
    else if (pre(mn, n, &k, "swpt"))
        cls = 1; /* swpt{a}{l}: the t comes first */
    else if (pre(mn, n, &k, "ldt") || pre(mn, n, &k, "stt")) {
        if ((mn[0] | 32) == 's') {
            cls = 3;
        } else {
            cls = 2;
        }
        for (opc = 0; opc < 4; opc++) {
            size_t k2 = k;
            if (ops[opc] && pre(mn, n, &k2, ops[opc])) {
                k = k2;
                break;
            }
        }
        if (opc == 4)
            return 0;
    } else
        return 0;
    if (cls != 3 && k < n && (mn[k] | 32) == 'a') {
        a = 1;
        k++;
    }
    if (k < n && (mn[k] | 32) == 'l') {
        l = 1;
        k++;
    }
    if (cls == 0) {
        if (k + 1 != n || (mn[k] | 32) != 't')
            return 0;
    } else if (k != n)
        return 0;
    *r = -1;
    *c->err = "invalid operand for instruction";
    if (cls == 3) { /* stt<op> Rs, [Xn] = ldt<op> with Rt = zr */
        if (c->n != 2 || !gpr_nosp(&o[0]) || !mem0(&o[1]))
            return 1;
        *c->out = 0x1920041fu | static_cast<uint32_t>(isx(&o[0])) << 30 |
                  static_cast<uint32_t>(l) << 22 | R(&o[0]) << 16 | opc << 12 |
                  static_cast<unsigned>(o[1].reg) << 5;
    } else {
        if (c->n != 3 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]) ||
            isx(&o[0]) != isx(&o[1]) || !mem0(&o[2]))
            return 1;
        if (cls == 0)
            *c->out = 0x89807c00u | static_cast<uint32_t>(isx(&o[0])) << 30 |
                      static_cast<uint32_t>(a) << 22 | R(&o[0]) << 16 |
                      static_cast<uint32_t>(l) << 15 |
                      static_cast<unsigned>(o[2].reg) << 5 | R(&o[1]);
        else
            *c->out = (cls == 1 ? 0x19208400u : 0x19200400u | opc << 12) |
                      static_cast<uint32_t>(isx(&o[0])) << 30 |
                      static_cast<uint32_t>(a) << 23 |
                      static_cast<uint32_t>(l) << 22 | R(&o[0]) << 16 |
                      static_cast<unsigned>(o[2].reg) << 5 | R(&o[1]);
    }
    *c->err = nullptr;
    *r = 0;
    return 1;
}

/* ---------------------------------------------------------------- AdvSIMD vector forms
 * Mnemonics with a vector form looked up when the first operand is a
 * vector (some share a name with a scalar instruction: mul, neg, fadd).
 * Returns 1 when the operands are not this form (the normal table goes on). */
enum {
    VS_SAME = 1,
    VS_FSAME,
    VS_MISC,
    VS_FMISC,
    VS_CMZ,
    VS_LONG,
    VS_SHLL,
    VS_XTN,
    VS_SHRN,
    VS_FMOV
};
struct Vf {
    a64_op op;
    uint8_t sub, fl;
    uint32_t base, b2, b3;
};
enum { VF_NO2D = 1, VF_NOB = 2, VF_WIDE = 4, VF_BHS = 8 };
static const Vf vtab[] = {
    /* sorted by name */
    {a64_op::abs, VS_MISC, 0, 0x0e20b800, 0, 0},
    {a64_op::cmeq, VS_CMZ, 0, 0x0e209800, 0, 0},
    {a64_op::cmge, VS_CMZ, 0, 0x2e208800, 0, 0},
    {a64_op::cmgt, VS_CMZ, 0, 0x0e208800, 0, 0},
    {a64_op::cmle, VS_CMZ, 0, 0x2e209800, 0, 0},
    {a64_op::cmlt, VS_CMZ, 0, 0x0e20a800, 0, 0},
    {a64_op::fabd, VS_FSAME, 0, 0x2ea0d400, 0, 0},
    {a64_op::fabs, VS_FMISC, 0, 0x0ea0f800, 0, 0},
    {a64_op::facge, VS_FSAME, 0, 0x2e20ec00, 0, 0},
    {a64_op::facgt, VS_FSAME, 0, 0x2ea0ec00, 0, 0},
    {a64_op::fadd, VS_FSAME, 0, 0x0e20d400, 0, 0},
    {a64_op::faddp, VS_FSAME, 0, 0x2e20d400, 0, 0},
    {a64_op::fcmeq, VS_FSAME, 0, 0x0e20e400, 0, 0x0ea0d800},
    {a64_op::fcmge, VS_FSAME, 0, 0x2e20e400, 0, 0x2ea0c800},
    {a64_op::fcmgt, VS_FSAME, 0, 0x2ea0e400, 0, 0x0ea0c800},
    {a64_op::fcmle, VS_FSAME, 0, 0, 0, 0x2ea0d800},
    {a64_op::fcmlt, VS_FSAME, 0, 0, 0, 0x0ea0e800},
    {a64_op::fcvtzs, VS_FMISC, 0, 0x0ea1b800, 0, 0},
    {a64_op::fcvtzu, VS_FMISC, 0, 0x2ea1b800, 0, 0},
    {a64_op::fdiv, VS_FSAME, 0, 0x2e20fc00, 0, 0},
    {a64_op::fmax, VS_FSAME, 0, 0x0e20f400, 0, 0},
    {a64_op::fmaxnm, VS_FSAME, 0, 0x0e20c400, 0, 0},
    {a64_op::fmaxnmp, VS_FSAME, 0, 0x2e20c400, 0, 0},
    {a64_op::fmaxp, VS_FSAME, 0, 0x2e20f400, 0, 0},
    {a64_op::fmin, VS_FSAME, 0, 0x0ea0f400, 0, 0},
    {a64_op::fminnm, VS_FSAME, 0, 0x0ea0c400, 0, 0},
    {a64_op::fminnmp, VS_FSAME, 0, 0x2ea0c400, 0, 0},
    {a64_op::fminp, VS_FSAME, 0, 0x2ea0f400, 0, 0},
    {a64_op::fmla, VS_FSAME, 0, 0x0e20cc00, 0x0f801000, 0},
    {a64_op::fmls, VS_FSAME, 0, 0x0ea0cc00, 0x0f805000, 0},
    {a64_op::fmov, VS_FMOV, 0, 0x0f00f400, 0, 0},
    {a64_op::fmul, VS_FSAME, 0, 0x2e20dc00, 0x0f809000, 0},
    {a64_op::fneg, VS_FMISC, 0, 0x2ea0f800, 0, 0},
    {a64_op::frinta, VS_FMISC, 0, 0x2e218800, 0, 0},
    {a64_op::frinti, VS_FMISC, 0, 0x2ea19800, 0, 0},
    {a64_op::frintm, VS_FMISC, 0, 0x0e219800, 0, 0},
    {a64_op::frintn, VS_FMISC, 0, 0x0e218800, 0, 0},
    {a64_op::frintp, VS_FMISC, 0, 0x0ea18800, 0, 0},
    {a64_op::frintx, VS_FMISC, 0, 0x2e219800, 0, 0},
    {a64_op::frintz, VS_FMISC, 0, 0x0ea19800, 0, 0},
    {a64_op::fsqrt, VS_FMISC, 0, 0x2ea1f800, 0, 0},
    {a64_op::fsub, VS_FSAME, 0, 0x0ea0d400, 0, 0},
    {a64_op::mla, VS_SAME, VF_NO2D, 0x0e209400, 0x2f000000, 0},
    {a64_op::mls, VS_SAME, VF_NO2D, 0x2e209400, 0x2f004000, 0},
    {a64_op::mul, VS_SAME, VF_NO2D, 0x0e209c00, 0x0f008000, 0},
    {a64_op::neg, VS_MISC, 0, 0x2e20b800, 0, 0},
    {a64_op::rshrn, VS_SHRN, 0, 0x0f008c00, 0, 0},
    {a64_op::rshrn2, VS_SHRN, 0, 0x4f008c00, 0, 0},
    {a64_op::sabal, VS_LONG, 0, 0x0e205000, 0, 0},
    {a64_op::sabal2, VS_LONG, 0, 0x4e205000, 0, 0},
    {a64_op::sabd, VS_SAME, VF_NO2D, 0x0e207400, 0, 0},
    {a64_op::sabdl, VS_LONG, 0, 0x0e207000, 0, 0},
    {a64_op::sabdl2, VS_LONG, 0, 0x4e207000, 0, 0},
    {a64_op::saddl, VS_LONG, 0, 0x0e200000, 0, 0},
    {a64_op::saddl2, VS_LONG, 0, 0x4e200000, 0, 0},
    {a64_op::saddw, VS_LONG, VF_WIDE, 0x0e201000, 0, 0},
    {a64_op::saddw2, VS_LONG, VF_WIDE, 0x4e201000, 0, 0},
    {a64_op::scvtf, VS_FMISC, 0, 0x0e21d800, 0, 0},
    {a64_op::shrn, VS_SHRN, 0, 0x0f008400, 0, 0},
    {a64_op::shrn2, VS_SHRN, 0, 0x4f008400, 0, 0},
    {a64_op::smax, VS_SAME, VF_NO2D, 0x0e206400, 0, 0},
    {a64_op::smaxp, VS_SAME, VF_NO2D, 0x0e20a400, 0, 0},
    {a64_op::smin, VS_SAME, VF_NO2D, 0x0e206c00, 0, 0},
    {a64_op::sminp, VS_SAME, VF_NO2D, 0x0e20ac00, 0, 0},
    {a64_op::smlal, VS_LONG, 0, 0x0e208000, 0x0f002000, 0},
    {a64_op::smlal2, VS_LONG, 0, 0x4e208000, 0x4f002000, 0},
    {a64_op::smlsl, VS_LONG, 0, 0x0e20a000, 0x0f006000, 0},
    {a64_op::smlsl2, VS_LONG, 0, 0x4e20a000, 0x4f006000, 0},
    {a64_op::smull, VS_LONG, 0, 0x0e20c000, 0x0f00a000, 0},
    {a64_op::smull2, VS_LONG, 0, 0x4e20c000, 0x4f00a000, 0},
    {a64_op::sqxtn, VS_XTN, 0, 0x0e214800, 0, 0},
    {a64_op::sqxtn2, VS_XTN, 0, 0x4e214800, 0, 0},
    {a64_op::sqxtun, VS_XTN, 0, 0x2e212800, 0, 0},
    {a64_op::sqxtun2, VS_XTN, 0, 0x6e212800, 0, 0},
    {a64_op::sshl, VS_SAME, 0, 0x0e204400, 0, 0},
    {a64_op::sshll, VS_SHLL, 0, 0x0f00a400, 0, 0},
    {a64_op::sshll2, VS_SHLL, 0, 0x4f00a400, 0, 0},
    {a64_op::ssubl, VS_LONG, 0, 0x0e202000, 0, 0},
    {a64_op::ssubl2, VS_LONG, 0, 0x4e202000, 0, 0},
    {a64_op::ssubw, VS_LONG, VF_WIDE, 0x0e203000, 0, 0},
    {a64_op::ssubw2, VS_LONG, VF_WIDE, 0x4e203000, 0, 0},
    {a64_op::sxtl, VS_SHLL, 0, 0x0f00a400, 0, 0},
    {a64_op::sxtl2, VS_SHLL, 0, 0x4f00a400, 0, 0},
    {a64_op::uabal, VS_LONG, 0, 0x2e205000, 0, 0},
    {a64_op::uabal2, VS_LONG, 0, 0x6e205000, 0, 0},
    {a64_op::uabd, VS_SAME, VF_NO2D, 0x2e207400, 0, 0},
    {a64_op::uabdl, VS_LONG, 0, 0x2e207000, 0, 0},
    {a64_op::uabdl2, VS_LONG, 0, 0x6e207000, 0, 0},
    {a64_op::uaddl, VS_LONG, 0, 0x2e200000, 0, 0},
    {a64_op::uaddl2, VS_LONG, 0, 0x6e200000, 0, 0},
    {a64_op::uaddw, VS_LONG, VF_WIDE, 0x2e201000, 0, 0},
    {a64_op::uaddw2, VS_LONG, VF_WIDE, 0x6e201000, 0, 0},
    {a64_op::ucvtf, VS_FMISC, 0, 0x2e21d800, 0, 0},
    {a64_op::umaxp, VS_SAME, VF_NO2D, 0x2e20a400, 0, 0},
    {a64_op::uminp, VS_SAME, VF_NO2D, 0x2e20ac00, 0, 0},
    {a64_op::umlal, VS_LONG, 0, 0x2e208000, 0x2f002000, 0},
    {a64_op::umlal2, VS_LONG, 0, 0x6e208000, 0x6f002000, 0},
    {a64_op::umlsl, VS_LONG, 0, 0x2e20a000, 0x2f006000, 0},
    {a64_op::umlsl2, VS_LONG, 0, 0x6e20a000, 0x6f006000, 0},
    {a64_op::umull, VS_LONG, 0, 0x2e20c000, 0x2f00a000, 0},
    {a64_op::umull2, VS_LONG, 0, 0x6e20c000, 0x6f00a000, 0},
    {a64_op::uqxtn, VS_XTN, 0, 0x2e214800, 0, 0},
    {a64_op::uqxtn2, VS_XTN, 0, 0x6e214800, 0, 0},
    {a64_op::ushl, VS_SAME, 0, 0x2e204400, 0, 0},
    {a64_op::ushll, VS_SHLL, 0, 0x2f00a400, 0, 0},
    {a64_op::ushll2, VS_SHLL, 0, 0x6f00a400, 0, 0},
    {a64_op::usubl, VS_LONG, 0, 0x2e202000, 0, 0},
    {a64_op::usubl2, VS_LONG, 0, 0x6e202000, 0, 0},
    {a64_op::usubw, VS_LONG, VF_WIDE, 0x2e203000, 0, 0},
    {a64_op::usubw2, VS_LONG, VF_WIDE, 0x6e203000, 0, 0},
    {a64_op::uxtl, VS_SHLL, 0, 0x2f00a400, 0, 0},
    {a64_op::uxtl2, VS_SHLL, 0, 0x6f00a400, 0, 0},
    {a64_op::xtn, VS_XTN, 0, 0x0e212800, 0, 0},
    {a64_op::xtn2, VS_XTN, 0, 0x4e212800, 0, 0},
};

/* the vector form of a mnemonic: text becomes an op once, then the table
 * (in a64_op order, which is alphabetical) is searched by op */
static const Vf *vlookup(const char *mn, size_t n)
{
    a64_op op;
    if (!a64_op_find(std::string_view(mn, n), op))
        return nullptr;
    size_t lo = 0, hi = sizeof vtab / sizeof vtab[0];
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (vtab[mid].op == op)
            return &vtab[mid];
        if (vtab[mid].op < op)
            lo = mid + 1;
        else
            hi = mid;
    }
    return nullptr;
}

static int isvec(const A64Op *o)
{
    return o->kind == A64O_VREG && o->arr && o->arr < A64_1Q;
}
static int iszero(const A64Op *o)
{
    return (o->kind == A64O_FIMM && o->fimm == 0) ||
           (isimm(o) && !o->hassym && !o->imm);
}

/* the wide arrangement of a narrow one (8b -> 8h, 16b -> 8h, ...) */
static int arr_wide(unsigned arr)
{
    switch (arr) {
    case A64_8B:
    case A64_16B:
        return A64_8H;
    case A64_4H:
    case A64_8H:
        return A64_4S;
    case A64_2S:
    case A64_4S:
        return A64_2D;
    }
    return -1;
}

static int k_simd(Ctx *c, const Vf *v)
{
    const A64Op *o = c->op;
    int q2 = (v->base >> 30) & 1; /* the "2" (upper half) forms */
    switch (v->sub) {
    case VS_SAME: {
        if (c->n != 3 || !isvec(&o[0]) || !isvec(&o[1]) || o[1].arr != o[0].arr)
            return 1;
        int sz = arr_size(o[0].arr);
        if (o[2].kind == A64O_VELEM &&
            v->b2) { /* by element: H (v0-v15) or S */
            unsigned i = o[2].idx, r = o[2].reg;
            if (o[2].arr != A64_ELB + sz)
                BADOPS; /* the lane is Vn's element size */
            if (sz == 1) {
                if (i > 7 || r > 15)
                    BADOPS;
                *c->out = v->b2 | (i >> 2) << 11 | (i & 3) << 20;
            } else if (sz == 2) {
                if (i > 3)
                    BADOPS;
                *c->out = v->b2 | (i >> 1) << 11 | (i & 1) << 21;
            } else
                BADOPS;
            *c->out |= arr_q(o[0].arr) << 30 | static_cast<uint32_t>(sz) << 22 |
                       r << 16 | R(&o[1]) << 5 | R(&o[0]);
            return 0;
        }
        if (!isvec(&o[2]) || o[2].arr != o[0].arr || sz < 0 ||
            ((v->fl & VF_NO2D) && sz == 3))
            return 1;
        *c->out = v->base | arr_q(o[0].arr) << 30 |
                  static_cast<uint32_t>(sz) << 22 | R(&o[2]) << 16 |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    case VS_FSAME: {
        if (c->n != 3 || !isvec(&o[0]) || !isvec(&o[1]) || o[1].arr != o[0].arr)
            return 1;
        unsigned a = o[0].arr;
        if ((a == A64_4H || a == A64_8H) && v->base && isvec(&o[2]) &&
            o[2].arr == a) { /* FP16: 0 Q U 01110 a 10 Rm 00 opc 1 Rn Rd */
            *c->out = ((v->base & ~0x0020c000u) | 0x00400000u) |
                      arr_q(a) << 30 | R(&o[2]) << 16 | R(&o[1]) << 5 |
                      R(&o[0]);
            return 0;
        }
        if (a != A64_2S && a != A64_4S && a != A64_2D)
            return 1;
        unsigned sz = a == A64_2D;
        if (o[2].kind == A64O_VELEM && v->b2) {
            unsigned i = o[2].idx;
            if (sz ? i > 1 : i > 3)
                BADOPS;
            *c->out = v->b2 | arr_q(a) << 30 | sz << 22 |
                      (sz ? i << 11 : (i >> 1) << 11 | (i & 1) << 21) |
                      R(&o[2]) << 16 | R(&o[1]) << 5 | R(&o[0]);
            return 0;
        }
        if (iszero(&o[2]) && v->b3) {
            *c->out =
                v->b3 | arr_q(a) << 30 | sz << 22 | R(&o[1]) << 5 | R(&o[0]);
            return 0;
        }
        if (!isvec(&o[2]) || o[2].arr != a || !v->base)
            return 1;
        *c->out = v->base | arr_q(a) << 30 | sz << 22 | R(&o[2]) << 16 |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    case VS_MISC:
    case VS_CMZ: {
        if (c->n != (v->sub == VS_CMZ ? 3 : 2) || !isvec(&o[0]) ||
            !isvec(&o[1]) || o[1].arr != o[0].arr)
            return 1;
        if (v->sub == VS_CMZ && !iszero(&o[2]))
            return 1;
        int sz = arr_size(o[0].arr);
        if (sz == 3 && !arr_q(o[0].arr))
            BADOPS;
        *c->out = v->base | arr_q(o[0].arr) << 30 |
                  static_cast<uint32_t>(sz) << 22 | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    case VS_FMISC: {
        if (c->n != 2 || !isvec(&o[0]) || !isvec(&o[1]) || o[1].arr != o[0].arr)
            return 1;
        unsigned a = o[0].arr;
        if (a == A64_4H || a == A64_8H) { /* FP16: bits 22..17 = 111100 */
            *c->out = (v->base & ~(0x3fu << 17)) | 0x3cu << 17 |
                      arr_q(a) << 30 | R(&o[1]) << 5 | R(&o[0]);
            return 0;
        }
        if (a != A64_2S && a != A64_4S && a != A64_2D)
            BADOPS;
        *c->out = v->base | arr_q(a) << 30 |
                  static_cast<uint32_t>(a == A64_2D) << 22 | R(&o[1]) << 5 |
                  R(&o[0]);
        return 0;
    }
    case VS_LONG: { /* Vd wide; Vn narrow (wide for the w forms), Vm narrow */
        if (c->n == 3 && isvec(&o[0]) && isvec(&o[1]) &&
            o[2].kind == A64O_VELEM && v->b2) {
            /* by element (smull Vd.2d, Vn.2s, Vm.s[i]): H (v0-v15) or S lanes */
            unsigned na = o[1].arr, i = o[2].idx, r = o[2].reg;
            int sz = arr_size(na);
            if (arr_q(na) != static_cast<unsigned>(q2) ||
                arr_wide(na) != static_cast<int>(o[0].arr) ||
                o[2].arr != A64_ELB + sz)
                BADOPS;
            if (sz == 1) {
                if (i > 7 || r > 15)
                    BADOPS;
                *c->out = v->b2 | (i >> 2) << 11 | (i & 3) << 20;
            } else if (sz == 2) {
                if (i > 3)
                    BADOPS;
                *c->out = v->b2 | (i >> 1) << 11 | (i & 1) << 21;
            } else
                BADOPS;
            *c->out |= static_cast<uint32_t>(sz) << 22 | r << 16 |
                       R(&o[1]) << 5 | R(&o[0]);
            return 0;
        }
        if (c->n != 3 || !isvec(&o[0]) || !isvec(&o[1]) || !isvec(&o[2]))
            return 1;
        unsigned na = o[2].arr;
        if (arr_q(na) != static_cast<unsigned>(q2) ||
            arr_wide(na) != static_cast<int>(o[0].arr))
            BADOPS;
        if ((v->fl & VF_WIDE) ? o[1].arr != o[0].arr : o[1].arr != na)
            BADOPS;
        *c->out = v->base | static_cast<uint32_t>(arr_size(na)) << 22 |
                  R(&o[2]) << 16 | R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    case VS_SHLL: { /* sshll Vd.wide, Vn.narrow, #sh ; sxtl = #0 */
        /* sxtl and uxtl (and their 2 forms) take no shift */
        bool ext = v->op == a64_op::sxtl || v->op == a64_op::sxtl2 ||
                   v->op == a64_op::uxtl || v->op == a64_op::uxtl2;
        if (c->n != (ext ? 2 : 3) || !isvec(&o[0]) || !isvec(&o[1]))
            return 1;
        unsigned na = o[1].arr;
        if (arr_q(na) != static_cast<unsigned>(q2) ||
            arr_wide(na) != static_cast<int>(o[0].arr))
            BADOPS;
        int64_t sh = 0;
        if (!ext) {
            if (!iscimm(&o[2]))
                BADOPS;
            sh = o[2].imm;
        }
        unsigned es = 8u << arr_size(na);
        if (sh < 0 || sh >= static_cast<int64_t>(es))
            FAIL("immediate out of range");
        *c->out = v->base | (es + static_cast<unsigned>(sh)) << 16 |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    case VS_XTN:
    case VS_SHRN: { /* Vd.narrow, Vn.wide [, #sh] */
        if (c->n != (v->sub == VS_SHRN ? 3 : 2) || !isvec(&o[0]) ||
            !isvec(&o[1]))
            return 1;
        unsigned na = o[0].arr;
        if (arr_q(na) != static_cast<unsigned>(q2) ||
            arr_wide(na) != static_cast<int>(o[1].arr))
            BADOPS;
        if (v->sub == VS_XTN) {
            *c->out = v->base | static_cast<uint32_t>(arr_size(na)) << 22 |
                      R(&o[1]) << 5 | R(&o[0]);
            return 0;
        }
        if (!iscimm(&o[2]))
            BADOPS;
        unsigned es = 8u << arr_size(na);
        int64_t sh = o[2].imm;
        if (sh < 1 || sh > static_cast<int64_t>(es))
            FAIL("immediate out of range");
        *c->out = v->base | (2 * es - static_cast<unsigned>(sh)) << 16 |
                  R(&o[1]) << 5 | R(&o[0]);
        return 0;
    }
    case VS_FMOV: { /* fmov Vd.2s|4s|2d, #imm */
        if (c->n != 2 || !isvec(&o[0]) ||
            (o[1].kind != A64O_FIMM && !(isimm(&o[1]) && !o[1].hassym)))
            return 1;
        unsigned a = o[0].arr, imm8;
        if (a != A64_2S && a != A64_4S && a != A64_2D)
            BADOPS;
        double d;
        if (o[1].kind == A64O_FIMM) {
            d = o[1].fimm;
        } else {
            d = static_cast<double>(o[1].imm);
        }
        if (fp_imm8(d, &imm8))
            FAIL("expected compatible register or floating-point constant");
        *c->out = v->base | arr_q(a) << 30 |
                  static_cast<uint32_t>(a == A64_2D) << 29 | (imm8 >> 5) << 16 |
                  (imm8 & 31) << 5 | R(&o[0]);
        return 0;
    }
    }
    return 1;
}

/* ---------------------------------------------------------------- dispatch */

#include "sve.inc"

int a64_asm(const char *mn, size_t n, const A64Op *op, int nop, uint32_t *out,
            A64Fix *fix, const char **err)
{
    Ctx c = {op, nop, out, fix, err, mn};
    fix->type = 0;
    *err = nullptr;
    const Mn *m = lookup(mn, n);
    /* none of the table's names is a b.cond, an LSUI form or an atomic,
	 * except the exclusives, which k_atomic encodes */
    if (!m || m->k == K_LDX || m->k == K_STX) {
        /* b.cond / bcond */
        if (n >= 3 && (mn[0] | 32) == 'b') {
            int cc = -1;
            if (mn[1] == '.' && n == 4)
                cc = a64_cond(mn + 2, 2);
            else if (n == 3)
                cc = a64_cond(mn + 1, 2);
            if (cc >= 0)
                return bcond(&c, cc);
        }
        int r;
        if (k_atomic(&c, mn, n, &r))
            return r;
        if (k_lsui(&c, mn, n, &r))
            return r;
    }
    if (sve_insn(mn, n, op, nop)) {
        int r = k_sve(&c, mn, n);
        if (r != 1)
            return r;
    }
    if (nop == 2 && op[0].kind == A64O_VREG && op[1].kind == A64O_VREG &&
        n >= 5 && mn[0] == 'f' && mn[1] == 'c' && mn[2] == 'v' &&
        mn[3] == 't') {
        /* fcvtn{2} / fcvtxn{2} (narrow), fcvtl{2} (long) */
        int two = mn[n - 1] == '2', len = static_cast<int>(n) - two;
        int nar = (len == 5 && mn[4] == 'n') ||
                  (len == 6 && mn[4] == 'x' && mn[5] == 'n'),
            lng = len == 5 && mn[4] == 'l';
        if (nar || lng) {
            unsigned w = nar ? op[0].arr : op[1].arr,
                     d = nar ? op[1].arr
                             : op[0].arr; /* narrow side, wide side */
            int sz;
            if (d == A64_2D) {
                sz = 1;
            } else if (d == A64_4S) {
                sz = 0;
            } else {
                sz = -1;
            }
            unsigned want;
            if (sz) {
                if (two) {
                    want = A64_4S;
                } else {
                    want = A64_2S;
                }
            } else if (two) {
                want = A64_8H;
            } else {
                want = A64_4H;
            }
            if (sz < 0 || w != want || (len == 6 && !sz)) {
                *err = "invalid operand for instruction";
                return -1;
            }
            uint32_t b;
            if (len == 6) {
                b = 0x2e216800u;
            } else if (nar) {
                b = 0x0e216800u;
            } else {
                b = 0x0e217800u;
            }
            *out = b | static_cast<uint32_t>(two) << 30 |
                   static_cast<uint32_t>(sz) << 22 |
                   static_cast<uint32_t>(op[1].reg) << 5 | op[0].reg;
            return 0;
        }
    }
    if (nop == 2 && op[0].kind == A64O_REG && op[1].kind == A64O_VREG &&
        n >= 5 && mn[0] == 'f' && mn[n - 1] == 'p') {
        /* faddp/fmaxp/fminp/fmaxnmp/fminnmp Vd, Vn.2T (scalar pairwise) */
        static const struct {
            const char *n;
            uint32_t b;
        } fp[] = {{"faddp", 0x7e30d800},
                  {"fmaxp", 0x7e30f800},
                  {"fminp", 0x7eb0f800},
                  {"fmaxnmp", 0x7e30c800},
                  {"fminnmp", 0x7eb0c800}};
        for (auto entry : fp)
            if (strlen(entry.n) == n && !memcmp(entry.n, mn, n)) {
                unsigned cl = op[0].cls, a = op[1].arr;
                uint32_t b = entry.b;
                if (cl == A64_S && a == A64_2S)
                    ;
                else if (cl == A64_D && a == A64_2D)
                    b |= 1u << 22;
                else {
                    *err = "invalid operand for instruction";
                    return -1;
                }
                *out = b | static_cast<uint32_t>(op[1].reg) << 5 | op[0].reg;
                return 0;
            }
    }
    if (nop == 3 && op[0].kind == A64O_REG && op[2].kind == A64O_VELEM &&
        n >= 4 && mn[0] == 'f' && (op[0].cls == A64_S || op[0].cls == A64_D) &&
        op[1].kind == A64O_REG && op[1].cls == op[0].cls) {
        /* fmul/fmla/fmls/fmulx Sd|Dd, Sn|Dn, Vm.T[i] */
        uint32_t b;
        if (n == 4 && !memcmp(mn, "fmul", 4)) {
            b = 0x5f809000u;
        } else if (n == 4 && !memcmp(mn, "fmla", 4)) {
            b = 0x5f801000u;
        } else if (n == 4 && !memcmp(mn, "fmls", 4)) {
            b = 0x5f805000u;
        } else if (n == 5 && !memcmp(mn, "fmulx", 5)) {
            b = 0x7f809000u;
        } else {
            b = 0;
        }
        if (b) {
            int d = op[0].cls == A64_D;
            unsigned i = op[2].idx;
            if (op[2].arr != (d ? A64_ELD : A64_ELS) || i > (d ? 1u : 3u)) {
                *err = "invalid operand for instruction";
                return -1;
            }
            *out = b | static_cast<uint32_t>(d) << 22 |
                   (d ? i << 11 : (i >> 1) << 11 | (i & 1) << 21) |
                   static_cast<uint32_t>(op[2].reg) << 16 |
                   static_cast<uint32_t>(op[1].reg) << 5 | op[0].reg;
            return 0;
        }
    }
    if (nop == 3 && op[0].kind == A64O_VREG && n >= 4 &&
        !memcmp(mn + n - 3, "dot", 3) &&
        (n == 4 ? mn[0] == 's' || mn[0] == 'u'
                : n == 5 && !memcmp(mn, "usdot", 5))) {
        /* sdot/udot/usdot Vd.2s|4s, Vn.8b|16b, Vm.8b|16b */
        int q = op[0].arr == A64_4S;
        if (!(q || op[0].arr == A64_2S) || op[1].kind != A64O_VREG ||
            op[2].kind != A64O_VREG || op[1].arr != (q ? A64_16B : A64_8B) ||
            op[2].arr != op[1].arr) {
            *err = "invalid operand for instruction";
            return -1;
        }
        uint32_t b;
        if (n == 5) {
            b = 0x0e809c00u;
        } else if (mn[0] == 'u') {
            b = 0x2e809400u;
        } else {
            b = 0x0e809400u;
        }
        *out = b | static_cast<uint32_t>(q) << 30 |
               static_cast<uint32_t>(op[2].reg) << 16 |
               static_cast<uint32_t>(op[1].reg) << 5 | op[0].reg;
        return 0;
    }
    if (nop && op[0].kind == A64O_VREG) {
        const Vf *v = vlookup(mn, n);
        if (v) {
            int r = k_simd(&c, v);
            if (r != 1)
                return r;
            if (!m) {
                *err = "invalid operand for instruction";
                return -1;
            }
        }
    }
    if (!m) {
        *err = "unrecognized instruction mnemonic";
        return -1;
    }
    switch (m->k) {
    case K_ADDSUB:
        return k_addsub(&c, m);
    case K_CMP:
        return k_cmp(&c, m);
    case K_NEG:
        return k_neg(&c, m);
    case K_LOGIC:
        return k_logic(&c, m);
    case K_TST:
        return k_tst(&c, m);
    case K_MOV:
        return k_mov(&c, m);
    case K_MOVW:
        return k_movw(&c, m);
    case K_SHIFT:
        return k_shift(&c, m);
    case K_BFX:
        return k_bfx(&c, m);
    case K_BFM:
        return k_bfm(&c, m);
    case K_BFI:
        return k_bfi(&c, m);
    case K_EXTR:
        return k_extr(&c, m);
    case K_ADR:
        return k_adr(&c, m);
    case K_B:
        return k_b(&c, m);
    case K_CBZ:
        return k_cbz(&c, m);
    case K_TBZ:
        return k_tbz(&c, m);
    case K_BR:
        return k_br(&c, m);
    case K_RET:
        return k_ret(&c, m);
    case K_LDST:
        return k_ldst(&c, m);
    case K_LDSTU:
        return k_ldstu(&c, m);
    case K_LDSTT:
        return k_ldstt(&c, m);
    case K_LDP:
        return k_ldp(&c, m);
    case K_LDX:
        return k_ldx(&c, m);
    case K_STX:
        return k_stx(&c, m);
    case K_PRFM:
        return k_prfm(&c, m);
    case K_FIXED:
        return k_fixed(&c, m);
    case K_HINT:
        return k_hint(&c, m);
    case K_BTI:
        return k_bti(&c, m);
    case K_EXC:
        return k_exc(&c, m);
    case K_BARRIER:
        return k_barrier(&c, m);
    case K_MSR:
        return k_msr(&c, m);
    case K_MRS:
        return k_mrs(&c, m);
    case K_DC:
        return k_dc(&c, m);
    case K_IC:
        return k_ic(&c, m);
    case K_TLBI:
        return k_tlbi(&c, m);
    case K_SYS:
        return k_sys(&c, m);
    case K_CSEL:
        return k_csel(&c, m);
    case K_CSET:
        return k_cset(&c, m);
    case K_CNEG:
        return k_cneg(&c, m);
    case K_CCMP:
        return k_ccmp(&c, m);
    case K_DP1:
        return k_dp1(&c, m);
    case K_DP2:
        return k_dp2(&c, m);
    case K_MUL:
        return k_mul(&c, m);
    case K_IALIAS:
        return k_ialias(&c, m);
    case K_PAC:
        return k_pac(&c, m);
    case K_CRC:
        return k_crc(&c, m);
    case K_VLD1:
        return k_vld1(&c, m);
    case K_VREV:
        return k_vrev(&c, m);
    case K_DUP:
        return k_dup(&c, m);
    case K_EXT:
        return k_ext(&c, m);
    case K_MOVI:
        return k_movi(&c, m);
    case K_VSHIFT:
        return k_vshift(&c, m);
    case K_VPERM:
        return k_vperm(&c, m);
    case K_PMULL:
        return k_pmull(&c, m);
    case K_FMOV:
        return k_fmov(&c, m);
    case K_FP:
        return k_fp(&c, m);
    case K_SHA3:
        return k_sha3(&c, m);
    case K_SHA2:
        return k_sha2(&c, m);
    case K_CPY:
        return k_cpy(&c, m);
    case K_SET:
        return k_set(&c, m);
    case K_UMOV:
        return k_umov(&c, m);
    case K_AT:
        return k_at(&c, m);
    case K_RDVL:
        return k_rdvl(&c, m);
    case K_PREG:
        return k_preg(&c, m);
    case K_V2:
        return k_v2(&c, m);
    case K_V3:
        return k_v3(&c, m);
    case K_TBL:
        return k_tbl(&c, m);
    case K_SHA512:
        return k_sha512(&c, m);
    case K_LDR_REP:
        return k_ldr_rep(&c, m);
    case K_INS:
        return k_ins(&c, m);
    case K_MTE:
        return k_mte(&c, m);
    case K_MTEM:
        return k_mtem(&c, m);
    case K_VNOT:
        return k_vnot(&c, m);
    case K_SMOV:
        return k_smov(&c, m);
    case K_ACROSS:
        return k_across(&c, m);
    case K_VMISC:
        return k_vmisc(&c, m);
    case K_ADDP:
        return k_addp(&c, m);
    }
    *err = "internal: unhandled class";
    return -1;
}
