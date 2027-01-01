/*
 * x86-builtin-call.h: a call of an x86 builtin as the front ends give it to the
 * code generator (include/codegen/x86-stencil.h): no node, no type of theirs.
 */
#ifndef VCC_FRONTEND_X86_BUILTIN_CALL_H
#define VCC_FRONTEND_X86_BUILTIN_CALL_H

#include <array>
#include <cstddef>
#include <cstdint>

namespace frontend
{

/* the size of what a builtin takes or gives (no bytes: void), and whether it is a vector */
struct X86Shape {
    uint32_t bytes = 0;
    bool is_vector = false;
};

/* a call of a builtin that a table of x86-64 code has */
struct X86BuiltinCall {
    static constexpr std::size_t MOST_ARGUMENTS = 32;
    enum class Table : uint8_t {
        None,
        Stencils,     /* frontend/x86-stencil-names.h */
        Instructions, /* frontend/x86-instructions.h */
    };
    struct Argument {
        X86Shape shape;
        /* an integer constant, its value converted to the parameter's type */
        bool is_constant = false;
        /* ... which the call itself does not say: a parameter of an inlined function */
        bool is_held = false;
        int64_t value = 0;
    };
    Table table = Table::None;
    uint32_t row = 0;
    uint32_t count = 0;
    X86Shape result;
    std::array<Argument, MOST_ARGUMENTS> arguments;

    bool is_known() const
    {
        return table != Table::None;
    }
};

} // namespace frontend

#endif
