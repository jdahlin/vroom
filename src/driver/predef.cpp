/*
 * predef.c: the text of a job's predefined macros, as clang predefines them for the target, the
 * language standard and the flags.
 *
 * The per-target base (Linux arm64, Linux x86-64, Darwin) is a table generated from clang once
 * (include/frontend/pp/predef-data.h by gen-ppdata.sh, predef-data-x86.h by gen-x86data.sh): no clang runs
 * here.  driver_predef_build appends it to job->predefines as `#define` lines, then what the options change:
 * __STDC_VERSION__ (the tables are for gnu11), -funsigned-char, the math flags, C23 additions,
 * assembler mode.  It also picks the order -dD prints them in (po.dd_order) and po.target.  What is
 * added here must be what clang prints for the same flags: `src/scripts/vcc-diff.py dm` and `dd` compare
 * it byte for byte.  The Darwin system and framework directory lists live here because they come out
 * of the same generated data.
 */
module;

#include <array>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include "common/attributes.h"
#include "frontend/pp/predef-data.h"
#include "frontend/pp/predef-data-x86.h"
#include "frontend/pp/predef-data-win64.h"
#include "frontend/pp/predef-data-wasm.h"
#include "x86-predefines.h"
#include "frontend/pp/predef-data-msvc.h"
#include "frontend/pp/predef-data-cxx.h"

module driver;

import :internal;

extern "C++" {

namespace driver
{

/* -D NAME[=VALUE] as a line of the predefines */
void define_append(common::Buffer *b, const char *d)
{
    const char *eq = strchr(d, '=');

    common::buffer_string_append(b, "#define ");
    if (eq) {
        common::buffer_append(b, d, static_cast<size_t>(eq - d));
        common::buffer_string_append(b, " ");
        common::buffer_string_append(b, eq + 1);
    } else {
        common::buffer_string_append(b, d);
        common::buffer_string_append(b, " 1");
    }
    common::buffer_string_append(b, "\n");
}

/* MSVC's keywords for the C front end, which has them as macros over GNU's spellings (MinGW's _mingw.h does the
   same); the C++ front end parses them.  The SDK's and the CRT's headers read: __int64, the calling conventions,
   __declspec, __pragma, the pointer qualifiers. */
static constexpr const char *predef_msvc_c_keywords =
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
    "#define __declspec(x) __attribute__((x))\n"
    "#define __pragma(x) _Pragma(#x)\n"
    "#define __forceinline inline __attribute__((always_inline))\n"
    "#define __unaligned\n"
    "#define __ptr64\n"
    "#define __ptr32\n" /* (parsed, not modelled: the SDK uses it for 32-bit handles in a few inline helpers) */
    "#define __sptr\n"
    "#define __uptr\n"
    "#define __w64\n";

/* -f[un]signed-char against the target's default, the math flags, -pthread */
static VNOINLINE VCOLD void predef_flags_append(common::Buffer *pre, int darwin,
                                                int uchar_def, int uchar,
                                                int fmath)
{
    if (uchar >= 0 && uchar != uchar_def)
        common::buffer_string_append(pre, uchar
                                              ? "#define __CHAR_UNSIGNED__ 1\n"
                                              : "#undef __CHAR_UNSIGNED__\n");
    if (fmath & 1)
        common::buffer_string_append(
            pre,
            "#undef __FINITE_MATH_ONLY__\n#define __FINITE_MATH_ONLY__ 1\n");
    if ((fmath & 2) && !darwin) /* Darwin's default is already no errno */
        common::buffer_string_append(pre, "#define __NO_MATH_ERRNO__ 1\n");
    if ((fmath & 16) && darwin)
        common::buffer_string_append(pre, "#undef __NO_MATH_ERRNO__\n");
    if (fmath & 4)
        common::buffer_string_append(pre, "#define __FAST_MATH__ 1\n");
    if (fmath & 32)
        common::buffer_string_append(pre, "#define __ARM_FP_FAST 1\n");
    if (fmath & 8)
        common::buffer_string_append(pre, "#define _REENTRANT 1\n");
}

/* C23: char8_t and the %B/%b formats (out of line: the caller's loops stay as compiled); llp64:
   Windows, where every 64-bit type is long long */
static VNOINLINE VCOLD void predef_c23_append(common::Buffer *pre, int darwin,
                                              int llp64)
{
    /* char8_t and the %B/%b formats */
    static constexpr const char *const fmt[][2] = {
        {"SIZE", "l"},        {"UINT16", "h"},       {"UINT32", ""},
        {"UINT64", "l"},      {"UINT8", "hh"},       {"UINTMAX", "l"},
        {"UINTPTR", "l"},     {"UINT_FAST16", "h"},  {"UINT_FAST32", ""},
        {"UINT_FAST64", "l"}, {"UINT_FAST8", "hh"},  {"UINT_LEAST16", "h"},
        {"UINT_LEAST32", ""}, {"UINT_LEAST64", "l"}, {"UINT_LEAST8", "hh"},
    };
    std::array<char, 96> b;

    common::buffer_string_append(
        pre, "#define __CHAR8_TYPE__ unsigned char\n#define "
             "__CLANG_ATOMIC_CHAR8_T_LOCK_FREE 2\n"
             "#define __GCC_ATOMIC_CHAR8_T_LOCK_FREE 2\n");
    for (const auto *entry : fmt) {
        /* Darwin's 64-bit types are long long */
        const char *l = nullptr;
        if ((darwin && strstr(entry[0], "64")) ||
            (darwin == 2 && !strcmp(entry[0], "UINTMAX")) ||
            (llp64 && !strcmp(entry[1], "l"))) {
            l = "ll";
        } else {
            l = entry[1];
        }

        snprintf(b.data(), sizeof(b),
                 "#define __%s_FMTB__ \"%sB\"\n#define __%s_FMTb__ \"%sb\"\n",
                 entry[0], l, entry[0], l);
        common::buffer_string_append(pre, b.data());
    }
}

/* the -dD order and the predefine text of the job */
void predef_build(driver::Job *job)
{
    std::string_view base = driver::predef_aarch64_linux;

    if (job->target_wasm == 32) {
        job->pp_options.dd_order = driver::predef_order_wasm32.data();
        job->pp_options.ndd_order =
            static_cast<int>(driver::predef_order_wasm32.size());
        base = driver::predef_wasm32;
    } else if (job->target_wasm) {
        job->pp_options.dd_order = driver::predef_order_wasm64.data();
        job->pp_options.ndd_order =
            static_cast<int>(driver::predef_order_wasm64.size());
        base = driver::predef_wasm64;
    } else if (job->darwin) {
        job->pp_options.dd_order = driver::predef_order_darwin.data();
        job->pp_options.ndd_order =
            static_cast<int>(driver::predef_order_darwin.size());
        base = driver::predef_darwin;
    } else if (job->target_windows) {
        job->pp_options.dd_order = driver::predef_order_win64.data();
        job->pp_options.ndd_order =
            static_cast<int>(driver::predef_order_win64.size());
        base = driver::predef_x86_64_win64;
    } else if (job->target_x64) {
        job->pp_options.dd_order = driver::predef_order_x86_64.data();
        job->pp_options.ndd_order =
            static_cast<int>(driver::predef_order_x86_64.size());
        base = driver::predef_x86_64_linux;
    } else {
        job->pp_options.dd_order = driver::predef_order_linux.data();
        job->pp_options.ndd_order =
            static_cast<int>(driver::predef_order_linux.size());
    }

    if (job->undefine_predefined) {
        base = driver::predef_undef_c;
        if (job->asm_mode)
            base = driver::predef_undef_asm;
    }
    common::buffer_append(&job->predefines, base.data(), base.size());
    if (job->target_msvc && !job->undefine_predefined)
        common::buffer_append(&job->predefines,
                              driver::predef_msvc_delta.data(),
                              driver::predef_msvc_delta.size());
    if (job->target_msvc && !job->target_x64 && !job->undefine_predefined)
        common::buffer_append(&job->predefines,
                              driver::predef_msvc_arm64_delta.data(),
                              driver::predef_msvc_arm64_delta.size());
    if (job->target_msvc && !job->cxx && !job->undefine_predefined)
        common::buffer_string_append(&job->predefines, predef_msvc_c_keywords);
    if (job->cxx && !job->undefine_predefined) {
        /* C++: the C base plus clang++'s difference for the target and standard (gen-cxxpredef.py);
		   the C base is clang's gnu17, so __STDC_VERSION__ is replaced, not appended */
        int t = 0;
        if (job->target_wasm == 32) {
            t = pp::PpWasm32;
        } else if (job->target_wasm) {
            t = pp::PpWasm64;
        } else if (job->darwin) {
            t = pp::PpDarwin;
        } else if (job->target_msvc) {
            t = driver::MsvcPredefTarget;
        } else if (job->target_windows) {
            t = pp::PpWin64;
        } else if (job->target_x64) {
            t = pp::PpLinuxX8664;
        } else {
            t = pp::PpLinuxAarch64;
        }

        common::buffer_string_append(
            &job->predefines,
            "#undef __STDC_VERSION__\n#define __STDC_VERSION__ 201710L\n");
        for (const auto &entry : driver::predef_cxx)
            if (entry.target == t && entry.standard == job->cxx &&
                entry.gnu == !job->strict_standard) {
                common::buffer_string_append(&job->predefines, entry.delta);
                if (job->no_exceptions)
                    common::buffer_string_append(&job->predefines,
                                                 entry.no_exceptions);
                if (job->no_rtti)
                    common::buffer_string_append(&job->predefines,
                                                 entry.no_rtti);
                break;
            }
    } else if (job->asm_mode && !job->undefine_predefined)
        common::buffer_string_append(
            &job->predefines,
            "#define __ASSEMBLER__ 1\n#undef __STDC_VERSION__\n#define "
            "__STDC_VERSION__ 201710L\n");
    else if (!job->undefine_predefined && job->standard) {
        /* the tables are for -std=gnu11 (the kernel's); other standards as clang predefines them */
        // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
        static constexpr auto ver =
            common::indexed_table<const char *, 100>({{89, nullptr},
                                                      {99, "199901L"},
                                                      {11, "201112L"},
                                                      {17, "201710L"},
                                                      {23, "202311L"}});

        common::buffer_string_append(&job->predefines,
                                     "#undef __STDC_VERSION__\n");
        if (job->standard_version || ver[job->standard]) {
            common::buffer_string_append(&job->predefines,
                                         "#define __STDC_VERSION__ ");
            const char *selected = nullptr;
            if (job->standard_version) {
                selected = job->standard_version;
            } else {
                selected = ver[job->standard];
            }
            common::buffer_string_append(&job->predefines, selected);
            common::buffer_string_append(&job->predefines, "\n");
        }
        if (job->standard == 89)
            common::buffer_string_append(
                &job->predefines,
                "#undef __GNUC_STDC_INLINE__\n#define __GNUC_GNU_INLINE__ 1\n");
        if (job->strict_standard)
            common::buffer_string_append(
                &job->predefines,
                job->target_windows
                    ? "#define __STRICT_ANSI__ 1\n#undef WIN32\n#undef "
                      "WIN64\n#undef WINNT\n"
                    : "#define __STRICT_ANSI__ 1\n#undef linux\n#undef unix\n");
        /* (wasm's row: __UINT64_FMTB__ and the others of "ll", as Darwin's) */
        int long_long = job->darwin;
        if (job->target_wasm)
            long_long = 2;
        if (job->standard == 23)
            driver::predef_c23_append(&job->predefines, long_long,
                                      job->target_windows);
    } else if (!job->undefine_predefined && !job->asm_mode) {
        common::buffer_string_append(
            &job->predefines,
            "#undef __STDC_VERSION__\n#define __STDC_VERSION__ 201710L\n");
    }
    /* C with -fexceptions: clang defines __EXCEPTIONS (C++'s tables have it) */
    if (!job->cxx && job->c_exceptions && !job->asm_mode &&
        !job->undefine_predefined)
        common::buffer_string_append(&job->predefines,
                                     "#define __EXCEPTIONS 1\n");
    if (job->cxx && !job->undefine_predefined) {
        /* (the last of an option's spellings decides; none: the edition's
           rows) */
        const char *aligned_new = "";
        const char *sized_deallocation = "";
        const auto arguments =
            common::vspan(job->cxx_arguments, job->cxx_argument_count);
        for (const char *a : arguments) {
            if (!strcmp(a, "-faligned-new") ||
                !strcmp(a, "-faligned-allocation"))
                aligned_new = "#undef __cpp_aligned_new\n"
                              "#define __cpp_aligned_new 201606L\n";
            else if (!strcmp(a, "-fno-aligned-new") ||
                     !strcmp(a, "-fno-aligned-allocation"))
                aligned_new = "#undef __cpp_aligned_new\n";
            else if (!strcmp(a, "-fsized-deallocation"))
                sized_deallocation =
                    "#undef __cpp_sized_deallocation\n"
                    "#define __cpp_sized_deallocation 201309L\n";
            else if (!strcmp(a, "-fno-sized-deallocation"))
                sized_deallocation = "#undef __cpp_sized_deallocation\n";
        }
        /* (clang's -Wno-deprecated takes back what <ext/hash_map> and the like
           ask before they warn) */
        const char *deprecated = "";
        for (const char *a : common::vspan(job->warning_arguments,
                                           job->warning_argument_count)) {
            if (!strcmp(a, "-Wno-deprecated"))
                deprecated = "#undef __DEPRECATED\n";
            else if (!strcmp(a, "-Wdeprecated"))
                deprecated = "";
        }
        common::buffer_string_append(&job->predefines, deprecated);
        common::buffer_string_append(&job->predefines, aligned_new);
        common::buffer_string_append(&job->predefines, sized_deallocation);
        if (job->objective_cxx)
            common::buffer_string_append(
                &job->predefines,
                "#define __OBJC__ 1\n"
                "#define OBJC_NEW_PROPERTIES 1\n"
                "#define IBAction void)__attribute__((ibaction)\n"
                "#define IBInspectable\n"
                "#define IBOutlet __attribute__((iboutlet))\n"
                "#define IBOutletCollection(ClassName) "
                "__attribute__((iboutletcollection(ClassName)))\n"
                "#define IB_DESIGNABLE\n"
                "#define __autoreleasing "
                "__attribute__((objc_ownership(autoreleasing)))\n"
                "#define __strong __attribute__((objc_ownership(strong)))\n"
                "#define __unsafe_unretained "
                "__attribute__((objc_ownership(none)))\n"
                "#define __weak __attribute__((objc_ownership(weak)))\n");
    }
    job->pp_options.ms_pragma = job->cxx && job->target_msvc;
    /* (after C++'s rows: a wasm OS changes some of them) */
    if (job->target_wasm && !job->undefine_predefined)
        driver::target_wasm_predef_append(job);
    if (job->target_wasm == 32) {
        job->pp_options.target = pp::PpWasm32;
    } else if (job->target_wasm) {
        job->pp_options.target = pp::PpWasm64;
    } else if (job->darwin) {
        job->pp_options.target = pp::PpDarwin;
    } else if (job->target_windows) {
        job->pp_options.target = pp::PpWinArm64;
        if (job->target_x64)
            job->pp_options.target = pp::PpWin64;
    } else if (job->target_x64) {
        job->pp_options.target = pp::PpLinuxX8664;
    } else {
        job->pp_options.target = pp::PpLinuxAarch64;
    }
    job->pp_options.target_triple = driver::selected_triple(*job);
    if (job->optimize == 0 && !job->undefine_predefined)
        common::buffer_string_append(
            &job->predefines, "#undef __OPTIMIZE__\n#define __NO_INLINE__ 1\n");
    else if (!job->undefine_predefined &&
             !driver::optimization_resolve(job).inlining)
        common::buffer_string_append(&job->predefines,
                                     "#define __NO_INLINE__ 1\n");
    if (job->optimize_size && !job->undefine_predefined)
        common::buffer_string_append(&job->predefines,
                                     "#define __OPTIMIZE_SIZE__ 1\n");
    if ((job->pie || job->pic) && !job->undefine_predefined &&
        !job->target_windows) { /* Windows: always __PIC__ 2 (the table) */
        std::array<char, 160> b;
        int l = 0;
        if (job->pie) {
            l = job->pie;
        } else {
            l = job->pic;
        }

        snprintf(b.data(), sizeof(b),
                 "#define __PIC__ %d\n#define __pic__ %d\n", l, l);
        common::buffer_string_append(&job->predefines, b.data());
        if (job->pie) {
            snprintf(b.data(), sizeof(b),
                     "#define __PIE__ %d\n#define __pie__ %d\n", l, l);
            common::buffer_string_append(&job->predefines, b.data());
        }
    }
    if (job->gnu89_inline < 0)
        job->gnu89_inline = job->standard == 89;
    else if (!job->undefine_predefined && !job->asm_mode && !job->cxx)
        common::buffer_string_append(
            &job->predefines,
            job->gnu89_inline
                ? "#undef __GNUC_STDC_INLINE__\n#undef "
                  "__GNUC_GNU_INLINE__\n#define __GNUC_GNU_INLINE__ 1\n"
                : "#undef __GNUC_GNU_INLINE__\n#undef "
                  "__GNUC_STDC_INLINE__\n#define __GNUC_STDC_INLINE__ 1\n");
    if (job->freestanding)
        common::buffer_string_append(
            &job->predefines,
            "#undef __STDC_HOSTED__\n#define __STDC_HOSTED__ 0\n");
    if (job->target_linux && !job->short_wchar &&
        !job->undefine_predefined) /* the Linux table is for the kernel's -fshort-wchar */
        common::buffer_string_append(
            &job->predefines,
            "#undef __ARM_SIZEOF_WCHAR_T\n#define __ARM_SIZEOF_WCHAR_T 4\n"
            "#undef __SIZEOF_WCHAR_T__\n#define __SIZEOF_WCHAR_T__ 4\n"
            "#undef __WCHAR_MAX__\n#define __WCHAR_MAX__ 4294967295U\n"
            "#undef __WCHAR_MIN__\n#define __WCHAR_MIN__ 0U\n"
            "#undef __WCHAR_TYPE__\n#define __WCHAR_TYPE__ unsigned int\n"
            "#undef __WCHAR_WIDTH__\n#define __WCHAR_WIDTH__ 32\n"
            "#undef __clang_wide_literal_encoding__\n#define "
            "__clang_wide_literal_encoding__ \"UTF-32\"\n");
    if (!job->undefine_predefined &&
        (job->math_flags ||
         (job->unsigned_char >= 0 &&
          job->unsigned_char !=
              job->target_linux))) /* char is unsigned by default on aarch64 Linux only */
        driver::predef_flags_append(
            &job->predefines, job->darwin, job->target_linux,
            job->unsigned_char,
            job->target_x64 || job->target_wasm
                ? job->math_flags & ~(job->target_windows ? 32 | 8 : 32)
                : job->math_flags); /* no __ARM_FP_FAST on x86, no _REENTRANT on Windows */
    if (job->darwin && job->macos_minimum_version &&
        !job->undefine_predefined) {
        /* clang: MMmmpp (10.x before 10.10: 10mp) */
        unsigned maj = 0, min = 0, pat = 0, vv = 0;
        std::array<char, 320> b;

        sscanf(job->macos_minimum_version, "%u.%u.%u", &maj, &min, &pat);
        if (maj == 10 && min < 10) {
            vv = 1000 + min * 10 + (pat > 9 ? 9 : pat);
        } else {
            vv = maj * 10000 + min * 100 + pat;
        }
        snprintf(b.data(), sizeof(b),
                 "#undef __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__\n"
                 "#define __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__ %u\n"
                 "#undef __ENVIRONMENT_OS_VERSION_MIN_REQUIRED__\n#define "
                 "__ENVIRONMENT_OS_VERSION_MIN_REQUIRED__ %u\n",
                 vv, vv);
        common::buffer_string_append(&job->predefines, b.data());
    }
    if (((job->target_x64 && !job->target_windows) || job->target_wasm) &&
        job->short_wchar &&
        !job->undefine_predefined) /* (Windows' wchar_t is 2 bytes already) */
        common::buffer_string_append(
            &job->predefines,
            "#undef __SIZEOF_WCHAR_T__\n#define __SIZEOF_WCHAR_T__ 2\n"
            "#undef __WCHAR_MAX__\n#define __WCHAR_MAX__ 65535\n"
            "#undef __WCHAR_MIN__\n#define __WCHAR_MIN__ 0\n"
            "#undef __WCHAR_TYPE__\n#define __WCHAR_TYPE__ unsigned short\n"
            "#define __WCHAR_UNSIGNED__ 1\n"
            "#undef __WCHAR_WIDTH__\n#define __WCHAR_WIDTH__ 16\n"
            "#undef __clang_wide_literal_encoding__\n#define "
            "__clang_wide_literal_encoding__ \"UTF-16\"\n");
    if (job->darwin && job->short_wchar && !job->undefine_predefined)
        common::buffer_string_append(
            &job->predefines,
            "#undef __ARM_SIZEOF_WCHAR_T\n#define __ARM_SIZEOF_WCHAR_T 2\n"
            "#undef __SIZEOF_WCHAR_T__\n#define __SIZEOF_WCHAR_T__ 2\n"
            "#undef __WCHAR_MAX__\n#define __WCHAR_MAX__ 65535\n"
            "#undef __WCHAR_MIN__\n#define __WCHAR_MIN__ 0\n"
            "#undef __WCHAR_TYPE__\n#define __WCHAR_TYPE__ unsigned short\n"
            "#define __WCHAR_UNSIGNED__ 1\n"
            "#undef __WCHAR_WIDTH__\n#define __WCHAR_WIDTH__ 16\n"
            "#undef __clang_wide_literal_encoding__\n#define "
            "__clang_wide_literal_encoding__ \"UTF-16\"\n");
    if (job->darwin && job->general_regs_only &&
        !job->undefine_predefined) /* the Darwin table has Apple's FP/SIMD features */
        common::buffer_string_append(
            &job->predefines,
            "#undef __ARM_FEATURE_AES\n#undef __ARM_FEATURE_CRYPTO\n#undef "
            "__ARM_FEATURE_DOTPROD\n"
            "#undef __ARM_FEATURE_FP16_FML\n#undef "
            "__ARM_FEATURE_FP16_SCALAR_ARITHMETIC\n"
            "#undef __ARM_FEATURE_FP16_VECTOR_ARITHMETIC\n#undef "
            "__ARM_FEATURE_SHA2\n"
            "#undef __ARM_FEATURE_SHA3\n#undef __ARM_FEATURE_SHA512\n#undef "
            "__ARM_FP\n"
            "#undef __ARM_NEON\n#undef __ARM_NEON_FP\n");
    if (job->target_x64 && !job->undefine_predefined) {
        driver::x86_feature_predefines_append(&job->predefines,
                                              job->x64_features, job->x64_cpu);
        /* clang: -mgeneral-regs-only is -mno-sse -mno-mmx; without SSE2 no _Float16 either */
        if (job->general_regs_only || job->no_sse)
            common::buffer_string_append(
                &job->predefines, "#undef __SSE__\n#undef __SSE_MATH__\n");
        if (job->general_regs_only || job->no_sse || job->no_sse2)
            common::buffer_string_append(
                &job->predefines,
                "#undef __SSE2__\n#undef __SSE2_MATH__\n#undef "
                "__FLT16_DECIMAL_DIG__\n#undef __FLT16_DENORM_MIN__\n"
                "#undef __FLT16_DIG__\n#undef __FLT16_EPSILON__\n#undef "
                "__FLT16_HAS_DENORM__\n"
                "#undef __FLT16_HAS_INFINITY__\n#undef "
                "__FLT16_HAS_QUIET_NAN__\n#undef __FLT16_MANT_DIG__\n"
                "#undef __FLT16_MAX_10_EXP__\n#undef __FLT16_MAX__\n#undef "
                "__FLT16_MAX_EXP__\n"
                "#undef __FLT16_MIN_10_EXP__\n#undef __FLT16_MIN__\n#undef "
                "__FLT16_MIN_EXP__\n#undef __FLT16_NORM_MAX__\n");
        if (job->general_regs_only || job->no_mmx)
            common::buffer_string_append(&job->predefines, "#undef __MMX__\n");
    }
    if (job->cfi && !job->undefine_predefined && !job->target_windows)
        common::buffer_string_append(
            &job->predefines,
            "#define __GCC_HAVE_DWARF2_CFI_ASM 1\n"); /* Windows: SEH, not CFI */
    if (job->darwin && job->freestanding && !job->undefine_predefined)
        common::buffer_string_append(&job->predefines,
                                     "#undef __GCC_HAVE_DWARF2_CFI_ASM\n");
    /* the Linux table is for the kernel's -mgeneral-regs-only */
    if (job->target_linux && !job->general_regs_only &&
        !job->undefine_predefined)
        common::buffer_string_append(&job->predefines,
                                     "#define __ARM_FP 0xE\n#define __ARM_NEON "
                                     "1\n#define __ARM_NEON_FP 0xE\n");
    /* -march wins over -mcpu (clang); Darwin: Apple cores, LSE always */
    if (job->darwin) {
        job->lse = 1;
    } else if (job->march_has_lse >= 0) {
        job->lse = job->march_has_lse;
    } else if (job->mcpu_has_lse >= 0) {
        job->lse = job->mcpu_has_lse;
    } else {
        job->lse = 0;
    }
    if (job->target_linux && job->lse && !job->undefine_predefined)
        common::buffer_string_append(&job->predefines,
                                     "#define __ARM_FEATURE_ATOMICS 1\n");
    if (job->strict_align)
        common::buffer_string_append(&job->predefines,
                                     "#undef __ARM_FEATURE_UNALIGNED\n");
    if (job->code_model_tiny)
        common::buffer_string_append(&job->predefines,
                                     "#undef __AARCH64_CMODEL_SMALL__\n#define "
                                     "__AARCH64_CMODEL_TINY__ 1\n");
}

} // namespace driver

} // extern "C++"
