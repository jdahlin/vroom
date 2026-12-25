#ifndef VCC_FRONTEND_AST_H
#define VCC_FRONTEND_AST_H
/*
 * The AST that code generation reads, shared by the C front end
 * (frontend/c/).
 *
 * The record types (ctype, field, tag, sym, node and their enumerators) are
 * in frontend/c/cc.h; here are the side tables and struct ast, the tables
 * and the few TU-wide values codegen/ and arch/<cpu>/codegen/ read.  A
 * front end owns a struct ast and fills it; the C front end embeds it as the
 * first member of struct cc (ccint.h), which the layout measurement
 * of 2026-11 requires: the per-node tables first, o
 * next to ty, under 504 bytes in all.
 */
#include "common/hash-table.h"
#include "common/int128.h"
#include <stddef.h>
#include "frontend/c/cc.h"
#include "common/span.h"

using I128 = common::Int128;
using U128 = common::UInt128;

struct Cstr {      /* a string literal */
    const char *s; /* bytes, element size each, zero terminated */
    uint32_t n;    /* elements, terminator included */
    uint8_t esz;   /* element size: 1, 2, 4 */
    uint8_t kind;  /* LEX_TOKEN_STRING / LEX_TOKEN_WIDE_STRING / ... */
};

struct Label {
    uint32_t name, loc;
    uint32_t defined; /* node of the AST_NODE_LABEL, 0 if only referenced */
    uint32_t shadow;  /* __label__ scoping */
    uint32_t depth;
    uint8_t local; /* declared with __label__ */
    uint8_t addr_taken;
};

namespace cc
{
/* a table's memory from the translation unit's heap, never given back */
struct HeapTableAllocator {
    cc::Context *context;
    void *allocate(size_t bytes) const;
    void *allocate_zeroed(size_t bytes) const;
    static void release(void *)
    {
    }
};
using HeapIndex =
    common::BasicHashIndex<common::IndexSlot, cc::HeapTableAllocator>;
} // namespace cc

/* Call-site restrictions kept with declaration attributes, including redeclarations. */
enum {
    CcAttributeFlagTailReturnsTwice = 1u << 0,
    CcAttributeFlagTailDisable = 1u << 1,
    CcAttributeFlagTailNotCalled = 1u << 2,
    CcAttributeFlagOptnone = 1u
        << 3, /* currently prevents the new sibling-call transformation */
    CcAttributeFlagNodebug = 1u
        << 4, /* clang's nodebug (AstSymbolFlagNodebug) */
    CcAttributeFlagRetain = 1u
        << 5, /* ELF: in a section of its own, SHF_GNU_RETAIN */
};

/*
 * [ext:gnu_attributes] The conventions in which the callee keeps registers a caller of the C
 * convention loses: preserve_most all integer argument and temporary registers but the ones the
 * result is in (x86-64: not r11; arm64: x9-x15), preserve_all the vector registers too (x86-64:
 * the xmm or ymm registers; arm64: q8-q31).  Arguments and results are the C convention's, so only
 * the function's definition differs: a caller that expects less is correct.
 */
enum {
    AstPreserveNothing,
    AstPreserveMost,
    AstPreserveAll,
};
using AstPreserve = uint8_t; /* an AST_PRESERVE_* (C has no enum base) */

/* a catch scope's handler type that is a filter (attrs::catch_list) */
constexpr uint32_t AST_CATCH_FILTER = 0x80000000u;

struct Attrs { /* the attributes of one declaration */
    X86Features x86_features;
    uint32_t x86_target; /* effective function target features are present */
    uint32_t aligned;    /* bytes; 0: none */
    uint32_t section, alias, asmname; /* string index + 1, 0: none */
    uint32_t
        comdat; /* string index + 1: the COMDAT group's signature when not the symbol's own name (C++'s C5/D5), 0: none */
    uint32_t cleanup; /* sym */
    uint32_t catch_list,
        catch_count; /* a catch scope (try block): lists[catch_list] the exception variable, then catch_count (type symbol or 0, label) pairs; cleanup is then that variable (never called).  A type with AST_CATCH_FILTER set is a filter (a dynamic exception specification): lists[type & ~AST_CATCH_FILTER] its type count, then the _ZTI symbols */
    uint32_t mode;   /* 0, or the integer type kind from mode() */
    uint32_t vecsize; /* vector_size(n) bytes, 0: none */
    uint32_t extvec;  /* ext_vector_type(n) elements, 0: none */
    uint32_t depr;    /* deprecated: the attribute name's location, 0: none */
    uint32_t deprmsg; /* deprecated("msg"): string index + 1, 0: none */
    uint32_t wur;     /* 1: warn_unused_result, 2: [[nodiscard]] */
    uint32_t
        nonnull; /* nonnull: bit 0 all pointer parameters, bit i parameter i (1-based) */
    uint32_t
        fmt; /* format(printf, i, j): 1 << 16 | i << 8 | j, 0: none or not printf */
    uint32_t
        ifunc; /* ifunc("resolver"): alias is the resolver, an STT_GNU_IFUNC symbol */
    uint32_t counted_by;  /* identifier id */
    uint32_t errmsg;      /* error("..."): string index + 1, 0: none */
    uint32_t interrupt;   /* x86 interrupt calling convention */
    AstPreserve preserve; /* clang's preserve_most and preserve_all */
    uint32_t ms_struct; /* Microsoft record layout: the attribute's location */
    uint32_t
        gcc_struct; /* gcc_struct: GCC's record layout even under -mms-bitfields; its location */
    uint32_t
        fnabi; /* x86-64 ms_abi / sysv_abi as written (CC_FNABI_MS, CC_FNABI_SYSV), 0: none;
				   declare() puts it on the function type (cc_func_abi) */
    uint32_t fnabi_loc;
    uint32_t
        dll; /* Windows: CC_DLLIMPORT or CC_DLLEXPORT (sym_attrs(c, s)->dll), 0: neither */
    uint32_t tlsloc; /* tls_model attribute location */
    uint32_t visibility;
    uint32_t flags;    /* AF_* declaration/call restrictions */
    uint32_t musttail; /* a statement's musttail: the attribute's location */
    uint8_t packed, transparent, used, unused, weak, noreturn, constructor,
        destructor;
    uint8_t nonstring, may_alias, cold, gnu_inline, always_inline, noinline,
        ainline, error_fn;
    uint8_t overloadable, noinstr;
    uint8_t pure; /* 1: pure, 2: const (-Wunused-value) */
    uint8_t
        unavail; /* unavailable("msg"): depr/deprmsg say where and why, uses are errors */
    uint8_t fmtarg; /* format_arg(i) */
    uint8_t
        enable_if; /* how many enable_if(...) attributes: clang prefers the overload with more (glibc's fortify) */
    uint16_t prio; /* constructor(N)/destructor(N), 0: none (65535) */
    uint8_t tlsmodel; /* tls_model(): VCC_TLS_*, 0: none */
    uint32_t
        debug_name; /* string index: C++'s source identifier, for -g (0: none) */
    uint8_t debug_kind;   /* AST_DEBUG_*: a reference, for -g */
    uint32_t debug_scope; /* string index: the namespaces around it, for -g */
    uint32_t debug_type;  /* the type -g says in place of C's (0: C's) */
    uint32_t debug_class; /* a class's member: the class's struct, for -g */
    uint32_t debug_owner; /* a static local: its function's symbol, for -g */
    uint32_t
        emit_owner; /* a symbol emitted only with this function's (a static local, its guard) */
};

struct AstAsmOperand {
    uint32_t name;       /* [name] id, 0 */
    uint32_t constraint; /* string index */
    uint32_t expr;       /* node; 0 for a front end that gives only the type */
    uint32_t type;       /* the operand's type when expr is 0 */
};

struct AstAsmStatement {
    uint32_t tmpl; /* string index */
    uint32_t nout, nin, nclob, nlabel;
    AstAsmOperand *ops; /* outputs then inputs */
    uint32_t *clob;     /* string indices */
    uint32_t *labels;   /* label indices */
    uint8_t vol, go, inl, extended;

    /* the nlabel elements at labels */
    auto labels_range() const
    {
        return common::vspan(labels, nlabel);
    }

    /* the nclob elements at clob */
    auto clobbers_range() const
    {
        return common::vspan(clob, nclob);
    }
};

/*
 * The types of a unit: what a back end needs to ask a type's size, layout and
 * members (codegen_type_*), apart from the nodes and symbols.
 */
namespace cc
{
struct AstTypeTable {
    cc::Ctype *ty;
    uint32_t nty;
    cc::AstQualifiedType *params;
    uint32_t nparams;
    cc::Tag *tags;
    uint32_t ntag;
};
} // namespace cc

/*
 * The fields, in this order (the measurement's): the per-node tables first.
 * A macro so that struct cc can hold them both as a named member (c->ast)
 * and as an anonymous one (c->syms) with one layout.
 */
#define AST_FIELDS                                                                                \
    pp::Context *p{}; /* diagnostics */                                                           \
    const cc::Options *o{};                                                                       \
    cc::AstTypeTable                                                                              \
        types{}; /* the types, their parameter lists and the records */                           \
    cc::Sym *syms{};                                                                              \
    uint32_t nsym{};                                                                              \
    cc::Node *nodes{};                                                                            \
    uint32_t nnode{};                                                                             \
    uint32_t *lists{};                                                                            \
    uint32_t nlist{};                                                                             \
    I128 *ipool{};                                                                                \
    uint32_t nipool{};                                                                            \
    double *                                                                                      \
        fpool{}; /* a 16-byte long double: its double, then its binary128 bits in the next two */ \
    uint32_t nfpool{};                                                                            \
    Cstr *strs{};                                                                                 \
    uint32_t nstr{};                                                                              \
    cc::HeapIndex                                                                                 \
        string_index; /* the literals of ast_builder_string_data by content */                    \
    Label *labels{};                                                                              \
    uint32_t nlabel{};                                                                            \
    Attrs *attr{};                                                                                \
    uint32_t nattr{};                                                                             \
    AstAsmStatement *asms{};                                                                      \
    uint32_t nasm{};                                                                              \
    cc::AstQualifiedType t_size{}, t_ptrdiff{}, t_wchar{}, t_char16{},                            \
        t_char32{}, t_valist{}; /* the TU's builtin types */                                      \
    uint32_t ntoplevel{};                                                                         \
    uint32_t *toplevel{}; /* file-scope syms in declaration order */                              \
    uint32_t                                                                                      \
        *tlasm{}; /* file-scope asm("...") statements (AST_NODE_ASM nodes) */                     \
    uint32_t ntlasm{};                                                                            \
    cc::UnitSymbol                                                                                \
        *usyms{}; /* the unit symbol table (0: the unit's are c->syms) */                         \
    uint32_t nusym{};

struct Ast {
    AST_FIELDS
};
#endif
