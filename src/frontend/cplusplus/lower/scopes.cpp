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
void CLowering::destroy(size_t mark, OwnedArray<uint32_t> &out, TokenIndex at)
{
    for (size_t i = live.size(); i-- > mark;) {
        const ScopeRecord &r = live[i];
        if (r.kind == ScopeRecord::Kind::Subobjects) {
            /* (a subobjects record's symbol: the destructions' node) */
            uint32_t destructions2 =
                subobject_destructions(SemanticIndex(r.symbol));
            if (destructions2)
                out.append(destructions2);
            continue;
        }
        if (r.kind == ScopeRecord::Kind::Constructed) {
            out.append(c_statement(c, guard_clear(r.guard)));
            continue;
        }
        if (r.kind != ScopeRecord::Kind::Object)
            continue;
        if (r.in_result) {
            cc::AstQualifiedType vp = pointer_to(void_type);
            cc::AstQualifiedType pointer = pointer_to(type(r.object_type, at));
            QualifiedType element;
            uint32_t call =
                special_call(element_destructor(r.object_type, element),
                             cast(c_variable(c, r.guard, vp), pointer,
                                  cc::AstCastPointerToPointer),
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
            cc::AstQualifiedType vp = pointer_to(void_type);
            out.append(c_statement(
                c,
                assign(
                    vp, c_variable(c, r.guard, vp),
                    cast(cc::ast_builder_integer(
                             c, cc::ast_builder_type_basic(cc::AstTypeLong), 0),
                         vp, cc::AstCastIntegerToPointer))));
        }
        if (destroyed)
            out.append(if_constructed(destroyed, r.flag));
    }
}

/* [class.dtor]/13: the destruction of the object in symbol s, of a class
   or array of classes type; "the elements of an array are destroyed in
   reverse order of their construction" */
uint32_t CLowering::destruction(uint32_t s, QualifiedType object_type,
                                TokenIndex at)
{
    QualifiedType element;
    EntityIndex destructor = element_destructor(object_type, element);
    cc::AstQualifiedType t = type(object_type, at);
    if (uint64_t count = element_count(object_type, element)) {
        /* [except.ctor]/2: an element whose destructor throws leaves the
           elements before it to the unwinding */
        if (destructor_may_throw(object_type)) {
            uint32_t guarded =
                guarded_array_destruction(c_variable(c, s, t), object_type, at);
            if (guarded || *failure.what)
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

uint32_t CLowering::each_element(uint32_t s, cc::AstQualifiedType array,
                                 cc::AstQualifiedType element, uint64_t bound,
                                 bool reverse, EntityIndex e, TokenIndex at,
                                 Optional<const SemanticNode &> construct,
                                 QualifiedType built_type)
{
    cc::AstQualifiedType index_type =
        cc::ast_builder_type_basic(cc::AstTypeLong);
    uint32_t i = c_local(c, index_type);
    /* the elements of an array of arrays too, as one sequence
       ([dcl.array]/6: contiguous) */
    cc::AstQualifiedType pointer = pointer_to(element);
    uint32_t first =
        cast(address_of(c_variable(c, s, array), pointer_to(array)), pointer,
             cc::AstCastPointerToPointer);
    uint32_t object =
        make(cc::AstNodeIndex, element, first, c_variable(c, i, index_type), 0,
             0, cc::AstNodeFlagLvalue);
    OwnedArray<uint32_t> arguments;
    uint32_t argument_count = 0;
    /* [class.temporary]/4: a default argument's temporaries are destroyed
       "before the construction of the next array element": the element's
       own, in the loop's body (no unwinding guards there yet) */
    bool guarded = temporaries_in_block;
    Collection each;
    if (construct) {
        each = collect(false);
        NodeList given = analysis.semantics.nodes(
            construct->as<SemanticNode::Kind::Construct>().arguments_first());
        argument_count =
            construct->as<SemanticNode::Kind::Construct>().arguments_count();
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
        OwnedArray<uint32_t> before, after;
        collected(each, before, after);
        if (!before.empty() || !after.empty()) {
            before.append(body);
            for (uint32_t a : after)
                before.append(a);
            body = block(before);
        }
    }
    PartialArray built;
    if (built_type != QualifiedType() && guarded)
        built = partial_array_cleanup(built_type, at, temporaries);
    if (built.guard) {
        std::array<uint32_t, 2> both = {
            c_statement(c, partial_array_set(built, first,
                                             c_variable(c, i, index_type))),
            body};
        body = block(both.data(), 2);
    }
    OwnedArray<uint32_t> items;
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
uint32_t CLowering::counted_loop(uint32_t i, cc::AstQualifiedType t,
                                 uint32_t count, bool reverse, uint32_t body)
{
    cc::AstQualifiedType truth = cc::ast_builder_type_basic(cc::AstTypeInt);
    auto index = [&] { return c_variable(c, i, t); };
    uint32_t zero = cc::ast_builder_integer(c, t, 0);
    uint32_t init = 0, cond = 0, step = 0;
    if (reverse) {
        init = assign(t, index(), count);
        cond = make(cc::AstNodeBinary, truth,
                    make(cc::AstNodePostDecrement, t, index(), 0, 0, 0, 0),
                    zero, 0, lex::LexTokenGreater, 0);
    } else {
        init = assign(t, index(), zero);
        cond = make(cc::AstNodeBinary, truth, index(), count, 0,
                    lex::LexTokenLess, 0);
        step = make(cc::AstNodePostIncrement, t, index(), 0, 0, 0, 0);
    }
    std::array<uint32_t, 2> step_body = {step, body};
    return cc::ast_builder_node(
        c, cc::AstNodeFor, void_type, c_statement(c, init), cond,
        cc::ast_builder_list(c, step_body.data(), 2), 0, 0);
}

bool CLowering::leaving_objects() const
{
    for (const ScopeRecord &r : live)
        if (r.kind == ScopeRecord::Kind::Object ||
            r.kind == ScopeRecord::Kind::Subobjects ||
            r.kind == ScopeRecord::Kind::Constructed)
            return true;
    return false;
}

size_t CLowering::leaving(bool is_break) const
{
    for (size_t i = live.size(); i-- > 0;)
        if (live[i].kind == ScopeRecord::Kind::Loop ||
            (is_break && live[i].kind == ScopeRecord::Kind::Switch))
            return i + 1;
    return 0;
}

uint32_t CLowering::constructed_flag()
{
    if (!conditional_depth)
        return 0;
    cc::AstQualifiedType b = cc::ast_builder_type_basic(cc::AstTypeBool);
    uint32_t flag = c_local(c, b);
    temporaries.append(c_declare(c, flag, cc::ast_builder_integer(c, b, 0)));
    return flag;
}

uint32_t CLowering::mark_constructed(uint32_t made, uint32_t flag)
{
    if (!flag || !made)
        return made;
    cc::AstQualifiedType b = cc::ast_builder_type_basic(cc::AstTypeBool);
    uint32_t set =
        assign(b, c_variable(c, flag, b), cc::ast_builder_integer(c, b, 1));
    return comma(b, made, set);
}

uint32_t CLowering::if_constructed(uint32_t statement, uint32_t flag)
{
    if (!flag)
        return statement;
    cc::AstQualifiedType b = cc::ast_builder_type_basic(cc::AstTypeBool);
    return if_statement(c_variable(c, flag, b), statement, 0);
}

/* [class.ctor]: a constructor call whose object is a temporary
   ([class.temporary]/1: "Temporary objects are created ... when a prvalue
   is converted to an xvalue", and a prvalue initializing an object is that
   object's initialization, [dcl.init]/17.6.1): GNU C's ({ T t; C(&t, ...);
   t; }) */
uint32_t CLowering::construct(const SemanticNode &n)
{
    auto construct_node = n.as<SemanticNode::Kind::Construct>();
    if (construct_node.object()) {
        /* [class.base.init]: a base or member of *this, constructed in
           place */
        uint32_t object = expression(construct_node.object());
        if (!object)
            return 0;
        uint32_t vtt = subobject_vtt(construct_node.object(), n.at);
        if (*failure.what)
            return 0;
        return construct_at(n, object, vtt, n.at);
    }
    if (!in_function)
        return fail("dynamic initialization of a variable", n.at);
    cc::AstQualifiedType t = type(n.type, n.at);
    uint32_t temporary = cc::ast_builder_symbol(
        c, cc::AstSymbolVariable, "", 0, t, cc::AstStorageAuto,
        cc::AstSymbolFlagAddressTaken, 1);
    uint32_t object = c_variable(c, temporary, t);
    uint32_t call = construct_at(n, object, 0, n.at);
    if (!call)
        return 0;
    std::array<uint32_t, 3> statements = {
        c_declare(c, temporary), c_statement(c, call),
        cc::ast_builder_node(c, cc::AstNodeExpression, t,
                             c_variable(c, temporary, t), 0, 0, 0, 0)};
    return statement_expression(t, block(statements.data(), 3));
}

} // namespace cplusplus::lowering
