/*
 * function.h: [dcl.fct] the semantic model's functions (doc/PLAN-sema2.md).
 * A member function ([class.mfct]) will be a Method, derived from this.
 */
#pragma once

#include "declaration.h"
#include "statement.h"

namespace cplusplus::sema2
{

/* [dcl.constexpr]/2: a function declared constexpr or consteval (an
   immediate function) */
enum class ConstexprKind : uint8_t {
    None,
    Constexpr,
    Consteval,
};

class Function : public Declaration
{
    SEMA2_HANDLE_OPTIONAL(Function)
    Function(const Storage &storage, uint32_t record)
        : Declaration(storage, record)
    {
    }
    /* [dcl.fct]/1: "function of (parameter-type-list) ... returning T":
       its return type T (no parameters yet) */
    Type return_type() const;
    /* [dcl.fct.def.general]/1: the function-body's compound-statement,
       once a definition gives it one */
    Optional<Statement> body() const;
    /* [dcl.constexpr]/1: the specifier all its declarations carry */
    ConstexprKind constexpr_kind() const;
    /* [basic.start.main]/1: the function is the program's main function */
    bool is_main() const;
    /* [class.mfct]: the class it is a member of, for a member function */
    Optional<Class> member_of() const;
};

} // namespace cplusplus::sema2
