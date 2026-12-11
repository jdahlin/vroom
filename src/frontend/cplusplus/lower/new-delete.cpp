/* new-delete.cpp: new and delete: allocation, initialization, array cookies, deallocation (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

/* ---- new and delete ------------------------------------------------ */

/* the value of the semantic node value held in a variable of type t,
   declared and assigned in items (a pointer converted to t): its symbol,
   0 on failure */
uint32_t CLowering::held_value(uint32_t value, cc::AstQualifiedType t,
                               OwnedArray<uint32_t> &items)
{
    uint32_t lowered = expression(value);
    if (!lowered)
        return 0;
    if (record(node(value).type).kind == Type::Kind::Pointer)
        lowered = cast(lowered, t, cc::AstCastPointerToPointer);
    uint32_t symbol = c_local(c, t);
    items.append(c_declare(c, symbol));
    uint32_t variable = c_variable(c, symbol, t);
    items.append(c_statement(c, assign(t, variable, lowered)));
    return symbol;
}

/* [expr.new]: ({ T *p = (T *)allocation; initialization of *p; p; }), the
   initialization skipped when p is null and the allocation function may
   return null ([expr.new]/20) */
uint32_t CLowering::new_object(const SemanticNode &n)
{
    auto new_object_node = n.as<SemanticNode::Kind::NewObject>();
    if (!in_function)
        return fail("a new-expression outside a function", n.at);
    cc::AstQualifiedType t = type(n.type, n.at);
    OwnedArray<uint32_t> items;
    if (new_object_node.element_count())
        return new_array(n, t);
    if (!placement_arguments_save(n, t, items))
        return 0;
    uint32_t symbol = held_value(new_object_node.allocation(), t, items);
    if (!symbol) {
        saved_arguments.clear();
        return 0;
    }
    auto variable = [&] { return c_variable(c, symbol, t); };
    if (new_object_node.initialization()) {
        QualifiedType object = record(n.type).operand;
        uint32_t guard = allocation_guard(n, symbol, t, items);
        saved_arguments.clear();
        if (failure.what)
            return 0;
        Allocation bound(*this, symbol, t, count_symbol);
        uint32_t done = initialize_into(
            symbol, object,
            type(QualifiedType::make(object.unqualified(), cv_none), n.at),
            new_object_node.initialization(), true);
        if (!done)
            return 0;
        uint32_t statement = c_statement(c, done);
        if (new_object_node.may_return_null())
            statement = if_statement(truth(variable()), statement, 0);
        items.append(statement);
        if (guard)
            items.append(c_statement(c, guard_clear(guard)));
    }
    items.append(cc::ast_builder_node(c, cc::AstNodeExpression, t, variable(),
                                      0, 0, 0, 0));
    return statement_expression(t, block(items));
}

uint32_t CLowering::element_loop(uint32_t first, cc::AstQualifiedType object,
                                 cc::AstQualifiedType size, uint32_t count,
                                 bool reverse, uint32_t each,
                                 QualifiedType built_type)
{
    cc::AstQualifiedType pointer = pointer_to(object);
    uint32_t i = c_local(c, size);
    uint32_t element = c_local(c, pointer);
    auto index = [&] { return c_variable(c, i, size); };
    auto counted = [&] { return c_variable(c, count, size); };
    Allocation bound(*this, element, pointer, count_symbol);
    /* [class.temporary]/4: a default argument's temporaries are destroyed
       "before the construction of the next array element" (no unwinding
       guards inside the loop yet) */
    bool guarded = temporaries_in_block;
    Collection own = collect(false);
    uint32_t done = expression(each);
    OwnedArray<uint32_t> own_before, after;
    collected(own, own_before, after);
    if (!done)
        return 0;
    uint32_t at_index =
        make(cc::AstNodeIndex, object, c_variable(c, first, pointer),
             to_ptrdiff(index()), 0, 0, cc::AstNodeFlagLvalue);
    PartialArray built;
    if (built_type != QualifiedType() && guarded)
        built = partial_array_cleanup(built_type, TokenIndex(), temporaries);
    OwnedArray<uint32_t> body_items;
    body_items.append(
        c_statement(c, assign(pointer, c_variable(c, element, pointer),
                              address_of(at_index, pointer))));
    if (built.guard) {
        /* counted in innermost elements, as the elements of an array of
           arrays are destroyed */
        QualifiedType innermost;
        element_destructor(built_type, innermost);
        uint64_t each_holds = element_count(built_type, innermost);
        uint32_t built_before = to_ptrdiff(index());
        if (each_holds)
            built_before = make(cc::AstNodeBinary, size, index(),
                                cc::ast_builder_integer(
                                    c, size, static_cast<int64_t>(each_holds)),
                                0, lex::LexTokenStar, 0);
        body_items.append(c_statement(
            c, partial_array_set(built, c_variable(c, first, pointer),
                                 built_before)));
    }
    for (uint32_t made_first : own_before)
        body_items.append(made_first);
    body_items.append(c_statement(c, done));
    for (uint32_t a : after)
        body_items.append(a);
    OwnedArray<uint32_t> items;
    items.append(c_declare(c, i));
    items.append(c_declare(c, element));
    items.append(counted_loop(i, size, counted(), reverse, block(body_items)));
    if (built.guard)
        items.append(c_statement(c, guard_clear(built.guard)));
    return block(items);
}

/* a variable symbol declared in items, assigned value if any */
static uint32_t declared_symbol(cc::Context *c, OwnedArray<uint32_t> &items,
                                cc::AstQualifiedType t)
{
    uint32_t s = c_local(c, t);
    items.append(c_declare(c, s));
    return s;
}

/* [dcl.init]/6: memset (first, 0, count * sizeof (element)); zero is not a
   null pointer to data member ([abi:data-member-pointers]) */
uint32_t CLowering::zero_elements(QualifiedType element, uint32_t first,
                                  uint32_t count, cc::AstQualifiedType size,
                                  TokenIndex at)
{
    if (analysis.holds_data_member_pointer(element))
        return fail("a zero-initialized array with a pointer to data member "
                    "in it",
                    at);
    cc::AstQualifiedType v = pointer_to(void_type);
    std::array<cc::AstQualifiedType, 3> parameters = {
        v, cc::ast_builder_type_basic(cc::AstTypeInt), size};
    uint32_t bytes =
        make(cc::AstNodeBinary, size, c_variable(c, count, size),
             cc::ast_builder_integer(
                 c, size, static_cast<int64_t>(analysis.size_of_type(element))),
             0, lex::LexTokenStar, 0);
    cc::AstQualifiedType pointer = pointer_to(type(element, at));
    std::array<uint32_t, 3> arguments = {
        cast(c_variable(c, first, pointer), v, cc::AstCastPointerToPointer),
        cc::ast_builder_integer(c, parameters[1], 0), bytes};
    uint32_t call = runtime_call(memset_function, "memset", v,
                                 parameters.data(), arguments.data(), 3);
    if (!call)
        return 0;
    return cast(call, void_type, cc::AstCastVoid);
}

/* [expr.new]/22 and [abi:array-cookies]: ({ size_t k = count; char *raw =
   allocation; T *p = (T *)raw; if (raw) { *(size_t *)raw = k; p = (T *)(raw
   + cookie); for each element: its initialization; } p; }), the test only
   when the allocation function may return null */
uint32_t CLowering::new_array(const SemanticNode &n, cc::AstQualifiedType t)
{
    auto new_object_node = n.as<SemanticNode::Kind::NewObject>();
    cc::AstQualifiedType size = ast_unqualified_type(
        type(node(new_object_node.element_count()).type, n.at));
    cc::AstQualifiedType bytes =
        pointer_to(cc::ast_builder_type_basic(cc::AstTypeChar));
    QualifiedType element = record(n.type).operand;
    cc::AstQualifiedType object = type(element, n.at);
    OwnedArray<uint32_t> items;
    uint32_t count = held_value(new_object_node.element_count(), size, items);
    if (!count)
        return 0;
    /* [expr.new]/28: the placement arguments kept for operator delete[], after the count as clang */
    if (!placement_arguments_save(n, bytes, items))
        return 0;
    uint32_t raw = 0;
    {
        Allocation bound(*this, allocated_symbol, allocated_type, count);
        raw = held_value(new_object_node.allocation(), bytes, items);
    }
    if (!raw) {
        saved_arguments.clear();
        return 0;
    }
    /* [expr.new]/25: before the elements' guard, so that they are destroyed
       before their storage is freed */
    uint32_t guard = allocation_guard(n, raw, bytes, items);
    saved_arguments.clear();
    if (failure.what)
        return 0;
    auto variable = [&](uint32_t s, cc::AstQualifiedType st) {
        return c_variable(c, s, st);
    };
    uint32_t p = declared_symbol(c, items, t);
    items.append(c_statement(
        c, assign(t, variable(p, t),
                  cast(variable(raw, bytes), t, cc::AstCastPointerToPointer))));
    OwnedArray<uint32_t> body;
    if (n.as<SemanticNode::Kind::NewObject>().cookie()) {
        cc::AstQualifiedType counts = pointer_to(size);
        uint32_t at_count =
            cast(variable(raw, bytes), counts, cc::AstCastPointerToPointer);
        /* (Apple's arm64: the element's size first) */
        if (target_id == pp::PpDarwin) {
            uint64_t bytes_each = analysis.size_of_type(element);
            body.append(c_statement(
                c, assign(size, dereference(at_count, size),
                          cc::ast_builder_integer(
                              c, size, static_cast<int64_t>(bytes_each)))));
            at_count = offset_pointer(variable(raw, bytes), 8, counts);
        }
        uint32_t stored = dereference(at_count, size);
        body.append(
            c_statement(c, assign(size, stored, variable(count, size))));
        body.append(c_statement(
            c, assign(t, variable(p, t),
                      offset_pointer(
                          variable(raw, bytes),
                          static_cast<int64_t>(
                              n.as<SemanticNode::Kind::NewObject>().cookie()),
                          t))));
    }
    if (new_object_node.initialization() &&
        node(new_object_node.initialization()).kind ==
            SemanticNode::Kind::Zero) {
        /* [dcl.init]/8: the elements zero-initialized, all at once */
        uint32_t zeroed = zero_elements(element, p, count, size, n.at);
        if (!zeroed)
            return 0;
        body.append(c_statement(c, zeroed));
    } else if (new_object_node.initialization() &&
               node(new_object_node.initialization()).kind ==
                   SemanticNode::Kind::InitializerList) {
        /* [dcl.init.aggr]: the listed elements in order, the rest zero */
        uint32_t zeroed = zero_elements(element, p, count, size, n.at);
        QualifiedType whole = node(new_object_node.initialization()).type;
        cc::AstQualifiedType listed_type = type(whole, n.at);
        uint32_t target =
            dereference(cast(variable(p, t), pointer_to(listed_type),
                             cc::AstCastPointerToPointer),
                        listed_type);
        uint32_t listed = initialize_list_into(
            target, whole, listed_type, new_object_node.initialization());
        if (!zeroed || !listed)
            return 0;
        body.append(c_statement(c, zeroed));
        body.append(c_statement(c, listed));
    } else if (new_object_node.initialization()) {
        uint32_t loop = element_loop(p, object, size, count, false,
                                     new_object_node.initialization(), element);
        if (!loop)
            return 0;
        body.append(loop);
    }
    if (!body.empty()) {
        uint32_t made = block(body);
        if (new_object_node.may_return_null())
            made = if_statement(truth(variable(raw, bytes)), made, 0);
        items.append(made);
    }
    if (guard)
        items.append(c_statement(c, guard_clear(guard)));
    items.append(cc::ast_builder_node(c, cc::AstNodeExpression, t,
                                      variable(p, t), 0, 0, 0, 0));
    return statement_expression(t, block(items));
}

/* [expr.delete]/6, /7 and [abi:array-cookies]: ({ T *p = operand; if (p) {
   char *raw = (char *)p - cookie; size_t k = *(size_t *)raw; each element,
   last first: its destruction; deallocation (raw, k * size + cookie); } }) */
uint32_t CLowering::delete_array(const SemanticNode &n)
{
    auto delete_object_node = n.as<SemanticNode::Kind::DeleteObject>();
    cc::AstQualifiedType t = type(delete_object_node.allocated(), n.at);
    cc::AstQualifiedType size =
        cc::ast_builder_type_basic(cc::AstTypeUnsignedLong);
    cc::AstQualifiedType bytes =
        pointer_to(cc::ast_builder_type_basic(cc::AstTypeChar));
    QualifiedType element = record(delete_object_node.allocated()).operand;
    cc::AstQualifiedType object =
        type(QualifiedType::make(element.unqualified(), cv_none), n.at);
    OwnedArray<uint32_t> items;
    uint32_t p = held_value(delete_object_node.operand(), t, items);
    if (!p)
        return 0;
    auto variable = [&](uint32_t s, cc::AstQualifiedType st) {
        return c_variable(c, s, st);
    };
    OwnedArray<uint32_t> body;
    uint32_t raw = declared_symbol(c, body, bytes);
    body.append(
        c_statement(c, assign(bytes, variable(raw, bytes),
                              offset_pointer(variable(p, t),
                                             -static_cast<int64_t>(
                                                 delete_object_node.cookie()),
                                             bytes))));
    uint32_t count = declared_symbol(c, body, size);
    uint32_t at_count = cast(variable(raw, bytes), pointer_to(size),
                             cc::AstCastPointerToPointer);
    if (target_id == pp::PpDarwin)
        at_count = offset_pointer(variable(raw, bytes), 8, pointer_to(size));
    uint32_t stored = dereference(at_count, size);
    body.append(c_statement(c, assign(size, variable(count, size), stored)));
    /* [expr.delete]/7: the deallocation function is called whether or not an element's destructor
       throws: with one that may, the storage's guard and the elements' (element_loop's partial
       array) */
    bool may_throw = delete_object_node.destruction() &&
                     destructor_may_throw(element) && saved_arguments.empty();
    uint32_t guard = 0;
    if (may_throw) {
        guard = deallocation_guard(delete_object_node.deallocation(),
                                   delete_object_node.cookie() != 0, raw, bytes,
                                   body);
        if (failure.what)
            return 0;
    }
    if (delete_object_node.destruction()) {
        QualifiedType built;
        if (may_throw)
            built = element;
        uint32_t loop = element_loop(p, object, size, count, true,
                                     delete_object_node.destruction(), built);
        if (!loop)
            return 0;
        body.append(loop);
    }
    if (guard)
        body.append(c_statement(c, guard_clear(guard)));
    Allocation bound(*this, raw, bytes, count);
    uint32_t deallocated = expression(delete_object_node.deallocation());
    if (!deallocated)
        return 0;
    body.append(c_statement(c, deallocated));
    items.append(if_statement(truth(variable(p, t)), block(body), 0));
    return statement_expression(void_type, block(items));
}

/* [expr.new]/9: ({ size_t k = count; k > SIZE_MAX / size ? SIZE_MAX : k *
   size; }): a size no allocation function can give when the product does
   not fit, as clang passes */
uint32_t CLowering::array_size(const SemanticNode &n)
{
    auto array_size_node = n.as<SemanticNode::Kind::ArraySize>();
    if (n.value() == 1 && !array_size_node.cookie())
        return expression(array_size_node.elements());
    cc::AstQualifiedType t = ast_unqualified_type(type(n.type, n.at));
    OwnedArray<uint32_t> items;
    uint32_t symbol = held_value(array_size_node.elements(), t, items);
    if (!symbol)
        return 0;
    auto variable = [&] { return c_variable(c, symbol, t); };
    auto constant = [&](uint64_t value) {
        return cc::ast_builder_integer(c, t, static_cast<int64_t>(value));
    };
    /* with an array cookie of d bytes: k > (SIZE_MAX - d) / size */
    uint32_t too_large =
        make(cc::AstNodeBinary, cc::ast_builder_type_basic(cc::AstTypeInt),
             variable(),
             constant((UINT64_MAX - array_size_node.cookie()) / n.value()), 0,
             lex::LexTokenGreater, 0);
    uint32_t product = make(cc::AstNodeBinary, t, variable(),
                            constant(n.value()), 0, lex::LexTokenStar, 0);
    if (array_size_node.cookie())
        product =
            make(cc::AstNodeBinary, t, product,
                 constant(array_size_node.cookie()), 0, lex::LexTokenPlus, 0);
    uint32_t chosen = make(cc::AstNodeConditional, t, too_large,
                           constant(UINT64_MAX), product, 0, 0);
    items.append(
        cc::ast_builder_node(c, cc::AstNodeExpression, t, chosen, 0, 0, 0, 0));
    return statement_expression(t, block(items));
}

/* [expr.delete]: ({ T *p = operand; if (p) { p->~T(); deallocation; } }) */
uint32_t CLowering::delete_object(const SemanticNode &n)
{
    auto delete_object_node = n.as<SemanticNode::Kind::DeleteObject>();
    if (!in_function)
        return fail("a delete-expression outside a function", n.at);
    if (delete_object_node.cookie())
        return delete_array(n);
    cc::AstQualifiedType t = type(delete_object_node.allocated(), n.at);
    OwnedArray<uint32_t> items;
    uint32_t symbol = held_value(delete_object_node.operand(), t, items);
    if (!symbol)
        return 0;
    std::array<uint32_t, 3> body;
    uint32_t count = 0;
    uint32_t destroyed = 0, deallocated = 0;
    auto variable = [&] { return c_variable(c, symbol, t); };
    if (n.as<SemanticNode::Kind::DeleteObject>().virtual_destructor() == 1) {
        /* [expr.delete]/3: a virtual destructor, the deleting destructor
           in the slot after the complete object one destroys and
           deallocates the most derived object ([abi:vtable-components]) */
        uint32_t callee =
            virtual_function(node(delete_object_node.destruction()).entity_b(),
                             variable(), n.at, 1);
        if (!callee)
            return 0;
        uint32_t argument = variable();
        uint32_t call = make(cc::AstNodeCall, void_type, callee,
                             cc::ast_builder_list(c, &argument, 1), 1, 0, 0);
        body[0] = c_statement(c, call);
        items.append(if_statement(truth(variable()), block(body.data(), 1), 0));
        return statement_expression(void_type, block(items));
    }
    uint32_t freed = symbol;
    if (n.as<SemanticNode::Kind::DeleteObject>().virtual_destructor() == 2) {
        /* [abi:vtable-components] ::delete: the most derived object's
           address, p plus the offset to top two entries before the address
           point, read before the destructor changes the table pointer */
        cc::AstQualifiedType offset_type =
            cc::ast_builder_type_basic(cc::AstTypeLong);
        cc::AstQualifiedType offsets = pointer_to(offset_type);
        uint32_t table = dereference(
            cast(variable(), pointer_to(offsets), cc::AstCastPointerToPointer),
            offsets);
        uint32_t top =
            make(cc::AstNodeIndex, offset_type, table,
                 to_ptrdiff(cc::ast_builder_integer(
                     c, cc::ast_builder_type_basic(cc::AstTypeInt), -2)),
                 0, 0, cc::AstNodeFlagLvalue);
        cc::AstQualifiedType character =
            cc::ast_builder_type_basic(cc::AstTypeChar);
        cc::AstQualifiedType bytes = pointer_to(character);
        uint32_t moved =
            make(cc::AstNodeAddress, bytes,
                 make(cc::AstNodeIndex, character,
                      cast(variable(), bytes, cc::AstCastPointerToPointer),
                      to_ptrdiff(top), 0, 0, cc::AstNodeFlagLvalue),
                 0, 0, 0, 0);
        /* (null: the operand is, and the table is not read) */
        freed = c_local(c, t);
        items.append(c_declare(c, freed, variable()));
        body[count++] =
            c_statement(c, assign(t, c_variable(c, freed, t),
                                  cast(moved, t, cc::AstCastPointerToPointer)));
    }
    /* [expr.delete]/7: freed when the destructor throws too */
    OwnedArray<uint32_t> guarded;
    uint32_t guard = 0;
    if (delete_object_node.destruction() &&
        destructor_may_throw(record(delete_object_node.allocated()).operand) &&
        saved_arguments.empty()) {
        guard = deallocation_guard(delete_object_node.deallocation(), false,
                                   freed, t, guarded);
        if (failure.what)
            return 0;
    }
    Allocation bound(*this, freed, t, count_symbol);
    if (n.as<SemanticNode::Kind::DeleteObject>().virtual_destructor() == 2) {
        uint32_t callee =
            virtual_function(node(delete_object_node.destruction()).entity_b(),
                             variable(), n.at);
        if (!callee)
            return 0;
        uint32_t argument = variable();
        destroyed = make(cc::AstNodeCall, void_type, callee,
                         cc::ast_builder_list(c, &argument, 1), 1, 0, 0);
    } else if (delete_object_node.destruction()) {
        destroyed = expression(delete_object_node.destruction());
    }
    deallocated = expression(delete_object_node.deallocation());
    if ((delete_object_node.destruction() && !destroyed) || !deallocated)
        return 0;
    if (destroyed && guard) {
        guarded.append(c_statement(c, destroyed));
        guarded.append(c_statement(c, guard_clear(guard)));
        body[count++] = block(guarded);
    } else if (destroyed)
        body[count++] = c_statement(c, destroyed);
    body[count++] = c_statement(c, deallocated);
    items.append(if_statement(truth(variable()), block(body.data(), count), 0));
    return statement_expression(void_type, block(items));
}

} // namespace cplusplus::lowering
