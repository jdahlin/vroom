/*
 * predefined-macros.cpp: the predefined macros of a job (predefined-macros.h).
 *
 * A target's table is clang's for one set of options; what another choice
 * changes comes behind it as #undef and #define.  The tables of the two Linux
 * targets were recorded with the kernel's options, so what a hosted compile
 * has is added.
 */
#include "predefined-macros.h"

#include <array>
#include <stdio.h>
#include <string.h>

#include "frontend/pp/predef-data-cxx.h"
#include "frontend/pp/predef-data-msvc.h"
#include "frontend/pp/predef-data-wasm.h"
#include "frontend/pp/predef-data-win64.h"
#include "frontend/pp/predef-data-x86.h"
#include "frontend/pp/predef-data.h"
#include "frontend/pp/x86macros-data.h"
#include "arch/a64/features.h"
#include "arch/wasm/features.h"

namespace vroom
{

namespace
{

/* lines of macros, added to a text */
class Lines
{
  public:
    explicit Lines(common::Buffer &to) : text(to)
    {
    }
    void add(std::string_view lines)
    {
        common::buffer_append(&text, lines.data(), lines.size());
    }
    void define(std::string_view name, std::string_view value = "1")
    {
        add("#define ");
        add(name);
        add(" ");
        add(value);
        add("\n");
    }
    void define(std::string_view name, uint32_t value)
    {
        std::array<char, 16> digits{};
        snprintf(digits.data(), digits.size(), "%u", value);
        define(name, std::string_view(digits.data()));
    }
    void undefine(std::string_view name)
    {
        add("#undef ");
        add(name);
        add("\n");
    }
    /* another value than the table's */
    void redefine(std::string_view name, std::string_view value)
    {
        undefine(name);
        define(name, value);
    }

  private:
    common::Buffer &text;
};

/* a job, with its choices where they are asked for often */
struct Source {
    const CompileJob &job;
    const CompileTarget &target;
    const COptions *c = nullptr;
    const CxxOptions *cxx = nullptr;
    const CFamilyOptions *family = nullptr; /* null: the assembler's */

    bool is_linux_a64() const
    {
        return target.is_a64() && !target.is_darwin();
    }
};

} // namespace

int c_standard_number(CStandard standard)
{
    switch (standard) {
    case CStandard::C89:
    case CStandard::C94:
        return 89;
    case CStandard::C99:
        return 99;
    case CStandard::C11:
        return 11;
    case CStandard::C17:
        return 17;
    case CStandard::C23:
    case CStandard::C2y:
        break;
    }
    return 23;
}

int cxx_standard_number(CxxStandard standard)
{
    switch (standard) {
    case CxxStandard::Cxx98:
        return 98;
    case CxxStandard::Cxx11:
        return 11;
    case CxxStandard::Cxx14:
        return 14;
    case CxxStandard::Cxx17:
        return 17;
    case CxxStandard::Cxx20:
        return 20;
    case CxxStandard::Cxx23:
        return 23;
    case CxxStandard::Cxx26:
        break;
    }
    return 26;
}

bool is_fast_math(const CodegenOptions &codegen)
{
    const FloatOptions &floating = codegen.settings.floating;
    return !codegen.math_errno && !floating.nans && !floating.infinities &&
           !floating.signed_zeros && floating.reassociates &&
           floating.reciprocals && floating.approximate_functions &&
           !floating.rounding_mode_varies &&
           codegen.float_exceptions == FloatExceptions::Ignored;
}

static std::string_view target_table(const CompileTarget &target)
{
    switch (target.preprocessor_target) {
    case pp::PpWasm32:
        return pp::predef_wasm32;
    case pp::PpWasm64:
        return pp::predef_wasm64;
    case pp::PpDarwin:
        return pp::predef_darwin;
    case pp::PpWin64:
    case pp::PpWinArm64:
        return pp::predef_x86_64_win64;
    case pp::PpLinuxX8664:
        return pp::predef_x86_64_linux;
    default:
        return pp::predef_aarch64_linux;
    }
}

common::VspanRange<const char *const>
predefined_macros_order(const CompileTarget &target)
{
    switch (target.preprocessor_target) {
    case pp::PpWasm32:
        return pp::predef_order_wasm32;
    case pp::PpWasm64:
        return pp::predef_order_wasm64;
    case pp::PpDarwin:
        return pp::predef_order_darwin;
    case pp::PpWin64:
    case pp::PpWinArm64:
        return pp::predef_order_win64;
    case pp::PpLinuxX8664:
        return pp::predef_order_x86_64;
    default:
        return pp::predef_order_linux;
    }
}

/* ---- the language ---- */

/* Microsoft's keywords, which the C front end has as macros over GNU's
   spellings; the C++ front end parses them.  __ptr32 is taken and means
   nothing: the SDK has it for 32-bit handles in a few inline functions */
static constexpr std::string_view microsoft_c_keywords =
    "#define __int8 char\n"
    "#define __int16 short\n"
    "#define __int32 int\n"
    "#define __int64 long long\n"
    "#define __cdecl __attribute__((__cdecl__))\n"
    "#define __stdcall __attribute__((__stdcall__))\n"
    "#define __fastcall __attribute__((__fastcall__))\n"
    "#define __thiscall __attribute__((__thiscall__))\n"
    "#define __vectorcall __attribute__((__vectorcall__))\n"
    "#define _cdecl __cdecl\n"
    "#define _stdcall __stdcall\n"
    "#define _fastcall __fastcall\n"
    "#define __pragma(x) _Pragma(#x)\n"
    "#define __forceinline inline __attribute__((always_inline))\n"
    "#define __unaligned\n"
    "#define __ptr64\n"
    "#define __ptr32\n"
    "#define __sptr\n"
    "#define __uptr\n"
    "#define __w64\n";

/* char8_t, and the formats of %b, as C23 adds them.  A 64-bit type's length is
   "ll" where it is long long */
static void c23_append(Lines &lines, const CompileTarget &target)
{
    struct Format {
        std::string_view type;
        std::string_view length;
        bool has_64_bits = false;
    };
    static constexpr auto formats = std::to_array<Format>({
        {.type = "SIZE", .length = "l"},
        {.type = "UINT16", .length = "h"},
        {.type = "UINT32", .length = ""},
        {.type = "UINT64", .length = "l", .has_64_bits = true},
        {.type = "UINT8", .length = "hh"},
        {.type = "UINTMAX", .length = "l"},
        {.type = "UINTPTR", .length = "l"},
        {.type = "UINT_FAST16", .length = "h"},
        {.type = "UINT_FAST32", .length = ""},
        {.type = "UINT_FAST64", .length = "l", .has_64_bits = true},
        {.type = "UINT_FAST8", .length = "hh"},
        {.type = "UINT_LEAST16", .length = "h"},
        {.type = "UINT_LEAST32", .length = ""},
        {.type = "UINT_LEAST64", .length = "l", .has_64_bits = true},
        {.type = "UINT_LEAST8", .length = "hh"},
    });
    lines.define("__CHAR8_TYPE__", "unsigned char");
    lines.define("__CLANG_ATOMIC_CHAR8_T_LOCK_FREE", "2");
    lines.define("__GCC_ATOMIC_CHAR8_T_LOCK_FREE", "2");
    for (const Format &format : formats) {
        const bool is_long_long =
            (format.has_64_bits && (target.is_darwin() || target.is_wasm())) ||
            (format.type == "UINTMAX" && target.is_wasm()) ||
            (format.length == "l" && target.is_windows());
        const std::string_view length = is_long_long ? "ll" : format.length;
        for (const std::string_view letter : {"B", "b"}) {
            lines.add("#define __");
            lines.add(format.type);
            lines.add("_FMT");
            lines.add(letter);
            lines.add("__ \"");
            lines.add(length);
            lines.add(letter);
            lines.add("\"\n");
        }
    }
}

/* Objective-C++'s own */
static constexpr std::string_view objective_macros =
    "#define __OBJC__ 1\n"
    "#define OBJC_NEW_PROPERTIES 1\n"
    "#define IBAction void)__attribute__((ibaction)\n"
    "#define IBInspectable\n"
    "#define IBOutlet __attribute__((iboutlet))\n"
    "#define IBOutletCollection(ClassName) "
    "__attribute__((iboutletcollection(ClassName)))\n"
    "#define IB_DESIGNABLE\n"
    "#define __autoreleasing __attribute__((objc_ownership(autoreleasing)))\n"
    "#define __strong __attribute__((objc_ownership(strong)))\n"
    "#define __unsafe_unretained __attribute__((objc_ownership(none)))\n"
    "#define __weak __attribute__((objc_ownership(weak)))\n";

static void c_append(Lines &lines, const COptions &c,
                     const CompileTarget &target)
{
    if (target.is_microsoft())
        lines.add(microsoft_c_keywords);
    lines.undefine("__STDC_VERSION__");
    switch (c.standard) {
    case CStandard::C89:
        break;
    case CStandard::C94:
        lines.define("__STDC_VERSION__", "199409L");
        break;
    case CStandard::C99:
        lines.define("__STDC_VERSION__", "199901L");
        break;
    case CStandard::C11:
        lines.define("__STDC_VERSION__", "201112L");
        break;
    case CStandard::C17:
        lines.define("__STDC_VERSION__", "201710L");
        break;
    case CStandard::C23:
        lines.define("__STDC_VERSION__", "202311L");
        break;
    case CStandard::C2y:
        lines.define("__STDC_VERSION__", "202400L");
        break;
    }
    if (*c.gnu_inline) {
        lines.undefine("__GNUC_STDC_INLINE__");
        lines.define("__GNUC_GNU_INLINE__");
    }
    if (!c.gnu_extensions) {
        lines.define("__STRICT_ANSI__");
        if (target.is_windows())
            lines.add("#undef WIN32\n#undef WIN64\n#undef WINNT\n");
        else
            lines.add("#undef linux\n#undef unix\n");
    }
    if (c.standard >= CStandard::C23)
        c23_append(lines, target);
    if (c.exceptions)
        lines.define("__EXCEPTIONS");
}

/* the C table, and what clang++ has otherwise for the target and standard */
static void cxx_append(Lines &lines, const CxxOptions &cxx,
                       const CompileTarget &target,
                       common::VspanRange<const WarningChoice> warnings)
{
    bool is_deprecation_off = false;
    for (const WarningChoice &choice : warnings)
        if (choice.group == "deprecated")
            is_deprecation_off = choice.state == WarningState::Off;
    const int table = target.is_microsoft() ? pp::MsvcPredefTarget
                                            : target.preprocessor_target;
    lines.redefine("__STDC_VERSION__", "201710L");
    for (const auto &row : pp::predef_cxx) {
        if (row.target != table ||
            row.standard != cxx_standard_number(cxx.standard) ||
            (row.gnu != 0) != cxx.gnu_extensions)
            continue;
        lines.add(row.delta);
        if (!cxx.exceptions)
            lines.add(row.no_exceptions);
        if (!cxx.rtti)
            lines.add(row.no_rtti);
        break;
    }
    if (!*cxx.aligned_new)
        lines.undefine("__cpp_aligned_new");
    else if (cxx.standard < CxxStandard::Cxx17)
        lines.redefine("__cpp_aligned_new", "201606L");
    if (cxx.sized_deallocation && *cxx.sized_deallocation)
        lines.redefine("__cpp_sized_deallocation", "201309L");
    else if (cxx.sized_deallocation)
        lines.undefine("__cpp_sized_deallocation");
    /* (what <ext/hash_map> and the like ask before they warn) */
    if (is_deprecation_off)
        lines.undefine("__DEPRECATED");
    if (cxx.objective)
        lines.add(objective_macros);
    if (!cxx.statics_thread_safe)
        lines.undefine("__cpp_threadsafe_static_init");
}

/* ---- the target ---- */

static void wasm_append(Lines &lines, const Source &source)
{
    const CompileTarget &target = source.target;
    for (const wasm::FeatureName &feature : wasm::feature_names) {
        const bool is_on = target.wasm_features & feature.bit;
        const bool in_table = wasm::features_generic & feature.bit;
        if (is_on == in_table)
            continue;
        lines.add(is_on ? "#define __wasm_" : "#undef __wasm_");
        lines.add(feature.macro);
        lines.add(is_on ? "__ 1\n" : "__\n");
    }
    if (source.cxx && (target.wasm_features & wasm::FeatureAtomics)) {
        lines.define("__STDCPP_THREADS__");
        if (source.cxx->statics_thread_safe)
            lines.define("__cpp_threadsafe_static_init", "200806L");
    }
    if (source.job.codegen.settings.wasm_exceptions)
        lines.define("__WASM_EXCEPTIONS__");
    if (target.target.system == System::Emscripten) {
        if (source.job.preprocessor.threads)
            lines.define("__EMSCRIPTEN_PTHREADS__");
        return;
    }
    lines.add("#undef __EMSCRIPTEN__\n#undef __unix\n#undef __unix__\n"
              "#undef unix\n");
    if (source.cxx) /* max_align_t has 16 bytes there, 8 on Emscripten */
        lines.redefine("__STDCPP_DEFAULT_NEW_ALIGNMENT__", "16UL");
    if (target.target.system == System::Wasi)
        lines.add("#define __wasi__ 1\n#define __wasip1__ 1\n");
}

/* wchar_t where it is not the table's */
static void wchar_append(Lines &lines, const Source &source)
{
    const CompileTarget &target = source.target;
    const bool is_short = source.family && *source.family->short_wchar;
    /* (the kernel's table has the short one) */
    if (source.is_linux_a64()) {
        if (is_short)
            return;
        lines.redefine("__ARM_SIZEOF_WCHAR_T", "4");
        lines.redefine("__SIZEOF_WCHAR_T__", "4");
        lines.redefine("__WCHAR_MAX__", "4294967295U");
        lines.redefine("__WCHAR_MIN__", "0U");
        lines.redefine("__WCHAR_TYPE__", "unsigned int");
        lines.redefine("__WCHAR_WIDTH__", "32");
        lines.redefine("__clang_wide_literal_encoding__", "\"UTF-32\"");
        return;
    }
    if (!is_short || target.is_windows())
        return;
    if (target.is_darwin())
        lines.redefine("__ARM_SIZEOF_WCHAR_T", "2");
    lines.redefine("__SIZEOF_WCHAR_T__", "2");
    lines.redefine("__WCHAR_MAX__", "65535");
    lines.redefine("__WCHAR_MIN__", "0");
    lines.redefine("__WCHAR_TYPE__", "unsigned short");
    lines.define("__WCHAR_UNSIGNED__");
    lines.redefine("__WCHAR_WIDTH__", "16");
    lines.redefine("__clang_wide_literal_encoding__", "\"UTF-16\"");
}

/* 11.2 as 110200; releases before 10.10 as 1090 */
static void macos_version_append(Lines &lines, std::string_view version)
{
    std::array<uint32_t, 3> parts{};
    size_t part = 0;
    for (const char c : version) {
        if (c == '.' && ++part == parts.size())
            break;
        if (c >= '0' && c <= '9')
            parts[part] = parts[part] * 10 + static_cast<uint32_t>(c - '0');
    }
    const auto [major, minor, patch] = parts;
    uint32_t number = major * 10000 + minor * 100 + patch;
    if (major == 10 && minor < 10)
        number = 1000 + minor * 10 + (patch > 9 ? 9 : patch);
    for (const std::string_view name :
         {"__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__",
          "__ENVIRONMENT_OS_VERSION_MIN_REQUIRED__"}) {
        lines.undefine(name);
        lines.define(name, number);
    }
}

static void x64_append(Lines &lines, const CompileTarget &target)
{
    for (const auto &row : pp::x86_feature_macros) {
        lines.undefine(row.name);
        if (x86_features_subset(row.required, target.features))
            lines.define(row.name, row.value);
    }
    for (const char *name : pp::x86_cpu_macro_names)
        lines.undefine(name);
    for (const auto &row : pp::x86_cpu_macros)
        if (target.cpu == row.cpu)
            lines.define(row.name, row.value);
    if (!target.has(X86_FEATURE_SSE))
        lines.add("#undef __SSE__\n#undef __SSE_MATH__\n");
    if (!target.has(X86_FEATURE_SSE2)) {
        lines.add("#undef __SSE2__\n#undef __SSE2_MATH__\n");
        /* nor is there a _Float16 */
        for (const std::string_view name :
             {"DECIMAL_DIG__", "DENORM_MIN__", "DIG__", "EPSILON__",
              "HAS_DENORM__", "HAS_INFINITY__", "HAS_QUIET_NAN__", "MANT_DIG__",
              "MAX_10_EXP__", "MAX__", "MAX_EXP__", "MIN_10_EXP__", "MIN__",
              "MIN_EXP__", "NORM_MAX__"}) {
            lines.add("#undef __FLT16_");
            lines.add(name);
            lines.add("\n");
        }
    }
    if (!target.has(X86_FEATURE_MMX))
        lines.undefine("__MMX__");
}

/* What says that an A64 instruction may be used: where <arm_neon.h> or
   <arm_acle.h> has functions for it, or assembly alone (RCPC, PAUTH, BTI).
   clang has more, which vroom does not define, as a program would then take
   code that vroom cannot compile: SVE and SME (their headers are a small part),
   RNG, MOPS, LS64, GCS, CSSC and those from Armv9.5 on (no functions), and RCPC
   is never 3 (no vldap1).  -march= takes the names of all of them */
struct A64Macro {
    std::string_view name;
    uint32_t needs = 0; /* a64::Feature bits, all of them */
    std::string_view value = "1";
};
static constexpr auto a64_macros = std::to_array<A64Macro>({
    {.name = "__ARM_FP", .needs = a64::FeatureFp, .value = "0xE"},
    {.name = "__ARM_NEON", .needs = a64::FeatureSimd},
    {.name = "__ARM_NEON_FP", .needs = a64::FeatureSimd, .value = "0xE"},
    {.name = "__ARM_FEATURE_AES", .needs = a64::FeatureAes},
    {.name = "__ARM_FEATURE_ATOMICS", .needs = a64::FeatureAtomics},
    {.name = "__ARM_FEATURE_BF16", .needs = a64::FeatureBf16},
    {.name = "__ARM_FEATURE_BF16_SCALAR_ARITHMETIC", .needs = a64::FeatureBf16},
    {.name = "__ARM_FEATURE_BF16_VECTOR_ARITHMETIC",
     .needs = a64::FeatureBf16 | a64::FeatureSimd},
    {.name = "__ARM_BF16_FORMAT_ALTERNATIVE", .needs = a64::FeatureBf16},
    {.name = "__ARM_FEATURE_BTI", .needs = a64::FeatureBti},
    {.name = "__ARM_FEATURE_COMPLEX", .needs = a64::FeatureComplex},
    {.name = "__ARM_FEATURE_CRC32", .needs = a64::FeatureCrc32},
    {.name = "__ARM_FEATURE_CRYPTO",
     .needs = a64::FeatureAes | a64::FeatureSha2},
    {.name = "__ARM_FEATURE_DOTPROD", .needs = a64::FeatureDotprod},
    {.name = "__ARM_FEATURE_FP16_FML", .needs = a64::FeatureFp16Fml},
    {.name = "__ARM_FEATURE_FP16_SCALAR_ARITHMETIC", .needs = a64::FeatureFp16},
    {.name = "__ARM_FEATURE_FP16_VECTOR_ARITHMETIC",
     .needs = a64::FeatureFp16 | a64::FeatureSimd},
    {.name = "__ARM_FEATURE_FRINT", .needs = a64::FeatureFrint},
    {.name = "__ARM_FEATURE_JCVT", .needs = a64::FeatureJscvt},
    {.name = "__ARM_FEATURE_MATMUL_INT8", .needs = a64::FeatureI8mm},
    {.name = "__ARM_FEATURE_MEMORY_TAGGING", .needs = a64::FeatureMemtag},
    {.name = "__ARM_FEATURE_PAUTH", .needs = a64::FeaturePauth},
    {.name = "__ARM_FEATURE_QRDMX", .needs = a64::FeatureRdm},
    {.name = "__ARM_FEATURE_RCPC", .needs = a64::FeatureRcpc},
    {.name = "__ARM_FEATURE_SHA2", .needs = a64::FeatureSha2},
    {.name = "__ARM_FEATURE_SHA3", .needs = a64::FeatureSha3},
    {.name = "__ARM_FEATURE_SHA512", .needs = a64::FeatureSha3},
    {.name = "__ARM_FEATURE_SM3", .needs = a64::FeatureSm4},
    {.name = "__ARM_FEATURE_SM4", .needs = a64::FeatureSm4},
});

/* what the target's table was recorded with: macOS's is an Apple M1's, and the
   Linux one the kernel's, without the vector registers */
static uint32_t a64_table_features(const CompileTarget &target)
{
    if (target.is_darwin())
        return a64::features_apple_m1;
    if (target.is_windows())
        return a64::FeatureFp | a64::FeatureSimd;
    return 0;
}

static void a64_append(Lines &lines, const Source &source)
{
    const CodegenSettings &settings = source.job.codegen.settings;
    const CompileTarget &target = source.target;
    const uint32_t in_table = a64_table_features(target);
    for (const A64Macro &macro : a64_macros) {
        const bool is_on = (macro.needs & ~target.a64_features) == 0;
        if (is_on == ((macro.needs & ~in_table) == 0))
            continue;
        if (is_on)
            lines.define(macro.name, macro.value);
        else
            lines.undefine(macro.name);
    }
    if (target.a64_version >= 90)
        lines.redefine("__ARM_ARCH", "9");
    if (target.a64_is_real_time)
        lines.redefine("__ARM_ARCH_PROFILE", "'R'");
    if (settings.strict_alignment)
        lines.undefine("__ARM_FEATURE_UNALIGNED");
    if (settings.code_model == CodeModel::Tiny)
        lines.add("#undef __AARCH64_CMODEL_SMALL__\n"
                  "#define __AARCH64_CMODEL_TINY__ 1\n");
}

/* ---- code generation ---- */

static void position_append(Lines &lines, const CodegenOptions &codegen)
{
    if (codegen.relocation == Relocation::Static)
        return;
    const uint32_t level = codegen.settings.small_offset_table ? 1 : 2;
    lines.define("__PIC__", level);
    lines.define("__pic__", level);
    if (codegen.relocation != Relocation::PositionIndependentExecutable)
        return;
    lines.define("__PIE__", level);
    lines.define("__pie__", level);
}

static void math_append(Lines &lines, const Source &source)
{
    const CompileTarget &target = source.target;
    const CodegenOptions &codegen = source.job.codegen;
    const FloatOptions &floating = codegen.settings.floating;
    if (!floating.nans && !floating.infinities)
        lines.redefine("__FINITE_MATH_ONLY__", "1");
    /* (these two targets' tables have it) */
    if (codegen.math_errno && (target.is_darwin() || target.is_wasm()))
        lines.undefine("__NO_MATH_ERRNO__");
    else if (!codegen.math_errno && !target.is_darwin() && !target.is_wasm())
        lines.define("__NO_MATH_ERRNO__");
    if (!is_fast_math(codegen))
        return;
    lines.define("__FAST_MATH__");
    if (target.is_a64())
        lines.define("__ARM_FP_FAST");
}

static void codegen_append(Lines &lines, const Source &source)
{
    const CompileTarget &target = source.target;
    const CodegenOptions &codegen = source.job.codegen;
    const CodegenSettings &settings = codegen.settings;
    if (settings.level == OptimizationLevel::O0)
        lines.add("#undef __OPTIMIZE__\n#define __NO_INLINE__ 1\n");
    else if (!codegen.optimizations.has(Optimization::Inlining))
        lines.define("__NO_INLINE__");
    if (settings.level == OptimizationLevel::Size ||
        settings.level == OptimizationLevel::MinimumSize)
        lines.define("__OPTIMIZE_SIZE__");
    /* (Windows' and macOS's tables have the only model there is) */
    if (!target.is_windows() && !target.is_darwin())
        position_append(lines, codegen);
    math_append(lines, source);
    /* (Windows has tables of its own, not DWARF's) */
    if (codegen.unwind_tables && !target.is_windows())
        lines.define("__GCC_HAVE_DWARF2_CFI_ASM");
    else if (target.is_darwin())
        lines.undefine("__GCC_HAVE_DWARF2_CFI_ASM");
}

void predefined_macros_append(const CompileJob &job,
                              const CompileTarget &target, common::Buffer &text)
{
    Source source = {.job = job, .target = target};
    source.c = std::get_if<COptions>(&job.source.language);
    source.cxx = std::get_if<CxxOptions>(&job.source.language);
    if (source.c)
        source.family = &source.c->family;
    else if (source.cxx)
        source.family = &source.cxx->family;

    Lines lines(text);
    const bool is_freestanding = job.codegen.settings.freestanding;
    if (!job.preprocessor.predefined_macros) {
        lines.add(source.family ? pp::predef_undef_c : pp::predef_undef_asm);
        if (is_freestanding)
            lines.redefine("__STDC_HOSTED__", "0");
        return;
    }
    lines.add(target_table(target));
    if (target.is_microsoft())
        lines.add(pp::predef_msvc_delta);
    if (target.is_microsoft() && target.is_a64())
        lines.add(pp::predef_msvc_arm64_delta);
    if (source.c)
        c_append(lines, *source.c, target);
    else if (source.cxx)
        cxx_append(lines, *source.cxx, target, job.diagnostics.warnings);
    else
        lines.add("#define __ASSEMBLER__ 1\n#undef __STDC_VERSION__\n"
                  "#define __STDC_VERSION__ 201710L\n");
    if (target.is_wasm())
        wasm_append(lines, source);
    else if (target.target.system == System::None) /* (Linux's table) */
        for (const std::string_view name :
             {"__gnu_linux__", "__linux", "__linux__", "linux", "__unix",
              "__unix__", "unix"})
            lines.undefine(name);
    codegen_append(lines, source);
    if (job.preprocessor.threads && !target.is_windows())
        lines.define("_REENTRANT");
    if (is_freestanding)
        lines.redefine("__STDC_HOSTED__", "0");
    wchar_append(lines, source);
    if (target.is_a64() && source.family && source.family->short_enumerations)
        lines.redefine("__ARM_SIZEOF_MINIMAL_ENUM", "1");
    /* (A64's Linux table has it, and no other) */
    const bool is_unsigned = source.family && !*source.family->signed_char;
    if (source.family && is_unsigned != source.is_linux_a64())
        lines.add(is_unsigned ? "#define __CHAR_UNSIGNED__ 1\n"
                              : "#undef __CHAR_UNSIGNED__\n");
    if (target.is_darwin() && !target.target.system_version.empty())
        macos_version_append(lines, target.target.system_version);
    if (target.is_x64()) {
        x64_append(lines, target);
        const BranchProtection &branches = source.job.codegen.settings.branches;
        const uint32_t cet = (branches.targets_marked ? 1u : 0u) +
                             (branches.shadow_stack ? 2u : 0u);
        if (cet)
            lines.define("__CET__", cet);
    }
    if (target.is_a64())
        a64_append(lines, source);
}

} // namespace vroom
