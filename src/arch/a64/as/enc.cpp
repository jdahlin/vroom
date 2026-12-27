/*
 * enc.c: A64 encoder for the assembler, over the operands parse.c produced (include/arch/a64/a64.h).
 *
 * A sorted mnemonic table maps each mnemonic to an encoder class and its
 * base opcode; the class function checks the operand shapes and fills the
 * fields.  Aliases (mov, cmp, tst, lsl, cset, ...) map to their canonical
 * instruction the way LLVM's AArch64AsmParser chooses them, so the
 * encodings are the ones clang produces.
 */
#include "common/indexed-table.h"
#include <array>
#include <bit>
#include "arch/a64/a64.h"
#include <string.h>
#include "port/strings.h"
#include "port/sync.h"
#include "common/hash-table.h"
#include "common/span.h"

#include "../a64sysreg.h"
#include "enc-internal.h"

static int lc_cmp(const char *a, size_t n, const char *b)
{
    for (size_t i = 0; i < n; i++) {
        int ca = 0;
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
    }
    return 0;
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
    }
    return -1;
}

static common::FixedHashIndex<4096> sysreg_index; /* sysregs by name */
static port::Once sysreg_index_once = PORT_ONCE_INIT;

static void sysreg_index_build()
{
    for (uint32_t i = 0; i < std::size(as::sysregs); i++)
        sysreg_index.insert(
            common::hash_spelling_caseless(as::sysregs[i].name,
                                           strlen(as::sysregs[i].name)),
            i);
}

int a64_sysreg(const char *name, size_t len, int write)
{
    (void)write;
    port::once(&sysreg_index_once, sysreg_index_build);
    uint32_t at = sysreg_index.find(
        common::hash_spelling_caseless(name, len),
        [&](uint32_t i) { return !lc_cmp(name, len, as::sysregs[i].name); });
    if (at != common::no_index)
        return as::sysregs[at].enc;
    /* generic S<op0>_<op1>_C<n>_C<m>_<op2> */
    if (len >= 11 && (name[0] == 's' || name[0] == 'S')) {
        std::array<int, 5> f;
        int k = 0;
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
            f[static_cast<size_t>(k)] =
                cinum(s, static_cast<size_t>(p - s), 15);
            if (f[static_cast<size_t>(k)] < 0)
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

static auto conds = std::to_array<const char *>(
    {"eq", "ne", "hs", "lo", "mi", "pl", "vs", "vc", "hi", "ls", "ge", "lt",
     "gt", "le", "al", "nv"});

int a64_cond(const char *s, size_t n)
{
    if (n != 2)
        return -1;
    char a = static_cast<char>(s[0] | 32), b = static_cast<char>(s[1] | 32);
    for (int i = 0; i < 16; i++)
        if (conds[static_cast<size_t>(i)][0] == a &&
            conds[static_cast<size_t>(i)][1] == b)
            return i;
    if (a == 'c' && b == 's')
        return A64Hs;
    if (a == 'c' && b == 'c')
        return A64Lo;
    return -1;
}

/* bitmask immediate: LLVM's processLogicalImmediate */
static int shifted_mask(uint64_t v)
{
    return v && (((v | (v - 1)) + 1) & (v | (v - 1))) == 0;
}

int a64_logimm(uint64_t imm, int is64)
{
    unsigned regsize = 0;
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
    unsigned cto = 0, i = 0;
    imm &= mask;
    if (shifted_mask(imm)) {
        i = static_cast<unsigned>(std::countr_zero(imm));
        cto = static_cast<unsigned>(std::countr_zero(~(imm >> i)));
    } else {
        imm |= ~mask;
        if (!shifted_mask(~imm))
            return -1;
        auto clo = static_cast<unsigned>(std::countl_zero(~imm));
        i = 64 - clo;
        cto = clo + static_cast<unsigned>(std::countr_zero(~imm)) - (64 - size);
    }
    unsigned immr = (size - i) & (size - 1);
    uint64_t nimms = ~static_cast<uint64_t>(size - 1) << 1;
    nimms |= cto - 1;
    unsigned n = ((nimms >> 6) & 1) ^ 1;
    return static_cast<int>(n << 12 | immr << 6 | (nimms & 0x3f));
}

/* ---------------------------------------------------------------- helpers */

/* (enc-internal.h's, shared with sve.cpp) */
using as::Ctx;
using as::fp_imm8;
using as::gpr_nosp;
using as::iscimm;
using as::isgpr;
using as::isreg;
using as::isx;

#define FAIL(msg)                                                              \
    do {                                                                       \
        *c->err = (msg);                                                       \
        return -1;                                                             \
    } while (0)
#define BADOPS FAIL("invalid operand for instruction")

static int isw(const A64Op *o)
{
    return o->kind == A64oReg && o->cls == A64W;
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
    return o->kind == A64oImm;
}

static unsigned reg_number(const A64Op *o)
{
    return o->reg;
}

static int setfix(Ctx *c, uint32_t type, const A64Op *o)
{
    c->fix->type = type;
    c->fix->v = o->v;
    return 0;
}

static unsigned arr_q(unsigned arr)
{
    return arr == A6416b || arr == A648h || arr == A644s || arr == A642d ||
           arr == A641q;
}
static int arr_size(unsigned arr)
{
    switch (arr) {
    case A648b:
    case A6416b:
    case A64Elb:
        return 0;
    case A644h:
    case A648h:
    case A64Elh:
        return 1;
    case A642s:
    case A644s:
    case A64Els:
        return 2;
    case A641d:
    case A642d:
    case A64Eld:
        return 3;
    case A641q:
    case A64Elq:
        return 4;
    }
    return -1;
}
static int arr_bits(unsigned arr)
{
    if (arr_q(arr)) {
        return 128;
    }
    return 64;
}

/* ---------------------------------------------------------------- classes */

enum {
    KAddsub,
    KCmp,
    KNeg,
    KLogic,
    KTst,
    KMov,
    KMovw,
    KShift,
    KBfx,
    KBfm,
    KBfi,
    KAdr,
    KindB,
    KBcond,
    KCbz,
    KTbz,
    KBr,
    KRet,
    KLdst,
    KLdstu,
    KLdstt,
    KLdp,
    KLdx,
    KStx,
    KPrfm,
    KFixed,
    KHint,
    KBti,
    KExc,
    KBarrier,
    KMsr,
    KMrs,
    KDc,
    KIc,
    KTlbi,
    KSys,
    KCsel,
    KCset,
    KCneg,
    KCcmp,
    KDp1,
    KMul,
    KCrc,
    KDp2,
    KExtr,
    KVld1,
    KVrev,
    KDup,
    KExt,
    KMovi,
    KVshift,
    KVperm,
    KPmull,
    KFmov,
    KSha3,
    KSha2,
    KCpy,
    KSet,
    KV3,
    KUmov,
    KAt,
    KRdvl,
    KPreg,
    KV2,
    KTbl,
    KSha512,
    KLdrRep,
    KIns,
    KMte,
    KMtem,
    KVnot,
    KSmov,
    KAcross,
    KVmisc,
    KAddp,
    KIalias,
    KPac,
    KFp,
};

struct Mn {
    const char *name;
    uint8_t k;
    uint32_t base;
    uint32_t x;
};

/* sorted by name */
static const auto mns = std::to_array<const Mn>({
    {.name = "abs", .k = KIalias, .base = 0x5ac02000, .x = 3},
    {.name = "adc", .k = KDp2, .base = 0x1a000000, .x = 0},
    {.name = "adcs", .k = KDp2, .base = 0x3a000000, .x = 0},
    {.name = "add", .k = KAddsub, .base = 0, .x = 0},
    {.name = "addg", .k = KPac, .base = 0x91800000, .x = 17},
    {.name = "addp", .k = KAddp, .base = 0x0e20bc00, .x = 0},
    {.name = "adds", .k = KAddsub, .base = 1, .x = 0},
    {.name = "addv", .k = KAcross, .base = 0x0e31b800, .x = 0},
    {.name = "adr", .k = KAdr, .base = 0x10000000, .x = 0},
    {.name = "adrp", .k = KAdr, .base = 0x90000000, .x = 1},
    {.name = "aesd", .k = KV2, .base = 0x4e285800, .x = 0},
    {.name = "aese", .k = KV2, .base = 0x4e284800, .x = 0},
    {.name = "aesimc", .k = KV2, .base = 0x4e287800, .x = 0},
    {.name = "aesmc", .k = KV2, .base = 0x4e286800, .x = 0},
    {.name = "and", .k = KLogic, .base = 0, .x = 0},
    {.name = "ands", .k = KLogic, .base = 3, .x = 0},
    {.name = "asr", .k = KShift, .base = 2, .x = 0},
    {.name = "at", .k = KAt, .base = 0, .x = 0},
    {.name = "autda", .k = KPac, .base = 0xdac11800, .x = 3},
    {.name = "autdb", .k = KPac, .base = 0xdac11c00, .x = 3},
    {.name = "autdza", .k = KPac, .base = 0xdac13be0, .x = 1},
    {.name = "autdzb", .k = KPac, .base = 0xdac13fe0, .x = 1},
    {.name = "autia", .k = KPac, .base = 0xdac11000, .x = 3},
    {.name = "autia1716", .k = KFixed, .base = 0xd503219f, .x = 0},
    {.name = "autiasp", .k = KFixed, .base = 0xd50323bf, .x = 0},
    {.name = "autiaz", .k = KFixed, .base = 0xd503239f, .x = 0},
    {.name = "autib", .k = KPac, .base = 0xdac11400, .x = 3},
    {.name = "autib1716", .k = KFixed, .base = 0xd50321df, .x = 0},
    {.name = "autibsp", .k = KFixed, .base = 0xd50323ff, .x = 0},
    {.name = "autibz", .k = KFixed, .base = 0xd50323df, .x = 0},
    {.name = "autiza", .k = KPac, .base = 0xdac133e0, .x = 1},
    {.name = "autizb", .k = KPac, .base = 0xdac137e0, .x = 1},
    {.name = "b", .k = KindB, .base = 0x14000000, .x = RAarch64Jump26},
    {.name = "bcax", .k = KSha512, .base = 0xce200000, .x = 3},
    {.name = "bfc", .k = KIalias, .base = 0, .x = 5},
    {.name = "bfi", .k = KBfi, .base = 1, .x = 0},
    {.name = "bfm", .k = KBfm, .base = 1, .x = 0},
    {.name = "bfxil", .k = KBfx, .base = 1, .x = 0},
    {.name = "bic", .k = KLogic, .base = 0, .x = 1},
    {.name = "bics", .k = KLogic, .base = 3, .x = 1},
    {.name = "bif", .k = KV3, .base = 0x2ee01c00, .x = 0},
    {.name = "bit", .k = KV3, .base = 0x2ea01c00, .x = 0},
    {.name = "bl", .k = KindB, .base = 0x94000000, .x = RAarch64Call26},
    {.name = "blr", .k = KBr, .base = 0xd63f0000, .x = 0},
    {.name = "blraa", .k = KPac, .base = 0xd73f0800, .x = 4},
    {.name = "blraaz", .k = KPac, .base = 0xd63f081f, .x = 2},
    {.name = "blrab", .k = KPac, .base = 0xd73f0c00, .x = 4},
    {.name = "blrabz", .k = KPac, .base = 0xd63f0c1f, .x = 2},
    {.name = "br", .k = KBr, .base = 0xd61f0000, .x = 0},
    {.name = "braa", .k = KPac, .base = 0xd71f0800, .x = 4},
    {.name = "braaz", .k = KPac, .base = 0xd61f081f, .x = 2},
    {.name = "brab", .k = KPac, .base = 0xd71f0c00, .x = 4},
    {.name = "brabz", .k = KPac, .base = 0xd61f0c1f, .x = 2},
    {.name = "brk", .k = KExc, .base = 0xd4200000, .x = 0},
    {.name = "bsl", .k = KV3, .base = 0x2e601c00, .x = 0},
    {.name = "bti", .k = KBti, .base = 0xd503241f, .x = 0},
    {.name = "cbnz", .k = KCbz, .base = 0x35000000, .x = 0},
    {.name = "cbz", .k = KCbz, .base = 0x34000000, .x = 0},
    {.name = "ccmn", .k = KCcmp, .base = 0x3a400000, .x = 0},
    {.name = "ccmp", .k = KCcmp, .base = 0x7a400000, .x = 0},
    {.name = "chkfeat", .k = KPac, .base = 0xd503251f, .x = 8},
    {.name = "cinc", .k = KCneg, .base = 0x1a800400, .x = 0},
    {.name = "cinv", .k = KCneg, .base = 0x5a800000, .x = 0},
    {.name = "clrbhb", .k = KFixed, .base = 0xd50322df, .x = 0},
    {.name = "clrex", .k = KFixed, .base = 0xd5033f5f, .x = 0},
    {.name = "cls", .k = KDp1, .base = 0x5ac01400, .x = 0},
    {.name = "clz", .k = KDp1, .base = 0x5ac01000, .x = 0},
    {.name = "cmeq", .k = KVperm, .base = 0x2e208c00, .x = 0},
    {.name = "cmge", .k = KVperm, .base = 0x0e203c00, .x = 0},
    {.name = "cmgt", .k = KVperm, .base = 0x0e203400, .x = 0},
    {.name = "cmhi", .k = KVperm, .base = 0x2e203400, .x = 0},
    {.name = "cmhs", .k = KVperm, .base = 0x2e203c00, .x = 0},
    {.name = "cmn", .k = KCmp, .base = 1, .x = 0},
    {.name = "cmp", .k = KCmp, .base = 3, .x = 0},
    {.name = "cmpp", .k = KPac, .base = 0xbac0001f, .x = 20},
    {.name = "cmtst", .k = KVperm, .base = 0x0e208c00, .x = 0},
    {.name = "cneg", .k = KCneg, .base = 0x5a800400, .x = 0},
    {.name = "cnt", .k = KIalias, .base = 0x5ac01c00, .x = 3},
    {.name = "cpye", .k = KCpy, .base = 0x1d800400, .x = 0},
    {.name = "cpyen", .k = KCpy, .base = 0x1d800400, .x = 12},
    {.name = "cpyern", .k = KCpy, .base = 0x1d800400, .x = 8},
    {.name = "cpyert", .k = KCpy, .base = 0x1d800400, .x = 2},
    {.name = "cpyewn", .k = KCpy, .base = 0x1d800400, .x = 4},
    {.name = "cpyewt", .k = KCpy, .base = 0x1d800400, .x = 1},
    {.name = "cpyfe", .k = KCpy, .base = 0x19800400, .x = 0},
    {.name = "cpyfen", .k = KCpy, .base = 0x19800400, .x = 12},
    {.name = "cpyfern", .k = KCpy, .base = 0x19800400, .x = 8},
    {.name = "cpyfert", .k = KCpy, .base = 0x19800400, .x = 2},
    {.name = "cpyfewn", .k = KCpy, .base = 0x19800400, .x = 4},
    {.name = "cpyfewt", .k = KCpy, .base = 0x19800400, .x = 1},
    {.name = "cpyfm", .k = KCpy, .base = 0x19400400, .x = 0},
    {.name = "cpyfmn", .k = KCpy, .base = 0x19400400, .x = 12},
    {.name = "cpyfmrn", .k = KCpy, .base = 0x19400400, .x = 8},
    {.name = "cpyfmrt", .k = KCpy, .base = 0x19400400, .x = 2},
    {.name = "cpyfmwn", .k = KCpy, .base = 0x19400400, .x = 4},
    {.name = "cpyfmwt", .k = KCpy, .base = 0x19400400, .x = 1},
    {.name = "cpyfp", .k = KCpy, .base = 0x19000400, .x = 0},
    {.name = "cpyfpn", .k = KCpy, .base = 0x19000400, .x = 12},
    {.name = "cpyfprn", .k = KCpy, .base = 0x19000400, .x = 8},
    {.name = "cpyfprt", .k = KCpy, .base = 0x19000400, .x = 2},
    {.name = "cpyfpwn", .k = KCpy, .base = 0x19000400, .x = 4},
    {.name = "cpyfpwt", .k = KCpy, .base = 0x19000400, .x = 1},
    {.name = "cpym", .k = KCpy, .base = 0x1d400400, .x = 0},
    {.name = "cpymn", .k = KCpy, .base = 0x1d400400, .x = 12},
    {.name = "cpymrn", .k = KCpy, .base = 0x1d400400, .x = 8},
    {.name = "cpymrt", .k = KCpy, .base = 0x1d400400, .x = 2},
    {.name = "cpymwn", .k = KCpy, .base = 0x1d400400, .x = 4},
    {.name = "cpymwt", .k = KCpy, .base = 0x1d400400, .x = 1},
    {.name = "cpyp", .k = KCpy, .base = 0x1d000400, .x = 0},
    {.name = "cpypn", .k = KCpy, .base = 0x1d000400, .x = 12},
    {.name = "cpyprn", .k = KCpy, .base = 0x1d000400, .x = 8},
    {.name = "cpyprt", .k = KCpy, .base = 0x1d000400, .x = 2},
    {.name = "cpypwn", .k = KCpy, .base = 0x1d000400, .x = 4},
    {.name = "cpypwt", .k = KCpy, .base = 0x1d000400, .x = 1},
    {.name = "crc32b", .k = KCrc, .base = 0x1ac04000, .x = 0},
    {.name = "crc32cb", .k = KCrc, .base = 0x1ac05000, .x = 0},
    {.name = "crc32ch", .k = KCrc, .base = 0x1ac05400, .x = 0},
    {.name = "crc32cw", .k = KCrc, .base = 0x1ac05800, .x = 0},
    {.name = "crc32cx", .k = KCrc, .base = 0x9ac05c00, .x = 1},
    {.name = "crc32h", .k = KCrc, .base = 0x1ac04400, .x = 0},
    {.name = "crc32w", .k = KCrc, .base = 0x1ac04800, .x = 0},
    {.name = "crc32x", .k = KCrc, .base = 0x9ac04c00, .x = 1},
    {.name = "csdb", .k = KFixed, .base = 0xd503229f, .x = 0},
    {.name = "csel", .k = KCsel, .base = 0x1a800000, .x = 0},
    {.name = "cset", .k = KCset, .base = 0x1a9f07e0, .x = 0},
    {.name = "csetm", .k = KCset, .base = 0x5a9f03e0, .x = 0},
    {.name = "csinc", .k = KCsel, .base = 0x1a800400, .x = 0},
    {.name = "csinv", .k = KCsel, .base = 0x5a800000, .x = 0},
    {.name = "csneg", .k = KCsel, .base = 0x5a800400, .x = 0},
    {.name = "ctz", .k = KIalias, .base = 0x5ac01800, .x = 3},
    {.name = "dc", .k = KDc, .base = 0, .x = 0},
    {.name = "dgh", .k = KFixed, .base = 0xd50320df, .x = 0},
    {.name = "dmb", .k = KBarrier, .base = 0xd50330bf, .x = 0},
    {.name = "dsb", .k = KBarrier, .base = 0xd503309f, .x = 0},
    {.name = "dup", .k = KDup, .base = 0, .x = 0},
    {.name = "eon", .k = KLogic, .base = 2, .x = 1},
    {.name = "eor", .k = KLogic, .base = 2, .x = 0},
    {.name = "eor3", .k = KSha512, .base = 0xce000000, .x = 3},
    {.name = "eret", .k = KFixed, .base = 0xd69f03e0, .x = 0},
    {.name = "eretaa", .k = KFixed, .base = 0xd69f0bff, .x = 0},
    {.name = "eretab", .k = KFixed, .base = 0xd69f0fff, .x = 0},
    {.name = "esb", .k = KFixed, .base = 0xd503221f, .x = 0},
    {.name = "ext", .k = KExt, .base = 0x2e000000, .x = 0},
    {.name = "extr", .k = KExtr, .base = 0x13800000, .x = 0},
    {.name = "fabs", .k = KFp, .base = 0x1e20c000, .x = 2},
    {.name = "fadd", .k = KFp, .base = 0x1e202800, .x = 1},
    {.name = "fccmp", .k = KFp, .base = 0x1e200400, .x = 5},
    {.name = "fccmpe", .k = KFp, .base = 0x1e200410, .x = 5},
    {.name = "fcmp", .k = KFp, .base = 0x1e202000, .x = 4},
    {.name = "fcmpe", .k = KFp, .base = 0x1e202010, .x = 4},
    {.name = "fcsel", .k = KFp, .base = 0x1e200c00, .x = 6},
    {.name = "fcvt", .k = KFp, .base = 0x1e224000, .x = 9},
    {.name = "fcvtas", .k = KFp, .base = 0x1e240000, .x = 7},
    {.name = "fcvtau", .k = KFp, .base = 0x1e250000, .x = 7},
    {.name = "fcvtms", .k = KFp, .base = 0x1e300000, .x = 7},
    {.name = "fcvtmu", .k = KFp, .base = 0x1e310000, .x = 7},
    {.name = "fcvtns", .k = KFp, .base = 0x1e200000, .x = 7},
    {.name = "fcvtnu", .k = KFp, .base = 0x1e210000, .x = 7},
    {.name = "fcvtps", .k = KFp, .base = 0x1e280000, .x = 7},
    {.name = "fcvtpu", .k = KFp, .base = 0x1e290000, .x = 7},
    {.name = "fcvtzs", .k = KFp, .base = 0x1e380000, .x = 7},
    {.name = "fcvtzu", .k = KFp, .base = 0x1e390000, .x = 7},
    {.name = "fdiv", .k = KFp, .base = 0x1e201800, .x = 1},
    {.name = "fmadd", .k = KFp, .base = 0x1f000000, .x = 3},
    {.name = "fmax", .k = KFp, .base = 0x1e204800, .x = 1},
    {.name = "fmaxnm", .k = KFp, .base = 0x1e206800, .x = 1},
    {.name = "fmin", .k = KFp, .base = 0x1e205800, .x = 1},
    {.name = "fminnm", .k = KFp, .base = 0x1e207800, .x = 1},
    {.name = "fmov", .k = KFmov, .base = 0, .x = 0},
    {.name = "fmsub", .k = KFp, .base = 0x1f008000, .x = 3},
    {.name = "fmul", .k = KFp, .base = 0x1e200800, .x = 1},
    {.name = "fneg", .k = KFp, .base = 0x1e214000, .x = 2},
    {.name = "fnmadd", .k = KFp, .base = 0x1f200000, .x = 3},
    {.name = "fnmsub", .k = KFp, .base = 0x1f208000, .x = 3},
    {.name = "fnmul", .k = KFp, .base = 0x1e208800, .x = 1},
    {.name = "frinta", .k = KFp, .base = 0x1e264000, .x = 2},
    {.name = "frinti", .k = KFp, .base = 0x1e27c000, .x = 2},
    {.name = "frintm", .k = KFp, .base = 0x1e254000, .x = 2},
    {.name = "frintn", .k = KFp, .base = 0x1e244000, .x = 2},
    {.name = "frintp", .k = KFp, .base = 0x1e24c000, .x = 2},
    {.name = "frintx", .k = KFp, .base = 0x1e274000, .x = 2},
    {.name = "frintz", .k = KFp, .base = 0x1e25c000, .x = 2},
    {.name = "fsqrt", .k = KFp, .base = 0x1e21c000, .x = 2},
    {.name = "fsub", .k = KFp, .base = 0x1e203800, .x = 1},
    {.name = "gmi", .k = KPac, .base = 0x9ac01400, .x = 5},
    {.name = "hint", .k = KHint, .base = 0xd503201f, .x = 0},
    {.name = "hlt", .k = KExc, .base = 0xd4400000, .x = 0},
    {.name = "hvc", .k = KExc, .base = 0xd4000002, .x = 0},
    {.name = "ic", .k = KIc, .base = 0, .x = 0},
    {.name = "ins", .k = KIns, .base = 0, .x = 0},
    {.name = "irg", .k = KPac, .base = 0x9ac01000, .x = 16},
    {.name = "isb", .k = KBarrier, .base = 0xd50330df, .x = 1},
    {.name = "ld1", .k = KVld1, .base = 0x0c400000, .x = 0},
    {.name = "ld1r", .k = KLdrRep, .base = 0x0d40c000, .x = 1},
    {.name = "ld2", .k = KVld1, .base = 0x0c400000, .x = 2},
    {.name = "ld2r", .k = KLdrRep, .base = 0x0d60c000, .x = 2},
    {.name = "ld3", .k = KVld1, .base = 0x0c400000, .x = 3},
    {.name = "ld3r", .k = KLdrRep, .base = 0x0d40e000, .x = 3},
    {.name = "ld4", .k = KVld1, .base = 0x0c400000, .x = 4},
    {.name = "ld4r", .k = KLdrRep, .base = 0x0d60e000, .x = 4},
    {.name = "ldapur", .k = KPac, .base = 0x99400000, .x = 12},
    {.name = "ldapurb", .k = KPac, .base = 0x19400000, .x = 11},
    {.name = "ldapurh", .k = KPac, .base = 0x59400000, .x = 11},
    {.name = "ldapursb", .k = KPac, .base = 0x19800000, .x = 13},
    {.name = "ldapursh", .k = KPac, .base = 0x59800000, .x = 13},
    {.name = "ldapursw", .k = KPac, .base = 0x99800000, .x = 14},
    {.name = "ldaxr", .k = KLdx, .base = 0x085ffc00, .x = 0},
    {.name = "ldg", .k = KMte, .base = 0xd9600000, .x = 1},
    {.name = "ldgm", .k = KMtem, .base = 0xd9e00000, .x = 0},
    {.name = "ldnp", .k = KLdp, .base = 0, .x = 1 | 2},
    {.name = "ldp", .k = KLdp, .base = 0, .x = 1},
    {.name = "ldpsw", .k = KLdp, .base = 0, .x = 1 | 4},
    {.name = "ldr", .k = KLdst, .base = 0x01, .x = 0xff},
    {.name = "ldraa", .k = KPac, .base = 0xf8200400, .x = 6},
    {.name = "ldrab", .k = KPac, .base = 0xf8a00400, .x = 6},
    {.name = "ldrb", .k = KLdst, .base = 0x01, .x = 0},
    {.name = "ldrh", .k = KLdst, .base = 0x01, .x = 1},
    {.name = "ldrsb", .k = KLdst, .base = 0x02, .x = 0},
    {.name = "ldrsh", .k = KLdst, .base = 0x02, .x = 1},
    {.name = "ldrsw", .k = KLdst, .base = 0x02, .x = 2},
    {.name = "ldtr", .k = KLdstt, .base = 0x01, .x = 0xff},
    {.name = "ldtrb", .k = KLdstt, .base = 0x01, .x = 0},
    {.name = "ldtrh", .k = KLdstt, .base = 0x01, .x = 1},
    {.name = "ldur", .k = KLdstu, .base = 0x01, .x = 0xff},
    {.name = "ldurb", .k = KLdstu, .base = 0x01, .x = 0},
    {.name = "ldurh", .k = KLdstu, .base = 0x01, .x = 1},
    {.name = "ldursb", .k = KLdstu, .base = 0x02, .x = 0},
    {.name = "ldursh", .k = KLdstu, .base = 0x02, .x = 1},
    {.name = "ldursw", .k = KLdstu, .base = 0x02, .x = 2},
    {.name = "ldxr", .k = KLdx, .base = 0x085f7c00, .x = 0},
    {.name = "lsl", .k = KShift, .base = 0, .x = 0},
    {.name = "lsr", .k = KShift, .base = 1, .x = 0},
    {.name = "madd", .k = KMul, .base = 0x1b000000, .x = 1},
    {.name = "mneg", .k = KMul, .base = 0x1b00fc00, .x = 0},
    {.name = "mov", .k = KMov, .base = 0, .x = 0},
    {.name = "movi", .k = KMovi, .base = 0, .x = 0},
    {.name = "movk", .k = KMovw, .base = 0x72800000, .x = 0},
    {.name = "movn", .k = KMovw, .base = 0x12800000, .x = 0},
    {.name = "movz", .k = KMovw, .base = 0x52800000, .x = 0},
    {.name = "mrs", .k = KMrs, .base = 0xd5300000, .x = 0},
    {.name = "msr", .k = KMsr, .base = 0xd5100000, .x = 0},
    {.name = "msub", .k = KMul, .base = 0x1b008000, .x = 1},
    {.name = "mul", .k = KMul, .base = 0x1b007c00, .x = 0},
    {.name = "mvn", .k = KNeg, .base = 0x2a2003e0, .x = 1},
    {.name = "mvni", .k = KMovi, .base = 0x00000000, .x = 1},
    {.name = "neg", .k = KNeg, .base = 0x4b0003e0, .x = 0},
    {.name = "negs", .k = KNeg, .base = 0x6b0003e0, .x = 0},
    {.name = "ngc", .k = KIalias, .base = 0x5a0003e0, .x = 2},
    {.name = "ngcs", .k = KIalias, .base = 0x7a0003e0, .x = 2},
    {.name = "nop", .k = KFixed, .base = 0xd503201f, .x = 0},
    {.name = "not", .k = KVnot, .base = 0x2e205800, .x = 0},
    {.name = "orn", .k = KLogic, .base = 1, .x = 1},
    {.name = "orr", .k = KLogic, .base = 1, .x = 0},
    {.name = "pacda", .k = KPac, .base = 0xdac10800, .x = 3},
    {.name = "pacdb", .k = KPac, .base = 0xdac10c00, .x = 3},
    {.name = "pacdza", .k = KPac, .base = 0xdac12be0, .x = 1},
    {.name = "pacdzb", .k = KPac, .base = 0xdac12fe0, .x = 1},
    {.name = "pacga", .k = KPac, .base = 0x9ac03000, .x = 5},
    {.name = "pacia", .k = KPac, .base = 0xdac10000, .x = 3},
    {.name = "pacia1716", .k = KFixed, .base = 0xd503211f, .x = 0},
    {.name = "paciasp", .k = KFixed, .base = 0xd503233f, .x = 0},
    {.name = "paciaz", .k = KFixed, .base = 0xd503231f, .x = 0},
    {.name = "pacib", .k = KPac, .base = 0xdac10400, .x = 3},
    {.name = "pacib1716", .k = KFixed, .base = 0xd503215f, .x = 0},
    {.name = "pacibsp", .k = KFixed, .base = 0xd503237f, .x = 0},
    {.name = "pacibz", .k = KFixed, .base = 0xd503235f, .x = 0},
    {.name = "paciza", .k = KPac, .base = 0xdac123e0, .x = 1},
    {.name = "pacizb", .k = KPac, .base = 0xdac127e0, .x = 1},
    {.name = "pfalse", .k = KPreg, .base = 0x2518e400, .x = 0},
    {.name = "pmul", .k = KV3, .base = 0x2e209c00, .x = 1},
    {.name = "pmull", .k = KPmull, .base = 0x0e20e000, .x = 0},
    {.name = "pmull2", .k = KPmull, .base = 0x4e20e000, .x = 0},
    {.name = "prfm", .k = KPrfm, .base = 0, .x = 0},
    {.name = "prfum", .k = KPac, .base = 0xf8800000, .x = 15},
    {.name = "psb", .k = KPac, .base = 0xd503223f, .x = 7},
    {.name = "pssbb", .k = KFixed, .base = 0xd503349f, .x = 0},
    {.name = "rbit", .k = KDp1, .base = 0x5ac00000, .x = 0},
    {.name = "rdffr", .k = KPreg, .base = 0x2519f000, .x = 0},
    {.name = "rdsvl", .k = KRdvl, .base = 0x04bf5800, .x = 0},
    {.name = "rdvl", .k = KRdvl, .base = 0x04bf5000, .x = 0},
    {.name = "ret", .k = KRet, .base = 0xd65f0000, .x = 0},
    {.name = "retaa", .k = KFixed, .base = 0xd65f0bff, .x = 0},
    {.name = "retab", .k = KFixed, .base = 0xd65f0fff, .x = 0},
    {.name = "rev", .k = KDp1, .base = 0x5ac00800, .x = 1},
    {.name = "rev16", .k = KVrev, .base = 0x0e201800, .x = 0x5ac00400},
    {.name = "rev32", .k = KVrev, .base = 0x2e200800, .x = 0xdac00800},
    {.name = "rev64", .k = KVrev, .base = 0x0e200800, .x = 0xdac00c00},
    {.name = "ror", .k = KShift, .base = 3, .x = 0},
    {.name = "saddlv", .k = KAcross, .base = 0x0e303800, .x = 1},
    {.name = "sb", .k = KFixed, .base = 0xd50330ff, .x = 0},
    {.name = "sbc", .k = KDp2, .base = 0x5a000000, .x = 0},
    {.name = "sbcs", .k = KDp2, .base = 0x7a000000, .x = 0},
    {.name = "sbfiz", .k = KBfi, .base = 0, .x = 0},
    {.name = "sbfm", .k = KBfm, .base = 0, .x = 0},
    {.name = "sbfx", .k = KBfx, .base = 0, .x = 0},
    {.name = "scvtf", .k = KFp, .base = 0x1e220000, .x = 8},
    {.name = "sdiv", .k = KDp2, .base = 0x1ac00c00, .x = 0},
    {.name = "sete", .k = KSet, .base = 0x19c08400, .x = 0},
    {.name = "seten", .k = KSet, .base = 0x19c08400, .x = 2},
    {.name = "setet", .k = KSet, .base = 0x19c08400, .x = 1},
    {.name = "setetn", .k = KSet, .base = 0x19c08400, .x = 3},
    {.name = "setffr", .k = KFixed, .base = 0x252c9000, .x = 0},
    {.name = "setm", .k = KSet, .base = 0x19c04400, .x = 0},
    {.name = "setmn", .k = KSet, .base = 0x19c04400, .x = 2},
    {.name = "setmt", .k = KSet, .base = 0x19c04400, .x = 1},
    {.name = "setmtn", .k = KSet, .base = 0x19c04400, .x = 3},
    {.name = "setp", .k = KSet, .base = 0x19c00400, .x = 0},
    {.name = "setpn", .k = KSet, .base = 0x19c00400, .x = 2},
    {.name = "setpt", .k = KSet, .base = 0x19c00400, .x = 1},
    {.name = "setptn", .k = KSet, .base = 0x19c00400, .x = 3},
    {.name = "sev", .k = KFixed, .base = 0xd503209f, .x = 0},
    {.name = "sevl", .k = KFixed, .base = 0xd50320bf, .x = 0},
    {.name = "sha1c", .k = KSha3, .base = 0x5e000000, .x = 0},
    {.name = "sha1h", .k = KSha2, .base = 0x5e280800, .x = 0},
    {.name = "sha1m", .k = KSha3, .base = 0x5e002000, .x = 0},
    {.name = "sha1p", .k = KSha3, .base = 0x5e001000, .x = 0},
    {.name = "sha1su0", .k = KSha3, .base = 0x5e003000, .x = 1},
    {.name = "sha1su1", .k = KSha2, .base = 0x5e281800, .x = 1},
    {.name = "sha256h", .k = KSha3, .base = 0x5e004000, .x = 2},
    {.name = "sha256h2", .k = KSha3, .base = 0x5e005000, .x = 2},
    {.name = "sha256su0", .k = KSha2, .base = 0x5e282800, .x = 1},
    {.name = "sha256su1", .k = KSha3, .base = 0x5e006000, .x = 1},
    {.name = "sha512h", .k = KSha512, .base = 0xce608000, .x = 0},
    {.name = "sha512h2", .k = KSha512, .base = 0xce608400, .x = 0},
    {.name = "sha512su0", .k = KSha512, .base = 0xcec08000, .x = 1},
    {.name = "sha512su1", .k = KSha512, .base = 0xce608800, .x = 2},
    {.name = "shl", .k = KVshift, .base = 0x0f005400, .x = 0},
    {.name = "sli", .k = KVshift, .base = 0x2f005400, .x = 0},
    {.name = "smaddl", .k = KMul, .base = 0x9b200000, .x = 3},
    {.name = "smax", .k = KIalias, .base = 0x1ac06000, .x = 4},
    {.name = "smaxv", .k = KAcross, .base = 0x0e30a800, .x = 0},
    {.name = "smc", .k = KExc, .base = 0xd4000003, .x = 0},
    {.name = "smin", .k = KIalias, .base = 0x1ac06800, .x = 4},
    {.name = "sminv", .k = KAcross, .base = 0x0e31a800, .x = 0},
    {.name = "smnegl", .k = KMul, .base = 0x9b20fc00, .x = 2},
    {.name = "smov", .k = KSmov, .base = 0x0e002c00, .x = 0},
    {.name = "smsubl", .k = KMul, .base = 0x9b208000, .x = 3},
    {.name = "smulh", .k = KDp2, .base = 0x9b407c00, .x = 1},
    {.name = "smull", .k = KMul, .base = 0x9b207c00, .x = 2},
    {.name = "sri", .k = KVshift, .base = 0x2f004400, .x = 1},
    {.name = "srshr", .k = KVshift, .base = 0x0f002400, .x = 1},
    {.name = "srsra", .k = KVshift, .base = 0x0f003400, .x = 1},
    {.name = "ssbb", .k = KFixed, .base = 0xd503309f, .x = 0},
    {.name = "sshr", .k = KVshift, .base = 0x0f000400, .x = 1},
    {.name = "ssra", .k = KVshift, .base = 0x0f001400, .x = 1},
    {.name = "st1", .k = KVld1, .base = 0x0c000000, .x = 0},
    {.name = "st2", .k = KVld1, .base = 0x0c000000, .x = 2},
    {.name = "st2g", .k = KMte, .base = 0xd9a00000, .x = 0},
    {.name = "st3", .k = KVld1, .base = 0x0c000000, .x = 3},
    {.name = "st4", .k = KVld1, .base = 0x0c000000, .x = 4},
    {.name = "stg", .k = KMte, .base = 0xd9200000, .x = 0},
    {.name = "stgm", .k = KMtem, .base = 0xd9a00000, .x = 0},
    {.name = "stgp", .k = KPac, .base = 0x69000000, .x = 21},
    {.name = "stlur", .k = KPac, .base = 0x99000000, .x = 12},
    {.name = "stlurb", .k = KPac, .base = 0x19000000, .x = 11},
    {.name = "stlurh", .k = KPac, .base = 0x59000000, .x = 11},
    {.name = "stlxr", .k = KStx, .base = 0x0800fc00, .x = 0},
    {.name = "stnp", .k = KLdp, .base = 0, .x = 2},
    {.name = "stp", .k = KLdp, .base = 0, .x = 0},
    {.name = "str", .k = KLdst, .base = 0x00, .x = 0xff},
    {.name = "strb", .k = KLdst, .base = 0x00, .x = 0},
    {.name = "strh", .k = KLdst, .base = 0x00, .x = 1},
    {.name = "sttr", .k = KLdstt, .base = 0x00, .x = 0xff},
    {.name = "sttrb", .k = KLdstt, .base = 0x00, .x = 0},
    {.name = "sttrh", .k = KLdstt, .base = 0x00, .x = 1},
    {.name = "stur", .k = KLdstu, .base = 0x00, .x = 0xff},
    {.name = "sturb", .k = KLdstu, .base = 0x00, .x = 0},
    {.name = "sturh", .k = KLdstu, .base = 0x00, .x = 1},
    {.name = "stxr", .k = KStx, .base = 0x08007c00, .x = 0},
    {.name = "stz2g", .k = KMte, .base = 0xd9e00000, .x = 0},
    {.name = "stzg", .k = KMte, .base = 0xd9600000, .x = 0},
    {.name = "stzgm", .k = KMtem, .base = 0xd9200000, .x = 0},
    {.name = "sub", .k = KAddsub, .base = 2, .x = 0},
    {.name = "subg", .k = KPac, .base = 0xd1800000, .x = 17},
    {.name = "subp", .k = KPac, .base = 0x9ac00000, .x = 5},
    {.name = "subps", .k = KPac, .base = 0xbac00000, .x = 5},
    {.name = "subs", .k = KAddsub, .base = 3, .x = 0},
    {.name = "svc", .k = KExc, .base = 0xd4000001, .x = 0},
    {.name = "sxtb", .k = KIalias, .base = 0, .x = 0x07},
    {.name = "sxth", .k = KIalias, .base = 0, .x = 0x0f},
    {.name = "sxtw", .k = KIalias, .base = 0, .x = 0x1f},
    {.name = "sys", .k = KSys, .base = 0xd5080000, .x = 0},
    {.name = "sysl", .k = KPac, .base = 0xd5280000, .x = 10},
    {.name = "tbl", .k = KTbl, .base = 0x0e000000, .x = 0},
    {.name = "tbnz", .k = KTbz, .base = 0x37000000, .x = 0},
    {.name = "tbx", .k = KTbl, .base = 0x0e001000, .x = 0},
    {.name = "tbz", .k = KTbz, .base = 0x36000000, .x = 0},
    {.name = "tlbi", .k = KTlbi, .base = 0, .x = 0},
    {.name = "trn1", .k = KVperm, .base = 0x0e002800, .x = 0},
    {.name = "trn2", .k = KVperm, .base = 0x0e006800, .x = 0},
    {.name = "tsb", .k = KPac, .base = 0xd503225f, .x = 7},
    {.name = "tst", .k = KTst, .base = 0, .x = 0},
    {.name = "uadalp", .k = KVmisc, .base = 0x2e206800, .x = 1},
    {.name = "uaddlp", .k = KVmisc, .base = 0x2e202800, .x = 1},
    {.name = "uaddlv", .k = KAcross, .base = 0x2e303800, .x = 1},
    {.name = "ubfiz", .k = KBfi, .base = 2, .x = 0},
    {.name = "ubfm", .k = KBfm, .base = 2, .x = 0},
    {.name = "ubfx", .k = KBfx, .base = 2, .x = 0},
    {.name = "ucvtf", .k = KFp, .base = 0x1e230000, .x = 8},
    {.name = "udiv", .k = KDp2, .base = 0x1ac00800, .x = 0},
    {.name = "umaddl", .k = KMul, .base = 0x9ba00000, .x = 3},
    {.name = "umax", .k = KIalias, .base = 0x1ac06400, .x = 4},
    {.name = "umaxv", .k = KAcross, .base = 0x2e30a800, .x = 0},
    {.name = "umin", .k = KIalias, .base = 0x1ac06c00, .x = 4},
    {.name = "uminv", .k = KAcross, .base = 0x2e31a800, .x = 0},
    {.name = "umnegl", .k = KMul, .base = 0x9ba0fc00, .x = 2},
    {.name = "umov", .k = KUmov, .base = 0, .x = 0},
    {.name = "umsubl", .k = KMul, .base = 0x9ba08000, .x = 3},
    {.name = "umulh", .k = KDp2, .base = 0x9bc07c00, .x = 1},
    {.name = "umull", .k = KMul, .base = 0x9ba07c00, .x = 2},
    {.name = "uqsub", .k = KVperm, .base = 0x2e202c00, .x = 0},
    {.name = "urshr", .k = KVshift, .base = 0x2f002400, .x = 1},
    {.name = "ursra", .k = KVshift, .base = 0x2f003400, .x = 1},
    {.name = "ushr", .k = KVshift, .base = 0x2f000400, .x = 1},
    {.name = "usra", .k = KVshift, .base = 0x2f001400, .x = 1},
    {.name = "uxtb", .k = KIalias, .base = 2, .x = 0x07},
    {.name = "uxth", .k = KIalias, .base = 2, .x = 0x0f},
    {.name = "uxtw", .k = KIalias, .base = 2, .x = 0x1f},
    {.name = "uzp1", .k = KVperm, .base = 0x0e001800, .x = 0},
    {.name = "uzp2", .k = KVperm, .base = 0x0e005800, .x = 0},
    {.name = "wfe", .k = KFixed, .base = 0xd503205f, .x = 0},
    {.name = "wfet", .k = KPac, .base = 0xd5031000, .x = 1},
    {.name = "wfi", .k = KFixed, .base = 0xd503207f, .x = 0},
    {.name = "wfit", .k = KPac, .base = 0xd5031020, .x = 1},
    {.name = "wrffr", .k = KPreg, .base = 0x25289000, .x = 5},
    {.name = "xpacd", .k = KPac, .base = 0xdac147e0, .x = 1},
    {.name = "xpaci", .k = KPac, .base = 0xdac143e0, .x = 1},
    {.name = "xpaclri", .k = KFixed, .base = 0xd50320ff, .x = 0},
    {.name = "yield", .k = KFixed, .base = 0xd503203f, .x = 0},
    {.name = "zip1", .k = KVperm, .base = 0x0e003800, .x = 0},
    {.name = "zip2", .k = KVperm, .base = 0x0e007800, .x = 0},
});

static common::FixedHashIndex<1024> mnemonic_index; /* mns by name */
static port::Once mnemonic_index_once = PORT_ONCE_INIT;

static void mnemonic_index_build()
{
    for (uint32_t i = 0; i < std::size(mns); i++)
        mnemonic_index.insert(
            common::hash_spelling_caseless(mns[i].name, strlen(mns[i].name)),
            i);
}

static const Mn *lookup(const char *s, size_t n)
{
    port::once(&mnemonic_index_once, mnemonic_index_build);
    uint32_t at = mnemonic_index.find(
        common::hash_spelling_caseless(s, n),
        [&](uint32_t i) { return !lc_cmp(s, n, mns[i].name); });
    if (at != common::no_index)
        return &mns[at];
    return nullptr;
}

/* ---------------------------------------------------------------- integer data processing */

static int addsub_imm(Ctx *c, int sf, int op, int s, unsigned rd, unsigned rn,
                      const A64Op *im, const A64Op *sh)
{
    int lsl12 = 0;
    if (sh) {
        if (sh->kind != A64oShift || sh->shift != A64Lsl ||
            (sh->imm != 0 && sh->imm != 12))
            BADOPS;
        lsl12 = sh->imm == 12;
    }
    if (im->hassym || im->mod) {
        uint32_t r = 0;
        switch (im->mod) {
        case A64ModLo12:
            r = RAarch64AddAbsLo12Nc;
            break;
        case A64ModTlsdescLo12:
            r = RAarch64TlsdescAddLo12;
            break;
        case A64ModTprelHi12:
            r = RAarch64TlsleAddTprelHi12;
            lsl12 = 1;
            break;
        case A64ModTprelLo12:
            r = RAarch64TlsleAddTprelLo12;
            break;
        case A64ModTprelLo12Nc:
            r = RAarch64TlsleAddTprelLo12Nc;
            break;
        case A64ModDtprelHi12:
            r = RAarch64TlsldAddDtprelHi12;
            lsl12 = 1;
            break;
        case A64ModDtprelLo12:
            r = RAarch64TlsldAddDtprelLo12;
            break;
        case A64ModDtprelLo12Nc:
            r = RAarch64TlsldAddDtprelLo12Nc;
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
    unsigned o = 0, a = 0;
    if (!sh) {
        if (rm_w) {
            o = 2;
        } else if (sf) {
            o = 3;
        } else {
            o = 2;
        }
    } else if (sh->kind != A64oShift)
        return -1;
    else {
        switch (sh->shift) {
        case A64Lsl: {
            if (sf) {
                o = 3;
            } else {
                o = 2;
            }
        } break;
        case A64Uxtb:
            o = 0;
            break;
        case A64Uxth:
            o = 1;
            break;
        case A64Uxtw:
            o = 2;
            break;
        case A64Uxtx:
            o = 3;
            break;
        case A64Sxtb:
            o = 4;
            break;
        case A64Sxth:
            o = 5;
            break;
        case A64Sxtw:
            o = 6;
            break;
        case A64Sxtx:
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
    int ext =
        issp(d) || issp(n) || (sf && isw(m)) || (sh && sh->shift >= A64Uxtb);
    if (ext) {
        unsigned opt = 0, amt = 0;
        if (ext_option(sh, sf, &opt, &amt, isw(m)))
            BADOPS;
        *c->out = 0x0b200000u | static_cast<uint32_t>(sf) << 31 |
                  static_cast<uint32_t>(op) << 30 |
                  static_cast<uint32_t>(s) << 29 | reg_number(m) << 16 |
                  opt << 13 | amt << 10 | reg_number(n) << 5 | reg_number(d);
        return 0;
    }
    unsigned st = 0, amt = 0;
    if (sh) {
        if (sh->kind != A64oShift || sh->shift > A64Asr)
            BADOPS;
        st = sh->shift;
        amt = static_cast<unsigned>(sh->imm);
        unsigned int selected = 0;
        if (sf) {
            selected = 64u;
        } else {
            selected = 32u;
        }
        if (amt >= selected)
            BADOPS;
    }
    *c->out = a64_addsub_reg(sf, op, s, reg_number(d), reg_number(n),
                             reg_number(m), st, amt);
    return 0;
}

static int vec3(Ctx *c, uint32_t base, int sized)
{
    const A64Op *o = c->op;
    if (c->n != 3 || o[0].kind != A64oVreg || o[1].kind != A64oVreg ||
        o[2].kind != A64oVreg)
        BADOPS;
    int sz = arr_size(o[0].arr);
    if (sz < 0 || sz > 3)
        BADOPS;
    *c->out = base | arr_q(o[0].arr) << 30 |
              (sized ? static_cast<uint32_t>(sz) << 22 : 0) |
              reg_number(&o[2]) << 16 | reg_number(&o[1]) << 5 |
              reg_number(&o[0]);
    return 0;
}

static int k_addsub(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    int op = static_cast<int>(m->base >> 1), s = static_cast<int>(m->base & 1);
    if (c->n == 3 && o[0].kind == A64oVreg) {
        uint32_t base_2 = 0;
        if (op) {
            base_2 = 0x2e208400;
        } else {
            base_2 = 0x0e208400;
        }
        return vec3(c, base_2, 1);
    }
    if (c->n == 3 && isreg(&o[0]) && o[0].cls == A64D) {
        *c->out = (op ? 0x7ee08400u : 0x5ee08400u) | reg_number(&o[2]) << 16 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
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
        return addsub_imm(c, sf, op, s, reg_number(&o[0]), reg_number(&o[1]),
                          &o[2], c->n == 4 ? &o[3] : nullptr);
    }
    if (!isgpr(&o[2]))
        BADOPS;
    const A64Op *selected = nullptr;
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
        return addsub_imm(c, sf, op, 1, 31, reg_number(&o[0]), &o[1],
                          c->n == 3 ? &o[2] : nullptr);
    if (!isgpr(&o[1]))
        BADOPS;
    const A64Op *selected = nullptr;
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
    if (m->x && c->n == 2 && o[0].kind == A64oVreg) { /* mvn Vd.T, Vn.T = not */
        static const Mn vnot = {
            .name = "not", .k = KVnot, .base = 0x2e205800, .x = 0};
        return k_vnot(c, &vnot);
    }
    if (c->n < 2 || c->n > 3 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]))
        BADOPS;
    int sf = isx(&o[0]);
    unsigned st = 0, amt = 0;
    if (c->n == 3) {
        if (o[2].kind != A64oShift || o[2].shift > (m->x ? A64Ror : A64Asr))
            BADOPS;
        st = o[2].shift;
        amt = static_cast<unsigned>(o[2].imm);
    }
    *c->out = m->base | static_cast<uint32_t>(sf) << 31 | st << 22 |
              reg_number(&o[1]) << 16 | amt << 10 | reg_number(&o[0]);
    return 0;
}

static int logic_reg(Ctx *c, int sf, unsigned opc, int n, unsigned rd,
                     unsigned rn, const A64Op *rm, const A64Op *sh)
{
    unsigned st = 0, amt = 0;
    if (sh) {
        if (sh->kind != A64oShift || sh->shift > A64Ror)
            BADOPS;
        st = sh->shift;
        amt = static_cast<unsigned>(sh->imm);
        unsigned int selected = 0;
        if (sf) {
            selected = 64u;
        } else {
            selected = 32u;
        }
        if (amt >= selected)
            BADOPS;
    }
    *c->out = a64_logic_reg(sf, opc, n, rd, rn, reg_number(rm), st, amt);
    return 0;
}

static int k_logic(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    unsigned opc = m->base;
    int inv = static_cast<int>(m->x);
    if (o[0].kind == A64oVreg && c->n >= 2 && iscimm(&o[1]) &&
        (opc == 1 && !inv ? 1 : opc == 0 && inv)) {
        /* orr/bic Vd.T, #imm8{, lsl #n}: modified immediate */
        int sz = arr_size(o[0].arr);
        unsigned sh = 0, cmode = 0;
        auto v = static_cast<uint64_t>(o[1].imm);
        if (c->n == 3) {
            if (o[2].kind != A64oShift || o[2].shift != A64Lsl)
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
                  static_cast<unsigned>(v & 31) << 5 | reg_number(&o[0]);
        return 0;
    }
    if (c->n == 3 && o[0].kind == A64oVreg) {
        static constexpr uint32_t vb[4][2] = {{0x0e201c00, 0x0e601c00},
                                              {0x0ea01c00, 0x0ee01c00},
                                              {0x2e201c00, 0},
                                              {0, 0}};
        uint32_t b = vb[opc][inv];
        if (!b)
            BADOPS;
        if (o[1].kind != A64oVreg || o[2].kind != A64oVreg)
            BADOPS;
        *c->out = b | arr_q(o[0].arr) << 30 | reg_number(&o[2]) << 16 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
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
        auto v = static_cast<uint64_t>(o[2].imm);
        if (inv)
            v = ~v;
        if (!sf)
            v &= 0xffffffffu;
        int e = a64_logimm(v, sf);
        if (e < 0)
            FAIL("expected compatible register or logical immediate");
        *c->out = a64_logic_imm(sf, opc, reg_number(&o[0]), reg_number(&o[1]),
                                static_cast<unsigned>(e));
        return 0;
    }
    if (!gpr_nosp(&o[0]) || !gpr_nosp(&o[2]))
        BADOPS;
    return logic_reg(c, sf, opc, inv, reg_number(&o[0]), reg_number(&o[1]),
                     &o[2], c->n == 4 ? &o[3] : nullptr);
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
        auto v = static_cast<uint64_t>(o[1].imm);
        if (!sf)
            v &= 0xffffffffu;
        int e = a64_logimm(v, sf);
        if (e < 0)
            FAIL("expected compatible register or logical immediate");
        *c->out = a64_logic_imm(sf, 3, 31, reg_number(&o[0]),
                                static_cast<unsigned>(e));
        return 0;
    }
    return logic_reg(c, sf, 3, 0, 31, reg_number(&o[0]), &o[1],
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
    unsigned imm = 0, hw = 0;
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
    unsigned imm5 = 0;
    if (c->n != 2 || !gpr_nosp(&o[0]) || o[1].kind != A64oVelem)
        BADOPS;
    int sz = velem_imm5(&o[1], &imm5);
    if (sz < 0)
        BADOPS;
    *c->out = 0x0e003c00u | static_cast<uint32_t>(sz == 3) << 30 | imm5 << 16 |
              reg_number(&o[1]) << 5 | reg_number(&o[0]);
    return 0;
}

static int k_mov(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2)
        BADOPS;
    if (o[0].kind == A64oVreg && o[1].kind == A64oVreg) {
        *c->out = 0x0ea01c00u | arr_q(o[0].arr) << 30 |
                  reg_number(&o[1]) << 16 | reg_number(&o[1]) << 5 |
                  reg_number(&o[0]);
        return 0;
    }
    if (o[0].kind == A64oVelem) {
        unsigned imm5 = 0;
        int sz = velem_imm5(&o[0], &imm5);
        if (sz < 0)
            BADOPS;
        if (isgpr(&o[1])) {
            *c->out = 0x4e001c00u | imm5 << 16 | reg_number(&o[1]) << 5 |
                      reg_number(&o[0]);
            return 0;
        }
        if (o[1].kind == A64oVelem) {
            unsigned imm4 = (static_cast<unsigned>(o[1].idx) << sz) & 15;
            *c->out = 0x6e000400u | imm5 << 16 | imm4 << 11 |
                      reg_number(&o[1]) << 5 | reg_number(&o[0]);
            return 0;
        }
        BADOPS;
    }
    if (o[1].kind == A64oVelem) {
        if (isgpr(&o[0]))
            return k_umov(c, m);
        if (isreg(&o[0])) { /* dup scalar */
            unsigned imm5 = 0;
            if (velem_imm5(&o[1], &imm5) < 0)
                BADOPS;
            *c->out = 0x5e000400u | imm5 << 16 | reg_number(&o[1]) << 5 |
                      reg_number(&o[0]);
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
        return mov_imm(c, sf, reg_number(&o[0]), o[1].imm, issp(&o[0]));
    }
    if (!isgpr(&o[1]) || isx(&o[1]) != sf)
        BADOPS;
    if (issp(&o[0]) || issp(&o[1])) {
        *c->out = a64_addsub_imm(sf, 0, 0, reg_number(&o[0]), reg_number(&o[1]),
                                 0, 0);
        return 0;
    }
    *c->out =
        a64_logic_reg(sf, 1, 0, reg_number(&o[0]), 31, reg_number(&o[1]), 0, 0);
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
        if (o[2].kind != A64oShift || o[2].shift != A64Lsl || (o[2].imm & 15) ||
            o[2].imm > (sf ? 48 : 16))
            BADOPS;
        hw = static_cast<unsigned>(o[2].imm) / 16;
    }
    uint32_t base = m->base | static_cast<uint32_t>(sf) << 31;
    if (o[1].mod) {
        struct MovwReloc {
            uint8_t hw;
            uint8_t sgn;
            uint32_t r;
        };
        static const auto g = common::indexed_table<MovwReloc, A64ModCount>(
            {{A64ModAbsG0, {.hw = 0, .sgn = 0, .r = RAarch64MovwUabsG0}},
             {A64ModAbsG0Nc, {.hw = 0, .sgn = 0, .r = RAarch64MovwUabsG0Nc}},
             {A64ModAbsG1, {.hw = 1, .sgn = 0, .r = RAarch64MovwUabsG1}},
             {A64ModAbsG1Nc, {.hw = 1, .sgn = 0, .r = RAarch64MovwUabsG1Nc}},
             {A64ModAbsG2, {.hw = 2, .sgn = 0, .r = RAarch64MovwUabsG2}},
             {A64ModAbsG2Nc, {.hw = 2, .sgn = 0, .r = RAarch64MovwUabsG2Nc}},
             {A64ModAbsG3, {.hw = 3, .sgn = 0, .r = RAarch64MovwUabsG3}},
             {A64ModAbsG0S, {.hw = 0, .sgn = 1, .r = RAarch64MovwSabsG0}},
             {A64ModAbsG1S, {.hw = 1, .sgn = 1, .r = RAarch64MovwSabsG1}},
             {A64ModAbsG2S, {.hw = 2, .sgn = 1, .r = RAarch64MovwSabsG2}},
             {A64ModGottprelG1,
              {.hw = 1, .sgn = 0, .r = RAarch64TlsieMovwGottprelG1}},
             {A64ModGottprelG0Nc,
              {.hw = 0, .sgn = 0, .r = RAarch64TlsieMovwGottprelG0Nc}},
             {A64ModTprelG2,
              {.hw = 2, .sgn = 0, .r = RAarch64TlsleMovwTprelG2}},
             {A64ModTprelG1,
              {.hw = 1, .sgn = 0, .r = RAarch64TlsleMovwTprelG1}},
             {A64ModTprelG1Nc,
              {.hw = 1, .sgn = 0, .r = RAarch64TlsleMovwTprelG1Nc}},
             {A64ModTprelG0,
              {.hw = 0, .sgn = 0, .r = RAarch64TlsleMovwTprelG0}},
             {A64ModTprelG0Nc,
              {.hw = 0, .sgn = 0, .r = RAarch64TlsleMovwTprelG0Nc}},
             {A64ModDtprelG2,
              {.hw = 2, .sgn = 0, .r = RAarch64TlsldMovwDtprelG2}},
             {A64ModDtprelG1,
              {.hw = 1, .sgn = 0, .r = RAarch64TlsldMovwDtprelG1}},
             {A64ModDtprelG1Nc,
              {.hw = 1, .sgn = 0, .r = RAarch64TlsldMovwDtprelG1Nc}},
             {A64ModDtprelG0,
              {.hw = 0, .sgn = 0, .r = RAarch64TlsldMovwDtprelG0}},
             {A64ModDtprelG0Nc,
              {.hw = 0, .sgn = 0, .r = RAarch64TlsldMovwDtprelG0Nc}},
             {A64ModPrelG3, {.hw = 3, .sgn = 0, .r = RAarch64MovwPrelG3}},
             {A64ModPrelG2, {.hw = 2, .sgn = 0, .r = RAarch64MovwPrelG2}},
             {A64ModPrelG2Nc, {.hw = 2, .sgn = 0, .r = RAarch64MovwPrelG2Nc}},
             {A64ModPrelG1, {.hw = 1, .sgn = 0, .r = RAarch64MovwPrelG1}},
             {A64ModPrelG1Nc, {.hw = 1, .sgn = 0, .r = RAarch64MovwPrelG1Nc}},
             {A64ModPrelG0, {.hw = 0, .sgn = 0, .r = RAarch64MovwPrelG0}},
             {A64ModPrelG0Nc, {.hw = 0, .sgn = 0, .r = RAarch64MovwPrelG0Nc}}});
        if (o[1].mod >= std::size(g) || !g[o[1].mod].r || c->n == 3)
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
                      reg_number(&o[0]);
            return 0;
        }
        *c->out = base | reg_number(&o[0]);
        switch (
            o[1].mod) { /* MC: a checked TLS group in movz is written as movn */
        case A64ModGottprelG1:
        case A64ModTprelG2:
        case A64ModTprelG1:
        case A64ModTprelG0:
        case A64ModDtprelG2:
        case A64ModDtprelG1:
        case A64ModDtprelG0:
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
        unsigned imm = 0, h = 0;
        if (c->n == 2 &&
            movz_fits(static_cast<uint64_t>(v) & (sf ? ~0ull : 0xffffffffull),
                      sf, &imm, &h) &&
            m->base != 0x72800000) {
            *c->out = base | h << 21 | imm << 5 | reg_number(&o[0]);
            return 0;
        }
        FAIL("immediate out of range");
    }
    *c->out =
        base | hw << 21 | static_cast<uint32_t>(v) << 5 | reg_number(&o[0]);
    return 0;
}

static int k_shift(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]))
        BADOPS;
    int sf = isx(&o[0]);
    unsigned size = 0;
    if (sf) {
        size = 64;
    } else {
        size = 32;
    }
    if (isgpr(&o[2])) {
        *c->out = a64_dp2(sf, 8 + m->base, reg_number(&o[0]), reg_number(&o[1]),
                          reg_number(&o[2]));
        return 0;
    }
    if (!iscimm(&o[2]))
        BADOPS;
    auto s = static_cast<unsigned>(o[2].imm);
    if (s >= size)
        FAIL("immediate out of range");
    switch (m->base) {
    case 0:
        *c->out = a64_bfm(sf, 2, reg_number(&o[0]), reg_number(&o[1]),
                          (size - s) & (size - 1), size - 1 - s);
        return 0;
    case 1:
        *c->out =
            a64_bfm(sf, 2, reg_number(&o[0]), reg_number(&o[1]), s, size - 1);
        return 0;
    case 2:
        *c->out =
            a64_bfm(sf, 0, reg_number(&o[0]), reg_number(&o[1]), s, size - 1);
        return 0;
    default:
        *c->out = 0x13800000u | static_cast<uint32_t>(sf) << 31 |
                  static_cast<uint32_t>(sf) << 22 | reg_number(&o[1]) << 16 |
                  s << 10 | reg_number(&o[1]) << 5 | reg_number(&o[0]);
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
    int sf = 0;
    unsigned r = 0, s = 0;
    if (bf_ops(c, &sf, &r, &s))
        BADOPS;
    *c->out = a64_bfm(sf, m->base, reg_number(&c->op[0]), reg_number(&c->op[1]),
                      r, s);
    return 0;
}

static int k_bfx(Ctx *c, const Mn *m)
{
    int sf = 0;
    unsigned lsb = 0, w = 0;
    if (bf_ops(c, &sf, &lsb, &w))
        BADOPS;
    unsigned size = 0;
    if (sf) {
        size = 64;
    } else {
        size = 32;
    }
    if (!w || lsb + w > size)
        FAIL("requested extract overflows register");
    *c->out = a64_bfm(sf, m->base, reg_number(&c->op[0]), reg_number(&c->op[1]),
                      lsb, lsb + w - 1);
    return 0;
}

static int k_bfi(Ctx *c, const Mn *m)
{
    int sf = 0;
    unsigned lsb = 0, w = 0;
    if (bf_ops(c, &sf, &lsb, &w))
        BADOPS;
    unsigned size = 0;
    if (sf) {
        size = 64;
    } else {
        size = 32;
    }
    if (!w || lsb + w > size)
        FAIL("requested insert overflows register");
    *c->out = a64_bfm(sf, m->base, reg_number(&c->op[0]), reg_number(&c->op[1]),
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
              static_cast<uint32_t>(sf) << 22 | reg_number(&o[2]) << 16 |
              static_cast<unsigned>(o[3].imm) << 10 | reg_number(&o[1]) << 5 |
              reg_number(&o[0]);
    return 0;
}

static int k_dp1(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n == 2 && o[0].kind == A64oVreg &&
        m->base == 0x5ac00000) { /* rbit Vd.8b|16b, Vn */
        static const Mn vrbit = {
            .name = "rbit", .k = KVnot, .base = 0x2e605800, .x = 0};
        return k_vnot(c, &vrbit);
    }
    if (c->n != 2 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]))
        BADOPS;
    int sf = isx(&o[0]);
    uint32_t b = m->base | static_cast<uint32_t>(sf) << 31;
    if (m->x && sf)
        b |= 0x400; /* rev: X form is opc 11 */
    *c->out = b | reg_number(&o[1]) << 5 | reg_number(&o[0]);
    return 0;
}

static int k_dp2(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]) || !gpr_nosp(&o[2]))
        BADOPS;
    if (m->x && (!isx(&o[0]) || !isx(&o[1]) || !isx(&o[2])))
        BADOPS;
    *c->out = m->base | static_cast<uint32_t>(isx(&o[0])) << 31 |
              reg_number(&o[2]) << 16 | reg_number(&o[1]) << 5 |
              reg_number(&o[0]);
    return 0;
}

static int k_mul(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    int n = 0;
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
        *c->out = m->base | reg_number(&o[2]) << 16 |
                  (n == 4 ? reg_number(&o[3]) << 10 : 0) |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    *c->out = m->base | static_cast<uint32_t>(isx(&o[0])) << 31 |
              reg_number(&o[2]) << 16 | (n == 4 ? reg_number(&o[3]) << 10 : 0) |
              reg_number(&o[1]) << 5 | reg_number(&o[0]);
    return 0;
}

static int k_crc(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || !isw(&o[0]) || !isw(&o[1]) || !gpr_nosp(&o[2]) ||
        isx(&o[2]) != static_cast<int>(m->x))
        BADOPS;
    *c->out = m->base | reg_number(&o[2]) << 16 | reg_number(&o[1]) << 5 |
              reg_number(&o[0]);
    return 0;
}

static int getcond(const A64Op *o)
{
    if (o->kind != A64oName)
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
              reg_number(&o[2]) << 16 | static_cast<unsigned>(cc) << 12 |
              reg_number(&o[1]) << 5 | reg_number(&o[0]);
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
              static_cast<unsigned>(cc ^ 1) << 12 | reg_number(&o[0]);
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
              reg_number(&o[1]) << 16 | static_cast<unsigned>(cc ^ 1) << 12 |
              reg_number(&o[1]) << 5 | reg_number(&o[0]);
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
                 static_cast<unsigned>(cc) << 12 | reg_number(&o[0]) << 5 |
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
        w |= reg_number(&o[1]) << 16;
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
    *c->out = m->base | reg_number(&o[0]);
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
        if (o[1].mod == A64ModGot)
            return setfix(c, RAarch64AdrGotPage, &o[1]);
        if (o[1].mod == A64ModTlvp)
            return setfix(c, RVccTlvpPage21, &o[1]);
        if (o[1].mod == A64ModTlsdesc)
            return setfix(c, RAarch64TlsdescAdrPage21, &o[1]);
        if (o[1].mod == A64ModGottprel)
            return setfix(c, RAarch64TlsieAdrGottprelPage21, &o[1]);
        if (o[1].mod == A64ModPgHi21Nc)
            return setfix(c, RAarch64AdrPrelPgHi21Nc, &o[1]);
        if (o[1].mod && o[1].mod != A64ModPgHi21)
            FAIL("invalid relocation specifier");
        return setfix(c, RAarch64AdrPrelPgHi21, &o[1]);
    }
    if (o[1].mod)
        FAIL("invalid relocation specifier");
    return setfix(c, RAarch64AdrPrelLo21, &o[1]);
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
    return setfix(c, RAarch64Condbr19, &o[0]);
}

static int k_cbz(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || !gpr_nosp(&o[0]) || !isimm(&o[1]))
        BADOPS;
    *c->out =
        m->base | static_cast<uint32_t>(isx(&o[0])) << 31 | reg_number(&o[0]);
    return setfix(c, RAarch64Condbr19, &o[1]);
}

static int k_tbz(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || !gpr_nosp(&o[0]) || !iscimm(&o[1]) || !isimm(&o[2]))
        BADOPS;
    auto bit = static_cast<unsigned>(o[1].imm);
    if (bit >= (isx(&o[0]) ? 64u : 32u))
        FAIL("immediate out of range");
    *c->out = m->base | (bit >> 5) << 31 | (bit & 31) << 19 | reg_number(&o[0]);
    return setfix(c, RAarch64Tstbr14, &o[2]);
}

static int k_br(Ctx *c, const Mn *m)
{
    if (c->n != 1 || !isx(&c->op[0]) || c->op[0].sp)
        BADOPS;
    *c->out = m->base | reg_number(&c->op[0]) << 5;
    return 0;
}

static int k_ret(Ctx *c, const Mn *m)
{
    unsigned r = 30;
    if (c->n == 1) {
        if (!isx(&c->op[0]) || c->op[0].sp)
            BADOPS;
        r = reg_number(&c->op[0]);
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
    case A64X:
        *size = 3;
        break;
    case A64W:
        *size = 2;
        break;
    case A64B:
        *size = 0;
        *v = 1;
        break;
    case A64H:
        *size = 1;
        *v = 1;
        break;
    case A64S:
        *size = 2;
        *v = 1;
        break;
    case A64D:
        *size = 3;
        *v = 1;
        break;
    case A64Q:
        *size = 0;
        *v = 1;
        *opc = 2 | static_cast<unsigned>(load);
        return 4;
    default:
        return -1;
    }
    return static_cast<int>(*size);
}

static const auto lo12_reloc = std::to_array<const uint32_t>({
    RAarch64Ldst8AbsLo12Nc,
    RAarch64Ldst16AbsLo12Nc,
    RAarch64Ldst32AbsLo12Nc,
    RAarch64Ldst64AbsLo12Nc,
    RAarch64Ldst128AbsLo12Nc,
});

static int ldst_common(Ctx *c, unsigned size, unsigned v, unsigned opc,
                       int scale, unsigned rt, const A64Op *mem,
                       const A64Op *post, int unscaled_only)
{
    unsigned rn = mem->reg;
    if (post) {
        if (mem->mode != A64mOff || mem->hasamt || !iscimm(post))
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
    if (mem->mode == A64mReg) {
        if (unscaled_only)
            return -1;
        unsigned option = 0, s = 0;
        switch (mem->shift) {
        case A64Lsl:
            option = 3;
            if (mem->idxcls != A64X)
                return -1;
            break;
        case A64Uxtw:
            option = 2;
            if (mem->idxcls != A64W)
                return -1;
            break;
        case A64Sxtw:
            option = 6;
            if (mem->idxcls != A64W)
                return -1;
            break;
        case A64Sxtx:
            option = 7;
            if (mem->idxcls != A64X)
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
            if (mem->shift == A64Lsl && mem->imm == 0)
                s = 0;
        }
        *c->out = 0x38200800u | size << 30 | v << 26 | opc << 22 |
                  static_cast<unsigned>(mem->index) << 16 | option << 13 |
                  s << 12 | rn << 5 | rt;
        return 0;
    }
    if ((mem->mod == A64ModGotLo12 || mem->mod == A64ModTlvpLo12) &&
        scale == 3 && opc == 1 && !v && mem->mode == A64mOff &&
        !unscaled_only) {
        *c->out = a64_ldst_uoff(size, 0, opc, rt, rn, 0);
        if (mem->mod == A64ModTlvpLo12) {
            c->fix->type = RVccTlvpPageoff12;
        } else {
            c->fix->type = RAarch64Ld64GotLo12Nc;
        }
        c->fix->v = mem->v;
        return 0;
    }
    if ((mem->mod == A64ModGottprelLo12Nc || mem->mod == A64ModTlsdescLo12) &&
        scale == 3 && opc == 1 && !v && mem->mode == A64mOff &&
        !unscaled_only) {
        *c->out = a64_ldst_uoff(size, 0, opc, rt, rn, 0);
        if (mem->mod == A64ModTlsdescLo12) {
            c->fix->type = RAarch64TlsdescLd64Lo12;
        } else {
            c->fix->type = RAarch64TlsieLd64GottprelLo12Nc;
        }
        c->fix->v = mem->v;
        return 0;
    }
    if (mem->mod >= A64ModTprelLo12 && mem->mod <= A64ModDtprelLo12Nc &&
        mem->mod != A64ModDtprelG2 &&
        (mem->mod == A64ModTprelLo12 || mem->mod == A64ModTprelLo12Nc ||
         mem->mod == A64ModDtprelLo12 || mem->mod == A64ModDtprelLo12Nc)) {
        if (mem->mode != A64mOff || unscaled_only)
            return -1;
        int nc =
            mem->mod == A64ModTprelLo12Nc || mem->mod == A64ModDtprelLo12Nc;
        int tp = mem->mod == A64ModTprelLo12 || mem->mod == A64ModTprelLo12Nc;
        uint32_t r = 0;
        if (scale == 4) {
            if (tp) {
                r = 570u;
            } else {
                r = 572u;
            }
        } else {
            r = (tp ? RAarch64TlsleLdst8TprelLo12
                    : RAarch64TlsldLdst8DtprelLo12) +
                2u * static_cast<unsigned>(scale);
        }
        *c->out = a64_ldst_uoff(size, static_cast<int>(v), opc, rt, rn, 0);
        c->fix->type = r + static_cast<unsigned>(nc);
        c->fix->v = mem->v;
        return 0;
    }
    if (mem->hassym || mem->mod) {
        if (mem->mod != A64ModLo12 || mem->mode != A64mOff || unscaled_only)
            return -1;
        *c->out = a64_ldst_uoff(size, static_cast<int>(v), opc, rt, rn, 0);
        c->fix->type = lo12_reloc[static_cast<size_t>(scale)];
        c->fix->v = mem->v;
        return 0;
    }
    int64_t off = mem->imm;
    if (mem->mode == A64mPre) {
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
    unsigned size = 0, v = 0, opc = 0;
    int scale = 0;
    if (c->n < 2 || c->n > 3)
        BADOPS;
    if (m->x == 0xff && c->n == 2 && isreg(&o[0]) &&
        (o[0].cls == A64Z || o[0].cls == A64P)) {
        /* SVE ldr/str Zt|Pt, [Xn{, #imm, mul vl}] */
        const A64Op *mm = &o[1];
        if (o[0].arr || mm->kind != A64oMem || mm->mode != A64mOff ||
            mm->hassym || mm->mod || (mm->imm && !mm->mulvl) ||
            mm->imm < -256 || mm->imm > 255)
            BADOPS;
        uint32_t i9 = static_cast<uint32_t>(mm->imm) & 0x1ff;
        *c->out = (load ? 0x85800000u : 0xe5800000u) |
                  (o[0].cls == A64Z ? 0x4000u : 0) | (i9 >> 3) << 16 |
                  (i9 & 7) << 10 | static_cast<unsigned>(mm->reg) << 5 |
                  reg_number(&o[0]);
        return 0;
    }
    /* ldr and ldrsw (literal) */
    bool word = m->base == 2 && m->x == 2;
    if (((m->x == 0xff && load) || word) && c->n == 2 && isimm(&o[1])) {
        if (!isreg(&o[0]) || (isgpr(&o[0]) && o[0].sp) ||
            (word && o[0].cls != A64X))
            BADOPS;
        uint32_t b = 0;
        switch (o[0].cls) {
        case A64W:
            b = 0x18000000;
            break;
        case A64X:
            b = 0x58000000;
            break;
        case A64S:
            b = 0x1c000000;
            break;
        case A64D:
            b = 0x5c000000;
            break;
        case A64Q:
            b = 0x9c000000;
            break;
        default:
            BADOPS;
        }
        if (word)
            b = 0x98000000;
        *c->out = b | reg_number(&o[0]);
        if (!o[1].hassym) { /* a constant is the pc-relative offset */
            int64_t v2 = o[1].imm;
            if (o[1].mod || (v2 & 3) || v2 < -(1 << 20) || v2 >= (1 << 20))
                FAIL("fixup value out of range");
            *c->out |= static_cast<uint32_t>((v2 >> 2) & 0x7ffff) << 5;
            return 0;
        }
        if (o[1].mod == A64ModGot)
            return setfix(c, RAarch64GotLdPrel19, &o[1]);
        if (o[1].mod == A64ModGottprel)
            return setfix(c, RAarch64TlsieLdGottprelPrel19, &o[1]);
        if (o[1].mod == A64ModTlsdesc)
            return setfix(c, RAarch64LdPrelLo19, &o[1]); /* as MC */
        if (o[1].mod)
            FAIL("unsupported literal");
        return setfix(c, RAarch64LdPrelLo19, &o[1]);
    }
    if (m->x == 0xff) {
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
    if (o[1].kind != A64oMem)
        BADOPS;
    int r = ldst_common(c, size, v, opc, scale, reg_number(&o[0]), &o[1],
                        c->n == 3 ? &o[2] : nullptr, 0);
    if (r == -1)
        BADOPS;
    if (r < 0) {
        return -1;
    }
    return 0;
}

static int k_ldstu(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    int load = static_cast<int>(m->base & 1);
    unsigned size = 0, v = 0, opc = 0;
    int scale = 0;
    if (c->n != 2 || o[1].kind != A64oMem || o[1].mode != A64mOff)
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
    int r = ldst_common(c, size, v, opc, scale, reg_number(&o[0]), &o[1],
                        nullptr, 1);
    if (r == -1)
        BADOPS;
    if (r < 0) {
        return -1;
    }
    return 0;
}

static int k_ldstt(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    unsigned size = 0;
    if (c->n != 2 || o[1].kind != A64oMem || o[1].mode != A64mOff ||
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
              static_cast<unsigned>(o[1].reg) << 5 | reg_number(&o[0]);
    return 0;
}

static int k_ldp(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    int load = m->x & 1, nt = (m->x & 2) != 0;
    if (c->n < 3 || c->n > 4 || !isreg(&o[0]) || !isreg(&o[1]) ||
        o[0].cls != o[1].cls || o[2].kind != A64oMem)
        BADOPS;
    unsigned opc = 0, v = 0, scale = 0;
    switch (o[0].cls) {
    case A64W:
        opc = 0;
        scale = 2;
        break;
    case A64X:
        opc = 2;
        scale = 3;
        break;
    case A64S:
        opc = 0;
        v = 1;
        scale = 2;
        break;
    case A64D:
        opc = 1;
        v = 1;
        scale = 3;
        break;
    case A64Q:
        opc = 2;
        v = 1;
        scale = 4;
        break;
    default:
        BADOPS;
    }
    if (m->x & 4) {
        if (o[0].cls != A64X)
            BADOPS;
        opc = 1;
        scale = 2;
    } /* ldpsw */
    if (isgpr(&o[0]) && (o[0].sp || o[1].sp))
        BADOPS;
    const A64Op *mem = &o[2];
    unsigned mode = 0;
    int64_t off = 0;
    if (c->n == 4) {
        if (mem->mode != A64mOff || mem->hasamt || !iscimm(&o[3]) || nt)
            BADOPS;
        mode = 1;
        off = o[3].imm;
    } else {
        if (mem->mode == A64mReg || mem->hassym)
            BADOPS;
        if (mem->mode == A64mPre) {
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
    *c->out =
        a64_ldstp(opc, static_cast<int>(v), mode, load, reg_number(&o[0]),
                  reg_number(&o[1]), mem->reg, static_cast<int>(off / unit));
    return 0;
}

static int k_ldx(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || !gpr_nosp(&o[0]) || o[1].kind != A64oMem ||
        o[1].mode != A64mOff || o[1].imm || o[1].hassym)
        BADOPS;
    *c->out = m->base | (isx(&o[0]) ? 0xc0000000u : 0x80000000u) |
              static_cast<unsigned>(o[1].reg) << 5 | reg_number(&o[0]);
    return 0;
}

static int k_stx(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || !isw(&o[0]) || o[0].sp || !gpr_nosp(&o[1]) ||
        o[2].kind != A64oMem || o[2].mode != A64mOff || o[2].imm)
        BADOPS;
    *c->out = m->base | (isx(&o[1]) ? 0xc0000000u : 0x80000000u) |
              reg_number(&o[0]) << 16 | static_cast<unsigned>(o[2].reg) << 5 |
              reg_number(&o[1]);
    return 0;
}

static int prfop(const char *s, size_t n)
{
    static auto t = std::to_array<const char *>({"pld", "pli", "pst"});
    static auto tg = std::to_array<const char *>({"l1", "l2", "l3"});
    if (n != 9)
        return -1;
    int ty = -1, lv = -1, pol = 0;
    for (int i = 0; i < 3; i++)
        if (!strncasecmp(s, t[static_cast<size_t>(i)], 3))
            ty = i;
    for (int i = 0; i < 3; i++)
        if (!strncasecmp(s + 3, tg[static_cast<size_t>(i)], 2))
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
    if (c->n != 2 || o[1].kind != A64oMem)
        BADOPS;
    int op = 0;
    if (o[0].kind == A64oName)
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
    }
    return 0;
}

/* ld1/st1 (multiple structures) */
static int k_vld1(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n < 2 || c->n > 3 || o[0].kind != A64oList || o[1].kind != A64oMem ||
        o[1].mode != A64mOff || o[1].hasamt)
        BADOPS;
    static std::array<const uint32_t, 5> opcode = {0, 0x7000, 0xa000, 0x6000,
                                                   0x2000};
    unsigned nr = o[0].nregs,
             ns = m->x ? m->x : 1; /* ld1: 1-4 registers; ldN: N */
    if (nr < 1 || nr > 4 || (m->x && nr != m->x))
        BADOPS;
    int sz = arr_size(o[0].arr);
    uint32_t w = 0;
    if (o[0].hasidx) { /* one lane: {Vt.T, ...}[i] (element arrangement) */
        unsigned i = o[0].idx, qs = 0, op3 = 0, sb = 0;
        switch (o[0].arr) {
        case A64Elb:
            if (i > 15)
                BADOPS;
            op3 = 0;
            qs = i >> 2;
            sb = i & 3;
            break;
        case A64Elh:
            if (i > 7)
                BADOPS;
            op3 = 2;
            qs = i >> 1;
            sb = (i & 1) << 1;
            break;
        case A64Els:
            if (i > 3)
                BADOPS;
            op3 = 4;
            qs = i;
            sb = 0;
            break;
        case A64Eld:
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
            reg_number(&o[0]);
        if (c->n == 3) {
            w |= 0x00800000;
            if (iscimm(&o[2])) {
                if (o[2].imm != static_cast<int64_t>(ns) << sz)
                    FAIL("invalid post-increment");
                w |= 31u << 16;
            } else if (gpr_nosp(&o[2]) && isx(&o[2]) && o[2].reg != 31)
                w |= reg_number(&o[2]) << 16;
            else
                BADOPS;
        }
        *c->out = w;
        return 0;
    }
    if (sz < 0 || sz > 3 || (m->x && sz == 3 && !arr_q(o[0].arr)))
        BADOPS;
    static std::array<const uint32_t, 5> sop = {0, 0, 0x8000, 0x4000, 0x0000};
    w = m->base | arr_q(o[0].arr) << 30 | (m->x ? sop[nr] : opcode[nr]) |
        static_cast<unsigned>(sz) << 10 | static_cast<unsigned>(o[1].reg) << 5 |
        reg_number(&o[0]);
    if (c->n == 3) {
        w |= 0x00800000;
        if (iscimm(&o[2])) {
            if (o[2].imm != static_cast<int64_t>(nr) * arr_bits(o[0].arr) / 8)
                FAIL("invalid post-increment");
            w |= 31u << 16;
        } else if (gpr_nosp(&o[2]) && isx(&o[2]) && o[2].reg != 31)
            w |= reg_number(&o[2]) << 16;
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
        if (o->kind != A64oName)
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
    static std::array<const char *, 16> t = {
        nullptr, "oshld", "oshst", "osh", nullptr, "nshld", "nshst", "nsh",
        nullptr, "ishld", "ishst", "ish", nullptr, "ld",    "st",    "sy"};
    if (o->kind == A64oName) {
        for (int i = 0; i < 16; i++)
            if (t[static_cast<size_t>(i)] &&
                strlen(t[static_cast<size_t>(i)]) == o->nlen &&
                !strncasecmp(o->name, t[static_cast<size_t>(i)], o->nlen))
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
        if (m->x && op != 15 && c->op[0].kind == A64oName)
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
    {.n = "spsel", .op1 = 0, .crn = 4, .crm = 0, .op2 = 5, .reg = 0},
    {.n = "daifset", .op1 = 3, .crn = 4, .crm = 0, .op2 = 6, .reg = 0},
    {.n = "daifclr", .op1 = 3, .crn = 4, .crm = 0, .op2 = 7, .reg = 0},
    {.n = "uao", .op1 = 0, .crn = 4, .crm = 0, .op2 = 3, .reg = 0},
    {.n = "pan", .op1 = 0, .crn = 4, .crm = 0, .op2 = 4, .reg = 0},
    {.n = "dit", .op1 = 3, .crn = 4, .crm = 0, .op2 = 2, .reg = 0},
    {.n = "ssbs", .op1 = 3, .crn = 4, .crm = 0, .op2 = 1, .reg = 0},
    {.n = "tco", .op1 = 3, .crn = 4, .crm = 0, .op2 = 4, .reg = 0},
};

static int k_msr(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || o[0].kind != A64oName)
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
              (static_cast<unsigned>(r) & 0xffff) << 5 | reg_number(&o[1]);
    return 0;
}

static int k_mrs(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || !isx(&o[0]) || o[0].sp || o[1].kind != A64oName)
        BADOPS;
    int r = a64_sysreg(o[1].name, o[1].nlen, 0);
    if (r < 0)
        FAIL("expected readable system register");
    *c->out = (m->base & 0xffe7ffffu) |
              (static_cast<unsigned>(r) & 0xffff) << 5 | reg_number(&o[0]);
    return 0;
}

struct SysOp {
    const char *n;
    uint8_t op1, crn, crm, op2, needreg;
};

static const auto dcops = std::to_array<const SysOp>({
    {.n = "zva", .op1 = 3, .crn = 7, .crm = 4, .op2 = 1, .needreg = 1},
    {.n = "ivac", .op1 = 0, .crn = 7, .crm = 6, .op2 = 1, .needreg = 1},
    {.n = "isw", .op1 = 0, .crn = 7, .crm = 6, .op2 = 2, .needreg = 1},
    {.n = "cvac", .op1 = 3, .crn = 7, .crm = 10, .op2 = 1, .needreg = 1},
    {.n = "csw", .op1 = 0, .crn = 7, .crm = 10, .op2 = 2, .needreg = 1},
    {.n = "cvau", .op1 = 3, .crn = 7, .crm = 11, .op2 = 1, .needreg = 1},
    {.n = "civac", .op1 = 3, .crn = 7, .crm = 14, .op2 = 1, .needreg = 1},
    {.n = "cisw", .op1 = 0, .crn = 7, .crm = 14, .op2 = 2, .needreg = 1},
    {.n = "cvap", .op1 = 3, .crn = 7, .crm = 12, .op2 = 1, .needreg = 1},
    {.n = "cvadp", .op1 = 3, .crn = 7, .crm = 13, .op2 = 1, .needreg = 1},
    {.n = "gva", .op1 = 3, .crn = 7, .crm = 4, .op2 = 3, .needreg = 1},
    {.n = "gzva", .op1 = 3, .crn = 7, .crm = 4, .op2 = 4, .needreg = 1},
});
static const auto icops = std::to_array<const SysOp>({
    {.n = "ialluis", .op1 = 0, .crn = 7, .crm = 1, .op2 = 0, .needreg = 0},
    {.n = "iallu", .op1 = 0, .crn = 7, .crm = 5, .op2 = 0, .needreg = 0},
    {.n = "ivau", .op1 = 3, .crn = 7, .crm = 5, .op2 = 1, .needreg = 1},
});
static const auto tlbiops = std::to_array<const SysOp>({
    {.n = "vmalle1is", .op1 = 0, .crn = 8, .crm = 3, .op2 = 0, .needreg = 0},
    {.n = "vmalle1", .op1 = 0, .crn = 8, .crm = 7, .op2 = 0, .needreg = 0},
    {.n = "vmalle1os", .op1 = 0, .crn = 8, .crm = 1, .op2 = 0, .needreg = 0},
    {.n = "vae1is", .op1 = 0, .crn = 8, .crm = 3, .op2 = 1, .needreg = 1},
    {.n = "vae1", .op1 = 0, .crn = 8, .crm = 7, .op2 = 1, .needreg = 1},
    {.n = "vae1os", .op1 = 0, .crn = 8, .crm = 1, .op2 = 1, .needreg = 1},
    {.n = "aside1is", .op1 = 0, .crn = 8, .crm = 3, .op2 = 2, .needreg = 1},
    {.n = "aside1", .op1 = 0, .crn = 8, .crm = 7, .op2 = 2, .needreg = 1},
    {.n = "aside1os", .op1 = 0, .crn = 8, .crm = 1, .op2 = 2, .needreg = 1},
    {.n = "vaae1is", .op1 = 0, .crn = 8, .crm = 3, .op2 = 3, .needreg = 1},
    {.n = "vaae1", .op1 = 0, .crn = 8, .crm = 7, .op2 = 3, .needreg = 1},
    {.n = "vaae1os", .op1 = 0, .crn = 8, .crm = 1, .op2 = 3, .needreg = 1},
    {.n = "vale1is", .op1 = 0, .crn = 8, .crm = 3, .op2 = 5, .needreg = 1},
    {.n = "vale1", .op1 = 0, .crn = 8, .crm = 7, .op2 = 5, .needreg = 1},
    {.n = "vale1os", .op1 = 0, .crn = 8, .crm = 1, .op2 = 5, .needreg = 1},
    {.n = "vaale1is", .op1 = 0, .crn = 8, .crm = 3, .op2 = 7, .needreg = 1},
    {.n = "vaale1", .op1 = 0, .crn = 8, .crm = 7, .op2 = 7, .needreg = 1},
    {.n = "vaale1os", .op1 = 0, .crn = 8, .crm = 1, .op2 = 7, .needreg = 1},
    {.n = "alle2", .op1 = 4, .crn = 8, .crm = 7, .op2 = 0, .needreg = 0},
    {.n = "alle2is", .op1 = 4, .crn = 8, .crm = 3, .op2 = 0, .needreg = 0},
    {.n = "alle1", .op1 = 4, .crn = 8, .crm = 7, .op2 = 4, .needreg = 0},
    {.n = "alle1is", .op1 = 4, .crn = 8, .crm = 3, .op2 = 4, .needreg = 0},
    {.n = "vmalls12e1", .op1 = 4, .crn = 8, .crm = 7, .op2 = 6, .needreg = 0},
    {.n = "vmalls12e1is", .op1 = 4, .crn = 8, .crm = 3, .op2 = 6, .needreg = 0},
    {.n = "ipas2e1is", .op1 = 4, .crn = 8, .crm = 0, .op2 = 1, .needreg = 1},
    {.n = "ipas2le1is", .op1 = 4, .crn = 8, .crm = 0, .op2 = 5, .needreg = 1},
    {.n = "ipas2e1", .op1 = 4, .crn = 8, .crm = 4, .op2 = 1, .needreg = 1},
    {.n = "vae2is", .op1 = 4, .crn = 8, .crm = 3, .op2 = 1, .needreg = 1},
    {.n = "vale2is", .op1 = 4, .crn = 8, .crm = 3, .op2 = 5, .needreg = 1},
    {.n = "rvae1is", .op1 = 0, .crn = 8, .crm = 2, .op2 = 1, .needreg = 1},
    {.n = "rvale1is", .op1 = 0, .crn = 8, .crm = 2, .op2 = 5, .needreg = 1},
    {.n = "rvaae1is", .op1 = 0, .crn = 8, .crm = 2, .op2 = 3, .needreg = 1},
    {.n = "rvaale1is", .op1 = 0, .crn = 8, .crm = 2, .op2 = 7, .needreg = 1},
    {.n = "rvae1", .op1 = 0, .crn = 8, .crm = 6, .op2 = 1, .needreg = 1},
    {.n = "rvale1", .op1 = 0, .crn = 8, .crm = 6, .op2 = 5, .needreg = 1},
    {.n = "rvaae1", .op1 = 0, .crn = 8, .crm = 6, .op2 = 3, .needreg = 1},
    {.n = "rvaale1", .op1 = 0, .crn = 8, .crm = 6, .op2 = 7, .needreg = 1},
    {.n = "rvae1os", .op1 = 0, .crn = 8, .crm = 5, .op2 = 1, .needreg = 1},
    {.n = "rvale1os", .op1 = 0, .crn = 8, .crm = 5, .op2 = 5, .needreg = 1},
    {.n = "ripas2e1is", .op1 = 4, .crn = 8, .crm = 0, .op2 = 2, .needreg = 1},
    {.n = "ripas2le1is", .op1 = 4, .crn = 8, .crm = 0, .op2 = 6, .needreg = 1},
    {.n = "ripas2e1", .op1 = 4, .crn = 8, .crm = 4, .op2 = 2, .needreg = 1},
    {.n = "ripas2le1", .op1 = 4, .crn = 8, .crm = 4, .op2 = 6, .needreg = 1},
    {.n = "ripas2e1os", .op1 = 4, .crn = 8, .crm = 4, .op2 = 3, .needreg = 1},
    {.n = "ripas2le1os", .op1 = 4, .crn = 8, .crm = 4, .op2 = 7, .needreg = 1},
    {.n = "ipas2e1os", .op1 = 4, .crn = 8, .crm = 4, .op2 = 0, .needreg = 1},
    {.n = "ipas2le1os", .op1 = 4, .crn = 8, .crm = 4, .op2 = 4, .needreg = 1},
    {.n = "ipas2le1", .op1 = 4, .crn = 8, .crm = 4, .op2 = 5, .needreg = 1},
    {.n = "vmalls12e1os", .op1 = 4, .crn = 8, .crm = 1, .op2 = 6, .needreg = 0},
    {.n = "alle1os", .op1 = 4, .crn = 8, .crm = 1, .op2 = 4, .needreg = 0},
    {.n = "alle2os", .op1 = 4, .crn = 8, .crm = 1, .op2 = 0, .needreg = 0},
    {.n = "vae2", .op1 = 4, .crn = 8, .crm = 7, .op2 = 1, .needreg = 1},
    {.n = "vale2", .op1 = 4, .crn = 8, .crm = 7, .op2 = 5, .needreg = 1},
    {.n = "vae2os", .op1 = 4, .crn = 8, .crm = 1, .op2 = 1, .needreg = 1},
    {.n = "vale2os", .op1 = 4, .crn = 8, .crm = 1, .op2 = 5, .needreg = 1},
    {.n = "rvaae1os", .op1 = 0, .crn = 8, .crm = 5, .op2 = 3, .needreg = 1},
    {.n = "rvaale1os", .op1 = 0, .crn = 8, .crm = 5, .op2 = 7, .needreg = 1},
});

static int sysop(Ctx *c, common::VspanRange<const SysOp> t)
{
    const A64Op *o = c->op;
    if (c->n < 1 || c->n > 2 || o[0].kind != A64oName)
        BADOPS;
    for (const auto &entry : t) {
        if (strlen(entry.n) != o[0].nlen ||
            strncasecmp(o[0].name, entry.n, o[0].nlen))
            continue;
        unsigned rt = 31;
        if (entry.needreg) {
            if (c->n != 2 || !isx(&o[1]) || o[1].sp)
                FAIL("specified op requires a register");
            rt = reg_number(&o[1]);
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

static const auto atops = std::to_array<const SysOp>({
    {.n = "s1e1r", .op1 = 0, .crn = 7, .crm = 8, .op2 = 0, .needreg = 1},
    {.n = "s1e1w", .op1 = 0, .crn = 7, .crm = 8, .op2 = 1, .needreg = 1},
    {.n = "s1e0r", .op1 = 0, .crn = 7, .crm = 8, .op2 = 2, .needreg = 1},
    {.n = "s1e0w", .op1 = 0, .crn = 7, .crm = 8, .op2 = 3, .needreg = 1},
    {.n = "s1e1rp", .op1 = 0, .crn = 7, .crm = 9, .op2 = 0, .needreg = 1},
    {.n = "s1e1wp", .op1 = 0, .crn = 7, .crm = 9, .op2 = 1, .needreg = 1},
    {.n = "s1e2r", .op1 = 4, .crn = 7, .crm = 8, .op2 = 0, .needreg = 1},
    {.n = "s1e2w", .op1 = 4, .crn = 7, .crm = 8, .op2 = 1, .needreg = 1},
    {.n = "s12e1r", .op1 = 4, .crn = 7, .crm = 8, .op2 = 4, .needreg = 1},
    {.n = "s12e1w", .op1 = 4, .crn = 7, .crm = 8, .op2 = 5, .needreg = 1},
    {.n = "s12e0r", .op1 = 4, .crn = 7, .crm = 8, .op2 = 6, .needreg = 1},
    {.n = "s12e0w", .op1 = 4, .crn = 7, .crm = 8, .op2 = 7, .needreg = 1},
});
static int k_at(Ctx *c, const Mn *m)
{
    (void)m;
    return sysop(c, common::vspan(atops.data(), atops.size()));
}
static int k_rdvl(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || !isx(&o[0]) || o[0].sp || !iscimm(&o[1]) ||
        o[1].imm < -32 || o[1].imm > 31)
        BADOPS;
    *c->out = m->base | (static_cast<unsigned>(o[1].imm) & 0x3f) << 5 |
              reg_number(&o[0]);
    return 0;
}
/* SVE predicate ops with one Pn.b operand: x = bit position of the register */
static int k_preg(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 1 || !isreg(&o[0]) || o[0].cls != A64P || o[0].arr != A64Elb)
        BADOPS;
    *c->out = m->base | reg_number(&o[0]) << m->x;
    return 0;
}
static int k_dc(Ctx *c, const Mn *m)
{
    (void)m;
    return sysop(c, common::vspan(dcops.data(), dcops.size()));
}
static int k_ic(Ctx *c, const Mn *m)
{
    (void)m;
    return sysop(c, common::vspan(icops.data(), icops.size()));
}
static int k_tlbi(Ctx *c, const Mn *m)
{
    (void)m;
    return sysop(c, common::vspan(tlbiops.data(), tlbiops.size()));
}

static int cname(const A64Op *o)
{
    if (o->kind != A64oName || o->nlen < 2 || (o->name[0] | 32) != 'c')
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
        rt = reg_number(&o[4]);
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
    if (c->n != 3 || o[0].kind != A64oMem || o[0].mode != A64mPre ||
        o[0].hasamt || o[1].kind != A64oMem || o[1].mode != A64mPre ||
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
    if (c->n != 3 || o[0].kind != A64oMem || o[0].mode != A64mPre ||
        o[0].hasamt || !isx(&o[1]) || !o[1].wb || !isx(&o[2]) || o[1].sp ||
        o[2].sp)
        BADOPS;
    *c->out = m->base | m->x << 12 | reg_number(&o[2]) << 16 |
              reg_number(&o[1]) << 5 | o[0].reg;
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
        *c->out = b | reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    if (c->n != 2 || o[0].kind != A64oVreg || o[1].kind != A64oVreg)
        BADOPS;
    int sz = arr_size(o[0].arr);
    if (sz < 0 || sz > 2)
        BADOPS;
    *c->out = m->base | arr_q(o[0].arr) << 30 |
              static_cast<unsigned>(sz) << 22 | reg_number(&o[1]) << 5 |
              reg_number(&o[0]);
    return 0;
}

static int k_dup(Ctx *c, const Mn *m)
{
    (void)m;
    const A64Op *o = c->op;
    if (c->n != 2 || o[0].kind != A64oVreg)
        BADOPS;
    int sz = arr_size(o[0].arr);
    if (sz < 0 || sz > 3)
        BADOPS;
    unsigned imm5 = 1u << sz;
    if (gpr_nosp(&o[1])) {
        *c->out = 0x0e000c00u | arr_q(o[0].arr) << 30 | imm5 << 16 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    if (o[1].kind == A64oVelem) {
        velem_imm5(&o[1], &imm5);
        *c->out = 0x0e000400u | arr_q(o[0].arr) << 30 | imm5 << 16 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    BADOPS;
}

static int k_ext(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 4 || o[0].kind != A64oVreg || o[1].kind != A64oVreg ||
        o[2].kind != A64oVreg || !iscimm(&o[3]))
        BADOPS;
    *c->out = m->base | arr_q(o[0].arr) << 30 | reg_number(&o[2]) << 16 |
              (static_cast<unsigned>(o[3].imm) & 15) << 11 |
              reg_number(&o[1]) << 5 | reg_number(&o[0]);
    return 0;
}

/* AdvSIMD three-same, sized; x=1: no .2d (umin, umax) */
static int k_vperm(Ctx *c, const Mn *m)
{
    if (m->x && c->n == 3 && c->op[0].kind == A64oVreg && c->op[0].arr == A642d)
        BADOPS;
    return vec3(c, m->base, 1);
}

static int k_pmull(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || o[0].kind != A64oVreg || o[1].kind != A64oVreg ||
        o[2].kind != A64oVreg)
        BADOPS;
    unsigned sz = 0;
    if (o[0].arr == A641q)
        sz = 3;
    else if (o[0].arr == A648h)
        sz = 0;
    else
        BADOPS;
    *c->out = m->base | sz << 22 | reg_number(&o[2]) << 16 |
              reg_number(&o[1]) << 5 | reg_number(&o[0]);
    return 0;
}

static int k_vshift(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || o[0].kind != A64oVreg || o[1].kind != A64oVreg ||
        !iscimm(&o[2]))
        BADOPS;
    int sz = arr_size(o[0].arr);
    if (sz < 0 || sz > 3)
        BADOPS;
    unsigned esize = 8u << sz, sh = static_cast<unsigned>(o[2].imm), immhb = 0;
    if (m->x) { /* right shifts: 1..esize */
        if (sh < 1 || sh > esize)
            FAIL("immediate out of range");
        immhb = 2 * esize - sh;
    } else {
        if (sh >= esize)
            FAIL("immediate out of range");
        immhb = esize + sh;
    }
    *c->out = m->base | arr_q(o[0].arr) << 30 | immhb << 16 |
              reg_number(&o[1]) << 5 | reg_number(&o[0]);
    return 0;
}

static int k_movi(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (!m->x && c->n == 2 && isreg(&o[0]) && o[0].cls == A64D &&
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
                  static_cast<unsigned>(abc & 31) << 5 | reg_number(&o[0]);
        return 0;
    }
    if (c->n < 2 || c->n > 3 || o[0].kind != A64oVreg || !iscimm(&o[1]))
        BADOPS;
    if (m->x && (o[0].arr == A642d || arr_size(o[0].arr) == 0))
        BADOPS; /* mvni: H and S */
    auto v = static_cast<uint64_t>(o[1].imm);
    unsigned q = arr_q(o[0].arr), op = m->x, cmode = 0;
    uint64_t abc = 0;
    int sz = arr_size(o[0].arr);
    if (o[0].arr == A642d) {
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
            if (o[2].kind != A64oShift ||
                (o[2].shift != A64Lsl && o[2].shift != A64Msl))
                BADOPS;
            sh = static_cast<unsigned>(o[2].imm);
            msl = o[2].shift == A64Msl;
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
                cmode = 12U | static_cast<unsigned>(sh == 16);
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
              static_cast<unsigned>(abc & 31) << 5 | reg_number(&o[0]);
    return 0;
}

/* scalar floating point: ftype S 00, D 01, H 11 at bit 22 */
static int ftype(const A64Op *o)
{
    if (!isreg(o))
        return -1;
    if (o->cls == A64S) {
        return 0;
    }
    if (o->cls == A64D) {
        return 1;
    }
    if (o->cls == A64H) {
        return 3;
    }
    return -1;
}

namespace as
{
/* fmov #imm: +-(16..31)/16 * 2^(-3..4) as abcdefgh */
VPRIV int fp_imm8(double v, unsigned *imm8)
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
} // namespace as

static int k_fp(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    int t = 0;
    if (c->n) {
        t = ftype(&o[0]);
    } else {
        t = -1;
    }
    uint32_t w = 0;
    switch (m->x) {
    case 1: /* fadd d, d, d */
        if (c->n != 3 || t < 0 || ftype(&o[1]) != t || ftype(&o[2]) != t)
            BADOPS;
        *c->out = m->base | static_cast<uint32_t>(t) << 22 |
                  reg_number(&o[2]) << 16 | reg_number(&o[1]) << 5 |
                  reg_number(&o[0]);
        return 0;
    case 2: /* fneg d, d */
        if (c->n != 2 || t < 0 || ftype(&o[1]) != t)
            BADOPS;
        *c->out = m->base | static_cast<uint32_t>(t) << 22 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    case 3: /* fmadd d, d, d, d */
        if (c->n != 4 || t < 0 || ftype(&o[1]) != t || ftype(&o[2]) != t ||
            ftype(&o[3]) != t)
            BADOPS;
        *c->out = m->base | static_cast<uint32_t>(t) << 22 |
                  reg_number(&o[2]) << 16 | reg_number(&o[3]) << 10 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    case 4: /* fcmp d, d | #0.0 */
        if (c->n != 2 || t < 0)
            BADOPS;
        if (ftype(&o[1]) == t) {
            *c->out = m->base | static_cast<uint32_t>(t) << 22 |
                      reg_number(&o[1]) << 16 | reg_number(&o[0]) << 5;
            return 0;
        }
        if ((o[1].kind == A64oFimm && o[1].fimm == 0) ||
            (isimm(&o[1]) && !o[1].hassym && !o[1].imm)) {
            *c->out = m->base | 8 | static_cast<uint32_t>(t) << 22 |
                      reg_number(&o[0]) << 5;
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
                      reg_number(&o[1]) << 16 |
                      static_cast<unsigned>(cc) << 12 | reg_number(&o[0]) << 5 |
                      static_cast<uint32_t>(o[2].imm);
        } else {
            if (ftype(&o[2]) != t)
                BADOPS;
            *c->out = m->base | static_cast<uint32_t>(t) << 22 |
                      reg_number(&o[2]) << 16 |
                      static_cast<unsigned>(cc) << 12 | reg_number(&o[1]) << 5 |
                      reg_number(&o[0]);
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
                {.fp = 0x1e220000, .simd = 0x5e21d800},
                {.fp = 0x1e230000, .simd = 0x7e21d800},
                {.fp = 0x1e380000, .simd = 0x5ea1b800},
                {.fp = 0x1e390000, .simd = 0x7ea1b800},
            };
            for (auto entry : sm)
                if (entry.fp == m->base) {
                    *c->out = entry.simd | static_cast<uint32_t>(t) << 22 |
                              reg_number(&o[1]) << 5 | reg_number(&o[0]);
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
            static_cast<uint32_t>(ft) << 22 | reg_number(&o[1]) << 5 |
            reg_number(&o[0]);
        if (c->n == 3) { /* fixed point: bit 21 clear, scale = 64 - fbits */
            int64_t fb = o[2].imm;
            if (!isimm(&o[2]) || o[2].hassym || fb < 1 ||
                fb > (isx(g) ? 64 : 32))
                FAIL("invalid fixed-point scale");
            unsigned int selected = 0;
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
        int st = 0;
        if (c->n == 2) {
            st = ftype(&o[1]);
        } else {
            st = -1;
        }
        if (c->n != 2 || t < 0 || st < 0 || st == t)
            BADOPS;
        unsigned opc = 0;
        if (t == 0) {
            opc = 0;
        } else if (t == 1) {
            opc = 1;
        } else {
            opc = 3;
        }
        *c->out = 0x1e224000u | static_cast<uint32_t>(st) << 22 | opc << 15 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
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
        (o[1].kind == A64oFimm || (isimm(&o[1]) && !o[1].hassym))) {
        double v = 0.0;
        if (o[1].kind == A64oFimm) {
            v = o[1].fimm;
        } else {
            v = static_cast<double>(o[1].imm);
        }
        unsigned imm8 = 0;
        if (fp_imm8(v, &imm8))
            FAIL("expected compatible register or floating-point constant");
        *c->out = 0x1e201000u | static_cast<uint32_t>(ftype(&o[0])) << 22 |
                  imm8 << 13 | reg_number(&o[0]);
        return 0;
    }
    if (c->n != 2 || !isreg(&o[0]) || !isreg(&o[1]))
        BADOPS;
    if (o[0].cls == A64H && (isw(&o[1]) || isx(&o[1]))) {
        *c->out = 0x1ee70000u | static_cast<uint32_t>(isx(&o[1])) << 31 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    if ((isw(&o[0]) || isx(&o[0])) && o[1].cls == A64H) {
        *c->out = 0x1ee60000u | static_cast<uint32_t>(isx(&o[0])) << 31 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    if (o[0].cls == A64H && o[1].cls == A64H) {
        *c->out = 0x1ee04000u | reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    if (o[0].cls == A64D && isx(&o[1])) {
        *c->out = 0x9e670000u | reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    if (isx(&o[0]) && o[1].cls == A64D) {
        *c->out = 0x9e660000u | reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    if (o[0].cls == A64S && isw(&o[1])) {
        *c->out = 0x1e270000u | reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    if (isw(&o[0]) && o[1].cls == A64S) {
        *c->out = 0x1e260000u | reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    if (o[0].cls == A64D && o[1].cls == A64D) {
        *c->out = 0x1e604000u | reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    if (o[0].cls == A64S && o[1].cls == A64S) {
        *c->out = 0x1e204000u | reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    BADOPS;
}

/* sha1c/p/m qd, sn, vm.4s ; sha256h qd, qn, vm.4s ; sha1su0/sha256su1 v.4s x3 */
static int k_sha3(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || o[2].kind != A64oVreg || o[2].arr != A644s)
        BADOPS;
    if (m->x == 1) {
        if (o[0].kind != A64oVreg || o[1].kind != A64oVreg)
            BADOPS;
    } else if (m->x == 2) {
        if (!isreg(&o[0]) || o[0].cls != A64Q || !isreg(&o[1]) ||
            o[1].cls != A64Q)
            BADOPS;
    } else {
        if (!isreg(&o[0]) || o[0].cls != A64Q || !isreg(&o[1]) ||
            o[1].cls != A64S)
            BADOPS;
    }
    *c->out = m->base | reg_number(&o[2]) << 16 | reg_number(&o[1]) << 5 |
              reg_number(&o[0]);
    return 0;
}

static int k_sha2(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2)
        BADOPS;
    if (m->x) {
        if (o[0].kind != A64oVreg || o[1].kind != A64oVreg)
            BADOPS;
    } else if (!isreg(&o[0]) || o[0].cls != A64S || !isreg(&o[1]) ||
               o[1].cls != A64S)
        BADOPS;
    *c->out = m->base | reg_number(&o[1]) << 5 | reg_number(&o[0]);
    return 0;
}

/* ---------------------------------------------------------------- atomics (parsed, not tabled) */

static int mem0(const A64Op *o)
{
    return o->kind == A64oMem && o->mode == A64mOff && !o->imm && !o->hassym;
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
    static const auto ops = std::to_array<const char *const>(
        {"add", "clr", "eor", "set", "smax", "smin", "umax", "umin"});
    const A64Op *o = c->op;
    size_t k = 0;
    int a = 0, l = 0, sz = 0,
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
                      static_cast<uint32_t>(a) << 22 | reg_number(&o[0]) << 16 |
                      static_cast<uint32_t>(l) << 15 |
                      static_cast<unsigned>(o[2].reg) << 5 | reg_number(&o[1]);
        else
            *c->out = 0x38200000u | static_cast<uint32_t>(sz) << 30 |
                      static_cast<uint32_t>(a) << 23 |
                      static_cast<uint32_t>(l) << 22 | reg_number(&o[0]) << 16 |
                      (cls == 3 ? 0x8000u : opc << 12) |
                      static_cast<unsigned>(o[2].reg) << 5 | reg_number(&o[1]);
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
                  static_cast<uint32_t>(l) << 22 | reg_number(&o[0]) << 16 |
                  opc << 12 | static_cast<unsigned>(o[1].reg) << 5;
        break;
    case 4:
    case 5:
    case 6:
    case 7:
    case 8: { /* Rt, [Xn] */
        static const auto base =
            std::to_array<const uint32_t>({0, 0, 0, 0, 0x08dffc00, 0x089ffc00,
                                           0x38bfc000, 0x085f7c00, 0x085ffc00});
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
        *c->out = base[static_cast<size_t>(cls)] |
                  static_cast<uint32_t>(sz) << 30 |
                  static_cast<unsigned>(o[1].reg) << 5 | reg_number(&o[0]);
        break;
    }
    case 11: /* casp: Rs, Rs+1, Rt, Rt+1, [Xn] */
        if (sz >= 0 || c->n != 5 || !mem0(&o[4]))
            return 1;
        for (const auto &a64op : common::vspan(o, 4))
            if (!gpr_nosp(&a64op) || isx(&a64op) != isx(&o[0]))
                return 1;
        if ((reg_number(&o[0]) & 1) ||
            reg_number(&o[1]) != reg_number(&o[0]) + 1 ||
            (reg_number(&o[2]) & 1) ||
            reg_number(&o[3]) != reg_number(&o[2]) + 1)
            return 1;
        *c->out = 0x08207c00u | static_cast<uint32_t>(isx(&o[0])) << 30 |
                  static_cast<uint32_t>(a) << 22 | reg_number(&o[0]) << 16 |
                  static_cast<uint32_t>(l) << 15 |
                  static_cast<unsigned>(o[4].reg) << 5 | reg_number(&o[2]);
        break;
    case 12:
    case 13: /* ldxp Rt, Rt2, [Xn] */
        if (sz >= 0 || c->n != 3 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]) ||
            isx(&o[0]) != isx(&o[1]) || !mem0(&o[2]))
            return 1;
        *c->out = 0x887f0000u | static_cast<uint32_t>(isx(&o[0])) << 30 |
                  (cls == 12 ? 0x8000u : 0) | reg_number(&o[1]) << 10 |
                  static_cast<unsigned>(o[2].reg) << 5 | reg_number(&o[0]);
        break;
    case 14:
    case 15: /* stxp Ws, Rt, Rt2, [Xn] */
        if (sz >= 0 || c->n != 4 || !isw(&o[0]) || !gpr_nosp(&o[1]) ||
            !gpr_nosp(&o[2]) || isx(&o[1]) != isx(&o[2]) || !mem0(&o[3]))
            return 1;
        *c->out = 0x88200000u | static_cast<uint32_t>(isx(&o[1])) << 30 |
                  reg_number(&o[0]) << 16 | (cls == 14 ? 0x8000u : 0) |
                  reg_number(&o[2]) << 10 |
                  static_cast<unsigned>(o[3].reg) << 5 | reg_number(&o[1]);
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
                  static_cast<uint32_t>(sz) << 30 | reg_number(&o[0]) << 16 |
                  static_cast<unsigned>(o[2].reg) << 5 | reg_number(&o[1]);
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
    unsigned imm5 = 0;
    if (c->n != 2 || !gpr_nosp(&o[0]) || o[1].kind != A64oVelem)
        BADOPS;
    int sz = velem_imm5(&o[1], &imm5);
    if (sz < 0 || sz > 2 || (sz == 2 && !isx(&o[0])))
        BADOPS;
    *c->out = m->base | static_cast<uint32_t>(isx(&o[0])) << 30 | imm5 << 16 |
              reg_number(&o[1]) << 5 | reg_number(&o[0]);
    return 0;
}

/* across lanes: sminv/smaxv/uminv/umaxv/addv Bd|Hd|Sd, Vn.T */
static int k_across(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    static constexpr uint8_t cls_of[3] = {A64B, A64H, A64S};
    if (c->n != 2 || !isreg(&o[0]) || o[1].kind != A64oVreg)
        BADOPS;
    int sz = arr_size(o[1].arr);
    static constexpr uint8_t cls_long[3] = {A64H, A64S, A64D};
    if (sz < 0 || sz > 2 || (sz == 2 && !arr_q(o[1].arr)) ||
        o[0].cls != (m->x ? cls_long : cls_of)[sz])
        BADOPS;
    *c->out = m->base | arr_q(o[1].arr) << 30 |
              static_cast<uint32_t>(sz) << 22 | reg_number(&o[1]) << 5 |
              reg_number(&o[0]);
    return 0;
}

/*
 * AdvSIMD two-register misc, size from the source: cnt Vd.T, Vn.T (8b/16b);
 * x=1, long pairwise (uaddlp, uadalp): Vd has elements twice Vn's, same Q.
 */
static int k_vmisc(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || o[0].kind != A64oVreg || o[1].kind != A64oVreg)
        BADOPS;
    int sz = arr_size(o[1].arr);
    if (!m->x) {
        if (o[0].arr != o[1].arr || (o[1].arr != A648b && o[1].arr != A6416b))
            BADOPS;
    } else if (sz < 0 || sz > 2 || arr_size(o[0].arr) != sz + 1 ||
               arr_q(o[0].arr) != arr_q(o[1].arr)) {
        BADOPS;
    }
    *c->out = m->base | arr_q(o[1].arr) << 30 |
              static_cast<uint32_t>(sz) << 22 | reg_number(&o[1]) << 5 |
              reg_number(&o[0]);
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
    if (o->kind != A64oMem || o->mode != A64mOff || o->hassym)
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
    int r = 0;

    switch (m->x) {
    case 1: /* Xd */
        if (c->n != 1 || !pac_x(&o[0], 0))
            BADOPS;
        *c->out = b | reg_number(&o[0]);
        return 0;
    case 2: /* Xn */
        if (c->n != 1 || !pac_x(&o[0], 0))
            BADOPS;
        *c->out = b | reg_number(&o[0]) << 5;
        return 0;
    case 3: /* Xd, Xn|sp */
        if (c->n != 2 || !pac_x(&o[0], 0) || !pac_x(&o[1], 1))
            BADOPS;
        *c->out = b | reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    case 4: /* Xn, Xm|sp */
        if (c->n != 2 || !pac_x(&o[0], 0) || !pac_x(&o[1], 1))
            BADOPS;
        *c->out = b | reg_number(&o[0]) << 5 | reg_number(&o[1]);
        return 0;
    case 5: /* Xd, Xn, Xm (sp where the instruction takes it) */
        if (c->n != 3 || !pac_x(&o[0], 0) || !pac_x(&o[1], 1) ||
            !pac_x(&o[2], 1))
            BADOPS;
        *c->out = b | reg_number(&o[2]) << 16 | reg_number(&o[1]) << 5 |
                  reg_number(&o[0]);
        return 0;
    case 6: { /* ldraa Xt, [Xn|sp{, #simm10*8}]{!} */
        if (c->n != 2 || !pac_x(&o[0], 0) || o[1].kind != A64oMem ||
            o[1].hassym || (o[1].mode != A64mOff && o[1].mode != A64mPre))
            BADOPS;
        int64_t v = o[1].imm;
        if (v & 7 || v < -4096 || v > 4088)
            FAIL("index must be a multiple of 8 in range [-4096, 4088].");
        unsigned u = static_cast<unsigned>(v / 8) & 0x3ff;
        *c->out = b | (u >> 9) << 22 | (u & 0x1ff) << 12 |
                  static_cast<unsigned>((o[1].mode == A64mPre) << 11) |
                  static_cast<unsigned>(o[1].reg) << 5 | reg_number(&o[0]);
        return 0;
    }
    case 7: /* psb/tsb csync */
        if (c->n != 1 || o[0].kind != A64oName || o[0].nlen != 5 ||
            strncasecmp(o[0].name, "csync", 5))
            BADOPS;
        *c->out = b;
        return 0;
    case 8: /* chkfeat x16 */
        if (c->n != 1 || !pac_x(&o[0], 0) || reg_number(&o[0]) != 16)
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
                  static_cast<unsigned>(o[4].imm) << 5 | reg_number(&o[0]);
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
                  static_cast<unsigned>(o[1].reg) << 5 | reg_number(&o[0]);
        return 0;
    case 15: { /* prfum op, [Xn|sp{, #simm9}] */
        int op = 0;
        if (c->n != 2)
            BADOPS;
        if (o[0].kind == A64oName)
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
        *c->out = b | (c->n == 3 ? reg_number(&o[2]) : 31) << 16 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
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
                  static_cast<unsigned>(o[3].imm) << 10 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    case 20: /* cmpp Xn|sp, Xm|sp */
        if (c->n != 2 || !pac_x(&o[0], 1) || !pac_x(&o[1], 1))
            BADOPS;
        *c->out = b | reg_number(&o[1]) << 16 | reg_number(&o[0]) << 5;
        return 0;
    case 21: { /* stgp Xt1, Xt2, [Xn|sp{, #imm7*16}]{!} | [Xn|sp], #imm7*16 */
        if (c->n < 3 || c->n > 4 || !pac_x(&o[0], 0) || !pac_x(&o[1], 0) ||
            o[2].kind != A64oMem || o[2].hassym)
            BADOPS;
        int64_t v = o[2].imm;
        uint32_t mode = 0x01000000; /* signed offset */
        if (c->n == 4) {
            if (o[2].mode != A64mOff || v || !iscimm(&o[3]))
                BADOPS;
            v = o[3].imm, mode = 0x00800000;
        } else if (o[2].mode == A64mPre)
            mode = 0x01800000;
        else if (o[2].mode != A64mOff)
            BADOPS;
        if (v & 15 || v < -1024 || v > 1008)
            FAIL("index must be a multiple of 16 in range [-1024, 1008].");
        *c->out = 0x68000000 | mode |
                  (static_cast<unsigned>(v / 16) & 0x7f) << 15 |
                  reg_number(&o[1]) << 10 |
                  static_cast<unsigned>(o[2].reg) << 5 | reg_number(&o[0]);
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

    if (c->n >= 2 && o[0].kind == A64oVreg) {
        static const Mn
            vcnt = {.name = "cnt", .k = KVmisc, .base = 0x0e205800, .x = 0},
            vumax = {.name = "umax", .k = KVperm, .base = 0x2e206400, .x = 1},
            vumin = {.name = "umin", .k = KVperm, .base = 0x2e206c00, .x = 1};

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
        *c->out =
            a64_bfm(sf, m->base, reg_number(&o[0]), reg_number(&o[1]), 0, m->x);
        return 0;
    }
    switch (m->x) {
    case 2: /* ngc Rd, Rm = sbc Rd, zr, Rm */
        if (c->n != 2 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]) ||
            isx(&o[0]) != isx(&o[1]))
            BADOPS;
        *c->out = m->base | static_cast<uint32_t>(isx(&o[0])) << 31 |
                  reg_number(&o[1]) << 16 | reg_number(&o[0]);
        return 0;
    case 3:
        if (c->n != 2 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]) ||
            isx(&o[0]) != isx(&o[1]))
            BADOPS;
        *c->out = m->base | static_cast<uint32_t>(isx(&o[0])) << 31 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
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
                      (static_cast<uint32_t>(v) & 255) << 10 |
                      reg_number(&o[1]) << 5 | reg_number(&o[0]);
            return 0;
        }
        if (!gpr_nosp(&o[2]) || isx(&o[2]) != sf)
            BADOPS;
        *c->out = m->base | static_cast<uint32_t>(sf) << 31 |
                  reg_number(&o[2]) << 16 | reg_number(&o[1]) << 5 |
                  reg_number(&o[0]);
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
        *c->out = a64_bfm(sf, 1, reg_number(&o[0]), 31,
                          (size - lsb) & (size - 1), w - 1);
        return 0;
    }
    }
    BADOPS;
}

/* addp: Vd.T, Vn.T, Vm.T, or the scalar Dd, Vn.2d */
static int k_addp(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n == 2 && isreg(&o[0]) && o[0].cls == A64D &&
        o[1].kind == A64oVreg && o[1].arr == A642d) {
        *c->out = 0x5ef1b800u | reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    if (c->n == 3 && o[0].kind == A64oVreg && o[0].arr == A641d)
        BADOPS;
    return vec3(c, m->base, 1);
}

/* not Vd.8b/16b, Vn.T (mvn's vector form) */
static int k_vnot(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || o[0].kind != A64oVreg || o[1].kind != A64oVreg ||
        (o[0].arr != A648b && o[0].arr != A6416b) || o[1].arr != o[0].arr)
        BADOPS;
    *c->out = m->base | arr_q(o[0].arr) << 30 | reg_number(&o[1]) << 5 |
              reg_number(&o[0]);
    return 0;
}

/* AdvSIMD two-register (aese/aesd/aesmc/aesimc: .16b only) */
static int k_v2(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || o[0].kind != A64oVreg || o[1].kind != A64oVreg ||
        o[0].arr != A6416b || o[1].arr != A6416b)
        BADOPS;
    *c->out = m->base | reg_number(&o[1]) << 5 | reg_number(&o[0]);
    return 0;
}

/* AdvSIMD three-same without size (bsl/bit/bif: .8b/.16b) or byte-only sized (pmul) */
static int k_v3(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || o[0].kind != A64oVreg || o[1].kind != A64oVreg ||
        o[2].kind != A64oVreg)
        BADOPS;
    if (o[0].arr != A648b && o[0].arr != A6416b)
        BADOPS;
    if (o[1].arr != o[0].arr || o[2].arr != o[0].arr)
        BADOPS;
    *c->out = m->base | arr_q(o[0].arr) << 30 | reg_number(&o[2]) << 16 |
              reg_number(&o[1]) << 5 | reg_number(&o[0]);
    return 0;
}

/* tbl/tbx Vd.T, {Vn.16b, ...}, Vm.T */
static int k_tbl(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 3 || o[0].kind != A64oVreg || o[1].kind != A64oList ||
        o[2].kind != A64oVreg)
        BADOPS;
    if ((o[0].arr != A648b && o[0].arr != A6416b) || o[2].arr != o[0].arr ||
        o[1].arr != A6416b || o[1].hasidx)
        BADOPS;
    if (o[1].nregs < 1 || o[1].nregs > 4)
        BADOPS;
    *c->out = m->base | arr_q(o[0].arr) << 30 | reg_number(&o[2]) << 16 |
              static_cast<unsigned>(o[1].nregs - 1) << 13 |
              static_cast<unsigned>(o[1].reg) << 5 | reg_number(&o[0]);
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
            if (o[i].kind != A64oVreg || o[i].arr != A6416b)
                BADOPS;
        *c->out = m->base | reg_number(&o[2]) << 16 | reg_number(&o[3]) << 10 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    if (m->x == 1) {
        if (c->n != 2 || o[0].kind != A64oVreg || o[1].kind != A64oVreg ||
            o[0].arr != A642d || o[1].arr != A642d)
            BADOPS;
        *c->out = m->base | reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    if (c->n != 3 || o[2].kind != A64oVreg || o[2].arr != A642d)
        BADOPS;
    if (m->x == 2) {
        if (o[0].kind != A64oVreg || o[1].kind != A64oVreg ||
            o[0].arr != A642d || o[1].arr != A642d)
            BADOPS;
    } else if (!isreg(&o[0]) || o[0].cls != A64Q || !isreg(&o[1]) ||
               o[1].cls != A64Q)
        BADOPS;
    *c->out = m->base | reg_number(&o[2]) << 16 | reg_number(&o[1]) << 5 |
              reg_number(&o[0]);
    return 0;
}

/* ld1r..ld4r {Vt.T, ...}, [Xn] / [Xn], #imm / [Xn], Xm */
static int k_ldr_rep(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n < 2 || c->n > 3 || o[0].kind != A64oList || o[0].hasidx ||
        o[1].kind != A64oMem || o[1].mode != A64mOff || o[1].hasamt || o[1].imm)
        BADOPS;
    unsigned nr = o[0].nregs;
    int sz = arr_size(o[0].arr);
    if (nr != m->x || sz < 0 || sz > 3)
        BADOPS;
    uint32_t w = m->base | arr_q(o[0].arr) << 30 |
                 static_cast<unsigned>(sz) << 10 |
                 static_cast<unsigned>(o[1].reg) << 5 | reg_number(&o[0]);
    if (c->n == 3) {
        w |= 0x00800000;
        if (iscimm(&o[2])) {
            if (o[2].imm != static_cast<int64_t>(nr) << sz)
                FAIL("invalid post-increment");
            w |= 31u << 16;
        } else if (gpr_nosp(&o[2]) && isx(&o[2]) && o[2].reg != 31)
            w |= reg_number(&o[2]) << 16;
        else
            BADOPS;
    }
    *c->out = w;
    return 0;
}

/* ins Vd.T[i], Rn / ins Vd.T[i], Vn.T[j]: the mov aliases */
static int k_ins(Ctx *c, const Mn *m)
{
    if (c->n != 2 || c->op[0].kind != A64oVelem)
        BADOPS;
    return k_mov(c, m);
}

/* MTE: stg/stzg/st2g/stz2g Xt|sp, [Xn|sp{, #simm}]{!} / [Xn], #simm; ldg Xt, [Xn{, #simm}] */
static int k_mte(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n < 2 || c->n > 3 || !isx(&o[0]) || o[1].kind != A64oMem ||
        o[1].mode == A64mReg || o[1].hassym)
        BADOPS;
    int64_t off = o[1].imm;
    unsigned mode = 2; /* signed offset */
    if (c->n == 3) {
        if (o[1].mode != A64mOff || off || !iscimm(&o[2]))
            BADOPS;
        off = o[2].imm, mode = 1;
    } else if (o[1].mode == A64mPre)
        mode = 3;
    if (off & 15 || off < -4096 || off > 4080)
        FAIL("index must be a multiple of 16 in range [-4096, 4080]");
    if (m->x == 1 && mode != 2)
        BADOPS; /* ldg: offset form only */
    *c->out = m->base | (static_cast<unsigned>(off / 16) & 0x1ff) << 12 |
              (m->x == 1 ? 0 : mode << 10) |
              static_cast<unsigned>(o[1].reg) << 5 | reg_number(&o[0]);
    return 0;
}

/* stgm/stzgm/ldgm Xt, [Xn|sp] */
static int k_mtem(Ctx *c, const Mn *m)
{
    const A64Op *o = c->op;
    if (c->n != 2 || !isx(&o[0]) || o[0].sp || o[1].kind != A64oMem ||
        o[1].mode != A64mOff || o[1].imm || o[1].hassym)
        BADOPS;
    *c->out =
        m->base | static_cast<unsigned>(o[1].reg) << 5 | reg_number(&o[0]);
    return 0;
}

/* FEAT_LSUI: cas{a}{l}t, swp{a}{l}t, ldt<add|clr|set>{a}{l}, stt<add|clr|set>{l} */
static int k_lsui(Ctx *c, const char *mn, size_t n, int *r)
{
    static const auto ops =
        std::to_array<const char *const>({"add", "clr", nullptr, "set"});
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
                  static_cast<uint32_t>(l) << 22 | reg_number(&o[0]) << 16 |
                  opc << 12 | static_cast<unsigned>(o[1].reg) << 5;
    } else {
        if (c->n != 3 || !gpr_nosp(&o[0]) || !gpr_nosp(&o[1]) ||
            isx(&o[0]) != isx(&o[1]) || !mem0(&o[2]))
            return 1;
        if (cls == 0)
            *c->out = 0x89807c00u | static_cast<uint32_t>(isx(&o[0])) << 30 |
                      static_cast<uint32_t>(a) << 22 | reg_number(&o[0]) << 16 |
                      static_cast<uint32_t>(l) << 15 |
                      static_cast<unsigned>(o[2].reg) << 5 | reg_number(&o[1]);
        else
            *c->out = (cls == 1 ? 0x19208400u : 0x19200400u | opc << 12) |
                      static_cast<uint32_t>(isx(&o[0])) << 30 |
                      static_cast<uint32_t>(a) << 23 |
                      static_cast<uint32_t>(l) << 22 | reg_number(&o[0]) << 16 |
                      static_cast<unsigned>(o[2].reg) << 5 | reg_number(&o[1]);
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
    VsSame = 1,
    VsFsame,
    VsMisc,
    VsFmisc,
    VsCmz,
    VsLong,
    VsShll,
    VsXtn,
    VsShrn,
    VsFmov
};
struct Vf {
    const char *name;
    uint8_t sub, fl;
    uint32_t base, b2, b3;
};
enum { VfNo2d = 1, VfNob = 2, VfWide = 4, VfBhs = 8 };
static const auto vtab = std::to_array<const Vf>({
    /* sorted by name */
    {.name = "abs",
     .sub = VsMisc,
     .fl = 0,
     .base = 0x0e20b800,
     .b2 = 0,
     .b3 = 0},
    {.name = "cmeq",
     .sub = VsCmz,
     .fl = 0,
     .base = 0x0e209800,
     .b2 = 0,
     .b3 = 0},
    {.name = "cmge",
     .sub = VsCmz,
     .fl = 0,
     .base = 0x2e208800,
     .b2 = 0,
     .b3 = 0},
    {.name = "cmgt",
     .sub = VsCmz,
     .fl = 0,
     .base = 0x0e208800,
     .b2 = 0,
     .b3 = 0},
    {.name = "cmle",
     .sub = VsCmz,
     .fl = 0,
     .base = 0x2e209800,
     .b2 = 0,
     .b3 = 0},
    {.name = "cmlt",
     .sub = VsCmz,
     .fl = 0,
     .base = 0x0e20a800,
     .b2 = 0,
     .b3 = 0},
    {.name = "fabd",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x2ea0d400,
     .b2 = 0,
     .b3 = 0},
    {.name = "fabs",
     .sub = VsFmisc,
     .fl = 0,
     .base = 0x0ea0f800,
     .b2 = 0,
     .b3 = 0},
    {.name = "facge",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x2e20ec00,
     .b2 = 0,
     .b3 = 0},
    {.name = "facgt",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x2ea0ec00,
     .b2 = 0,
     .b3 = 0},
    {.name = "fadd",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x0e20d400,
     .b2 = 0,
     .b3 = 0},
    {.name = "faddp",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x2e20d400,
     .b2 = 0,
     .b3 = 0},
    {.name = "fcmeq",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x0e20e400,
     .b2 = 0,
     .b3 = 0x0ea0d800},
    {.name = "fcmge",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x2e20e400,
     .b2 = 0,
     .b3 = 0x2ea0c800},
    {.name = "fcmgt",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x2ea0e400,
     .b2 = 0,
     .b3 = 0x0ea0c800},
    {.name = "fcmle",
     .sub = VsFsame,
     .fl = 0,
     .base = 0,
     .b2 = 0,
     .b3 = 0x2ea0d800},
    {.name = "fcmlt",
     .sub = VsFsame,
     .fl = 0,
     .base = 0,
     .b2 = 0,
     .b3 = 0x0ea0e800},
    {.name = "fcvtzs",
     .sub = VsFmisc,
     .fl = 0,
     .base = 0x0ea1b800,
     .b2 = 0,
     .b3 = 0},
    {.name = "fcvtzu",
     .sub = VsFmisc,
     .fl = 0,
     .base = 0x2ea1b800,
     .b2 = 0,
     .b3 = 0},
    {.name = "fdiv",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x2e20fc00,
     .b2 = 0,
     .b3 = 0},
    {.name = "fmax",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x0e20f400,
     .b2 = 0,
     .b3 = 0},
    {.name = "fmaxnm",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x0e20c400,
     .b2 = 0,
     .b3 = 0},
    {.name = "fmaxnmp",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x2e20c400,
     .b2 = 0,
     .b3 = 0},
    {.name = "fmaxp",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x2e20f400,
     .b2 = 0,
     .b3 = 0},
    {.name = "fmin",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x0ea0f400,
     .b2 = 0,
     .b3 = 0},
    {.name = "fminnm",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x0ea0c400,
     .b2 = 0,
     .b3 = 0},
    {.name = "fminnmp",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x2ea0c400,
     .b2 = 0,
     .b3 = 0},
    {.name = "fminp",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x2ea0f400,
     .b2 = 0,
     .b3 = 0},
    {.name = "fmla",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x0e20cc00,
     .b2 = 0x0f801000,
     .b3 = 0},
    {.name = "fmls",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x0ea0cc00,
     .b2 = 0x0f805000,
     .b3 = 0},
    {.name = "fmov",
     .sub = VsFmov,
     .fl = 0,
     .base = 0x0f00f400,
     .b2 = 0,
     .b3 = 0},
    {.name = "fmul",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x2e20dc00,
     .b2 = 0x0f809000,
     .b3 = 0},
    {.name = "fneg",
     .sub = VsFmisc,
     .fl = 0,
     .base = 0x2ea0f800,
     .b2 = 0,
     .b3 = 0},
    {.name = "frinta",
     .sub = VsFmisc,
     .fl = 0,
     .base = 0x2e218800,
     .b2 = 0,
     .b3 = 0},
    {.name = "frinti",
     .sub = VsFmisc,
     .fl = 0,
     .base = 0x2ea19800,
     .b2 = 0,
     .b3 = 0},
    {.name = "frintm",
     .sub = VsFmisc,
     .fl = 0,
     .base = 0x0e219800,
     .b2 = 0,
     .b3 = 0},
    {.name = "frintn",
     .sub = VsFmisc,
     .fl = 0,
     .base = 0x0e218800,
     .b2 = 0,
     .b3 = 0},
    {.name = "frintp",
     .sub = VsFmisc,
     .fl = 0,
     .base = 0x0ea18800,
     .b2 = 0,
     .b3 = 0},
    {.name = "frintx",
     .sub = VsFmisc,
     .fl = 0,
     .base = 0x2e219800,
     .b2 = 0,
     .b3 = 0},
    {.name = "frintz",
     .sub = VsFmisc,
     .fl = 0,
     .base = 0x0ea19800,
     .b2 = 0,
     .b3 = 0},
    {.name = "fsqrt",
     .sub = VsFmisc,
     .fl = 0,
     .base = 0x2ea1f800,
     .b2 = 0,
     .b3 = 0},
    {.name = "fsub",
     .sub = VsFsame,
     .fl = 0,
     .base = 0x0ea0d400,
     .b2 = 0,
     .b3 = 0},
    {.name = "mla",
     .sub = VsSame,
     .fl = VfNo2d,
     .base = 0x0e209400,
     .b2 = 0x2f000000,
     .b3 = 0},
    {.name = "mls",
     .sub = VsSame,
     .fl = VfNo2d,
     .base = 0x2e209400,
     .b2 = 0x2f004000,
     .b3 = 0},
    {.name = "mul",
     .sub = VsSame,
     .fl = VfNo2d,
     .base = 0x0e209c00,
     .b2 = 0x0f008000,
     .b3 = 0},
    {.name = "neg",
     .sub = VsMisc,
     .fl = 0,
     .base = 0x2e20b800,
     .b2 = 0,
     .b3 = 0},
    {.name = "rshrn",
     .sub = VsShrn,
     .fl = 0,
     .base = 0x0f008c00,
     .b2 = 0,
     .b3 = 0},
    {.name = "rshrn2",
     .sub = VsShrn,
     .fl = 0,
     .base = 0x4f008c00,
     .b2 = 0,
     .b3 = 0},
    {.name = "sabal",
     .sub = VsLong,
     .fl = 0,
     .base = 0x0e205000,
     .b2 = 0,
     .b3 = 0},
    {.name = "sabal2",
     .sub = VsLong,
     .fl = 0,
     .base = 0x4e205000,
     .b2 = 0,
     .b3 = 0},
    {.name = "sabd",
     .sub = VsSame,
     .fl = VfNo2d,
     .base = 0x0e207400,
     .b2 = 0,
     .b3 = 0},
    {.name = "sabdl",
     .sub = VsLong,
     .fl = 0,
     .base = 0x0e207000,
     .b2 = 0,
     .b3 = 0},
    {.name = "sabdl2",
     .sub = VsLong,
     .fl = 0,
     .base = 0x4e207000,
     .b2 = 0,
     .b3 = 0},
    {.name = "saddl",
     .sub = VsLong,
     .fl = 0,
     .base = 0x0e200000,
     .b2 = 0,
     .b3 = 0},
    {.name = "saddl2",
     .sub = VsLong,
     .fl = 0,
     .base = 0x4e200000,
     .b2 = 0,
     .b3 = 0},
    {.name = "saddw",
     .sub = VsLong,
     .fl = VfWide,
     .base = 0x0e201000,
     .b2 = 0,
     .b3 = 0},
    {.name = "saddw2",
     .sub = VsLong,
     .fl = VfWide,
     .base = 0x4e201000,
     .b2 = 0,
     .b3 = 0},
    {.name = "scvtf",
     .sub = VsFmisc,
     .fl = 0,
     .base = 0x0e21d800,
     .b2 = 0,
     .b3 = 0},
    {.name = "shrn",
     .sub = VsShrn,
     .fl = 0,
     .base = 0x0f008400,
     .b2 = 0,
     .b3 = 0},
    {.name = "shrn2",
     .sub = VsShrn,
     .fl = 0,
     .base = 0x4f008400,
     .b2 = 0,
     .b3 = 0},
    {.name = "smax",
     .sub = VsSame,
     .fl = VfNo2d,
     .base = 0x0e206400,
     .b2 = 0,
     .b3 = 0},
    {.name = "smaxp",
     .sub = VsSame,
     .fl = VfNo2d,
     .base = 0x0e20a400,
     .b2 = 0,
     .b3 = 0},
    {.name = "smin",
     .sub = VsSame,
     .fl = VfNo2d,
     .base = 0x0e206c00,
     .b2 = 0,
     .b3 = 0},
    {.name = "sminp",
     .sub = VsSame,
     .fl = VfNo2d,
     .base = 0x0e20ac00,
     .b2 = 0,
     .b3 = 0},
    {.name = "smlal",
     .sub = VsLong,
     .fl = 0,
     .base = 0x0e208000,
     .b2 = 0x0f002000,
     .b3 = 0},
    {.name = "smlal2",
     .sub = VsLong,
     .fl = 0,
     .base = 0x4e208000,
     .b2 = 0x4f002000,
     .b3 = 0},
    {.name = "smlsl",
     .sub = VsLong,
     .fl = 0,
     .base = 0x0e20a000,
     .b2 = 0x0f006000,
     .b3 = 0},
    {.name = "smlsl2",
     .sub = VsLong,
     .fl = 0,
     .base = 0x4e20a000,
     .b2 = 0x4f006000,
     .b3 = 0},
    {.name = "smull",
     .sub = VsLong,
     .fl = 0,
     .base = 0x0e20c000,
     .b2 = 0x0f00a000,
     .b3 = 0},
    {.name = "smull2",
     .sub = VsLong,
     .fl = 0,
     .base = 0x4e20c000,
     .b2 = 0x4f00a000,
     .b3 = 0},
    {.name = "sqxtn",
     .sub = VsXtn,
     .fl = 0,
     .base = 0x0e214800,
     .b2 = 0,
     .b3 = 0},
    {.name = "sqxtn2",
     .sub = VsXtn,
     .fl = 0,
     .base = 0x4e214800,
     .b2 = 0,
     .b3 = 0},
    {.name = "sqxtun",
     .sub = VsXtn,
     .fl = 0,
     .base = 0x2e212800,
     .b2 = 0,
     .b3 = 0},
    {.name = "sqxtun2",
     .sub = VsXtn,
     .fl = 0,
     .base = 0x6e212800,
     .b2 = 0,
     .b3 = 0},
    {.name = "sshl",
     .sub = VsSame,
     .fl = 0,
     .base = 0x0e204400,
     .b2 = 0,
     .b3 = 0},
    {.name = "sshll",
     .sub = VsShll,
     .fl = 0,
     .base = 0x0f00a400,
     .b2 = 0,
     .b3 = 0},
    {.name = "sshll2",
     .sub = VsShll,
     .fl = 0,
     .base = 0x4f00a400,
     .b2 = 0,
     .b3 = 0},
    {.name = "ssubl",
     .sub = VsLong,
     .fl = 0,
     .base = 0x0e202000,
     .b2 = 0,
     .b3 = 0},
    {.name = "ssubl2",
     .sub = VsLong,
     .fl = 0,
     .base = 0x4e202000,
     .b2 = 0,
     .b3 = 0},
    {.name = "ssubw",
     .sub = VsLong,
     .fl = VfWide,
     .base = 0x0e203000,
     .b2 = 0,
     .b3 = 0},
    {.name = "ssubw2",
     .sub = VsLong,
     .fl = VfWide,
     .base = 0x4e203000,
     .b2 = 0,
     .b3 = 0},
    {.name = "sxtl",
     .sub = VsShll,
     .fl = 0,
     .base = 0x0f00a400,
     .b2 = 0,
     .b3 = 0},
    {.name = "sxtl2",
     .sub = VsShll,
     .fl = 0,
     .base = 0x4f00a400,
     .b2 = 0,
     .b3 = 0},
    {.name = "uabal",
     .sub = VsLong,
     .fl = 0,
     .base = 0x2e205000,
     .b2 = 0,
     .b3 = 0},
    {.name = "uabal2",
     .sub = VsLong,
     .fl = 0,
     .base = 0x6e205000,
     .b2 = 0,
     .b3 = 0},
    {.name = "uabd",
     .sub = VsSame,
     .fl = VfNo2d,
     .base = 0x2e207400,
     .b2 = 0,
     .b3 = 0},
    {.name = "uabdl",
     .sub = VsLong,
     .fl = 0,
     .base = 0x2e207000,
     .b2 = 0,
     .b3 = 0},
    {.name = "uabdl2",
     .sub = VsLong,
     .fl = 0,
     .base = 0x6e207000,
     .b2 = 0,
     .b3 = 0},
    {.name = "uaddl",
     .sub = VsLong,
     .fl = 0,
     .base = 0x2e200000,
     .b2 = 0,
     .b3 = 0},
    {.name = "uaddl2",
     .sub = VsLong,
     .fl = 0,
     .base = 0x6e200000,
     .b2 = 0,
     .b3 = 0},
    {.name = "uaddw",
     .sub = VsLong,
     .fl = VfWide,
     .base = 0x2e201000,
     .b2 = 0,
     .b3 = 0},
    {.name = "uaddw2",
     .sub = VsLong,
     .fl = VfWide,
     .base = 0x6e201000,
     .b2 = 0,
     .b3 = 0},
    {.name = "ucvtf",
     .sub = VsFmisc,
     .fl = 0,
     .base = 0x2e21d800,
     .b2 = 0,
     .b3 = 0},
    {.name = "umaxp",
     .sub = VsSame,
     .fl = VfNo2d,
     .base = 0x2e20a400,
     .b2 = 0,
     .b3 = 0},
    {.name = "uminp",
     .sub = VsSame,
     .fl = VfNo2d,
     .base = 0x2e20ac00,
     .b2 = 0,
     .b3 = 0},
    {.name = "umlal",
     .sub = VsLong,
     .fl = 0,
     .base = 0x2e208000,
     .b2 = 0x2f002000,
     .b3 = 0},
    {.name = "umlal2",
     .sub = VsLong,
     .fl = 0,
     .base = 0x6e208000,
     .b2 = 0x6f002000,
     .b3 = 0},
    {.name = "umlsl",
     .sub = VsLong,
     .fl = 0,
     .base = 0x2e20a000,
     .b2 = 0x2f006000,
     .b3 = 0},
    {.name = "umlsl2",
     .sub = VsLong,
     .fl = 0,
     .base = 0x6e20a000,
     .b2 = 0x6f006000,
     .b3 = 0},
    {.name = "umull",
     .sub = VsLong,
     .fl = 0,
     .base = 0x2e20c000,
     .b2 = 0x2f00a000,
     .b3 = 0},
    {.name = "umull2",
     .sub = VsLong,
     .fl = 0,
     .base = 0x6e20c000,
     .b2 = 0x6f00a000,
     .b3 = 0},
    {.name = "uqxtn",
     .sub = VsXtn,
     .fl = 0,
     .base = 0x2e214800,
     .b2 = 0,
     .b3 = 0},
    {.name = "uqxtn2",
     .sub = VsXtn,
     .fl = 0,
     .base = 0x6e214800,
     .b2 = 0,
     .b3 = 0},
    {.name = "ushl",
     .sub = VsSame,
     .fl = 0,
     .base = 0x2e204400,
     .b2 = 0,
     .b3 = 0},
    {.name = "ushll",
     .sub = VsShll,
     .fl = 0,
     .base = 0x2f00a400,
     .b2 = 0,
     .b3 = 0},
    {.name = "ushll2",
     .sub = VsShll,
     .fl = 0,
     .base = 0x6f00a400,
     .b2 = 0,
     .b3 = 0},
    {.name = "usubl",
     .sub = VsLong,
     .fl = 0,
     .base = 0x2e202000,
     .b2 = 0,
     .b3 = 0},
    {.name = "usubl2",
     .sub = VsLong,
     .fl = 0,
     .base = 0x6e202000,
     .b2 = 0,
     .b3 = 0},
    {.name = "usubw",
     .sub = VsLong,
     .fl = VfWide,
     .base = 0x2e203000,
     .b2 = 0,
     .b3 = 0},
    {.name = "usubw2",
     .sub = VsLong,
     .fl = VfWide,
     .base = 0x6e203000,
     .b2 = 0,
     .b3 = 0},
    {.name = "uxtl",
     .sub = VsShll,
     .fl = 0,
     .base = 0x2f00a400,
     .b2 = 0,
     .b3 = 0},
    {.name = "uxtl2",
     .sub = VsShll,
     .fl = 0,
     .base = 0x6f00a400,
     .b2 = 0,
     .b3 = 0},
    {.name = "xtn",
     .sub = VsXtn,
     .fl = 0,
     .base = 0x0e212800,
     .b2 = 0,
     .b3 = 0},
    {.name = "xtn2",
     .sub = VsXtn,
     .fl = 0,
     .base = 0x4e212800,
     .b2 = 0,
     .b3 = 0},
});

static const Vf *vlookup(const char *mn, size_t n)
{
    size_t lo = 0, hi = std::size(vtab);
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int r = strncmp(vtab[mid].name, mn, n);
        if (!r && vtab[mid].name[n])
            r = 1;
        if (!r)
            return &vtab[mid];
        if (r < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return nullptr;
}

static int isvec(const A64Op *o)
{
    return o->kind == A64oVreg && o->arr && o->arr < A641q;
}
static int iszero(const A64Op *o)
{
    return (o->kind == A64oFimm && o->fimm == 0) ||
           (isimm(o) && !o->hassym && !o->imm);
}

/* the wide arrangement of a narrow one (8b -> 8h, 16b -> 8h, ...) */
static int arr_wide(unsigned arr)
{
    switch (arr) {
    case A648b:
    case A6416b:
        return A648h;
    case A644h:
    case A648h:
        return A644s;
    case A642s:
    case A644s:
        return A642d;
    }
    return -1;
}

static int k_simd(Ctx *c, const Vf *v)
{
    const A64Op *o = c->op;
    int q2 = (v->base >> 30) & 1; /* the "2" (upper half) forms */
    switch (v->sub) {
    case VsSame: {
        if (c->n != 3 || !isvec(&o[0]) || !isvec(&o[1]) || o[1].arr != o[0].arr)
            return 1;
        int sz = arr_size(o[0].arr);
        if (o[2].kind == A64oVelem && v->b2) { /* by element: H (v0-v15) or S */
            unsigned i = o[2].idx, r = o[2].reg;
            if (o[2].arr != A64Elb + sz)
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
                       r << 16 | reg_number(&o[1]) << 5 | reg_number(&o[0]);
            return 0;
        }
        if (!isvec(&o[2]) || o[2].arr != o[0].arr || sz < 0 ||
            ((v->fl & VfNo2d) && sz == 3))
            return 1;
        *c->out = v->base | arr_q(o[0].arr) << 30 |
                  static_cast<uint32_t>(sz) << 22 | reg_number(&o[2]) << 16 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    case VsFsame: {
        if (c->n != 3 || !isvec(&o[0]) || !isvec(&o[1]) || o[1].arr != o[0].arr)
            return 1;
        unsigned a = o[0].arr;
        if ((a == A644h || a == A648h) && v->base && isvec(&o[2]) &&
            o[2].arr == a) { /* FP16: 0 Q U 01110 a 10 Rm 00 opc 1 Rn Rd */
            *c->out = ((v->base & ~0x0020c000u) | 0x00400000u) |
                      arr_q(a) << 30 | reg_number(&o[2]) << 16 |
                      reg_number(&o[1]) << 5 | reg_number(&o[0]);
            return 0;
        }
        if (a != A642s && a != A644s && a != A642d)
            return 1;
        unsigned sz = a == A642d;
        if (o[2].kind == A64oVelem && v->b2) {
            unsigned i = o[2].idx;
            if (sz ? i > 1 : i > 3)
                BADOPS;
            *c->out = v->b2 | arr_q(a) << 30 | sz << 22 |
                      (sz ? i << 11 : (i >> 1) << 11 | (i & 1) << 21) |
                      reg_number(&o[2]) << 16 | reg_number(&o[1]) << 5 |
                      reg_number(&o[0]);
            return 0;
        }
        if (iszero(&o[2]) && v->b3) {
            *c->out = v->b3 | arr_q(a) << 30 | sz << 22 |
                      reg_number(&o[1]) << 5 | reg_number(&o[0]);
            return 0;
        }
        if (!isvec(&o[2]) || o[2].arr != a || !v->base)
            return 1;
        *c->out = v->base | arr_q(a) << 30 | sz << 22 |
                  reg_number(&o[2]) << 16 | reg_number(&o[1]) << 5 |
                  reg_number(&o[0]);
        return 0;
    }
    case VsMisc:
    case VsCmz: {
        if (c->n != (v->sub == VsCmz ? 3 : 2) || !isvec(&o[0]) ||
            !isvec(&o[1]) || o[1].arr != o[0].arr)
            return 1;
        if (v->sub == VsCmz && !iszero(&o[2]))
            return 1;
        int sz = arr_size(o[0].arr);
        if (sz == 3 && !arr_q(o[0].arr))
            BADOPS;
        *c->out = v->base | arr_q(o[0].arr) << 30 |
                  static_cast<uint32_t>(sz) << 22 | reg_number(&o[1]) << 5 |
                  reg_number(&o[0]);
        return 0;
    }
    case VsFmisc: {
        if (c->n != 2 || !isvec(&o[0]) || !isvec(&o[1]) || o[1].arr != o[0].arr)
            return 1;
        unsigned a = o[0].arr;
        if (a == A644h || a == A648h) { /* FP16: bits 22..17 = 111100 */
            *c->out = (v->base & ~(0x3fu << 17)) | 0x3cu << 17 |
                      arr_q(a) << 30 | reg_number(&o[1]) << 5 |
                      reg_number(&o[0]);
            return 0;
        }
        if (a != A642s && a != A644s && a != A642d)
            BADOPS;
        *c->out = v->base | arr_q(a) << 30 |
                  static_cast<uint32_t>(a == A642d) << 22 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    case VsLong: { /* Vd wide; Vn narrow (wide for the w forms), Vm narrow */
        if (c->n == 3 && isvec(&o[0]) && isvec(&o[1]) &&
            o[2].kind == A64oVelem && v->b2) {
            /* by element (smull Vd.2d, Vn.2s, Vm.s[i]): H (v0-v15) or S lanes */
            unsigned na = o[1].arr, i = o[2].idx, r = o[2].reg;
            int sz = arr_size(na);
            if (arr_q(na) != static_cast<unsigned>(q2) ||
                arr_wide(na) != static_cast<int>(o[0].arr) ||
                o[2].arr != A64Elb + sz)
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
                       reg_number(&o[1]) << 5 | reg_number(&o[0]);
            return 0;
        }
        if (c->n != 3 || !isvec(&o[0]) || !isvec(&o[1]) || !isvec(&o[2]))
            return 1;
        unsigned na = o[2].arr;
        if (arr_q(na) != static_cast<unsigned>(q2) ||
            arr_wide(na) != static_cast<int>(o[0].arr))
            BADOPS;
        if ((v->fl & VfWide) ? o[1].arr != o[0].arr : o[1].arr != na)
            BADOPS;
        *c->out = v->base | static_cast<uint32_t>(arr_size(na)) << 22 |
                  reg_number(&o[2]) << 16 | reg_number(&o[1]) << 5 |
                  reg_number(&o[0]);
        return 0;
    }
    case VsShll: { /* sshll Vd.wide, Vn.narrow, #sh ; sxtl = #0 */
        int ext = v->name[1] == 'x';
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
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    case VsXtn:
    case VsShrn: { /* Vd.narrow, Vn.wide [, #sh] */
        if (c->n != (v->sub == VsShrn ? 3 : 2) || !isvec(&o[0]) ||
            !isvec(&o[1]))
            return 1;
        unsigned na = o[0].arr;
        if (arr_q(na) != static_cast<unsigned>(q2) ||
            arr_wide(na) != static_cast<int>(o[1].arr))
            BADOPS;
        if (v->sub == VsXtn) {
            *c->out = v->base | static_cast<uint32_t>(arr_size(na)) << 22 |
                      reg_number(&o[1]) << 5 | reg_number(&o[0]);
            return 0;
        }
        if (!iscimm(&o[2]))
            BADOPS;
        unsigned es = 8u << arr_size(na);
        int64_t sh = o[2].imm;
        if (sh < 1 || sh > static_cast<int64_t>(es))
            FAIL("immediate out of range");
        *c->out = v->base | (2 * es - static_cast<unsigned>(sh)) << 16 |
                  reg_number(&o[1]) << 5 | reg_number(&o[0]);
        return 0;
    }
    case VsFmov: { /* fmov Vd.2s|4s|2d, #imm */
        if (c->n != 2 || !isvec(&o[0]) ||
            (o[1].kind != A64oFimm && !(isimm(&o[1]) && !o[1].hassym)))
            return 1;
        unsigned a = o[0].arr, imm8 = 0;
        if (a != A642s && a != A644s && a != A642d)
            BADOPS;
        double d = 0.0;
        if (o[1].kind == A64oFimm) {
            d = o[1].fimm;
        } else {
            d = static_cast<double>(o[1].imm);
        }
        if (fp_imm8(d, &imm8))
            FAIL("expected compatible register or floating-point constant");
        *c->out = v->base | arr_q(a) << 30 |
                  static_cast<uint32_t>(a == A642d) << 29 | (imm8 >> 5) << 16 |
                  (imm8 & 31) << 5 | reg_number(&o[0]);
        return 0;
    }
    }
    return 1;
}

/* ---------------------------------------------------------------- dispatch */

int a64_asm(const char *mn, size_t n, const A64Op *op, int nop, uint32_t *out,
            A64Fix *fix, const char **err)
{
    Ctx c = {.op = op, .n = nop, .out = out, .fix = fix, .err = err, .mn = mn};
    fix->type = 0;
    *err = nullptr;
    const Mn *m = lookup(mn, n);
    /* none of the table's names is a b.cond, an LSUI form or an atomic,
	 * except the exclusives, which k_atomic encodes */
    if (!m || m->k == KLdx || m->k == KStx) {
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
        int r = 0;
        if (k_atomic(&c, mn, n, &r))
            return r;
        if (k_lsui(&c, mn, n, &r))
            return r;
    }
    if (as::sve_insn(mn, n, op, nop)) {
        int r = as::k_sve(&c, mn, n);
        if (r != 1)
            return r;
    }
    if (nop == 2 && op[0].kind == A64oVreg && op[1].kind == A64oVreg &&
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
            int sz = 0;
            if (d == A642d) {
                sz = 1;
            } else if (d == A644s) {
                sz = 0;
            } else {
                sz = -1;
            }
            unsigned want = 0;
            if (sz) {
                if (two) {
                    want = A644s;
                } else {
                    want = A642s;
                }
            } else if (two) {
                want = A648h;
            } else {
                want = A644h;
            }
            if (sz < 0 || w != want || (len == 6 && !sz)) {
                *err = "invalid operand for instruction";
                return -1;
            }
            uint32_t b = 0;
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
    if (nop == 2 && op[0].kind == A64oReg && op[1].kind == A64oVreg && n >= 5 &&
        mn[0] == 'f' && mn[n - 1] == 'p') {
        /* faddp/fmaxp/fminp/fmaxnmp/fminnmp Vd, Vn.2T (scalar pairwise) */
        static const struct {
            const char *n;
            uint32_t b;
        } fp[] = {{.n = "faddp", .b = 0x7e30d800},
                  {.n = "fmaxp", .b = 0x7e30f800},
                  {.n = "fminp", .b = 0x7eb0f800},
                  {.n = "fmaxnmp", .b = 0x7e30c800},
                  {.n = "fminnmp", .b = 0x7eb0c800}};
        for (auto entry : fp)
            if (strlen(entry.n) == n && !memcmp(entry.n, mn, n)) {
                unsigned cl = op[0].cls, a = op[1].arr;
                uint32_t b = entry.b;
                if (cl == A64S && a == A642s)
                    ;
                else if (cl == A64D && a == A642d)
                    b |= 1u << 22;
                else {
                    *err = "invalid operand for instruction";
                    return -1;
                }
                *out = b | static_cast<uint32_t>(op[1].reg) << 5 | op[0].reg;
                return 0;
            }
    }
    if (nop == 3 && op[0].kind == A64oReg && op[2].kind == A64oVelem &&
        n >= 4 && mn[0] == 'f' && (op[0].cls == A64S || op[0].cls == A64D) &&
        op[1].kind == A64oReg && op[1].cls == op[0].cls) {
        /* fmul/fmla/fmls/fmulx Sd|Dd, Sn|Dn, Vm.T[i] */
        uint32_t b = 0;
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
            int d = op[0].cls == A64D;
            unsigned i = op[2].idx;
            if (op[2].arr != (d ? A64Eld : A64Els) || i > (d ? 1u : 3u)) {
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
    if (nop == 3 && op[0].kind == A64oVreg && n >= 4 &&
        !memcmp(mn + n - 3, "dot", 3) &&
        (n == 4 ? mn[0] == 's' || mn[0] == 'u'
                : n == 5 && !memcmp(mn, "usdot", 5))) {
        /* sdot/udot/usdot Vd.2s|4s, Vn.8b|16b, Vm.8b|16b */
        int q = op[0].arr == A644s;
        if (!(q || op[0].arr == A642s) || op[1].kind != A64oVreg ||
            op[2].kind != A64oVreg || op[1].arr != (q ? A6416b : A648b) ||
            op[2].arr != op[1].arr) {
            *err = "invalid operand for instruction";
            return -1;
        }
        uint32_t b = 0;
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
    if (nop && op[0].kind == A64oVreg) {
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
    case KAddsub:
        return k_addsub(&c, m);
    case KCmp:
        return k_cmp(&c, m);
    case KNeg:
        return k_neg(&c, m);
    case KLogic:
        return k_logic(&c, m);
    case KTst:
        return k_tst(&c, m);
    case KMov:
        return k_mov(&c, m);
    case KMovw:
        return k_movw(&c, m);
    case KShift:
        return k_shift(&c, m);
    case KBfx:
        return k_bfx(&c, m);
    case KBfm:
        return k_bfm(&c, m);
    case KBfi:
        return k_bfi(&c, m);
    case KExtr:
        return k_extr(&c, m);
    case KAdr:
        return k_adr(&c, m);
    case KindB:
        return k_b(&c, m);
    case KCbz:
        return k_cbz(&c, m);
    case KTbz:
        return k_tbz(&c, m);
    case KBr:
        return k_br(&c, m);
    case KRet:
        return k_ret(&c, m);
    case KLdst:
        return k_ldst(&c, m);
    case KLdstu:
        return k_ldstu(&c, m);
    case KLdstt:
        return k_ldstt(&c, m);
    case KLdp:
        return k_ldp(&c, m);
    case KLdx:
        return k_ldx(&c, m);
    case KStx:
        return k_stx(&c, m);
    case KPrfm:
        return k_prfm(&c, m);
    case KFixed:
        return k_fixed(&c, m);
    case KHint:
        return k_hint(&c, m);
    case KBti:
        return k_bti(&c, m);
    case KExc:
        return k_exc(&c, m);
    case KBarrier:
        return k_barrier(&c, m);
    case KMsr:
        return k_msr(&c, m);
    case KMrs:
        return k_mrs(&c, m);
    case KDc:
        return k_dc(&c, m);
    case KIc:
        return k_ic(&c, m);
    case KTlbi:
        return k_tlbi(&c, m);
    case KSys:
        return k_sys(&c, m);
    case KCsel:
        return k_csel(&c, m);
    case KCset:
        return k_cset(&c, m);
    case KCneg:
        return k_cneg(&c, m);
    case KCcmp:
        return k_ccmp(&c, m);
    case KDp1:
        return k_dp1(&c, m);
    case KDp2:
        return k_dp2(&c, m);
    case KMul:
        return k_mul(&c, m);
    case KIalias:
        return k_ialias(&c, m);
    case KPac:
        return k_pac(&c, m);
    case KCrc:
        return k_crc(&c, m);
    case KVld1:
        return k_vld1(&c, m);
    case KVrev:
        return k_vrev(&c, m);
    case KDup:
        return k_dup(&c, m);
    case KExt:
        return k_ext(&c, m);
    case KMovi:
        return k_movi(&c, m);
    case KVshift:
        return k_vshift(&c, m);
    case KVperm:
        return k_vperm(&c, m);
    case KPmull:
        return k_pmull(&c, m);
    case KFmov:
        return k_fmov(&c, m);
    case KFp:
        return k_fp(&c, m);
    case KSha3:
        return k_sha3(&c, m);
    case KSha2:
        return k_sha2(&c, m);
    case KCpy:
        return k_cpy(&c, m);
    case KSet:
        return k_set(&c, m);
    case KUmov:
        return k_umov(&c, m);
    case KAt:
        return k_at(&c, m);
    case KRdvl:
        return k_rdvl(&c, m);
    case KPreg:
        return k_preg(&c, m);
    case KV2:
        return k_v2(&c, m);
    case KV3:
        return k_v3(&c, m);
    case KTbl:
        return k_tbl(&c, m);
    case KSha512:
        return k_sha512(&c, m);
    case KLdrRep:
        return k_ldr_rep(&c, m);
    case KIns:
        return k_ins(&c, m);
    case KMte:
        return k_mte(&c, m);
    case KMtem:
        return k_mtem(&c, m);
    case KVnot:
        return k_vnot(&c, m);
    case KSmov:
        return k_smov(&c, m);
    case KAcross:
        return k_across(&c, m);
    case KVmisc:
        return k_vmisc(&c, m);
    case KAddp:
        return k_addp(&c, m);
    }
    *err = "internal: unhandled class";
    return -1;
}

/* The emitter's inline encoders (a64.h) against llvm-mc's encodings of the
   same instructions. */
static_assert(a64_movz(1, 0, 1, 0) == 0xd2800020); /* mov x0, #1 */
static_assert(a64_movn(0, 3, 0x1234, 1) ==
              0x12a24683); /* movn w3, #0x1234, lsl #16 */
static_assert(a64_movk(1, 2, 0xbeef, 3) ==
              0xf2f7dde2); /* movk x2, #0xbeef, lsl #48 */
static_assert(a64_addsub_imm(1, 0, 0, 0, 1, 16, 0) ==
              0x91004020); /* add x0, x1, #16 */
static_assert(a64_addsub_imm(0, 1, 1, 2, 3, 1, 1) ==
              0x71400462); /* subs w2, w3, #1, lsl #12 */
static_assert(a64_addsub_reg(1, 0, 0, 0, 1, 2, 0, 3) ==
              0x8b020c20); /* add x0, x1, x2, lsl #3 */
static_assert(a64_logic_reg(1, 1, 0, 0, A64_ZR, 1, 0, 0) ==
              0xaa0103e0); /* mov x0, x1 */
static_assert(a64_logic_reg(0, 0, 1, 4, 5, 6, 1, 2) ==
              0x0a6608a4); /* bic w4, w5, w6, lsr #2 */
static_assert(a64_logic_imm(1, 0, 0, 1, 0x1007) ==
              0x92401c20); /* and x0, x1, #0xff */
static_assert(a64_bfm(1, 2, 0, 1, 4, 7) ==
              0xd3441c20); /* ubfx x0, x1, #4, #4 */
static_assert(a64_madd(1, 0, 0, 1, 2, 3) ==
              0x9b020c20); /* madd x0, x1, x2, x3 */
static_assert(a64_madd(0, 1, 0, 1, 2, 3) ==
              0x1b028c20);                           /* msub w0, w1, w2, w3 */
static_assert(a64_dp2(1, 3, 0, 1, 2) == 0x9ac20c20); /* sdiv x0, x1, x2 */
static_assert(a64_dp2(0, 8, 3, 4, 5) == 0x1ac52083); /* lsl w3, w4, w5 */
static_assert(a64_csel(0, 0, 1, 0, A64_ZR, A64_ZR, 1) ==
              0x1a9f17e0); /* cset w0, eq */
static_assert(a64_csel(1, 1, 1, 1, 2, 3, 11) ==
              0xda83b441); /* csneg x1, x2, x3, lt */
static_assert(a64_ldst_uoff(3, 0, 1, 0, 1, 1) ==
              0xf9400420); /* ldr x0, [x1, #8] */
static_assert(a64_ldst_uoff(0, 0, 0, 2, 3, 4095) ==
              0x393ffc62); /* strb w2, [x3, #4095] */
static_assert(a64_ldst_imm9(2, 0, 1, 0, 0, 1, -4) ==
              0xb85fc020); /* ldur w0, [x1, #-4] */
static_assert(a64_ldst_imm9(3, 0, 0, 3, 0, A64_SP, -16) ==
              0xf81f0fe0); /* str x0, [sp, #-16]! */
static_assert(a64_ldstp(2, 0, 1, 1, 29, 30, A64_SP, 2) ==
              0xa8c17bfd); /* ldp x29, x30, [sp], #16 */
static_assert(a64_ldstp(2, 0, 3, 0, 29, 30, A64_SP, -4) ==
              0xa9be7bfd); /* stp x29, x30, [sp, #-32]! */
static_assert(a64_b(8) == 0x14000002);
static_assert(a64_bl(-4) == 0x97ffffff);
static_assert(a64_bcond(1, 12) == 0x54000061);      /* b.ne #12 */
static_assert(a64_cbz(1, 1, 3, -8) == 0xb5ffffc3);  /* cbnz x3, #-8 */
static_assert(a64_tbz(0, 1, 3, 16) == 0x36180081);  /* tbz w1, #3, #16 */
static_assert(a64_tbz(1, 1, 40, -4) == 0xb747ffe1); /* tbnz x1, #40, #-4 */
static_assert(a64_br(16) == 0xd61f0200);
static_assert(a64_blr(8) == 0xd63f0100);
static_assert(a64_ret(30) == 0xd65f03c0);
static_assert(a64_adr(0, 5) == 0x30000020);
static_assert(a64_adrp(0, 1) == 0xb0000000); /* adrp x0, one page on */
