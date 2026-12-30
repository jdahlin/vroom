/* vcc front end: -finstrument-functions and -pg calls inserted into a body */
module;

#include <array>
#include <stdint.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* a call of void name(void *this_fn, void *call_site) (declared if need be) */
static uint32_t instrument_call_new(Context *c, const char *name, uint32_t fn,
                                    uint32_t loc)
{
    /* a literal is not padded as intern_find reads it: intern_cstr copies it */
    uint32_t id = port::intern_cstr(name), f = 0, v = 0, n = 0;
    AstQualifiedType vp = type_pointer(c, type_basic(AstTypeKind::Void));
    IdList args;

    f = symbol_file_scope_find(c, id);
    if (!f || c->syms[f].kind != AstSymbolKind::Function) {
        std::array<AstQualifiedType, 2> pt = {vp, vp};

        f = symbol_new(
            c, AstSymbolKind::Function, id,
            type_function(c, type_basic(AstTypeKind::Void), pt.data(), 2, 0),
            loc);
        c->syms[f].sc = AstStorageClass::Extern;
        c->syms[f].flags |= AstSymbolFlagGlobal;
    }
    c->syms[f].flags |= AstSymbolFlagUsed;
    id_list_init(c, &args);
    v = node_new(c, AstNodeKind::Variable, c->syms[fn].ty, loc);
    node_at(c, v)->a = fn;
    c->syms[fn].flags |= AstSymbolFlagUsed | AstSymbolFlagAddressTaken;
    id_list_append(&args, cast_insert(c, node_rvalue(c, v), vp,
                                      AstCastKind::PointerToPointer));
    {
        IdList ra;

        id_list_init(c, &ra);
        id_list_append(
            &ra,
            node_integer_new(c, 0, type_basic(AstTypeKind::UnsignedInt), loc));
        id_list_append(
            &args, builtin_node_new(c, BuiltinId::ReturnAddress, vp, loc, &ra));
    }
    v = node_new(c, AstNodeKind::Variable, c->syms[f].ty, loc);
    node_at(c, v)->a = f;
    n = node_new(c, AstNodeKind::Call, type_basic(AstTypeKind::Void), loc);
    node_at(c, n)->a = node_rvalue(c, v);
    node_at(c, n)->b = id_list_freeze(c, &args);
    node_at(c, n)->c = args.size();
    return n;
}

/* -finstrument-functions: every return of fn (in statements st) calls the exit hook first */
static void instrument_returns(Context *c, uint32_t fn, uint32_t st)
{

    if (!st)
        return;
    Node *x = node_at(c, st);
    switch (x->op) {
    case AstNodeKind::Block:
        for (uint32_t i = 0; i < x->c; i++)
            instrument_returns(c, fn, c->lists[x->b + i]);
        break;
    case AstNodeKind::If:
        instrument_returns(c, fn, x->b);
        instrument_returns(c, fn, x->c);
        break;
    case AstNodeKind::While:
    case AstNodeKind::Do:
    case AstNodeKind::Switch:
        instrument_returns(c, fn, x->b);
        break;
    case AstNodeKind::For:
        instrument_returns(c, fn, c->lists[x->c + 1]);
        break;
    case AstNodeKind::Case:
    case AstNodeKind::Default:
    case AstNodeKind::Label:
        instrument_returns(c, fn, x->c);
        break;
    case AstNodeKind::Return: {
        uint32_t ex = instrument_call_new(c, "__cyg_profile_func_exit", fn,
                                          x->loc),
                 e = x->a;

        if (!e || type_is_void(c, node_at(c, e)->ty)) {
            node_at(c, st)->a =
                e ? node_new_operands(c, AstNodeKind::Comma,
                                      type_basic(AstTypeKind::Void), x->loc, e,
                                      ex)
                  : ex;
        } else {
            uint32_t pre = 0, t = 0;

            /* return (tmp = e, exit(), tmp) */
            t = lowering_once(c, e, &pre);
            if (!pre) {
                uint32_t s =
                    symbol_new(c, AstSymbolKind::Variable, 0,
                               ast_type_unqualified(node_at(c, e)->ty), x->loc);

                c->syms[s].sc = AstStorageClass::Auto;
                t = node_new(c, AstNodeKind::Variable,
                             ast_type_unqualified(node_at(c, e)->ty), x->loc);
                node_at(c, t)->a = s;
                node_at(c, t)->flags = AstNodeFlagLvalue;
                pre = node_new_operands(c, AstNodeKind::Assign,
                                        ast_type_unqualified(node_at(c, e)->ty),
                                        x->loc, t, e);
            }
            node_at(c, st)->a = node_new_operands(
                c, AstNodeKind::Comma, node_at(c, t)->ty, x->loc, pre,
                node_new_operands(c, AstNodeKind::Comma, node_at(c, t)->ty,
                                  x->loc, ex, node_rvalue(c, t)));
        }
        break;
    }
    default:
        break;
    }
}

uint32_t instrument_functions(Context *c, uint32_t fn, uint32_t body)
{
    IdList items;
    uint32_t loc = node_at(c, body)->loc;

    instrument_returns(c, fn, body);
    id_list_init(c, &items);
    id_list_append(
        &items,
        statement_new(
            c, AstNodeKind::Expression, loc,
            instrument_call_new(c, "__cyg_profile_func_enter", fn, loc), 0, 0));
    for (uint32_t i = 0; i < node_at(c, body)->c; i++)
        id_list_append(&items, c->lists[node_at(c, body)->b + i]);
    id_list_append(
        &items,
        statement_new(
            c, AstNodeKind::Expression, loc,
            instrument_call_new(c, "__cyg_profile_func_exit", fn, loc), 0, 0));
    return statement_new(c, AstNodeKind::Block, loc, 0,
                         id_list_freeze(c, &items), items.size());
}

} // namespace cc

} // extern "C++"
