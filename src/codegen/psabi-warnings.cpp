/*
 * -Wpsabi: x86-64 System V passes a 32-byte vector in AVX registers and a
 * 64-byte one in AVX-512 registers only when the feature is enabled, so code
 * compiled with and without it disagrees.  clang warns where it generates IR
 * for such a definition or direct call; this is that set, found by one walk of
 * the AST before any emitter runs, so it is the same at every -O level and for
 * both emitters, and in source order.
 *
 * As clang: a definition warns once for the result and once for the first wide
 * parameter, a call once (the first wide argument, else the result); internal
 * and always_inline functions are exempt, indirect calls are not checked.
 * Unlike clang, a call in unreachable code is still reported.
 *
 * C++'s lowered AST has no source locations: the lowering notes them
 * (ast-builder.h), a site without one is silent, and the report is C++'s.
 */
module;

#include <array>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

struct CodegenPsabi {
    cc::Unit *c;
    uint8_t *queued; /* per symbol */
    uint32_t *queue, count;
    uint32_t function; /* being walked, 0: a variable's initializer */
    int errors;
};

/* the feature a vector of type t needs to travel in registers, 0: none */
static int codegen_psabi_feature(cc::Unit *c, cc::AstQualifiedType t)
{
    if (!codegen_type_is_vector(c, t))
        return 0;
    uint64_t size = codegen_type_size(c, t);

    if (size > 32)
        return X86_FEATURE_AVX512F;
    if (size > 16)
        return X86_FEATURE_AVX;
    return 0;
}

/* where to report the site: as noted, else (C) at fallback; 0: nowhere */
static uint32_t codegen_psabi_location(cc::Unit *c, int kind, uint32_t key,
                                       uint32_t fallback)
{
    for (const struct cc::PsabiSite *r = c->psabi_sites; r; r = r->next)
        if (r->kind == static_cast<uint32_t>(kind) && r->key == key)
            return r->loc;
    if (c->from_ast_builder)
        return 0;
    return fallback;
}

/* C++'s report, the type as clang spells one without an alias */
static void codegen_psabi_report_built(CodegenPsabi *psabi, uint32_t loc,
                                       const char *what, cc::AstQualifiedType t,
                                       const char *feature)
{
    cc::Unit *c = psabi->c;
    const cc::Ctype *vector = ast_type(c, t);
    std::array<char, 238> text;

    snprintf(text.data(), sizeof text,
             "AVX vector %s of type '%s' (vector of %u '%s' values) without "
             "'%s' enabled changes the ABI",
             what, cc::type_diagnostic_name(c, t),
             static_cast<unsigned>(vector->n),
             cc::type_diagnostic_name(c, vector->base), feature);
    if (c->psabi_report(c->psabi_context, loc, text.data()))
        psabi->errors++;
}

static void codegen_psabi_report(CodegenPsabi *psabi, uint32_t loc,
                                 const char *what, cc::AstQualifiedType t,
                                 int feature)
{
    cc::Unit *c = psabi->c;
    diag::Info d = {.what = "warning",
                    .loc = loc,
                    .r = nullptr,
                    .nr = 0,
                    .fx = nullptr,
                    .nfx = 0,
                    .ms = nullptr,
                    .mlen = 0};
    const char *name = "avx";

    if (!loc)
        return;
    if (feature == X86_FEATURE_AVX512F)
        name = "avx512f";
    if (c->from_ast_builder) {
        codegen_psabi_report_built(psabi, loc, what, t, name);
        return;
    }
    if (diag::warning_level(pp::diagnostics(c->p), "psabi", true, nullptr,
                            loc) == diag::LevelError)
        psabi->errors++;
    diag::warning_report(pp::diagnostics(c->p), "psabi", true, nullptr, &d,
                         "AVX vector %s of type '%s' without '%s' enabled "
                         "changes the ABI",
                         what, cc::type_diagnostic_name(c, t), name);
}

static void codegen_psabi_definition(CodegenPsabi *psabi, uint32_t s)
{
    cc::Unit *c = psabi->c;
    const cc::Sym *y = &c->syms[s];
    X86Features have = cc::x86_features_get(c, s);

    if (y->sc == cc::AstStorageStatic)
        return;
    cc::AstQualifiedType result = ast_type(c, y->ty)->base;
    int feature = codegen_psabi_feature(c, result);

    if (feature && !x86_feature_has(have, static_cast<unsigned>(feature)))
        codegen_psabi_report(
            psabi,
            codegen_psabi_location(c, cc::AstBuilderPsabiResult, s, y->loc),
            "return", result, feature);
    SymbolInfo info = SymbolInfo::of(c, s, false);

    for (uint32_t i = 0; i < info.parameter_count(c); i++) {
        uint32_t p = info.parameter(c, i);
        const cc::Sym *parameter = &c->syms[p];

        feature = codegen_psabi_feature(c, parameter->ty);
        if (feature && !x86_feature_has(have, static_cast<unsigned>(feature))) {
            codegen_psabi_report(
                psabi,
                codegen_psabi_location(c, cc::AstBuilderPsabiParameter, p,
                                       parameter->loc),
                "argument", parameter->ty, feature);
            break;
        }
    }
}

static void codegen_psabi_call(CodegenPsabi *psabi, uint32_t n)
{
    cc::Unit *c = psabi->c;
    const cc::Node *x = ast_node(c, n);
    uint32_t reference = 0,
             callee = codegen_call_direct_callee(c, x->a, &reference);
    const cc::Node *name = ast_node(c, x->a);

    while (name->op == cc::AstNodeCast)
        name = ast_node(c, name->a);
    uint32_t loc =
        codegen_psabi_location(c, cc::AstBuilderPsabiCall, n, name->loc);

    /* an indirect call is not checked: C++ notes a site for a virtual one */
    if (!callee && !c->from_ast_builder)
        return;
    X86Features caller_has = cc::x86_features_get(c, psabi->function);
    X86Features callee_has = caller_has;

    if (callee) {
        callee = codegen_symbol_canonical(c, callee);
        if (c->syms[callee].sc == cc::AstStorageStatic ||
            (c->syms[callee].flags & cc::AstSymbolFlagAlwaysInline))
            return;
        callee_has = cc::x86_features_get(c, callee);
    }
    for (uint32_t i = 0; i <= x->c; i++) {
        cc::AstQualifiedType t = x->ty; /* (after the arguments: the result) */
        const char *what = "return";

        if (i < x->c) {
            t = ast_node(c, c->lists[x->b + i])->ty;
            what = "argument";
        }
        int feature = codegen_psabi_feature(c, t);

        /* one side having the feature is an error, the lowering's */
        if (feature &&
            !x86_feature_has(caller_has, static_cast<unsigned>(feature)) &&
            !x86_feature_has(callee_has, static_cast<unsigned>(feature))) {
            codegen_psabi_report(psabi, loc, what, t, feature);
            return;
        }
    }
}

static void codegen_psabi_queue(CodegenPsabi *psabi, uint32_t s)
{
    cc::Unit *c = psabi->c;

    s = codegen_symbol_canonical(c, s);
    if (psabi->queued[s] || c->syms[s].kind != cc::AstSymbolFunction ||
        !(c->syms[s].flags & cc::AstSymbolFlagDefined) ||
        !(c->syms[s].body || c->syms[s].definition.defined))
        return;
    psabi->queued[s] = 1;
    psabi->queue[psabi->count++] = s;
}

namespace
{

/* whether the noted call site r needs a feature its function and its callee
   lack; a call of a function that is not a root reaches that callee's own
   calls (queued) */
bool codegen_psabi_site_reportable(CodegenPsabi *psabi, const cc::PsabiSite *r,
                                   int &feature)
{
    cc::Unit *c = psabi->c;
    X86Features caller_has = cc::x86_features_get(c, psabi->function);
    X86Features callee_has = caller_has;

    if (!r->type)
        return false;
    if (r->callee) {
        uint32_t callee = codegen_symbol_canonical(c, r->callee);
        if (c->syms[callee].sc == cc::AstStorageStatic ||
            (c->syms[callee].flags & cc::AstSymbolFlagAlwaysInline))
            return false;
        callee_has = cc::x86_features_get(c, callee);
    }
    feature = codegen_psabi_feature(c, r->type);
    return feature &&
           !x86_feature_has(caller_has, static_cast<unsigned>(feature)) &&
           !x86_feature_has(callee_has, static_cast<unsigned>(feature));
}

/* the calls a front end noted for function P->function: one warning a call,
   as clang's, for its first argument that needs a feature the function and
   its callee lack, else for its result */
void codegen_psabi_noted_calls(CodegenPsabi *psabi)
{
    cc::Unit *c = psabi->c;

    for (const struct cc::PsabiSite *r = c->psabi_sites; r; r = r->next) {
        if (r->kind != cc::AstBuilderPsabiDirectCall ||
            r->key != psabi->function)
            continue;
        /* (what a function calls is checked too: a static helper no AST
           names is reached through this call) */
        if (r->callee)
            codegen_psabi_queue(psabi, codegen_symbol_canonical(c, r->callee));
        int feature = 0;
        if (!codegen_psabi_site_reportable(psabi, r, feature))
            continue;
        /* the sites of one call share its location; the list is newest
           first, so an argument's earlier ones follow it, a result has
           every argument before it */
        bool earlier = false;
        int other = 0;
        const struct cc::PsabiSite *s = r->next;
        if (r->result)
            s = c->psabi_sites;
        for (; s && !earlier; s = s->next)
            earlier = s->kind == cc::AstBuilderPsabiDirectCall &&
                      s->key == r->key && s->loc == r->loc && !s->result &&
                      codegen_psabi_site_reportable(psabi, s, other);
        if (earlier)
            continue;
        const char *what = "argument";
        if (r->result)
            what = "return";
        codegen_psabi_report(psabi, r->loc, what, r->type, feature);
    }
}

} // namespace

/* the calls under n, operands first, and the functions it refers to */
static void codegen_psabi_walk(CodegenPsabi *psabi, uint32_t n)
{
    cc::Unit *c = psabi->c;

    if (!n)
        return;
    const cc::Node *x = ast_node(c, n);

    switch (x->op) {
    case cc::AstNodeVariable:
        codegen_psabi_queue(psabi, x->a);
        break;
    case cc::AstNodeCall:
    case cc::AstNodeBuiltin:
        if (x->op == cc::AstNodeCall)
            codegen_psabi_walk(psabi, x->a);
        for (uint32_t i = 0; i < x->c; i++)
            codegen_psabi_walk(psabi, c->lists[x->b + i]);
        if (x->op == cc::AstNodeCall && psabi->function)
            codegen_psabi_call(psabi, n);
        break;
    case cc::AstNodeInitializer:
        for (uint32_t i = 0; i < x->c; i++) {
            if (x->aux == 1)
                codegen_psabi_walk(psabi, c->lists[x->b + 3 * i + 2]);
            else
                codegen_psabi_walk(psabi, c->lists[x->b + i]);
        }
        break;
    case cc::AstNodeBlock:
        for (uint32_t i = 0; i < x->c; i++)
            codegen_psabi_walk(psabi, c->lists[x->b + i]);
        break;
    case cc::AstNodeFor:
        codegen_psabi_walk(psabi, x->a);
        codegen_psabi_walk(psabi, x->b);
        codegen_psabi_walk(psabi, c->lists[x->c + 1]);
        codegen_psabi_walk(psabi, c->lists[x->c]);
        break;
    case cc::AstNodeAsm: {
        const AstAsmStatement *a = &c->asms[x->a];

        for (uint32_t i = 0; i < a->nout + a->nin; i++)
            codegen_psabi_walk(psabi, a->ops[i].expr);
        break;
    }
    case cc::AstNodeDeclaration:
        codegen_psabi_walk(psabi, x->b);
        break;
    case cc::AstNodeConditional:
    case cc::AstNodeIf:
        codegen_psabi_walk(psabi, x->a);
        codegen_psabi_walk(psabi, x->b);
        codegen_psabi_walk(psabi, x->c);
        break;
    case cc::AstNodeIndex:
    case cc::AstNodeBinary:
    case cc::AstNodeLogicalAnd:
    case cc::AstNodeLogicalOr:
    case cc::AstNodeComma:
    case cc::AstNodeComplex:
    case cc::AstNodeAssign:
    case cc::AstNodeWhile:
    case cc::AstNodeSwitch:
        codegen_psabi_walk(psabi, x->a);
        codegen_psabi_walk(psabi, x->b);
        break;
    case cc::AstNodeDo:
        codegen_psabi_walk(psabi, x->b);
        codegen_psabi_walk(psabi, x->a);
        break;
    case cc::AstNodeCase:
    case cc::AstNodeDefault:
    case cc::AstNodeLabel:
        codegen_psabi_walk(psabi, x->c);
        break;
    case cc::AstNodeMember:
    case cc::AstNodeCast:
    case cc::AstNodeUnary:
    case cc::AstNodeAddress:
    case cc::AstNodeDereference:
    case cc::AstNodePreIncrement:
    case cc::AstNodePreDecrement:
    case cc::AstNodePostIncrement:
    case cc::AstNodePostDecrement:
    case cc::AstNodeSizeofVla:
    case cc::AstNodeStatementExpression:
    case cc::AstNodeCompoundLiteral:
    case cc::AstNodeVaArg:
    case cc::AstNodeExpression:
    case cc::AstNodeReturn:
    case cc::AstNodeGotoIndirect:
        codegen_psabi_walk(psabi, x->a);
        break;
    default:
        break;
    }
}

static bool codegen_psabi_has_wide_vector(cc::Unit *c)
{
    for (uint32_t i = 1; i < c->types.nty; i++)
        if (c->types.ty[i].kind == cc::AstTypeVector &&
            c->types.ty[i].size > 16)
            return true;
    return false;
}

/* the number of warnings that -Werror made errors */
int codegen_psabi_warn(cc::Unit *c)
{
    /* a TU without a vector over 16 bytes has nothing to warn about */
    if (!target_is_x64(c) || target_is_windows(c) ||
        !codegen_psabi_has_wide_vector(c))
        return 0;
    CodegenPsabi psabi = {.c = c,
                          .queued = nullptr,
                          .queue = nullptr,
                          .count = 0,
                          .function = 0,
                          .errors = 0};

    psabi.queued = static_cast<uint8_t *>(calloc(codegen_symbol_count(c), 1));
    psabi.queue = static_cast<uint32_t *>(
        malloc(codegen_symbol_count(c) * sizeof *psabi.queue));
    if (!psabi.queued || !psabi.queue)
        common::out_of_memory();
    /* what is emitted whether used or not, in order; then what that refers to */
    for (uint32_t i = 0; i < c->ntoplevel; i++) {
        uint32_t s = c->toplevel[i];

        if (!codegen_symbol_is_root(c, s))
            continue;
        if (c->syms[s].kind == cc::AstSymbolFunction)
            codegen_psabi_queue(&psabi, s);
        else
            codegen_psabi_walk(&psabi, c->syms[s].body);
    }
    for (uint32_t i = 0; i < psabi.count; i++) {
        psabi.function = psabi.queue[i];
        codegen_psabi_definition(&psabi, psabi.function);
        codegen_psabi_walk(&psabi, c->syms[psabi.function].body);
        codegen_psabi_noted_calls(&psabi);
    }
    free(psabi.queued);
    free(psabi.queue);
    return psabi.errors;
}
} // namespace codegen

} // extern "C++"
