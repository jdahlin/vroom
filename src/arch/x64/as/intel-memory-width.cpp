/* intel-memory-width.cpp: x86-64 assembler, Intel syntax: what "size ptr" says of an instruction.
 * AT&T syntax has the width of a memory operand in the mnemonic (fldl, cvtsi2sdq, vcvtpd2psy) or in
 * the registers beside it.  Here the width written becomes that suffix, or is checked against the
 * one the mnemonic and the registers give. */
module;

#include <array>
#include <stddef.h>
#include <string.h>
#include <string_view>

module as;

import :internal;
import :x64;

extern "C++" {

namespace as
{

/* a mnemonic with one width of memory whatever its registers are */
struct X64FixedWidth {
    std::string_view name;
    int bytes; /* 0: any, the operand is an area */
};

/* the bytes of the element a letter names, 0 for none */
static int x64_element_bytes(char letter)
{
    switch (letter) {
    case 'b':
        return 1;
    case 'w':
        return 2;
    case 'd':
        return 4;
    case 'q':
        return 8;
    default:
        return 0;
    }
}

static const X64FixedWidth *
x64_fixed_width_find(common::VspanRange<const X64FixedWidth> rows,
                     std::string_view name)
{
    for (const auto &row : rows)
        if (row.name == name)
            return &row;
    return nullptr;
}

/* the element of an operation on packed or scalar numbers, by the end of its name */
static int x64_name_element(std::string_view name)
{
    if (name.ends_with("ps") || name.ends_with("ss"))
        return 4;
    if (name.ends_with("pd"))
        return 8;
    if (name.ends_with("sd") && !name.starts_with('p'))
        return 8;
    if (name.ends_with("ph") || name.ends_with("sh"))
        return 2;
    return x64_element_bytes(name.back());
}

/* pmovzxbw, pmovqd: a vector of the wider elements in a register, the narrower ones in memory */
static int x64_element_move_width(std::string_view name, int vector)
{
    int from = x64_element_bytes(name[name.size() - 2]);
    int to = x64_element_bytes(name.back());

    if (!from || !to)
        return 0;
    if (from < to)
        return vector * from / to;
    return vector * to / from;
}

/* the lanes of broadcasti32x4, insertf128 and their like: 0 when the name has none */
static int x64_lanes_width(std::string_view name)
{
    if (!name.starts_with("broadcast") && !name.starts_with("insert") &&
        !name.starts_with("extract"))
        return 0;
    if (name.ends_with("32x2"))
        return 8;
    if (name.ends_with("128") || name.ends_with("32x4") ||
        name.ends_with("64x2"))
        return 16;
    if (name.ends_with("32x8") || name.ends_with("64x4"))
        return 32;
    return 0;
}

/* the bytes of memory an instruction on vector or mask registers has.  name: without its v; vector:
 * the width of its first register; counted: registers alone stand beside the memory */
static int x64_vector_memory_width(std::string_view name, int vector,
                                   bool counted)
{
    static constexpr auto fixed = std::to_array<X64FixedWidth>(
        {{.name = "movd", .bytes = 4},      {.name = "movq", .bytes = 8},
         {.name = "movlps", .bytes = 8},    {.name = "movhps", .bytes = 8},
         {.name = "movlpd", .bytes = 8},    {.name = "movhpd", .bytes = 8},
         {.name = "insertps", .bytes = 4},  {.name = "extractps", .bytes = 4},
         {.name = "pinsrb", .bytes = 1},    {.name = "pinsrw", .bytes = 2},
         {.name = "pinsrd", .bytes = 4},    {.name = "pinsrq", .bytes = 8},
         {.name = "pextrb", .bytes = 1},    {.name = "pextrw", .bytes = 2},
         {.name = "pextrd", .bytes = 4},    {.name = "pextrq", .bytes = 8},
         {.name = "cvtpd2pi", .bytes = 16}, {.name = "cvttpd2pi", .bytes = 16},
         {.name = "cvtpi2ps", .bytes = 8},  {.name = "cvtpi2pd", .bytes = 8},
         {.name = "ldmxcsr", .bytes = 4},   {.name = "stmxcsr", .bytes = 4}});
    static constexpr auto halves = std::to_array<std::string_view>(
        {"cvtdq2pd", "cvtudq2pd", "cvtps2pd", "cvtph2ps", "cvtps2ph",
         "cvtps2qq", "cvtps2uqq", "cvttps2qq", "cvttps2uqq"});
    static constexpr auto counts = std::to_array<std::string_view>(
        {"psllw", "pslld", "psllq", "psrlw", "psrld", "psrlq", "psraw", "psrad",
         "psraq"});

    if (const X64FixedWidth *row = x64_fixed_width_find(
            common::vspan(fixed.data(), fixed.size()), name))
        return row->bytes;
    if (int lanes = x64_lanes_width(name))
        return lanes;
    if (name.starts_with("pbroadcast") || name.starts_with("broadcast"))
        return x64_name_element(name);
    if (name == "movddup" && vector == 16)
        return 8;
    if (vector == 8 && name.starts_with("punpckl"))
        return 4;
    if (name.starts_with("pmov"))
        return x64_element_move_width(name, vector);
    for (std::string_view half : halves)
        if (name == half)
            return vector / 2;
    if (counted)
        for (std::string_view shift : counts)
            if (name == shift && vector > 16)
                return 16;
    /* the source of a scalar conversion is before the 2 */
    for (size_t i = 2; i + 1 < name.size(); i++)
        if (name[i] == '2' && name.starts_with("cvt"))
            if (name[i - 2] == 's' &&
                (name[i - 1] == 's' || name[i - 1] == 'd'))
                return x64_name_element({name.data(), i});
    if (!name.starts_with('p') &&
        (name.ends_with("ss") || name.ends_with("sd") || name.ends_with("sh")))
        return x64_name_element(name);
    return vector;
}

/* the suffix by which AT&T syntax names the width of an x87 instruction's memory: the number is
 * an integer in fi..., else floating point.  Null: not such an instruction; empty: a width it
 * does not have */
static const char *x64_x87_suffix(std::string_view name, int bytes)
{
    static constexpr auto reals = std::to_array<std::string_view>(
        {"fld", "fst", "fstp", "fadd", "fmul", "fsub", "fsubr", "fdiv", "fdivr",
         "fcom", "fcomp"});
    static constexpr auto integers = std::to_array<std::string_view>(
        {"fild", "fist", "fistp", "fisttp", "fiadd", "fimul", "fisub", "fisubr",
         "fidiv", "fidivr", "ficom", "ficomp"});

    for (std::string_view real : reals) {
        if (name != real)
            continue;
        if (bytes == 4)
            return "s";
        if (bytes == 8)
            return "l";
        if (bytes == 10 && (name == "fld" || name == "fstp"))
            return "t";
        return "";
    }
    for (std::string_view integer : integers) {
        if (name != integer)
            continue;
        if (bytes == 2)
            return "s";
        if (bytes == 4)
            return "l";
        if (bytes == 8 &&
            (name == "fild" || name == "fistp" || name == "fisttp"))
            return "ll";
        return "";
    }
    return nullptr;
}

/* what the width adds to the name of an instruction without a register that tells it */
static const char *x64_memory_suffix(std::string_view name, int bytes)
{
    static constexpr auto narrowing = std::to_array<std::string_view>(
        {"vcvtpd2ps", "vcvtpd2dq", "vcvttpd2dq", "vcvtpd2udq", "vcvttpd2udq",
         "vcvtqq2ps", "vcvtuqq2ps", "vfpclassps", "vfpclasspd"});

    for (std::string_view conversion : narrowing) {
        if (name != conversion)
            continue;
        switch (bytes) {
        case 16:
            return "x";
        case 32:
            return "y";
        case 64:
            return "z";
        default:
            return "";
        }
    }
    if (name.starts_with("cvtsi2s") || name.starts_with("vcvtsi2s") ||
        name.starts_with("vcvtusi2s")) {
        if (bytes == 4)
            return "l";
        if (bytes == 8)
            return "q";
        return "";
    }
    return nullptr;
}

/* a string instruction's name ends in its element: d in Intel syntax, l in AT&T's */
bool x64_string_name(std::string_view name)
{
    std::string_view stem = name;

    stem.remove_suffix(1);
    return x64_element_bytes(name.back()) != 0 &&
           (stem == "movs" || stem == "cmps" || stem == "scas" ||
            stem == "lods" || stem == "stos" || stem == "ins" ||
            stem == "outs");
}

static bool x64_is_shift(std::string_view name)
{
    return name == "shl" || name == "sal" || name == "shr" || name == "sar" ||
           name == "rol" || name == "ror" || name == "rcl" || name == "rcr";
}

static bool x64_is_bit_test(std::string_view name)
{
    return name == "bt" || name == "btc" || name == "btr" || name == "bts";
}

/* instructions on memory alone whose AT&T names have no suffix */
static constexpr auto x64_unsuffixed = std::to_array<X64FixedWidth>(
    {{.name = "clflush", .bytes = 1},     {.name = "clflushopt", .bytes = 1},
     {.name = "clwb", .bytes = 1},        {.name = "cldemote", .bytes = 1},
     {.name = "invlpg", .bytes = 1},      {.name = "prefetch", .bytes = 1},
     {.name = "prefetchw", .bytes = 1},   {.name = "prefetchwt1", .bytes = 1},
     {.name = "prefetchnta", .bytes = 1}, {.name = "prefetcht0", .bytes = 1},
     {.name = "prefetcht1", .bytes = 1},  {.name = "prefetcht2", .bytes = 1},
     {.name = "clrssbsy", .bytes = 0},    {.name = "rstorssp", .bytes = 0},
     {.name = "cmpxchg8b", .bytes = 8},   {.name = "cmpxchg16b", .bytes = 16},
     {.name = "vmclear", .bytes = 8},     {.name = "vmptrld", .bytes = 8},
     {.name = "vmptrst", .bytes = 8},     {.name = "vmxon", .bytes = 8},
     {.name = "fldcw", .bytes = 2},       {.name = "fnstcw", .bytes = 2},
     {.name = "fstcw", .bytes = 2},       {.name = "fnstsw", .bytes = 2},
     {.name = "fstsw", .bytes = 2},       {.name = "lldt", .bytes = 2},
     {.name = "ltr", .bytes = 2},         {.name = "lmsw", .bytes = 2},
     {.name = "sldt", .bytes = 2},        {.name = "str", .bytes = 2},
     {.name = "smsw", .bytes = 2},        {.name = "verr", .bytes = 2},
     {.name = "verw", .bytes = 2},        {.name = "ldmxcsr", .bytes = 4},
     {.name = "stmxcsr", .bytes = 4},     {.name = "vldmxcsr", .bytes = 4},
     {.name = "vstmxcsr", .bytes = 4},    {.name = "fbld", .bytes = 10},
     {.name = "fbstp", .bytes = 10},      {.name = "fldenv", .bytes = 0},
     {.name = "fnstenv", .bytes = 0},     {.name = "fstenv", .bytes = 0},
     {.name = "fnsave", .bytes = 0},      {.name = "fsave", .bytes = 0},
     {.name = "frstor", .bytes = 0},      {.name = "fxsave", .bytes = 0},
     {.name = "fxsave64", .bytes = 0},    {.name = "fxrstor", .bytes = 0},
     {.name = "fxrstor64", .bytes = 0},   {.name = "xsave", .bytes = 0},
     {.name = "xsave64", .bytes = 0},     {.name = "xsavec", .bytes = 0},
     {.name = "xsavec64", .bytes = 0},    {.name = "xsaveopt", .bytes = 0},
     {.name = "xsaveopt64", .bytes = 0},  {.name = "xsaves", .bytes = 0},
     {.name = "xsaves64", .bytes = 0},    {.name = "xrstor", .bytes = 0},
     {.name = "xrstor64", .bytes = 0},    {.name = "xrstors", .bytes = 0},
     {.name = "xrstors64", .bytes = 0},   {.name = "lgdt", .bytes = 0},
     {.name = "lidt", .bytes = 0},        {.name = "sgdt", .bytes = 0},
     {.name = "sidt", .bytes = 0}});

/* the bytes of memory beside a general register of width bytes: 0 for any */
static int x64_general_memory_width(std::string_view name, int width)
{
    if (name == "lea" || name == "nop")
        return 0;
    if (name == "lsl" || name == "lar")
        return 2;
    if (name == "invpcid" || name == "invept" || name == "invvpid")
        return 16;
    if (name == "movdir64b" || name == "enqcmd" || name == "enqcmds")
        return 64;
    return width;
}

/* Take a memory operand of bytes ("size ptr"; 0: not said) into the mnemonic, or check it.
 * operands: in AT&T's order. */
int x64_intel_memory_width(as::Context *a, char *mn, size_t capacity,
                           common::VspanRange<const as::XOp> operands,
                           int bytes)
{
    const as::XOp *vector = nullptr, *general = nullptr, *mask = nullptr;
    const as::XOp *memory = nullptr;
    std::string_view name = mn;
    size_t registers = 0;

    for (const auto &xop : operands) {
        if (xop.kind == as::XkMem)
            memory = &xop;
        if (xop.kind != as::XkReg)
            continue;
        registers++;
        /* the last: Intel's first, the destination */
        if (xop.cls == as::XrXmm || xop.cls == as::XrZmm || xop.cls == as::XrMm)
            vector = &xop;
        else if (xop.cls == as::XrMask)
            mask = &xop;
        else if (xop.cls == as::XrGpr &&
                 !(x64_is_shift(name) && &xop == &operands[0]))
            general = &xop;
    }
    if (!memory)
        return 0;
    /* (movsd and cmpsd with a vector register are SSE's) */
    if (x64_string_name(name) && !vector) {
        if (bytes && bytes != x64_element_bytes(name.back()))
            return as::x64_operands_refused(a);
        return 0;
    }
    if (*mn == 'j' || name == "call") {
        if (bytes && bytes != 8)
            return as::x64_operands_refused(a);
        return 0;
    }
    /* (a broadcast's element is the EVEX row's to know: XOp::written) */
    if (memory->broadcast)
        return 0;
    const char *suffix = x64_x87_suffix(name, bytes);

    /* (a ymm destination is of a 512-bit source, the only one) */
    if (!suffix && (bytes || !vector || vector->size == 16))
        suffix = x64_memory_suffix(name, bytes);
    /* bt, bts and their like with an immediate have no other width */
    if (!suffix && !bytes && !registers && x64_is_bit_test(name))
        return as::x64_operands_refused(a);
    if (!bytes && !suffix)
        return 0;
    std::array<char, 2> letter = {};

    if (!suffix && name == "crc32") {
        letter[0] = as::x64_intel_suffix(bytes);
        suffix = letter.data();
    }
    if (!suffix) {
        const X64FixedWidth *row = x64_fixed_width_find(
            common::vspan(x64_unsuffixed.data(), x64_unsuffixed.size()), name);
        int expected = bytes;

        if (vector || mask || name.starts_with("cvt") ||
            name.starts_with("vcvt")) {
            int width = 8;

            if (name.starts_with('v'))
                name.remove_prefix(1);
            if (vector)
                width = vector->size;
            else if (name.starts_with("kmov"))
                width = x64_element_bytes(name.back());
            expected = x64_vector_memory_width(
                name, width, registers == operands.size() - 1);
        } else if (row) {
            expected = row->bytes;
        } else if (name.starts_with("set")) {
            expected = 1;
        } else if (general) {
            expected = x64_general_memory_width(name, general->size);
        } else {
            letter[0] = as::x64_intel_suffix(bytes);
            suffix = letter.data();
        }
        if (!suffix) {
            if (expected && expected != bytes)
                return as::x64_operands_refused(a);
            return 0;
        }
    }
    size_t n = strlen(mn), added = strlen(suffix);

    if (!added || n + added + 1 > capacity)
        return as::x64_operands_refused(a);
    memcpy(mn + n, suffix, added + 1);
    return 0;
}

} // namespace as

} // extern "C++"
