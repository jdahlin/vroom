/* vcc front end: a function definition, from its declarator to the checks of its body */
module;

#include <stdint.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

static bool function_is_naked(const Context *c, uint32_t s)
{
    uint32_t attributes = c->syms[s].attrs;
    return attributes && (c->attr[attributes].flags & CcAttributeFlagNaked);
}

/* __attribute__((naked)): a body of assembly alone, and register variables
   without an initializer, that names no parameter; clang's words */
static void naked_body_check(Context *c, uint32_t body, const Declarator *d)
{
    for (uint32_t i = 0; i < node_at(c, body)->c; i++) {
        const Node *n = node_at(c, c->lists[node_at(c, body)->b + i]);
        bool registers = n->op == AstNodeDeclaration && !n->b &&
                         c->syms[n->a].attrs &&
                         c->attr[c->syms[n->a].attrs].asmname;
        if (n->op == AstNodeAsm || registers ||
            (n->op == AstNodeExpression && !n->a))
            continue;
        report_error(c, n->loc,
                     "non-ASM statement in naked function is not supported");
        return;
    }
    for (uint32_t i = 0; i < d->npsyms; i++) {
        const Sym *p = &c->syms[c->lists[d->psyms + i]];
        if (p->flags & (AstSymbolFlagUsed | AstSymbolFlagReferenced)) {
            report_error(c, p->loc,
                         "parameter references not allowed in naked functions");
            return;
        }
    }
}

void function_definition_parse(Context *c, uint32_t s, const Declarator *d)
{
    uint8_t fp_state = 0;
    bool clean = false;
    uint32_t body = 0, first_label = c->nlabel;
    uint32_t object_sym0 = c->nsym, object_node0 = c->nnode;
    uint32_t saved_fn = c->fn;
    int saved_fnerr = c->fnerr;
    uint32_t saved_fnconv = c->fnconv;

    if (c->syms[s].flags & AstSymbolFlagDefined &&
        !(c->syms[s].flags & AstSymbolFlagGnuInline)) {
        report_error(c, d->loc, "redefinition of '%.*s'",
                     identifier_length(d->name), identifier_string(d->name));
        report_note(c, c->syms[s].loc, "previous definition is here");
    }
    c->syms[s].flags |= AstSymbolFlagDefined;
    c->syms[s].defloc = d->loc;
    c->fn = s;
    c->fnerr = c->errors, c->fnconv = c->nconv;
    {
        AstQualifiedType rt = type_at(c, c->syms[s].ty)->base;

        if (!type_is_void(c, rt) && !type_complete(c, rt)) {
            report_error(c, d->loc,
                         "incomplete result type '%s' in function definition",
                         tyname(c, rt));
            report_forward_note(c, rt);
        }
    }
    scope_open(c);
    for (uint32_t i = 0; i < d->npsyms; i++) {
        uint32_t p = c->lists[d->psyms + i];
        Sym *y = &c->syms[p];

        if (!type_is_void(c, y->ty) && !type_complete(c, y->ty) &&
            !(y->flags & AstSymbolFlagInvalid)) {
            report_error(c, y->loc, "variable has incomplete type '%s'",
                         tyname(c, y->ty));
            report_forward_note(c, y->ty);
            y->flags |= AstSymbolFlagInvalid;
        }
        if (!y->name) { /* C23: unnamed parameters in definitions */
            if (keyword_map != keyword_map_c23 &&
                type_kind(c, y->ty) != AstTypeVoid)
                report_warning(c, "c23-extensions", true, nullptr, y->loc,
                               nullptr, 0, nullptr, 0,
                               "omitting the parameter name in a function "
                               "definition is a C23 extension");
            continue;
        }
        symbol_bind(c, p);
    }
    if (!d->kr) /* tags from the parameter list (clang: visible in the body; not K&R's) */
        for (uint32_t tag : c->prototype_tags)
            symbol_bind(c, tag);
    c->in_loop = c->in_switch = 0;
    c->in_proto = 0, c->uv_any = 0, c->nuv = 0, c->cnd = 0, c->uv_asg = 0;
    {
        int errs = c->errors;

        c->fp_state_seen = c->fp_state;
        c->fp_state_throughout = UINT8_MAX;
        body = compound_statement_parse(c, nullptr);
        fp_state = c->fp_state_block;
        clean =
            c->errors ==
            errs; /* after an error the body is incomplete: no flow warnings */
    }
    scope_close(c);
    const bool naked = function_is_naked(c, s);
    if (naked && clean)
        naked_body_check(c, body, d);
    if (d->kr && d->npsyms) /* (clang: at the end of the body) */
        report_warning(
            c, "deprecated-non-prototype", true, nullptr, d->loc, nullptr, 0,
            nullptr, 0,
            "a function definition without a prototype is deprecated in all "
            "versions of C and is not supported in C23");
    report_runtime_flush(
        c); /* (clang: only if reachable; vcc: not under a constant-false condition) */
    {
        uint32_t rb = c->previous.loc; /* the closing brace */
        const Sym *y = &c->syms[s];
        bool nr = y->flags & AstSymbolFlagNoreturn;
        AstQualifiedType rt = type_at(c, y->ty)->base;
        bool main_ = identifier_length(y->name) == 4 &&
                     !memcmp(identifier_string(y->name), "main", 4);

        if (clean && !naked && (nr || (!type_is_void(c, rt) && !main_))) {
            int k = reach_body_falls_off(c, body, first_label);

            if (k && nr)
                report_warning(
                    c, "invalid-noreturn", true, nullptr, rb, nullptr, 0,
                    nullptr, 0,
                    "function declared 'noreturn' should not return");
            else if (k)
                return_type_check(c, s, body, rb, first_label, k);
        }
    }
    if ((c->uv_any & 14) && clean)
        uninitialized_check(c, body, first_label);
    {
        /* side effects of decayed VLA parameter sizes run first, in order */
        IdList items;

        id_list_init(c, &items);
        for (uint32_t i = 0; i < d->npsyms; i++) {
            uint32_t p = c->lists[d->psyms + i];

            if (c->syms[p].body)
                id_list_append(&items, statement_new(c, AstNodeExpression,
                                                     c->syms[p].loc,
                                                     c->syms[p].body, 0, 0));
        }
        if (!items.empty()) {
            for (uint32_t i = 0; i < node_at(c, body)->c; i++)
                id_list_append(&items, c->lists[node_at(c, body)->b + i]);
            body = statement_new(c, AstNodeBlock, node_at(c, body)->loc, 0,
                                 id_list_freeze(c, &items), items.size());
        }
    }
    for (uint32_t l = first_label; l < c->nlabel; l++) {
        Label *lb = &c->labels[l];

        if (!lb->defined && !lb->local)
            report_error(c, lb->loc, "use of undeclared label '%.*s'",
                         identifier_length(lb->name),
                         identifier_string(lb->name));
        if (!lb->local && scope_get(c->ldir, lb->name) == l)
            *scope_slot(c, c->ldir, lb->name) = 0;
    }
    if (c->o->instrument && !naked &&
        !(c->syms[s].flags &
          (AstSymbolFlagNoInstrument | AstSymbolFlagAlwaysInline)))
        body = instrument_functions(c, s, body);
    c->syms[s].body = body;
    if (clean)
        function_body_fold(c, object_sym0, object_node0);
    if (clean && (c->syms[s].flags & AstSymbolFlagObjectSizeQuery))
        function_object_size_locals(c, object_sym0, object_node0);
    /* for the emitter: the parameter syms, on the body block */
    node_at(c, body)->a = d->psyms;
    node_at(c, body)->aux = static_cast<uint16_t>(d->npsyms);
    node_at(c, body)->flags = fp_state; /* (AstBodyFlag*) */
    c->fn = saved_fn;
    c->fnerr = saved_fnerr, c->fnconv = saved_fnconv;
}

} // namespace cc

} // extern "C++"
