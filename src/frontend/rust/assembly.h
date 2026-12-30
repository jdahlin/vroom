/*
 * assembly.h: asm!, global_asm! and naked_asm! (reference.inline-assembly) as
 * they are written, and the registers that the operands may be in.
 */
#ifndef VCC_FRONTEND_RUST_ASSEMBLY_H
#define VCC_FRONTEND_RUST_ASSEMBLY_H

#include <optional>
#include <string_view>

#include "syntax.h"

namespace rust
{

/* what a register class or an explicit register is in */
enum class RegisterFile : uint8_t {
    General,
    Vector,
    /* what a value cannot be in: x87's, mmx, a mask */
    Other,
};

/* `reg` in in(reg), or "rax" */
struct AssemblyRegisterClass {
    RegisterFile file = RegisterFile::General;
    /* the registers an operand of it may get, by number */
    uint32_t allowed = 0;
    /* the size of the values it is for at most and at least */
    uint32_t most = 0, least = 0;
    /* what `{}` without a modifier is written with */
    char modifier = 0;
    /* the modifiers it has */
    std::string_view modifiers;
    bool is_explicit = false;
};

struct AssemblyOperand {
    enum class Kind : uint8_t { In, Out, InOut, Constant, Symbol, Label };
    static constexpr uint32_t none = UINT32_MAX;
    Kind kind = Kind::In;
    /* lateout, inlateout: an input may be in the same register */
    bool is_late = false;
    bool is_used = false; /* the template has it */
    Location at;
    Name name;
    AssemblyRegisterClass where;
    /* which value given to the call and which of its result it is; a Label's
       output: which of the labels */
    uint32_t input = none, output = none;
};

/* the template: a text, and the operand behind it */
struct AssemblyPiece {
    List<uint8_t> text;
    uint32_t operand = AssemblyOperand::none;
    char modifier = 0;
};

namespace assembly_option
{
inline constexpr uint32_t Pure = 1, NoMemory = 2, ReadOnly = 4,
                          PreservesFlags = 8, NoReturn = 16, NoStack = 32,
                          AttSyntax = 64, Raw = 128, MayUnwind = 256;
} // namespace assembly_option

/* a call of core's __asm that is one of the macros */
struct Assembly {
    enum class Kind : uint8_t { Inline, Global, Naked };
    Kind kind = Kind::Inline;
    Location at;
    List<AssemblyPiece> pieces;
    List<AssemblyOperand> operands;
    uint32_t options = 0;
    /* how many `label { }` there are.  The last of the call's results says to
       which it went, 0 for none */
    uint32_t labels = 0;
    /* what clobber_abi(...) says, by number */
    uint32_t general = 0, vector = 0;
};

/* none: the target has no such class or register */
std::optional<AssemblyRegisterClass> register_class(std::string_view name,
                                                    bool is_arm);
std::optional<AssemblyRegisterClass> explicit_register(std::string_view name,
                                                       bool is_arm);
/* why `name`, a register, is for no operand; null: it is for one */
const char *refused_register(std::string_view name, bool is_arm);
/* false: the target has no such ABI */
bool clobbered_by(std::string_view abi, bool is_arm, bool is_windows,
                  Assembly &by);
/* register `number` of a class as the template names it; modifier 0: none */
void write_register(OwnedArray<char> &out, const AssemblyRegisterClass &of,
                    uint32_t number, char modifier, bool is_arm);

} // namespace rust
#endif
