/*
 * registers.cpp: the register classes and registers of asm!
 * (reference.inline-assembly.register-operands).
 */
module;

#include <array>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

namespace
{

struct ClassRow {
    std::string_view name;
    AssemblyRegisterClass is;
};

/* ax, cx, dx, bx, si, di, r8, r9, r13, r14, r15: the others are the stack's
   or the code generator's */
constexpr uint32_t x86_general = 0xe3cfU, x86_vector = 0x3fffU;
constexpr uint32_t arm_general = 0x1ff8ffffU, arm_vector = 0x7fff00ffU;

constexpr auto x86_classes = std::to_array<ClassRow>({
    {.name = "reg",
     .is =
         {.allowed = x86_general, .most = 8, .least = 2, .modifiers = "lhxer"}},
    {.name = "reg_abcd",
     .is = {.allowed = 0xfU, .most = 8, .least = 2, .modifiers = "lhxer"}},
    {.name = "reg_byte",
     .is = {.allowed = x86_general, .most = 1, .least = 1, .modifier = 'l'}},
    {.name = "xmm_reg",
     .is = {.file = RegisterFile::Vector,
            .allowed = x86_vector,
            .most = 16,
            .least = 4,
            .modifier = 'x',
            .modifiers = "xyz"}},
    {.name = "ymm_reg",
     .is = {.file = RegisterFile::Vector,
            .allowed = x86_vector,
            .most = 32,
            .least = 4,
            .modifier = 'y',
            .modifiers = "xyz"}},
});

constexpr auto arm_classes = std::to_array<ClassRow>({
    {.name = "reg",
     .is = {.allowed = arm_general, .most = 8, .least = 1, .modifiers = "wx"}},
    {.name = "vreg",
     .is = {.file = RegisterFile::Vector,
            .allowed = arm_vector,
            .most = 16,
            .least = 1,
            .modifiers = "vbhsdq"}},
    {.name = "vreg_low16",
     .is = {.file = RegisterFile::Vector,
            .allowed = 0xffU,
            .most = 16,
            .least = 1,
            .modifiers = "vbhsdq"}},
});

/* the numbers are the instructions' */
constexpr auto x86_names = std::to_array<std::string_view>(
    {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di"});
constexpr auto x86_bytes = std::to_array<std::string_view>(
    {"al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil"});
constexpr auto x86_high =
    std::to_array<std::string_view>({"ah", "ch", "dh", "bh"});

/* the number behind `prefix`, less than `end` */
std::optional<uint32_t> numbered(std::string_view name, std::string_view prefix,
                                 uint32_t end)
{
    constexpr uint32_t base = 10;
    if (!name.starts_with(prefix) || name.size() == prefix.size() ||
        name.size() > prefix.size() + 2)
        return {};
    name.remove_prefix(prefix.size());
    if (name.size() > 1 && name[0] == '0')
        return {};
    uint32_t number = 0;
    for (const char c : name) {
        if (c < '0' || c > '9')
            return {};
        number = number * base + static_cast<uint32_t>(c - '0');
    }
    if (number >= end)
        return {};
    return number;
}

std::optional<AssemblyRegisterClass> one_of(std::string_view name,
                                            uint32_t number, bool is_arm)
{
    std::optional<AssemblyRegisterClass> made = register_class(name, is_arm);
    made->is_explicit = true;
    made->allowed = 1U << number;
    return made;
}

std::optional<AssemblyRegisterClass> x86_register(std::string_view name)
{
    for (uint32_t n = 0; n < x86_names.size(); n++) {
        std::string_view wide = name;
        if (name.size() == 3 && (name[0] == 'r' || name[0] == 'e'))
            wide.remove_prefix(1);
        if (wide == x86_names[n])
            return one_of("reg", n, false);
        if (name == x86_bytes[n])
            return one_of("reg_byte", n, false);
    }
    for (const std::string_view high : x86_high)
        if (name == high)
            return AssemblyRegisterClass{
                .file = RegisterFile::Other, .allowed = 0, .is_explicit = true};
    constexpr uint32_t first_numbered = 8, generals = 16, vectors = 16;
    std::string_view number = name;
    std::string_view of = "reg";
    if (name.ends_with('b'))
        of = "reg_byte";
    if (name.ends_with('b') || name.ends_with('w') || name.ends_with('d'))
        number.remove_suffix(1);
    if (const auto n = numbered(number, "r", generals);
        n && *n >= first_numbered)
        return one_of(of, *n, false);
    if (const auto n = numbered(name, "xmm", vectors))
        return one_of("xmm_reg", *n, false);
    for (const std::string_view wide : {"ymm", "zmm"})
        if (const auto n = numbered(name, wide, vectors))
            return one_of("ymm_reg", *n, false);
    constexpr uint32_t eight = 8, high_vectors = 32;
    const bool is_other =
        numbered(name, "k", eight) || numbered(name, "mm", eight) ||
        numbered(name, "tmm", eight) || numbered(name, "xmm", high_vectors) ||
        numbered(name, "ymm", high_vectors) ||
        numbered(name, "zmm", high_vectors) ||
        (name.size() == 5 && name.starts_with("st(") && name[4] == ')');
    if (is_other)
        return AssemblyRegisterClass{.file = RegisterFile::Other,
                                     .is_explicit = true};
    return {};
}

std::optional<AssemblyRegisterClass> arm_register(std::string_view name)
{
    constexpr uint32_t link = 30, generals = 31, vectors = 32;
    if (name == "lr")
        return one_of("reg", link, true);
    for (const std::string_view prefix : {"x", "w"})
        if (const auto n = numbered(name, prefix, generals))
            return one_of("reg", *n, true);
    for (const std::string_view prefix : {"v", "b", "h", "s", "d", "q"})
        if (const auto n = numbered(name, prefix, vectors))
            return one_of("vreg", *n, true);
    if (numbered(name, "p", generals) || name == "ffr")
        return AssemblyRegisterClass{.file = RegisterFile::Other,
                                     .is_explicit = true};
    return {};
}

void append(OwnedArray<char> &out, std::string_view text)
{
    for (const char c : text)
        out.push_back(c);
}

void append_number(OwnedArray<char> &out, uint32_t number)
{
    constexpr uint32_t base = 10;
    if (number >= base)
        out.push_back(static_cast<char>('0' + number / base));
    out.push_back(static_cast<char>('0' + number % base));
}

} // namespace

std::optional<AssemblyRegisterClass> register_class(std::string_view name,
                                                    bool is_arm)
{
    common::VspanRange<const ClassRow> rows = {
        x86_classes.data(), x86_classes.data() + x86_classes.size()};
    if (is_arm)
        rows = {arm_classes.data(), arm_classes.data() + arm_classes.size()};
    for (const ClassRow &row : rows)
        if (row.name == name)
            return row.is;
    return {};
}

std::optional<AssemblyRegisterClass> explicit_register(std::string_view name,
                                                       bool is_arm)
{
    if (is_arm)
        return arm_register(name);
    return x86_register(name);
}

const char *refused_register(std::string_view name, bool is_arm)
{
    constexpr uint32_t stack = 4, frame = 5, base = 3;
    constexpr uint32_t arm_base = 19, arm_platform = 18, arm_frame = 29;
    if (is_arm && (name == "sp" || name == "wsp"))
        return "the stack pointer cannot be used as an operand for inline asm";
    if (is_arm && (name == "xzr" || name == "wzr"))
        return "the zero register cannot be used as an operand for inline asm";
    if (is_arm && name == "fp")
        return "the frame pointer cannot be used as an operand for inline asm";
    if (!is_arm && (name == "ip" || name == "eip" || name == "rip"))
        return "the instruction pointer cannot be used as an operand for "
               "inline asm";
    const std::optional<AssemblyRegisterClass> found =
        explicit_register(name, is_arm);
    if (!found || found->file != RegisterFile::General)
        return nullptr;
    if (is_arm && found->allowed == 1U << arm_base)
        return "x19 is used internally by LLVM and cannot be used as an "
               "operand for inline asm";
    if (is_arm && found->allowed == 1U << arm_platform)
        return "x18 is a reserved register on this target";
    if ((is_arm && found->allowed == 1U << arm_frame) ||
        (!is_arm && found->allowed == 1U << frame))
        return "the frame pointer cannot be used as an operand for inline asm";
    if (!is_arm && found->allowed == 1U << stack)
        return "the stack pointer cannot be used as an operand for inline asm";
    if (!is_arm && found->allowed == 1U << base)
        return "rbx is used internally by LLVM and cannot be used as an "
               "operand for inline asm";
    return nullptr;
}

bool clobbered_by(std::string_view abi, bool is_arm, bool is_windows,
                  Assembly &by)
{
    constexpr uint32_t sysv = 0xfc7U, microsoft = 0xf07U, all = 0xffffU,
                       low = 0x3fU, aapcs = 0x4003ffffU, platform = 1U << 18;
    const bool is_native =
        abi == "C" || abi == "system" || abi == "cdecl" || abi == "efiapi";
    if (is_arm) {
        if (!is_native)
            return false;
        by.general |= aapcs & ~platform;
        by.vector |= UINT32_MAX;
        return true;
    }
    if (abi == "win64" || abi == "efiapi" || (is_native && is_windows)) {
        by.general |= microsoft;
        by.vector |= low;
        return true;
    }
    if (abi != "sysv64" && !is_native)
        return false;
    by.general |= sysv;
    by.vector |= all;
    return true;
}

void write_register(OwnedArray<char> &out, const AssemblyRegisterClass &of,
                    uint32_t number, char modifier, bool is_arm)
{
    if (!modifier)
        modifier = of.modifier;
    if (is_arm) {
        if (!modifier && of.file == RegisterFile::General)
            modifier = 'x';
        if (!modifier)
            modifier = 'v';
        out.push_back(modifier);
        append_number(out, number);
        return;
    }
    if (of.file == RegisterFile::Vector) {
        out.push_back(modifier);
        append(out, "mm");
        append_number(out, number);
        return;
    }
    if (number >= x86_names.size()) {
        out.push_back('r');
        append_number(out, number);
        if (modifier == 'e')
            out.push_back('d');
        if (modifier == 'x')
            out.push_back('w');
        if (modifier == 'l')
            out.push_back('b');
        return;
    }
    if (modifier == 'h') {
        append(out, x86_high[number % x86_high.size()]);
    } else if (modifier == 'l') {
        append(out, x86_bytes[number]);
    } else {
        if (modifier != 'x')
            out.push_back('r');
        if (modifier == 'e')
            out[out.size() - 1] = 'e';
        append(out, x86_names[number]);
    }
}

} // namespace rust

} // extern "C++"
