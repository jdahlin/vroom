/* member-pointers.cpp: pointers to members: their representation, conversions, comparisons, calls (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

/* ---- pointers to members ([dcl.mptr]) ------------------------------- */

uint32_t CLowering::null_member_pointer(QualifiedType t, TokenIndex at)
{
    if (record(record(t).operand).kind != Type::Kind::Function)
        return cc::ast_builder_integer(c, cc::ast_builder_type_ptrdiff(c), -1);
    uint32_t zero = cc::ast_builder_integer(
        c, cc::ast_builder_type_basic(cc::AstTypeInt), 0);
    return member_function_pointer_of(
        cast(zero, pointer_to(void_type), cc::AstCastNullPointer),
        cc::ast_builder_integer(c, cc::ast_builder_type_ptrdiff(c), 0), at);
}

/*
 * [abi:member-function-pointers]: "the basic ABI properties of member
 * function pointer types are those of the following class, where fnptr_t
 * is the appropriate function-pointer type for a member function of this
 * type: struct { fnptr_t ptr; ptrdiff_t adj; };": one C struct, ptr a
 * void *.  AArch64 has the 32-bit ARM representation: "the
 * this-adjustment stored in adj is left-shifted by one, and the low bit of
 * adj indicates whether ptr is a function pointer (including null) or the
 * offset of a v-table entry."  x86-64 has the generic one: ptr of a virtual
 * function is one plus its v-table offset, adj the adjustment itself.
 */
/* {ptr, adj}: an initializer */
uint32_t CLowering::member_function_pointer_of(uint32_t ptr, uint32_t adj,
                                               TokenIndex at)
{
    cc::AstQualifiedType t = member_function_pointer_type();
    std::array<uint32_t, 2> values = {ptr, adj};
    uint32_t init = make(cc::AstNodeInitializer, t, 0,
                         cc::ast_builder_list(c, values.data(), 2), 2, 0, 0);
    return init;
}

} // namespace cplusplus::lowering
