/*
 * The WebAssembly assembler (PLAN-wasm.md, W5): LLVM's wasm `.s` syntax, the
 * subset vcc's wasm code generator writes plus what hand-written files
 * commonly use, to a relocatable wasm object (tool-conventions Linking.md),
 * laid out as LLVM's WasmObjectWriter does so that the bytes match clang's
 * for the same text.
 *
 * as.c parses and encodes instructions into the model below;
 * platform/wasm/wasm.cpp lays the model out as an object.
 */
#ifndef VCC_WAS_H
#define VCC_WAS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "common/buffer.h"
#include "arch/wasm/as/wasmas.h"

/* ---------------- the model (as.c -> wasm.c) ---------------- */

enum {
    WvI32 = 0x7f,
    WvI64 = 0x7e,
    WvF32 = 0x7d,
    WvF64 = 0x7c,
    WvFuncref = 0x70
};

/* symbol kinds (Linking.md) */
enum {
    WsFunction = 0,
    WsData = 1,
    WsGlobal = 2,
    WsSection = 3,
    WsTag = 4,
    WsTable = 5,
    WsNone = 255
};

/* symbol flags */
enum {
    WfWeak = 0x1,
    WfLocal = 0x2,
    WfHidden = 0x4,
    WfUndefined = 0x10,
    WfExported = 0x20,
    WfExplicitName = 0x40,
    WfNoStrip = 0x80,
    WfTls = 0x100,
    WfAbsolute = 0x200,
};

/* relocation types */
enum {
    RFunctionIndexLeb = 0,
    RTableIndexSleb = 1,
    RTableIndexI32 = 2,
    RMemoryAddrLeb = 3,
    RMemoryAddrSleb = 4,
    RMemoryAddrI32 = 5,
    RTypeIndexLeb = 6,
    RGlobalIndexLeb = 7,
    RTagIndexLeb = 10,
    RMemoryAddrLeb64 = 14,
    RMemoryAddrSleb64 = 15,
    RMemoryAddrI64 = 16,
    RTableIndexSleb64 = 18,
    RTableIndexI64 = 19,
    RTableNumberLeb = 20,
    /* resolved when laid out: a symbol's address, or its table slot if it is a function */
    RAddrSleb64 = 100,
    RAddrSleb,
    RAddrI64,
    RAddrI32,
};

/* a signature: params then results, valtype bytes */
typedef struct Wsig {
    uint16_t np, nr;
    uint8_t t[1020];
} Wsig;

typedef struct Wrel {
    uint8_t type;
    uint32_t off; /* in the function body / segment */
    uint32_t sym; /* symbol, or for R_TYPE_INDEX_LEB a signature */
    int64_t addend;
} Wrel;

typedef struct Wsym {
    char *name;
    uint32_t nlen;
    uint8_t kind; /* WS_*, WS_NONE until known */
    bool global, weak, hidden, defined, reg, used_reloc, temp;
    bool set;      /* defined by .set (clang: exported, no-strip) */
    bool nostrip;  /* .no_dead_strip: no-strip, exported */
    int32_t sig;   /* signature (.functype), -1 none */
    int32_t alias; /* `a = b`: b, -1 none */
    int32_t seg;   /* data: segment; function: its wfunc; -1 */
    uint64_t off, size;
    uint8_t gtype; /* global: valtype, mutability */
    bool gmut;
    /* layout (wasm.c) */
    uint32_t index;  /* function / global / table index */
    uint32_t symidx; /* in the symbol table */
    uint32_t elem;   /* table slot, 0 none */
    bool in_symtab;
} Wsym;

typedef struct Wseg {
    char *name;
    uint32_t p2align;
    uint32_t flags;
    vbuffer data;
    Wrel *rel;
    uint32_t nrel, crel;
    uint64_t vaddr; /* layout */
} Wseg;

typedef struct Wfunc {
    uint32_t sym;
    int32_t sig;
    vbuffer locals; /* valtype per local */
    vbuffer body;   /* instructions, the final end included */
    Wrel *rel;
    uint32_t nrel, crel;
    bool done;
} Wfunc;

struct Winit {
    uint32_t prio, sym;
};
typedef struct Wmod {
    Wsym *sym;
    uint32_t nsym, csym;
    uint32_t *ht; /* name hash -> sym + 1 */
    uint32_t htcap;
    uint32_t *reg; /* symbols in registration order */
    uint32_t nreg, creg;
    uint32_t *ci_at,
        *ci_sig; /* call_indirect signatures: registered after reg[0 .. at) */
    uint32_t nci, cci, cci2;
    Wsig *sig;
    uint32_t nsig, csig;
    Wseg *seg;
    uint32_t nseg, cseg;
    Wseg *cust; /* custom sections (.custom_section.NAME): bytes only */
    uint32_t ncust, ccust;
    struct Winit *init; /* .init_array entries: the init functions */
    uint32_t ninit, cinit;
    Wfunc *fn;
    uint32_t nfn, cfn;
    char *err;
    size_t errcap;
    uint32_t line;
    bool w32; /* wasm32: 32-bit memory and addresses */
} Wmod;

/* platform/wasm/wasm.cpp */
int wasm_write(Wmod *m, vbuffer *out);

/* as.c, shared with wasm.c */
int was_error(Wmod *m, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
uint32_t was_sig_intern(Wmod *m, const Wsig *s);
uint32_t was_sym(Wmod *m, const char *s, size_t n); /* find or create */
void was_reg(Wmod *m, uint32_t s); /* register (the symbol order) */

#endif
