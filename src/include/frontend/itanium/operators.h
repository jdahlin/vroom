/*
 * The operator encodings, the one table of them: the name of an operator
 * function, and the operator of an expression (the <unary operator-name>,
 * <binary operator-name> and <ternary operator-name> of expressions).
 * [abi:mangling-operator]:
 *
 *     <operator-name> ::= nw  # new
 *                     ::= na  # new[]
 *                     ::= dl  # delete
 *                     ::= da  # delete[]
 *                     ::= aw  # co_await
 *                     ::= ps  # + (unary)
 *                     ::= ng  # - (unary)
 *                     ::= ad  # & (unary)
 *                     ::= de  # * (unary)
 *                     ::= co  # ~
 *                     ::= pl  # +
 *                     ::= mi  # -
 *                     ::= ml  # *
 *                     ::= dv  # /
 *                     ::= rm  # %
 *                     ::= an  # &
 *                     ::= or  # |
 *                     ::= eo  # ^
 *                     ::= aS  # =
 *                     ::= pL  # +=
 *                     ::= mI  # -=
 *                     ::= mL  # *=
 *                     ::= dV  # /=
 *                     ::= rM  # %=
 *                     ::= aN  # &=
 *                     ::= oR  # |=
 *                     ::= eO  # ^=
 *                     ::= ls  # <<
 *                     ::= lS  # <<=
 *                     ::= eq  # ==
 *                     ::= ne  # !=
 *                     ::= lt  # <
 *                     ::= le  # <=
 *                     ::= ss  # <=>
 *                     ::= nt  # !
 *                     ::= aa  # &&
 *                     ::= oo  # ||
 *                     ::= pp  # ++ (postfix in <expression> context)
 *                     ::= mm  # -- (postfix in <expression> context)
 *                     ::= cm  # ,
 *                     ::= pm  # ->*
 *                     ::= pt  # ->
 *                     ::= cl  # ()
 *                     ::= ix  # []
 *                     ::= qu  # ?
 *
 * and rs (>>), rS (>>=), gt (>) and ge (>=), which the section's table has
 * and work/spec/itanium-abi-grammar.tsv's extraction of it lacks.
 *
 * A row: the section's table, in its order (a name starts with its code:
 * NtLogicalNot is nt); arity its operand count (0 for the allocation
 * functions and the call, whose count varies).  The token an operator is
 * written with is the C++ front end's to know (operator_tokens,
 * frontend/cplusplus/sema2/lower/mangling.cpp).
 */
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace itanium
{

/* the operators */
enum class OperatorName : uint8_t {
    NwNew,
    NaNewArray,
    DlDelete,
    DaDeleteArray,
    AwCoAwait,
    PsUnaryPlus,
    NgNegate,
    AdAddressOf,
    DeDereference,
    CoComplement,
    PlPlus,
    MiMinus,
    MlMultiply,
    DvDivide,
    RmRemainder,
    AnBitwiseAnd,
    OrBitwiseOr,
    EoExclusiveOr,
    ASAssign,
    PLPlusAssign,
    MIMinusAssign,
    MLMultiplyAssign,
    DVDivideAssign,
    RMRemainderAssign,
    ANAndAssign,
    OROrAssign,
    EOExclusiveOrAssign,
    LsLeftShift,
    RsRightShift,
    LSLeftShiftAssign,
    RSRightShiftAssign,
    EqEqual,
    NeNotEqual,
    LtLess,
    GtGreater,
    LeLessEqual,
    GeGreaterEqual,
    SsThreeWayCompare,
    NtLogicalNot,
    AaLogicalAnd,
    OoLogicalOr,
    PpIncrement,
    MmDecrement,
    CmComma,
    PmPointerToMember,
    PtArrow,
    DsDotStar,
    ClCall,
    IxSubscript,
    QuConditional,
    None,
};

struct OperatorEncoding {
    OperatorName kind;
    const char *encoding;
    uint8_t arity;
};

/* in OperatorName's order: code(OperatorName) reads it by index */
inline constexpr auto operator_encodings = std::to_array<OperatorEncoding>({
    {.kind = OperatorName::NwNew, .encoding = "nw", .arity = 0},
    {.kind = OperatorName::NaNewArray, .encoding = "na", .arity = 0},
    {.kind = OperatorName::DlDelete, .encoding = "dl", .arity = 0},
    {.kind = OperatorName::DaDeleteArray, .encoding = "da", .arity = 0},
    {.kind = OperatorName::AwCoAwait, .encoding = "aw", .arity = 1},
    {.kind = OperatorName::PsUnaryPlus, .encoding = "ps", .arity = 1},
    {.kind = OperatorName::NgNegate, .encoding = "ng", .arity = 1},
    {.kind = OperatorName::AdAddressOf, .encoding = "ad", .arity = 1},
    {.kind = OperatorName::DeDereference, .encoding = "de", .arity = 1},
    {.kind = OperatorName::CoComplement, .encoding = "co", .arity = 1},
    {.kind = OperatorName::PlPlus, .encoding = "pl", .arity = 2},
    {.kind = OperatorName::MiMinus, .encoding = "mi", .arity = 2},
    {.kind = OperatorName::MlMultiply, .encoding = "ml", .arity = 2},
    {.kind = OperatorName::DvDivide, .encoding = "dv", .arity = 2},
    {.kind = OperatorName::RmRemainder, .encoding = "rm", .arity = 2},
    {.kind = OperatorName::AnBitwiseAnd, .encoding = "an", .arity = 2},
    {.kind = OperatorName::OrBitwiseOr, .encoding = "or", .arity = 2},
    {.kind = OperatorName::EoExclusiveOr, .encoding = "eo", .arity = 2},
    {.kind = OperatorName::ASAssign, .encoding = "aS", .arity = 2},
    {.kind = OperatorName::PLPlusAssign, .encoding = "pL", .arity = 2},
    {.kind = OperatorName::MIMinusAssign, .encoding = "mI", .arity = 2},
    {.kind = OperatorName::MLMultiplyAssign, .encoding = "mL", .arity = 2},
    {.kind = OperatorName::DVDivideAssign, .encoding = "dV", .arity = 2},
    {.kind = OperatorName::RMRemainderAssign, .encoding = "rM", .arity = 2},
    {.kind = OperatorName::ANAndAssign, .encoding = "aN", .arity = 2},
    {.kind = OperatorName::OROrAssign, .encoding = "oR", .arity = 2},
    {.kind = OperatorName::EOExclusiveOrAssign, .encoding = "eO", .arity = 2},
    {.kind = OperatorName::LsLeftShift, .encoding = "ls", .arity = 2},
    {.kind = OperatorName::RsRightShift, .encoding = "rs", .arity = 2},
    {.kind = OperatorName::LSLeftShiftAssign, .encoding = "lS", .arity = 2},
    {.kind = OperatorName::RSRightShiftAssign, .encoding = "rS", .arity = 2},
    {.kind = OperatorName::EqEqual, .encoding = "eq", .arity = 2},
    {.kind = OperatorName::NeNotEqual, .encoding = "ne", .arity = 2},
    {.kind = OperatorName::LtLess, .encoding = "lt", .arity = 2},
    {.kind = OperatorName::GtGreater, .encoding = "gt", .arity = 2},
    {.kind = OperatorName::LeLessEqual, .encoding = "le", .arity = 2},
    {.kind = OperatorName::GeGreaterEqual, .encoding = "ge", .arity = 2},
    {.kind = OperatorName::SsThreeWayCompare, .encoding = "ss", .arity = 2},
    {.kind = OperatorName::NtLogicalNot, .encoding = "nt", .arity = 1},
    {.kind = OperatorName::AaLogicalAnd, .encoding = "aa", .arity = 2},
    {.kind = OperatorName::OoLogicalOr, .encoding = "oo", .arity = 2},
    {.kind = OperatorName::PpIncrement, .encoding = "pp", .arity = 1},
    {.kind = OperatorName::MmDecrement, .encoding = "mm", .arity = 1},
    {.kind = OperatorName::CmComma, .encoding = "cm", .arity = 2},
    {.kind = OperatorName::PmPointerToMember, .encoding = "pm", .arity = 2},
    {.kind = OperatorName::PtArrow, .encoding = "pt", .arity = 2},
    {.kind = OperatorName::DsDotStar, .encoding = "ds", .arity = 2},
    {.kind = OperatorName::ClCall, .encoding = "cl", .arity = 0},
    {.kind = OperatorName::IxSubscript, .encoding = "ix", .arity = 2},
    {.kind = OperatorName::QuConditional, .encoding = "qu", .arity = 3},
});

/* row i is the row of the enumerator of value i, and no enumerator lacks
   one */
consteval bool operator_encodings_in_order()
{
    for (size_t i = 0; i < operator_encodings.size(); i++)
        if (static_cast<size_t>(operator_encodings[i].kind) != i)
            return false;
    return true;
}
static_assert(operator_encodings_in_order(),
              "operator_encodings: a row out of OperatorName's order");
static_assert(operator_encodings.size() ==
                  static_cast<size_t>(OperatorName::None),
              "operator_encodings: a row for each enumerator of OperatorName");

constexpr const char *code(OperatorName kind)
{
    return operator_encodings[static_cast<size_t>(kind)].encoding;
}

} // namespace itanium
