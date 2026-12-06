/* scopes.cpp: scopes: the destruction of objects, element loops, constructed flags, temporaries constructed (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

/* [stmt.dcl]/2: "Upon each transfer of control (including sequential
   execution of statements) within a function from a point P to a point Q,
   each variable with automatic storage duration that is active at P and
   not at Q is destroyed by the evaluation of its destructor (if any) ...
   Variables with automatic storage duration that are destroyed in this way
   are destroyed in the reverse order of their construction." */
void c_lowering::destroy(size_t mark, owned_array<uint32_t> &out,
                         token_index at)
{
    for (size_t i = live.size(); i-- > mark;) {
        const scope_record &r = live[i];
        if (r.kind == scope_record::Kind::subobjects) {
            uint32_t destructions2 = subobject_destructions(r.symbol);
            if (destructions2)
                out.append(destructions2);
            continue;
        }
        if (r.kind == scope_record::Kind::constructed) {
            out.append(c_statement(c, guard_clear(r.guard)));
            continue;
        }
        if (r.kind != scope_record::Kind::object)
            continue;
        if (r.in_result) {
            cc::ast_qualified_type vp = pointer_to(void_type);
            cc::ast_qualified_type pointer =
                pointer_to(type(r.object_type, at));
            qualified_type element;
            uint32_t call =
                special_call(element_destructor(r.object_type, element),
                             cast(c_variable(c, r.guard, vp), pointer,
                                  cc::AST_CAST_POINTER_TO_POINTER),
                             {}, at);
            if (!call)
                continue;
            std::array<uint32_t, 2> items = {
                c_statement(c, call), c_statement(c, guard_clear(r.guard))};
            out.append(if_statement(truth(c_variable(c, r.guard, vp)),
                                    block(items.data(), 2), 0));
            continue;
        }
        uint32_t destroyed = destruction(r.symbol, r.object_type, at);
        if (destroyed && r.guard) {
            /* the lowering destroys it here: the unwinding cleanup is off */
            cc::ast_qualified_type vp = pointer_to(void_type);
            out.append(c_statement(
                c,
                assign(
                    vp, c_variable(c, r.guard, vp),
                    cast(cc::ast_builder_integer(
                             c, cc::ast_builder_type_basic(cc::AST_TYPE_LONG),
                             0),
                         vp, cc::AST_CAST_INTEGER_TO_POINTER))));
        }
        if (destroyed)
            out.append(if_constructed(destroyed, r.flag));
    }
}

/* [class.dtor]/13: the destruction of the object in symbol s, of a class
   or array of classes type; "the elements of an array are destroyed in
   reverse order of their construction" */
uint32_t c_lowering::destruction(uint32_t s, qualified_type object_type,
                                 token_index at)
{
    qualified_type element;
    entity_index destructor = element_destructor(object_type, element);
    cc::ast_qualified_type t = type(object_type, at);
    if (uint64_t count = element_count(object_type, element)) {
        /* [except.ctor]/2: an element whose destructor throws leaves the
           elements before it to the unwinding */
        if (destructor_may_throw(object_type)) {
            uint32_t guarded =
                guarded_array_destruction(c_variable(c, s, t), object_type, at);
            if (guarded || failure.what)
                return guarded;
        }
        return each_element(s, t, type(element, at), count, true, destructor,
                            at);
    }
    uint32_t call = special_call(
        destructor, address_of(c_variable(c, s, t), pointer_to(t)), {}, at);
    if (!call)
        return 0;
    return c_statement(c, call);
}

uint32_t c_lowering::each_element(uint32_t s, cc::ast_qualified_type array,
                                  cc::ast_qualified_type element,
                                  uint64_t bound, bool reverse, entity_index e,
                                  token_index at,
                                  const semantic_node *construct,
                                  qualified_type built_type)
{
    cc::ast_qualified_type index_type =
        cc::ast_builder_type_basic(cc::AST_TYPE_LONG);
    uint32_t i = c_local(c, index_type);
    /* the elements of an array of arrays too, as one sequence
       ([dcl.array]/6: contiguous) */
    cc::ast_qualified_type pointer = pointer_to(element);
    uint32_t first =
        cast(address_of(c_variable(c, s, array), pointer_to(array)), pointer,
             cc::AST_CAST_POINTER_TO_POINTER);
    uint32_t object =
        make(cc::AST_NODE_INDEX, element, first, c_variable(c, i, index_type),
             0, 0, cc::AST_NODE_FLAG_LVALUE);
    owned_array<uint32_t> arguments;
    uint32_t argument_count = 0;
    /* [class.temporary]/4: a default argument's temporaries are destroyed
       "before the construction of the next array element": the element's
       own, in the loop's body (no unwinding guards there yet) */
    bool guarded = temporaries_in_block;
    collection each;
    if (construct) {
        each = collect(false);
        checked_span<const uint32_t> given =
            analysis.semantics.items(construct->first);
        argument_count = construct->count;
        for (uint32_t k = 0; k < argument_count; k++) {
            uint32_t a = expression(given[k]);
            if (!a)
                return 0;
            arguments.append(a);
        }
    }
    uint32_t call = special_call(e, address_of(object, pointer),
                                 {arguments.data(), argument_count}, at);
    if (!call)
        return 0;
    uint32_t body = c_statement(c, call);
    if (construct) {
        owned_array<uint32_t> before, after;
        collected(each, before, after);
        if (!before.empty() || !after.empty()) {
            before.append(body);
            for (uint32_t a : after)
                before.append(a);
            body = block(before);
        }
    }
    partial_array built;
    if (built_type != qualified_type() && guarded)
        built = partial_array_cleanup(built_type, at, temporaries);
    if (built.guard) {
        std::array<uint32_t, 2> both = {
            c_statement(c, partial_array_set(built, first,
                                             c_variable(c, i, index_type))),
            body};
        body = block(both.data(), 2);
    }
    owned_array<uint32_t> items;
    items.append(c_declare(c, i));
    items.append(counted_loop(
        i, index_type,
        cc::ast_builder_integer(c, index_type, static_cast<int64_t>(bound)),
        reverse, body));
    if (built.guard)
        items.append(c_statement(c, guard_clear(built.guard)));
    return block(items);
}

/* for (i = 0; i < count; i++) body, or reverse for (i = count; i-- > 0;)
   body; count a constant or a variable */
uint32_t c_lowering::counted_loop(uint32_t i, cc::ast_qualified_type t,
                                  uint32_t count, bool reverse, uint32_t body)
{
    cc::ast_qualified_type truth = cc::ast_builder_type_basic(cc::AST_TYPE_INT);
    auto index = [&] { return c_variable(c, i, t); };
    uint32_t zero = cc::ast_builder_integer(c, t, 0);
    uint32_t init, cond, step = 0;
    if (reverse) {
        init = assign(t, index(), count);
        cond = make(cc::AST_NODE_BINARY, truth,
                    make(cc::AST_NODE_POST_DECREMENT, t, index(), 0, 0, 0, 0),
                    zero, 0, lex::LEX_TOKEN_GREATER, 0);
    } else {
        init = assign(t, index(), zero);
        cond = make(cc::AST_NODE_BINARY, truth, index(), count, 0,
                    lex::LEX_TOKEN_LESS, 0);
        step = make(cc::AST_NODE_POST_INCREMENT, t, index(), 0, 0, 0, 0);
    }
    std::array<uint32_t, 2> step_body = {step, body};
    return cc::ast_builder_node(
        c, cc::AST_NODE_FOR, void_type, c_statement(c, init), cond,
        cc::ast_builder_list(c, step_body.data(), 2), 0, 0);
}

bool c_lowering::leaving_objects() const
{
    for (const scope_record &r : live)
        if (r.kind == scope_record::Kind::object ||
            r.kind == scope_record::Kind::subobjects ||
            r.kind == scope_record::Kind::constructed)
            return true;
    return false;
}

size_t c_lowering::leaving(bool is_break) const
{
    for (size_t i = live.size(); i-- > 0;)
        if (live[i].kind == scope_record::Kind::loop ||
            (is_break && live[i].kind == scope_record::Kind::switch_))
            return i + 1;
    return 0;
}

uint32_t c_lowering::constructed_flag()
{
    if (!conditional_depth)
        return 0;
    cc::ast_qualified_type b = cc::ast_builder_type_basic(cc::AST_TYPE_BOOL);
    uint32_t flag = c_local(c, b);
    temporaries.append(c_declare(c, flag, cc::ast_builder_integer(c, b, 0)));
    return flag;
}

uint32_t c_lowering::mark_constructed(uint32_t made, uint32_t flag)
{
    if (!flag || !made)
        return made;
    cc::ast_qualified_type b = cc::ast_builder_type_basic(cc::AST_TYPE_BOOL);
    uint32_t set =
        assign(b, c_variable(c, flag, b), cc::ast_builder_integer(c, b, 1));
    return comma(b, made, set);
}

uint32_t c_lowering::if_constructed(uint32_t statement, uint32_t flag)
{
    if (!flag)
        return statement;
    cc::ast_qualified_type b = cc::ast_builder_type_basic(cc::AST_TYPE_BOOL);
    return if_statement(c_variable(c, flag, b), statement, 0);
}

/* [class.ctor]: a constructor call whose object is a temporary
   ([class.temporary]/1: "Temporary objects are created ... when a prvalue
   is converted to an xvalue", and a prvalue initializing an object is that
   object's initialization, [dcl.init]/17.6.1): GNU C's ({ T t; C(&t, ...);
   t; }) */
uint32_t c_lowering::construct(const semantic_node &n)
{
    if (n.a) {
        /* [class.base.init]: a base or member of *this, constructed in
           place */
        uint32_t object = expression(n.a);
        if (!object)
            return 0;
        uint32_t vtt = 0;
        if (entity_index b = base_subobject_of(n.a))
            vtt = vtt_argument(b, n.at);
        if (failure.what)
            return 0;
        return construct_at(n, object, vtt, n.at);
    }
    if (!in_function)
        return fail("dynamic initialization of a variable", n.at);
    cc::ast_qualified_type t = type(n.type, n.at);
    uint32_t temporary = cc::ast_builder_symbol(
        c, cc::AST_SYMBOL_VARIABLE, "", 0, t, cc::AST_STORAGE_AUTO,
        cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN, 1);
    uint32_t object = c_variable(c, temporary, t);
    uint32_t call = construct_at(n, object, 0, n.at);
    if (!call)
        return 0;
    std::array<uint32_t, 3> statements = {
        c_declare(c, temporary), c_statement(c, call),
        cc::ast_builder_node(c, cc::AST_NODE_EXPRESSION, t,
                             c_variable(c, temporary, t), 0, 0, 0, 0)};
    return statement_expression(t, block(statements.data(), 3));
}

} // namespace cplusplus::lowering
