/* scopes.cpp: scopes: the destruction of objects, element loops, constructed flags, temporaries constructed (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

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
        return each_element(s, t, type(element, at), count, destructor, at);
    }
    uint32_t call = special_call(
        destructor, address_of(c_variable(c, s, t), pointer_to(t)), {}, at);
    if (!call)
        return 0;
    return c_statement(c, call);
}

uint32_t CLowering::each_element(uint32_t s, cc::AstQualifiedType array,
                                 cc::AstQualifiedType element, uint64_t bound,
                                 EntityIndex e, TokenIndex at)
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
    uint32_t call = special_call(e, address_of(object, pointer), {}, at);
    if (!call)
        return 0;
    OwnedArray<uint32_t> items;
    items.append(c_declare(c, i));
    items.append(counted_loop(
        i, index_type,
        cc::ast_builder_integer(c, index_type, static_cast<int64_t>(bound)),
        true, c_statement(c, call)));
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

} // namespace cplusplus::lowering
