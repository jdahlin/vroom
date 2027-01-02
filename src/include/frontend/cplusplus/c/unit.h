#ifndef VCC_FRONTEND_C_UNIT_H
#define VCC_FRONTEND_C_UNIT_H
/*
 * A translation unit as code generation is given it, by the C front end or by one that
 * builds its AST through frontend/cplusplus/c/ast-builder.h: the AST, what goes with it, and the
 * questions the C front end answers about its nodes.  The parser's own state is
 * frontend/cplusplus/c/internal.cppm, which only the C front end includes.
 */
#include <array>
#include <setjmp.h>
#include <stdint.h>
#include <string_view>
#include "frontend/ast.h"
#include "frontend/cplusplus/c/builtin-ids.h"
#include "frontend/cplusplus/c/cc.h"
namespace codegen::gen
{
class PrebuiltFunctions;
struct NamedBlocks;
} // namespace codegen::gen
namespace vir
{
struct Function;
enum class Target : uint32_t;
} // namespace vir

namespace cc
{

/* -Wpsabi: where a site with a vector over 16 bytes is written.  C notes a
   definition's result; C++'s lowering, whose AST has no locations, notes
   every site (frontend/cplusplus/c/ast-builder.h). */
struct PsabiSite {
    PsabiSiteKind kind;
    uint32_t key, loc;
    /* a direct call site (key: the caller): the callee (0: not a named
       function), the type that needs the feature and whether it is the
       result */
    uint32_t callee, type, result;
    PsabiSite *next;
};
/* -Wframe-larger-than=: a function's frame in bytes, and whether the code
   written has the function (one inlined everywhere is dropped again) */
struct FrameSize {
    uint64_t bytes;
    bool emitted;
};
/* where C++'s warning of the frame of a symbol is, in pp's terms, and the
   function's name in it (ast_builder_frame_site) */
struct FrameSite {
    uint32_t symbol, location;
    const char *name;
    FrameSite *next;
};
/* the AST is its base, so first: the per-node tables stay in reach of a scaled
   load and of ldp */
/* why a function of C's was not made */
struct FunctionProblem {
    uint32_t location = 0;
    /* an error of the program's, and the text is all of it; else the text names what vcc has no code for */
    bool is_error = false;
    std::array<char, 256> text{};
};

struct Unit : Ast {
    uint32_t
        eh_resume_sym{}; /* C++ with exceptions: _Unwind_Resume, what a landing pad ends with (0: none yet) */
    uint32_t eh_end_catch_sym{}, eh_begin_catch_sym{},
        eh_terminate_sym{}; /* ... __cxa_begin_catch (C: 0), std::terminate (C: abort): a cleanup that throws terminates */
    const char *
        eh_personality{}; /* __gxx_personality_v0 or C's __gcc_personality_v0 (0: no exceptions in the TU) */
    uint32_t eh_personality_sym{}; /* ... as a symbol (VIR's personality) */
    /* functions a front end built as VIR: the code
       generator compiles them in place of their symbols' bodies */
    codegen::gen::PrebuiltFunctions *prebuilt_functions{};
    /* C's lowering: makes the function of a symbol with a body, or says what of it has no code.  Called by the
       threads that generate code */
    bool (*build_function)(Unit *unit, uint32_t symbol, vir::Target target,
                           vir::Function *built,
                           codegen::gen::NamedBlocks *named,
                           FunctionProblem *problem){};
    /* the AST was made by another front end (ast_builder_open): it has no source
       locations and no typedef names */
    bool from_ast_builder{};
    /* prebuilt_functions has every function of C's that is compiled (codegen_functions_save) */
    bool has_all_functions{};
    /* a link's: a byte per symbol, whether the image being linked defines it (codegen_symbol_is_in_image) */
    common::vector<uint8_t> in_image;
    /* ... and nothing else has: the unit was read from an object of -flto */
    bool has_no_bodies{};
    /* C++'s diagnostics, for -Wpsabi (ast_builder_psabi_reporter) */
    bool (*psabi_report)(void *context, uint32_t location, const char *text){};
    void *psabi_context{};
    /* -g with C++: its source locations, which the nodes hold in place of
       pp's (ast_builder_location_describer) */
    bool (*describe_location)(void *context, uint32_t location,
                              const char **name, uint32_t *line,
                              uint32_t *column){};
    void *describe_location_context{};
    PsabiSite *psabi_sites{};
    FrameSite *frame_sites{}; /* newest first */
    /* per symbol, while code is generated; null without the option */
    FrameSize *frame_sizes{};
    /* may_alias attributes parsed so far: the type does not keep the attribute, so a
       TU with one has no type-based aliasing (codegen/walk, walk_alias_class_t) */
    uint32_t may_alias_count{};
    /* a pragma was seen after which code reads the floating-point environment
       (pragma_reads_environment) */
    bool floating_environment{};
    int errors{};
    jmp_buf bail{}; /* where a fatal error in the unit goes */
};
static_assert(sizeof(Ast) < 504, "Ast stays within ldp's reach");

enum class ValueKind : uint8_t { None, Integer, Float, Address, Bitint };

struct Value {
    ValueKind kind;
    uint32_t big,
        nbig; /* CC_VALUE_BITINT: immutable LE32 storage words in lists */
    bool ice; /* integer constant expression (C11 6.6p6, clang's rules) */
    I128 i;   /* CC_VALUE_INTEGER; CC_VALUE_ADDRESS: byte offset */
    double f; /* CC_VALUE_FLOAT; with ld, the nearest double of q */
    U128
        q; /* CC_VALUE_FLOAT with ld: the binary128 value (16-byte long double) */
    bool ld;
    uint32_t sym, str; /* CC_VALUE_ADDRESS base: sym or string literal */
    uint32_t label;    /* CC_VALUE_ADDRESS base: &&label */
    uint32_t
        sublabel; /* CC_VALUE_ADDRESS: minus &&sublabel (GNU label difference: a constant once laid out) */
};

bool eval(Unit *unit, uint32_t n, Value *v);
bool initializer_subobject_find(Unit *unit, uint32_t n, uint32_t *init);
/* Constant object representation, little-endian bytes plus a known-bit mask. */
bool bit_cast_object_read(Unit *unit, uint32_t n, uint64_t off, unsigned len,
                          unsigned char *data, unsigned char *known);
bool builtin_object_size(Unit *unit, uint32_t pointer, unsigned mode,
                         I128 *size);
bool cc_is_signed(Unit *unit, AstQualifiedType t);
/* t as clang spells it in diagnostics (a buffer in rotation) */
const char *type_diagnostic_name(Unit *unit, AstQualifiedType t);
/* Kinds for library builtins that the emitter treats specially. Other
 * builtins retain their normal call path. */
enum class LibraryKind : uint8_t {
    Other,
    Memcpy,
    Memmove,
    Memset,
    Strcmp,
    Fabsl,
    Checked
};
LibraryKind builtin_library_kind(int64_t i);
int64_t builtin_unchecked(int64_t i);
/* the builtin of the library's function `name` of `length` characters, -1: it has none */
int64_t builtin_of_function(const char *name, size_t length);
int64_t builtin_checked_simplify(int64_t bi, int na, bool osz_const,
                                 uint64_t osz, bool len_const, uint64_t len);
const char *builtin_name_get(int64_t i);
/* of all their names, in order: an id in an object means the same to a compiler with the same */
uint64_t builtin_names_fingerprint();
const char *builtin_library_signature(const char *name, int *clang_enc);
uint32_t symbol_global_find(Unit *unit, const char *s);

/* A declaration's target state overrides the translation-unit default. */
inline X86Features x86_features_get(const Unit *c, uint32_t fn)
{
    if (fn && c->syms[fn].attrs && c->attr[c->syms[fn].attrs].x86_target)
        return c->attr[c->syms[fn].attrs].x86_features;
    if (c->o->x86_features_set)
        return c->o->x86_features;
    X86Features features = {0};
    x86_cpu_features("x86-64", &features);
    return features;
}

/*
 * x86-64: the calling convention of function type t (or of the function a pointer type points to),
 * Ms (Microsoft x64) or Sysv: the target's own unless ms_abi/sysv_abi said
 * otherwise (PLAN-win64.md WIN2).  Other targets: Default.  Any target: PreserveNone
 * where the source says preserve_none.
 */
inline FunctionAbi func_abi(const Unit *c, AstQualifiedType t)
{
    const Ctype *f = &c->types.ty[ast_type_index(t)];

    if (f->kind == AstTypeKind::Pointer)
        f = &c->types.ty[ast_type_index(f->base)];
    if (f->kind == AstTypeKind::Function && f->ext)
        return static_cast<FunctionAbi>(f->ext);
    if (!pp::target_is_x86_64(c->o->target))
        return FunctionAbi::Default;
    if (c->o->target == pp::PpWin64) {
        return FunctionAbi::Ms;
    }
    return FunctionAbi::Sysv;
}

/* x86-64: a va_list operand of type t (the va_start/va_copy/va_end argument, or va_arg's) is the
   Microsoft one (a char *: Windows' __builtin_va_list, or __builtin_ms_va_list), not System V's */
inline bool valist_is_ms(const Unit *c, AstQualifiedType t)
{
    const Ctype *p = &c->types.ty[ast_type_index(t)];

    if (!pp::target_is_x86_64(c->o->target))
        return false;
    if (p->kind ==
        AstTypeKind::
            Array) /* (System V's struct __va_list_tag[1], not decayed) */
        return false;
    return p->kind == AstTypeKind::Pointer &&
           c->types.ty[ast_type_index(p->base)].kind != AstTypeKind::Struct;
}

} // namespace cc
#endif
