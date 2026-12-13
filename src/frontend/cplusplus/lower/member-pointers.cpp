/* member-pointers.cpp: pointers to members: their representation, conversions, comparisons, calls (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

/* ---- pointers to members ([dcl.mptr]) ------------------------------- */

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
cc::AstQualifiedType CLowering::member_function_pointer_type()
{
    if (member_function_pair)
        return member_function_pair;
    std::array<cc::AstQualifiedType, 2> fields = {
        pointer_to(void_type), cc::ast_builder_type_ptrdiff(c)};
    std::array<const char *, 2> names = {"ptr", "adj"};
    std::array<size_t, 2> lengths = {3, 3};
    std::array<uint32_t, 2> aligned = {0, 0};
    std::array<uint8_t, 2> packed = {0, 0};
    std::array<int32_t, 2> widths = {-1, -1};
    member_function_pair = cc::ast_builder_type_record(c, "", 0, false);
    cc::ast_builder_type_record_complete(
        c, member_function_pair, fields.data(), names.data(), lengths.data(),
        aligned.data(), packed.data(), widths.data(), 2);
    return member_function_pair;
}

/* {ptr, adj}: an initializer at namespace scope, an object in a
   function */
uint32_t CLowering::member_function_pointer_of(uint32_t ptr, uint32_t adj,
                                               TokenIndex at)
{
    cc::AstQualifiedType t = member_function_pointer_type();
    std::array<uint32_t, 2> values = {ptr, adj};
    uint32_t init = make(cc::AstNodeInitializer, t, 0,
                         cc::ast_builder_list(c, values.data(), 2), 2, 0, 0);
    if (!in_function)
        return init;
    return compound_literal_of(init, t);
}

/*
 * A member pointer constant: [expr.unary.op]/3.1's, or the null member
 * pointer value, through conversions.  [abi:data-member-pointers]: "A data
 * member pointer is represented as the data member's offset in bytes from
 * the address point of an object of the base type"; "A null data member
 * pointer is represented as an offset of -1."
 * [abi:member-function-pointers]: "A member function pointer for a
 * non-virtual member function is represented with ptr set to a pointer to
 * the function"; in the ARM representation "A virtual member function
 * pointer sets ptr to the v-table entry offset"; "A null member function
 * pointer sets ptr to a null function pointer and must ensure that the low
 * bit of adj is clear".
 */
uint32_t CLowering::member_pointer(SemanticIndex n)
{
    const SemanticNode &x = node(n);
    EntityIndex member = 0;
    int64_t adjustment = 0;
    if (!constants.member_pointer_value(n, member, adjustment))
        return fail("a pointer to member", x.at);
    return member_pointer_constant(x.type, member, adjustment, x.at);
}

uint32_t CLowering::member_pointer_constant(QualifiedType t, EntityIndex member,
                                            int64_t adjustment, TokenIndex at)
{
    if (!member)
        return null_member_pointer(t, at);
    cc::AstQualifiedType d = cc::ast_builder_type_ptrdiff(c);
    const Entity &f = analysis.entity_table[member];
    if (record(record(t).operand).kind != Type::Kind::Function)
        return cc::ast_builder_integer(
            c, d,
            static_cast<int64_t>(analysis.member_pointer_offset(member)) +
                adjustment);
    cc::AstQualifiedType vp = pointer_to(void_type);
    uint32_t ptr = 0;
    const int shift = member_function_adj_shift();
    int64_t adj = adjustment * (1 << shift);
    if (f.virtual_) {
        ptr = cast(cc::ast_builder_integer(
                       c, d,
                       static_cast<int64_t>(f.details().vtable_slot) *
                               static_cast<int64_t>(analysis.pointer_size()) +
                           (1 - shift)),
                   vp, cc::AstCastIntegerToPointer);
        adj |= shift;
    } else {
        uint32_t s = symbol(member, at);
        if (!s)
            return 0;
        cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagUsed);
        cc::AstQualifiedType ft = entity_type(member, at);
        ptr = cast(cast(make(cc::AstNodeVariable, ft, s, 0, 0, 0, 0),
                        pointer_to(ft), cc::AstCastFunctionDecay),
                   vp, cc::AstCastPointerToPointer);
    }
    return member_function_pointer_of(ptr, cc::ast_builder_integer(c, d, adj),
                                      at);
}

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

bool CLowering::null_member_slots(QualifiedType t, uint64_t base,
                                  OwnedArray<uint64_t> &offsets,
                                  OwnedArray<QualifiedType> &types)
{
    if (!analysis.holds_data_member_pointer(t))
        return true;
    const Type &k = record(t);
    if (k.kind == Type::Kind::Array) {
        uint64_t element = analysis.size_of_type(k.operand);
        uint64_t count = 0;
        if (element)
            count = analysis.size_of_type(t) / element;
        for (uint64_t i = 0; i < count; i++)
            if (!null_member_slots(k.operand, base + i * element, offsets,
                                   types))
                return false;
        return true;
    }
    if (k.kind == Type::Kind::PointerToMember) {
        offsets.append(base);
        types.append(t);
        return true;
    }
    if (k.kind != Type::Kind::ClassType)
        return false;
    const Entity &x = analysis.entity_table[k.entity];
    if (x.details().virtual_base_count)
        return false;
    for (EntityIndex b : analysis.bases_of(x))
        if (!null_member_slots(analysis.entity_table[b].type,
                               base + analysis.entity_table[b].details().offset,
                               offsets, types))
            return false;
    for (EntityIndex m : analysis.members_of(x)) {
        const Entity &member = analysis.entity_table[m];
        if (member.base_subobject)
            continue;
        if (!null_member_slots(member.type, base + member.details().offset,
                               offsets, types))
            return false;
    }
    return true;
}

/* [dcl.init]/6 an object holding pointers to data members, zero-initialized:
   a temporary of the full-expression, zeroed, then each pointer set to -1
   ([abi:data-member-pointers]) */
uint32_t CLowering::null_member_array(QualifiedType t, TokenIndex at)
{
    const Type &k = record(t);
    if (k.kind != Type::Kind::Array || !k.bound_known ||
        record(k.operand).kind != Type::Kind::PointerToMember ||
        record(record(k.operand).operand).kind == Type::Kind::Function)
        return 0;
    OwnedArray<uint32_t> nulls;
    for (uint64_t i = 0; i < k.bound; i++) {
        nulls.append(static_cast<uint32_t>(i));
        nulls.append(static_cast<uint32_t>(i));
        nulls.append(null_member_pointer(k.operand, at));
    }
    return make(cc::AstNodeInitializer, type(t, at), 0,
                cc::ast_builder_list(c, nulls.data(), nulls.size()),
                static_cast<uint32_t>(k.bound), 1, 0);
}

uint32_t CLowering::zero_in_place_nulling(const SemanticNode &x,
                                          QualifiedType object_type,
                                          uint32_t object,
                                          cc::AstQualifiedType t)
{
    OwnedArray<uint64_t> offsets;
    OwnedArray<QualifiedType> types;
    if (!null_member_slots(object_type, 0, offsets, types))
        return fail("a zero-initialized object with a pointer to data member "
                    "in it",
                    x.at);
    uint32_t result = zero_in_place(x, object_type, object, t);
    if (!result)
        return 0;
    cc::AstQualifiedType byte = cc::ast_builder_type_basic(cc::AstTypeChar);
    cc::AstQualifiedType bytes = pointer_to(byte);
    cc::AstQualifiedType offset_type = cc::ast_builder_type_ptrdiff(c);
    for (size_t i = 0; i < offsets.size(); i++) {
        cc::AstQualifiedType mt = type(types[i], x.at);
        uint32_t base = cast(address_of(object, pointer_to(t)), bytes,
                             cc::AstCastPointerToPointer);
        uint32_t at =
            make(cc::AstNodeIndex, byte, base,
                 cc::ast_builder_integer(c, offset_type,
                                         static_cast<int64_t>(offsets[i])),
                 0, 0, cc::AstNodeFlagLvalue);
        uint32_t slot =
            dereference(cast(make(cc::AstNodeAddress, bytes, at, 0, 0, 0, 0),
                             pointer_to(mt), cc::AstCastPointerToPointer),
                        mt);
        result = comma(void_type, result,
                       assign(mt, slot, null_member_pointer(types[i], x.at)));
    }
    return result;
}

uint32_t CLowering::zero_with_null_member_pointers(const SemanticNode &n)
{
    if (uint32_t nulls = null_member_array(n.type, n.at))
        return nulls;
    OwnedArray<uint64_t> offsets;
    OwnedArray<QualifiedType> types;
    if (!collecting || !null_member_slots(n.type, 0, offsets, types))
        return fail("a zero-initialized object with a pointer to data "
                    "member in it",
                    n.at);
    cc::AstQualifiedType t = type(n.type, n.at);
    uint32_t held = full_expression_temporary(t);
    uint32_t result = assign(t, c_variable(c, held, t),
                             make(cc::AstNodeZero, t, 0, 0, 0, 0, 0));
    cc::AstQualifiedType byte = cc::ast_builder_type_basic(cc::AstTypeChar);
    cc::AstQualifiedType bytes = pointer_to(byte);
    cc::AstQualifiedType pointer_size = cc::ast_builder_type_ptrdiff(c);
    for (size_t i = 0; i < offsets.size(); i++) {
        cc::AstQualifiedType mt = type(types[i], n.at);
        uint32_t base = cast(
            make(cc::AstNodeAddress, bytes, c_variable(c, held, t), 0, 0, 0, 0),
            bytes, cc::AstCastPointerToPointer);
        uint32_t at =
            make(cc::AstNodeIndex, byte, base,
                 cc::ast_builder_integer(c, pointer_size,
                                         static_cast<int64_t>(offsets[i])),
                 0, 0, cc::AstNodeFlagLvalue);
        uint32_t slot =
            dereference(cast(make(cc::AstNodeAddress, bytes, at, 0, 0, 0, 0),
                             pointer_to(mt), cc::AstCastPointerToPointer),
                        mt);
        result = comma(t, result,
                       assign(mt, slot, null_member_pointer(types[i], n.at)));
    }
    return comma(t, result, c_variable(c, held, t));
}

uint32_t CLowering::read_first(SemanticIndex n, Reread &r, const char *what)
{
    r = Reread();
    r.node = n;
    uint32_t p = expression(n);
    if (!p)
        return 0;
    r.type = ast_unqualified_type(type_of(p));
    if (side_effect_free(p) || rereadable_member_pointer(n))
        return p;
    if (!collecting)
        return fail(what, node(n).at);
    r.symbol = full_expression_temporary(r.type);
    return comma(r.type, assign(r.type, read_again(r), p), read_again(r));
}

/* a member pointer constant, or a variable's value, through member pointer
   conversions: lowered as new objects (compound literals) each time, with
   no effect */
bool CLowering::rereadable_member_pointer(SemanticIndex n) const
{
    EntityIndex member = 0;
    int64_t adjustment = 0;
    bool variable = false;
    return constants.member_pointer_value(n, member, adjustment, variable);
}

uint32_t CLowering::read_again(const Reread &r)
{
    if (!r.symbol)
        return expression(r.node);
    return c_variable(c, r.symbol, r.type);
}

/*
 * [conv.mem]/1, /2 and [expr.static.cast]/12: a constant is folded
 * (member_pointer); otherwise [abi:data-member-pointers]: "Base-to-derived
 * and derived-to-base conversions of a non-null data member pointer can be
 * performed by adding or subtracting (respectively) the static offset of
 * the base within the derived class" (p == -1 ? -1 : p + offset), and
 * [abi:member-function-pointers]: "in the 32-bit ARM representation, the
 * addend must be left-shifted by one.  Because the adjustment does not
 * factor into whether a member function pointer is null, this addition can
 * be done unconditionally when performing a conversion."
 */
uint32_t CLowering::member_pointer_conversion(const SemanticNode &n)
{
    auto conversion_node = n.as<SemanticNode::Kind::Conversion>();
    if (n.conversion() == ConversionKind::NullMemberPointer)
        return null_member_pointer(n.type, n.at);
    auto offset = static_cast<int64_t>(n.value);
    if (n.conversion() == ConversionKind::MemberPointerToBase)
        offset = -offset;
    EntityIndex member = 0;
    int64_t adjustment = 0;
    if (constants.member_pointer_value(conversion_node.operand(), member,
                                       adjustment))
        return member_pointer_constant(n.type, member, adjustment + offset,
                                       n.at);
    cc::AstQualifiedType d = cc::ast_builder_type_ptrdiff(c);
    if (record(record(n.type).operand).kind == Type::Kind::Function) {
        /* {p.ptr, p.adj + 2 * offset}, p read twice */
        if (!offset)
            return expression(conversion_node.operand());
        Reread r;
        uint32_t first = read_first(conversion_node.operand(), r,
                                    "a pointer to member function converted "
                                    "outside a statement");
        if (!first)
            return 0;
        uint32_t held = first;
        if (r.symbol)
            held = read_again(r);
        uint32_t adj =
            make(cc::AstNodeBinary, d,
                 cc::ast_builder_member(c, read_again(r), 1, d),
                 cc::ast_builder_integer(
                     c, d, offset * (1 << member_function_adj_shift())),
                 0, lex::LexTokenPlus, 0);
        uint32_t pair = member_function_pointer_of(
            cc::ast_builder_member(c, held, 0, pointer_to(void_type)), adj,
            n.at);
        if (!r.symbol)
            return pair;
        /* the temporary assigned before the pair reads it */
        return comma(r.type, first, pair);
    }
    if (!offset)
        return expression(conversion_node.operand());
    Reread r;
    uint32_t first = read_first(conversion_node.operand(), r,
                                "a pointer to data member converted "
                                "outside a statement");
    if (!first)
        return 0;
    uint32_t null = cc::ast_builder_integer(c, d, -1);
    uint32_t test = make(
        cc::AstNodeBinary, cc::ast_builder_type_basic(cc::AstTypeInt), first,
        cc::ast_builder_integer(c, d, -1), 0, lex::LexTokenEqualEqual, 0);
    uint32_t moved =
        make(cc::AstNodeBinary, d, read_again(r),
             cc::ast_builder_integer(c, d, offset), 0, lex::LexTokenPlus, 0);
    return make(cc::AstNodeConditional, d, test, null, moved, 0, 0);
}

/*
 * [expr.mptr.oper]/2: "The result is an object ... of the type specified
 * by the second operand": *(T *)((char *)object + p), the object's address
 * first ([expr.mptr.oper]/4: "the expression E1 is sequenced before the
 * expression E2").
 */
uint32_t CLowering::member_pointer_object(const SemanticNode &n)
{
    auto member_pointer_access_node =
        n.as<SemanticNode::Kind::MemberPointerAccess>();
    if (record(n.type).kind == Type::Kind::Function)
        return fail("a member function through a pointer to member outside "
                    "a call",
                    n.at);
    uint32_t object = expression(member_pointer_access_node.object());
    uint32_t offset = expression(member_pointer_access_node.pointer());
    if (!object || !offset)
        return 0;
    cc::AstQualifiedType byte = cc::ast_builder_type_basic(cc::AstTypeChar);
    cc::AstQualifiedType bytes = pointer_to(byte);
    cc::AstQualifiedType t = type(n.type, n.at);
    uint32_t base = cast(object, bytes, cc::AstCastPointerToPointer);
    /* C's operands are unsequenced: with effects in both, the object's
       address is held in a temporary first */
    uint32_t sequenced = 0;
    if (!side_effect_free(object) && !side_effect_free(offset)) {
        if (!collecting)
            return fail("a pointer to data member applied with effects in "
                        "both operands outside a statement",
                        n.at);
        uint32_t held = full_expression_temporary(bytes);
        sequenced = assign(bytes, c_variable(c, held, bytes), base);
        base = c_variable(c, held, bytes);
    }
    uint32_t at = make(cc::AstNodeIndex, byte, base, to_ptrdiff(offset), 0, 0,
                       cc::AstNodeFlagLvalue);
    uint32_t address = cast(make(cc::AstNodeAddress, bytes, at, 0, 0, 0, 0),
                            pointer_to(t), cc::AstCastPointerToPointer);
    if (sequenced)
        address = comma(pointer_to(t), sequenced, address);
    return dereference(address, t);
}

/*
 * [conv.bool]/1: "A zero value, null pointer value, or null member pointer
 * value is converted to false": [abi:data-member-pointers] p != -1;
 * [abi:member-function-pointers]: "A member function pointer is null if
 * ptr is equal to a null function pointer and (only when using the 32-bit
 * ARM representation) the low bit of adj is clear": p.ptr != 0 || (p.adj &
 * 1).
 */
uint32_t CLowering::member_pointer_test(SemanticIndex n, TokenIndex at)
{
    cc::AstQualifiedType i = cc::ast_builder_type_basic(cc::AstTypeInt);
    cc::AstQualifiedType d = cc::ast_builder_type_ptrdiff(c);
    if (record(record(node(n).type).operand).kind != Type::Kind::Function) {
        uint32_t p = expression(n);
        if (!p)
            return 0;
        return to_bool(make(cc::AstNodeBinary, i, p,
                            cc::ast_builder_integer(c, d, -1), 0,
                            lex::LexTokenExclamationEqual, 0));
    }
    cc::AstQualifiedType vp = pointer_to(void_type);
    Reread r;
    uint32_t first = read_first(n, r,
                                "a pointer to member function tested "
                                "outside a statement");
    if (!first)
        return 0;
    uint32_t ptr = cc::ast_builder_member(c, first, 0, vp);
    uint32_t adj = cc::ast_builder_member(c, read_again(r), 1, d);
    if (!member_function_adj_shift())
        return to_bool(make(
            cc::AstNodeUnary, i,
            make(cc::AstNodeUnary, i, ptr, 0, 0, lex::LexTokenExclamation, 0),
            0, 0, lex::LexTokenExclamation, 0));
    uint32_t odd =
        make(cc::AstNodeBinary, d, adj, cc::ast_builder_integer(c, d, 1), 0,
             lex::LexTokenAmpersand, 0);
    return to_bool(make(cc::AstNodeLogicalOr, i, ptr, odd, 0, 0, 0));
}

/*
 * [expr.eq]/4: "If two pointers to members are both the null member
 * pointer value, they compare equal. ... Otherwise, they compare equal if
 * and only if they would refer to the same member of the same most derived
 * object or the same subobject if indirection with a hypothetical object
 * of the associated class type were performed".  [abi:data-member-pointers]
 * as integers; [abi:member-function-pointers]: "Two member function
 * pointers are equal if they are both null or if their corresponding
 * values of ptr and adj are equal": a.ptr == b.ptr && (a.adj == b.adj ||
 * (a.ptr == 0 && ((a.adj | b.adj) & 1) == 0)).
 */
uint32_t CLowering::member_pointer_equality(const SemanticNode &n, int op)
{
    auto binary_node = n.as<SemanticNode::Kind::Binary>();
    cc::AstQualifiedType i = cc::ast_builder_type_basic(cc::AstTypeInt);
    cc::AstQualifiedType d = cc::ast_builder_type_ptrdiff(c);
    if (record(record(node(binary_node.left()).type).operand).kind !=
        Type::Kind::Function) {
        uint32_t a = expression(binary_node.left()),
                 b = expression(binary_node.right());
        if (!a || !b)
            return 0;
        return to_bool(
            make(cc::AstNodeBinary, i, a, b, 0, static_cast<uint16_t>(op), 0));
    }
    cc::AstQualifiedType vp = pointer_to(void_type);
    const char *what = "pointers to member functions compared outside a "
                       "statement";
    Reread ra, rb;
    uint32_t a = read_first(binary_node.left(), ra, what);
    if (!a)
        return 0;
    uint32_t b = read_first(binary_node.right(), rb, what);
    if (!b)
        return 0;
    auto binary_int = [&](uint32_t x, uint32_t y, int o) {
        return make(cc::AstNodeBinary, i, x, y, 0, static_cast<uint16_t>(o), 0);
    };
    uint32_t same_ptr = binary_int(cc::ast_builder_member(c, a, 0, vp),
                                   cc::ast_builder_member(c, b, 0, vp),
                                   lex::LexTokenEqualEqual);
    uint32_t same_adj =
        binary_int(cc::ast_builder_member(c, read_again(ra), 1, d),
                   cc::ast_builder_member(c, read_again(rb), 1, d),
                   lex::LexTokenEqualEqual);
    uint32_t null_ptr = make(cc::AstNodeUnary, i,
                             cc::ast_builder_member(c, read_again(ra), 0, vp),
                             0, 0, lex::LexTokenExclamation, 0);
    uint32_t both = make(cc::AstNodeBinary, d,
                         cc::ast_builder_member(c, read_again(ra), 1, d),
                         cc::ast_builder_member(c, read_again(rb), 1, d), 0,
                         lex::LexTokenPipe, 0);
    uint32_t even = binary_int(
        make(cc::AstNodeBinary, d, both, cc::ast_builder_integer(c, d, 1), 0,
             lex::LexTokenAmpersand, 0),
        cc::ast_builder_integer(c, d, 0), lex::LexTokenEqualEqual);
    /* (the generic representation: a null ptr is a null pointer) */
    uint32_t null = null_ptr;
    if (member_function_adj_shift())
        null = make(cc::AstNodeLogicalAnd, i, null_ptr, even, 0, 0, 0);
    uint32_t equal =
        make(cc::AstNodeLogicalAnd, i, same_ptr,
             make(cc::AstNodeLogicalOr, i, same_adj, null, 0, 0, 0), 0, 0, 0);
    if (op == lex::LexTokenExclamationEqual)
        equal =
            make(cc::AstNodeUnary, i, equal, 0, 0, lex::LexTokenExclamation, 0);
    return to_bool(equal);
}

/*
 * [expr.mptr.oper]/6: (E1.*E2)(args), as [abi:member-function-pointers]
 * says: "A call is performed as follows: Add the stored adjustment to the
 * this address.  If the member pointer stores a v-table entry offset,
 * load the v-table from the adjusted this address and call the v-table
 * entry at the stored offset.  Otherwise, call the stored function
 * pointer."  Into items: p = E2's value, o = (char *)E1's address + (p.adj
 * >> 1); the callee returned, (p.adj & 1 ? *(F **)(*(char **)o +
 * (ptrdiff_t)p.ptr) : (F *)p.ptr), and object o.
 */
uint32_t CLowering::member_function_call(const SemanticNode &n,
                                         OwnedArray<uint32_t> &items,
                                         uint32_t &object, bool expressions)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    const SemanticNode &access = node(call_node.callee());
    cc::AstQualifiedType vp = pointer_to(void_type);
    cc::AstQualifiedType d = cc::ast_builder_type_ptrdiff(c);
    cc::AstQualifiedType byte = cc::ast_builder_type_basic(cc::AstTypeChar);
    cc::AstQualifiedType bytes = pointer_to(byte);
    auto hold = [&](SemanticIndex value, cc::AstQualifiedType to) -> uint32_t {
        if (!expressions)
            return held_value(value, to, items);
        uint32_t lowered = expression(value);
        if (!lowered)
            return 0;
        if (record(node(value).type).kind == Type::Kind::Pointer)
            lowered = cast(lowered, to, cc::AstCastPointerToPointer);
        uint32_t symbol = full_expression_temporary(to);
        items.append(assign(to, c_variable(c, symbol, to), lowered));
        return symbol;
    };
    uint32_t address = hold(
        access.as<SemanticNode::Kind::MemberPointerAccess>().object(), bytes);
    if (!address)
        return 0;
    uint32_t pair =
        hold(access.as<SemanticNode::Kind::MemberPointerAccess>().pointer(),
             member_function_pointer_type());
    if (!pair)
        return 0;
    cc::AstQualifiedType t = member_function_pointer_type();
    auto read = [&](uint32_t s, cc::AstQualifiedType type_) {
        return c_variable(c, s, type_);
    };
    auto adj = [&] { return cc::ast_builder_member(c, read(pair, t), 1, d); };
    /* o = (char *)E1 + the adjustment */
    const int shift = member_function_adj_shift();
    uint32_t by = adj();
    if (shift)
        by =
            make(cc::AstNodeBinary, d, by, cc::ast_builder_integer(c, d, shift),
                 0, lex::LexTokenGreaterGreater, 0);
    uint32_t moved = make(cc::AstNodeIndex, byte, read(address, bytes), by, 0,
                          0, cc::AstNodeFlagLvalue);
    uint32_t adjusted =
        assign(bytes, read(address, bytes),
               make(cc::AstNodeAddress, bytes, moved, 0, 0, 0, 0));
    if (!expressions)
        adjusted = c_statement(c, adjusted);
    items.append(adjusted);
    const struct Type &pointer = record(
        node(access.as<SemanticNode::Kind::MemberPointerAccess>().pointer())
            .type);
    QualifiedType class_type_ = QualifiedType::make(
        analysis.entity_table[pointer.entity].type.unqualified(), cv_none);
    cc::AstQualifiedType ft =
        member_function_type(class_type_, pointer.operand, n.at);
    cc::AstQualifiedType fp = pointer_to(ft);
    /* *(F **)(*(char **)o + (ptrdiff_t)p.ptr) */
    uint32_t table = dereference(cast(read(address, bytes), pointer_to(bytes),
                                      cc::AstCastPointerToPointer),
                                 bytes);
    uint32_t slot = cast(cc::ast_builder_member(c, read(pair, t), 0, vp), d,
                         cc::AstCastPointerToInteger);
    if (!shift)
        slot = make(cc::AstNodeBinary, d, slot,
                    cc::ast_builder_integer(c, d, 1), 0, lex::LexTokenMinus, 0);
    uint32_t entry =
        make(cc::AstNodeIndex, byte, table, slot, 0, 0, cc::AstNodeFlagLvalue);
    uint32_t virtual_callee =
        dereference(cast(make(cc::AstNodeAddress, bytes, entry, 0, 0, 0, 0),
                         pointer_to(fp), cc::AstCastPointerToPointer),
                    fp);
    uint32_t direct_callee =
        cast(cc::ast_builder_member(c, read(pair, t), 0, vp), fp,
             cc::AstCastPointerToPointer);
    uint32_t flags = adj();
    if (!shift)
        flags = cast(cc::ast_builder_member(c, read(pair, t), 0, vp), d,
                     cc::AstCastPointerToInteger);
    uint32_t odd =
        make(cc::AstNodeBinary, d, flags, cc::ast_builder_integer(c, d, 1), 0,
             lex::LexTokenAmpersand, 0);
    object = cast(read(address, bytes), pointer_to(type(class_type_, n.at)),
                  cc::AstCastPointerToPointer);
    return make(cc::AstNodeConditional, fp, odd, virtual_callee, direct_callee,
                0, 0);
}

} // namespace cplusplus::lowering
