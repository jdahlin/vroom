/*
 * Building VIR through typed operands (doc/PLAN-vir-typed-build.md TB1).
 *
 * vir::emit<Op::X>(f, [type,] flags, operands...) appends one instruction.  Its operands are the
 * row's non-empty fields (a, b, c) in order, each of the type its operand kind asks for:
 *
 *   a value                    vir::TypedValue (its id and type)
 *   an immediate               an unsigned integer
 *   a block                    vir::BlockId
 *   an extra list, signature   vir::Extra
 *   an asm template            vir::AsmTemplate
 *   a unit symbol              vir::SymbolRef
 *
 * so their number and kinds are checked when the call compiles: a value where a block belongs,
 * a missing operand or a stray one does not compile.  An opcode with one result type takes no
 * type.  What depends on the values (the result type against the row's set, each value's type
 * against its kind, the flags against the row's mask: T1-T3 of SPEC-vir.md 12) is checked by
 * VCHECK as the instruction is made.  vir::emit_of<Ops...>(f, op, ...) is the same for an
 * opcode chosen at run time among Ops, each of which must take these operands.
 */
#ifndef VCC_VIR_BUILD_H
#define VCC_VIR_BUILD_H

#include <bit>
#include <concepts>
#include <type_traits>

#include "common/fail.h"
#include "vir/vir.h"

namespace vir
{

/* an SSA value: an instruction's index (0: none) and its type */
struct TypedValue {
    uint32_t id = 0;
    vir::Type type = vir::Type::Void;
    TypedValue() = default;
    TypedValue(uint32_t value, vir::Type value_type)
        : id(value), type(value_type)
    {
    }
    explicit operator bool() const
    {
        return id != 0;
    }
};

/* a value whose type VIR fixes (doc/PLAN-vir-typed-build.md TB2): an address is a Ref<Type::Ptr>,
   a compare's result a Ref<Type::I32>.  It is a TypedValue; a TypedValue becomes one only
   explicitly, which checks its type */
template <vir::Type T> struct Ref : vir::TypedValue {
    static constexpr vir::Type fixed_type = T;
    Ref() : vir::TypedValue(0, T)
    {
    }
    explicit Ref(vir::TypedValue v) : vir::TypedValue(v)
    {
        VCHECK(v.id == 0 || v.type == T);
        type = T;
    }
};
using Pointer = vir::Ref<vir::Type::Ptr>;

struct BlockId {
    uint32_t id;
};
struct Extra { /* an offset into the function's extra words */
    uint32_t at;
};
struct AsmTemplate {
    uint32_t id;
};
struct SymbolRef {
    uint32_t id;
};

namespace detail
{

/* what an operand kind holds */
enum class OperandClass : uint8_t {
    None,
    Value,
    Immediate,
    Block,
    Extra,
    Template,
    Symbol
};

constexpr OperandClass operand_class(uint8_t kind)
{
    switch (kind) {
    case vir::VirOperandKindNone:
        return OperandClass::None;
    case vir::VirOperandKindImm:
        return OperandClass::Immediate;
    case vir::VirOperandKindBlk:
        return OperandClass::Block;
    case vir::VirOperandKindExt:
    case vir::VirOperandKindSig:
    case vir::VirOperandKindGrp:
        return OperandClass::Extra;
    case vir::VirOperandKindTpl:
        return OperandClass::Template;
    case vir::VirOperandKindSymref:
        return OperandClass::Symbol;
    default:
        return OperandClass::Value;
    }
}

/* the fields an opcode's operands go to, in order; how many */
struct OperandShape {
    std::array<uint8_t, 3> field{};
    std::array<OperandClass, 3> classes{};
    uint32_t count = 0;
};

constexpr OperandShape operand_shape(vir::Op op)
{
    OperandShape s;
    for (uint8_t k = 0; k < 3; k++) {
        OperandClass c = operand_class(vir::opcode_info(op).operand_kinds[k]);
        if (c == OperandClass::None)
            continue;
        s.field[s.count] = k;
        s.classes[s.count] = c;
        s.count++;
    }
    return s;
}

/* whether a value of type v can be an operand of kind kind, as far as the kind alone tells (the
   kinds that depend on the result's type say yes; the VCHECK decides) */
constexpr bool kind_may_take(uint8_t kind, vir::Type v)
{
    bool integer = v == vir::Type::I32 || v == vir::Type::I64;
    bool floating = v == vir::Type::F32 || v == vir::Type::F64;
    switch (kind) {
    case vir::VirOperandKindI:
        return integer;
    case vir::VirOperandKindX:
        return integer || v == vir::Type::Ptr;
    case vir::VirOperandKindF:
    case vir::VirOperandKindFp:
        return floating;
    case vir::VirOperandKindI32:
        return v == vir::Type::I32;
    case vir::VirOperandKindI64:
    case vir::VirOperandKindConstv:
        return v == vir::Type::I64;
    case vir::VirOperandKindF32:
        return v == vir::Type::F32;
    case vir::VirOperandKindF64:
        return v == vir::Type::F64;
    case vir::VirOperandKindPtr:
        return v == vir::Type::Ptr;
    case vir::VirOperandKindMulti:
        return v == vir::Type::Multi;
    default: /* T, Any, X, ...: of a type the row ties to the result, but never no value */
        return v != vir::Type::Void && v != vir::Type::Multi;
    }
}

/* a value whose type is fixed in its C++ type (a vir::Ref) */
template <typename T>
concept StaticallyTyped = requires { T::fixed_type; };

template <typename A, uint8_t Kind> constexpr bool operand_fits()
{
    using T = std::remove_cvref_t<A>;
    constexpr OperandClass C = operand_class(Kind);
    if constexpr (C == OperandClass::Value) {
        if constexpr (StaticallyTyped<T>)
            return std::derived_from<T, vir::TypedValue> &&
                   kind_may_take(Kind, T::fixed_type);
        else
            return std::derived_from<T, vir::TypedValue>;
    }
    return (C == OperandClass::Immediate && std::integral<T> &&
            !std::same_as<T, bool>) ||
           (C == OperandClass::Block && std::convertible_to<T, vir::BlockId>) ||
           (C == OperandClass::Extra && std::same_as<T, vir::Extra>) ||
           (C == OperandClass::Template && std::same_as<T, vir::AsmTemplate>) ||
           (C == OperandClass::Symbol && std::same_as<T, vir::SymbolRef>);
}

template <vir::Op O, typename... A, size_t... I>
constexpr bool operands_fit(std::index_sequence<I...>)
{
    [[maybe_unused]] constexpr OperandShape s = operand_shape(O);
    return (
        (operand_fits<A, vir::opcode_info(O).operand_kinds[s.field[I]]>()) &&
        ...);
}

/* the operands A... are what op O's row asks for, in number and kind */
template <vir::Op O, typename... A>
concept OperandsFit =
    vir::opcode_info(O).name != nullptr &&
    /* (a constant is vir::constant_add's: hash-consed, made before any block) */
    vir::opcode_info(O).form != vir::VirFormConst &&
    operand_shape(O).count == sizeof...(A) &&
    operands_fit<O, A...>(std::index_sequence_for<A...>{});

/* the one result type of op O, Type::Void when it has several */
constexpr vir::Type single_result_type(vir::Op op)
{
    uint32_t mask = vir::opcode_info(op).type_mask;
    if (!std::has_single_bit(mask))
        return vir::Type::Void;
    return static_cast<vir::Type>(std::countr_zero(mask));
}

template <vir::Op O>
concept SingleResultType =
    std::has_single_bit(uint32_t{vir::opcode_info(O).type_mask});

/* the flags word: flags of a wider type must fit in it (the opcode's mask is checked after) */
inline uint32_t flags_word(std::integral auto flags)
{
    VCHECK(std::in_range<uint32_t>(flags));
    return static_cast<uint32_t>(flags);
}

/* the word an operand is in its field */
inline uint32_t operand_word(vir::TypedValue v)
{
    return v.id;
}
/* an immediate is 32 bits, signed or not by its opcode: a wider value is a
   constant's (loud here, where cutting it would compute with another) */
inline uint32_t operand_word(std::integral auto immediate)
{
    VCHECK(std::in_range<uint32_t>(+immediate) ||
           std::in_range<int32_t>(+immediate));
    return static_cast<uint32_t>(immediate);
}
inline uint32_t operand_word(vir::BlockId b)
{
    return b.id;
}
inline uint32_t operand_word(vir::Extra x)
{
    return x.at;
}
inline uint32_t operand_word(vir::AsmTemplate t)
{
    return t.id;
}
inline uint32_t operand_word(vir::SymbolRef s)
{
    return s.id;
}

template <typename A>
void operand_check(uint8_t kind, vir::Type t, const A &operand)
{
    if constexpr (std::derived_from<std::remove_cvref_t<A>, vir::TypedValue>) {
        VCHECK(operand.id != 0);
        VCHECK(vir::operand_type_fits(kind, operand.type, t));
    }
}

template <typename... A>
vir::TypedValue emit_checked(vir::Function *f, vir::Op op, vir::Type t,
                             uint32_t flags, const A &...operands)
{
    const vir::OpcodeInfo &row = vir::opcode_info(op);
    /* after a limit was reached (the sticky fail) an operand may be the 0 a full table
       returned; the function is given up, as insn_add would */
    if (vir::is_failed())
        return {0, t};
    VCHECK(row.type_mask & vir::type_bit(t));
    VCHECK((flags & ~uint32_t{row.flags_mask}) == 0);
    [[maybe_unused]] OperandShape s = operand_shape(op);
    std::array<uint32_t, 3> w = {};
    uint32_t i = 0;
    ((operand_check(row.operand_kinds[s.field[i]], t, operands),
      w[s.field[i]] = operand_word(operands), i++),
     ...);
    return {vir::insn_add(f, op, t, flags, w[0], w[1], w[2]), t};
}

} // namespace detail

/* an instruction of opcode O and type t */
template <vir::Op O, typename... A>
    requires(!detail::SingleResultType<O> && detail::OperandsFit<O, A...>)
vir::TypedValue emit(vir::Function *f, vir::Type t, std::integral auto flags,
                     const A &...operands)
{
    return detail::emit_checked(f, O, t, detail::flags_word(flags),
                                operands...);
}

/* ... of the one type opcode O has, typed so */
template <vir::Op O, typename... A>
    requires(detail::SingleResultType<O> && detail::OperandsFit<O, A...>)
vir::Ref<detail::single_result_type(O)>
emit(vir::Function *f, std::integral auto flags, const A &...operands)
{
    return vir::Ref<detail::single_result_type(O)>(
        detail::emit_checked(f, O, detail::single_result_type(O),
                             detail::flags_word(flags), operands...));
}

/* an instruction of opcode op, one of Os, each of which takes these operands */
template <vir::Op... Os, typename... A>
    requires(detail::OperandsFit<Os, A...> && ...)
vir::TypedValue emit_of(vir::Function *f, vir::Op op, vir::Type t,
                        std::integral auto flags, const A &...operands)
{
    VCHECK(((op == Os) || ...));
    return detail::emit_checked(f, op, t, detail::flags_word(flags),
                                operands...);
}

} // namespace vir
#endif
