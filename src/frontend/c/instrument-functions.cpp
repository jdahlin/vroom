/* vcc front end: -finstrument-functions and -pg calls inserted into a body */
#include <array>
#include "cc-internal.h"

namespace cc
{

/* a call of void name(void *this_fn, void *call_site) (declared if need be) */
static uint32_t instrument_call_new(cc::Context *c, const char *name,
                                    uint32_t fn, uint32_t loc)
{
    uint32_t id = common::intern_find(name, strlen(name),
                                      common::intern_hash(name, strlen(name))),
             f, v, n;
    cc::ast_qualified_type vp =
        cc::type_pointer(c, cc::type_basic(cc::AST_TYPE_VOID));
    cc::IdList args;

    if (id) {
        f = cc::symbol_file_scope_find(c, id);
    } else {
        f = 0;
    }
    if (!f || c->syms[f].kind != cc::AST_SYMBOL_FUNCTION) {
        std::array<cc::ast_qualified_type, 2> pt = {vp, vp};

        if (!id)
            id = common::vintern(name, strlen(name),
                                 common::intern_hash(name, strlen(name)));
        f = cc::symbol_new(c, cc::AST_SYMBOL_FUNCTION, id,
                           cc::type_function(c,
                                             cc::type_basic(cc::AST_TYPE_VOID),
                                             pt.data(), 2, 0),
                           loc);
        c->syms[f].sc = cc::AST_STORAGE_EXTERN;
        c->syms[f].flags |= cc::AST_SYMBOL_FLAG_GLOBAL;
    }
    c->syms[f].flags |= cc::AST_SYMBOL_FLAG_USED;
    cc::id_list_init(&args);
    v = cc::node_new(c, cc::AST_NODE_VARIABLE, c->syms[fn].ty, loc);
    AST_NODE(v)->a = fn;
    c->syms[fn].flags |=
        cc::AST_SYMBOL_FLAG_USED | cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN;
    cc::id_list_append(c, &args,
                       cc::cast_insert(c, cc::node_rvalue(c, v), vp,
                                       cc::AST_CAST_POINTER_TO_POINTER));
    {
        cc::IdList ra;

        cc::id_list_init(&ra);
        cc::id_list_append(
            c, &ra,
            cc::node_integer_new(
                c, 0, cc::type_basic(cc::AST_TYPE_UNSIGNED_INT), loc));
        cc::id_list_append(c, &args,
                           cc::builtin_node_new(
                               c, cc::CC_BUILTIN_RETURN_ADDRESS, vp, loc, &ra));
    }
    v = cc::node_new(c, cc::AST_NODE_VARIABLE, c->syms[f].ty, loc);
    AST_NODE(v)->a = f;
    n = cc::node_new(c, cc::AST_NODE_CALL, cc::type_basic(cc::AST_TYPE_VOID),
                     loc);
    AST_NODE(n)->a = cc::node_rvalue(c, v);
    AST_NODE(n)->b = cc::id_list_freeze(c, &args);
    AST_NODE(n)->c = args.n;
    return n;
}

/* -finstrument-functions: every return of fn (in statements st) calls the exit hook first */
static void instrument_returns(cc::Context *c, uint32_t fn, uint32_t st)
{
    cc::node *x;

    if (!st)
        return;
    x = AST_NODE(st);
    switch (x->op) {
    case cc::AST_NODE_BLOCK:
        for (uint32_t i = 0; i < x->c; i++)
            cc::instrument_returns(c, fn, c->lists[x->b + i]);
        break;
    case cc::AST_NODE_IF:
        cc::instrument_returns(c, fn, x->b);
        cc::instrument_returns(c, fn, x->c);
        break;
    case cc::AST_NODE_WHILE:
    case cc::AST_NODE_DO:
    case cc::AST_NODE_SWITCH:
        cc::instrument_returns(c, fn, x->b);
        break;
    case cc::AST_NODE_FOR:
        cc::instrument_returns(c, fn, c->lists[x->c + 1]);
        break;
    case cc::AST_NODE_CASE:
    case cc::AST_NODE_DEFAULT:
    case cc::AST_NODE_LABEL:
        cc::instrument_returns(c, fn, x->c);
        break;
    case cc::AST_NODE_RETURN: {
        uint32_t ex = cc::instrument_call_new(c, "__cyg_profile_func_exit", fn,
                                              x->loc),
                 e = x->a;

        if (!e || cc::type_is_void(c, AST_NODE(e)->ty)) {
            AST_NODE(st)->a =
                e ? cc::node_new_operands(c, cc::AST_NODE_COMMA,
                                          cc::type_basic(cc::AST_TYPE_VOID),
                                          x->loc, e, ex)
                  : ex;
        } else {
            uint32_t pre, t;

            /* return (tmp = e, exit(), tmp) */
            t = cc::lowering_once(c, e, &pre);
            if (!pre) {
                uint32_t s = cc::symbol_new(
                    c, cc::AST_SYMBOL_VARIABLE, 0,
                    AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(e)->ty), x->loc);

                c->syms[s].sc = cc::AST_STORAGE_AUTO;
                t = cc::node_new(
                    c, cc::AST_NODE_VARIABLE,
                    AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(e)->ty), x->loc);
                AST_NODE(t)->a = s;
                AST_NODE(t)->flags = cc::AST_NODE_FLAG_LVALUE;
                pre = cc::node_new_operands(
                    c, cc::AST_NODE_ASSIGN,
                    AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(e)->ty), x->loc, t,
                    e);
            }
            AST_NODE(st)->a = cc::node_new_operands(
                c, cc::AST_NODE_COMMA, AST_NODE(t)->ty, x->loc, pre,
                cc::node_new_operands(c, cc::AST_NODE_COMMA, AST_NODE(t)->ty,
                                      x->loc, ex, cc::node_rvalue(c, t)));
        }
        break;
    }
    default:
        break;
    }
}

CC_PRIVATE uint32_t instrument_functions(cc::Context *c, uint32_t fn,
                                         uint32_t body)
{
    cc::IdList items;
    uint32_t loc = AST_NODE(body)->loc;

    cc::instrument_returns(c, fn, body);
    cc::id_list_init(&items);
    cc::id_list_append(
        c, &items,
        cc::statement_new(
            c, cc::AST_NODE_EXPRESSION, loc,
            cc::instrument_call_new(c, "__cyg_profile_func_enter", fn, loc), 0,
            0));
    for (uint32_t i = 0; i < AST_NODE(body)->c; i++)
        cc::id_list_append(c, &items, c->lists[AST_NODE(body)->b + i]);
    cc::id_list_append(
        c, &items,
        cc::statement_new(
            c, cc::AST_NODE_EXPRESSION, loc,
            cc::instrument_call_new(c, "__cyg_profile_func_exit", fn, loc), 0,
            0));
    return cc::statement_new(c, cc::AST_NODE_BLOCK, loc, 0,
                             cc::id_list_freeze(c, &items), items.n);
}

} // namespace cc
