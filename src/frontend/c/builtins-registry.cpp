/* vcc front end: the builtin table (name, id, signature), its name directory and the library-signature decoder. A new builtin's other facts: its id in frontend/c/builtin-ids.h, its typing in builtins-call.cpp or builtins-atomic.cpp, its folding in builtins-fold.cpp, and its code in codegen/walk/expression.cpp */
#include <atomic>
#include <array>
#include "common/fail.h"
#include "common/startup.h"
#include "cc-internal.h"
#include "frontend/c/builtin-stubs.h"
#include "frontend/c/target-builtins.h"
#include "frontend/integer-builtins.h"
#include "frontend/stdc-builtins.h"
#include "frontend/wasm-builtins.h"
#include "frontend/x86-instructions.h"
#include "frontend/x86-stencil-names.h"

namespace cc
{

/* "too few/many arguments", as clang: the caret after the arguments, the callee's name underlined */
CC_PRIVATE void builtin_arity_check(cc::Context *c, uint32_t loc, unsigned want,
                                    const cc::IdList *args)
{
    diag::Span r = {.b = loc, .e = pp::token_end_find(c->p, loc)};
    unsigned have = args->size();

    if (have &&
        AST_NODE_IS_ERROR(
            args->data()
                [have -
                 1])) /* the ')' was missing (cc_builtin_arguments_parse): said */
        return;

    const char *selected = nullptr;
    if (have < want) {
        selected = "few";
    } else {
        selected = "many";
    }
    cc::report(c, "error", c->prevloc, &r, 1, nullptr, 0,
               "too %s arguments to function call, expected %u, have %u",
               selected, want, have);
}

/* The table's hand-written rows; builtin_table_make puts the generated
   tables' rows between them.  These follow the stencils.  The first are one
   instruction without operands (clang's xmmintrin.h _mm_pause, libstdc++'s
   __thread_relax): the C++ front end lowers them as asm (x86_instructions) */
static constexpr auto builtin_rows_after_stencils = std::to_array<cc::Builtin>(
    {{.name = "__builtin_ia32_pause",
      .id = cc::CcBuiltinX86Instruction,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_ia32_clflush",
      .id = cc::CcBuiltinX86Instruction,
      .flags = 0,
      .sig = "vP"},
     {.name = "__builtin_ia32_rdtsc",
      .id = cc::CcBuiltinX86Instruction,
      .flags = 0,
      .sig = "W"},
     {.name = "__builtin_ia32_pblendvb128",
      .id = cc::CcBuiltinX86Blendvb,
      .flags = 1,
      .sig = "BBBB"},
     {.name = "__builtin_elementwise_fma",
      .id = cc::CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_sqrt",
      .id = cc::CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_fshl",
      .id = cc::CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_fshr",
      .id = cc::CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_popcount",
      .id = cc::CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_bitreverse",
      .id = cc::CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_clzg",
      .id = cc::CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_ctzg",
      .id = cc::CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_reduce_mul",
      .id = cc::CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_reduce_add",
      .id = cc::CcBuiltinReduceAdd,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_reduce_max",
      .id = cc::CcBuiltinReduceMax,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_reduce_min",
      .id = cc::CcBuiltinReduceMin,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_reduce_and",
      .id = cc::CcBuiltinReduceAnd,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_reduce_or",
      .id = cc::CcBuiltinReduceOr,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_reduce_xor",
      .id = cc::CcBuiltinReduceXor,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_cpu_supports",
      .id = cc::CcBuiltinCpuSupports,
      .flags = 0,
      .sig = "i."},
     {.name = "__builtin_cpu_is",
      .id = cc::CcBuiltinCpuIs,
      .flags = 0,
      .sig = "i."},
     {.name = "__builtin_cpu_init",
      .id = cc::CcBuiltinCpuInit,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_nondeterministic_value",
      .id = cc::CcBuiltinNondeterministic,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_nontemporal_store",
      .id = cc::CcBuiltinNontemporalStore,
      .flags = 1,
      .sig = "v."},
     {.name = "__builtin_nontemporal_load",
      .id = cc::CcBuiltinNontemporalLoad,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_abs",
      .id = cc::CcBuiltinElementwiseAbs,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_min",
      .id = cc::CcBuiltinElementwiseMin,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_max",
      .id = cc::CcBuiltinElementwiseMax,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_add_sat",
      .id = cc::CcBuiltinElementwiseAddSat,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_sub_sat",
      .id = cc::CcBuiltinElementwiseSubSat,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_ia32_vec_ext_v16qi",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "cBi"},
     {.name = "__builtin_ia32_vec_ext_v4si",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "iIi"},
     {.name = "__builtin_ia32_vec_ext_v2di",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "wQi"},
     {.name = "__builtin_ia32_vec_ext_v4sf",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "fFi"},
     {.name = "__builtin_ia32_vec_set_v16qi",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "BBci"},
     {.name = "__builtin_ia32_vec_set_v4si",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "IIii"},
     {.name = "__builtin_ia32_vec_set_v2di",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "QQwi"},
     {.name = "__builtin_ia32_pshufd",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "IIi"},
     {.name = "__builtin_ia32_pshuflw",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "HHi"},
     {.name = "__builtin_ia32_pshufhw",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "HHi"},
     {.name = "__builtin_ia32_pslldqi128_byteshift",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "BBi"},
     {.name = "__builtin_ia32_psrldqi128_byteshift",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "BBi"},
     {.name = "__builtin_ia32_cvttps2dq",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "IF"},
     {.name = "__builtin_ia32_cvttpd2dq",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "IE"},
     {.name = "__builtin_ia32_undef128",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "Q"},
     {.name = "__builtin_ia32_emms",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "v"},
     {.name = "__builtin_ia32_vec_ext_v8hi",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "NHi"},
     {.name = "__builtin_ia32_vec_set_v8hi",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "HHNi"},
     {.name = "__builtin_ia32_pslldi128",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "IIi"},
     {.name = "__builtin_ia32_psllqi128",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "QQi"},
     {.name = "__builtin_ia32_psrldi128",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "IIi"},
     {.name = "__builtin_ia32_psrlqi128",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "QQi"},
     {.name = "__builtin_ia32_psrawi128",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "HHi"},
     {.name = "__builtin_ia32_psradi128",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "IIi"},
     {.name = "__builtin_ia32_shufps",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "FFFi"},
     {.name = "__builtin_ia32_maxps",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "FFF"},
     {.name = "__builtin_ia32_minps",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "FFF"},
     {.name = "__builtin_ia32_cmpnleps",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "FFF"},
     {.name = "__builtin_ia32_psllwi128",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "HHi"},
     {.name = "__builtin_ia32_psrlwi128",
      .id = cc::CcBuiltinX86Simd,
      .flags = 1,
      .sig = "HHi"},
     {.name = "__builtin_ia32_pcmpistri128",
      .id = cc::CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBBc"},
     {.name = "__builtin_ia32_pcmpistrm128",
      .id = cc::CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "BBBc"},
     {.name = "__builtin_ia32_pcmpistria128",
      .id = cc::CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBBc"},
     {.name = "__builtin_ia32_pcmpistric128",
      .id = cc::CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBBc"},
     {.name = "__builtin_ia32_pcmpistrio128",
      .id = cc::CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBBc"},
     {.name = "__builtin_ia32_pcmpistris128",
      .id = cc::CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBBc"},
     {.name = "__builtin_ia32_pcmpistriz128",
      .id = cc::CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBBc"},
     {.name = "__builtin_ia32_pcmpestri128",
      .id = cc::CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBiBic"},
     {.name = "__builtin_ia32_pcmpestrm128",
      .id = cc::CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "BBiBic"},
     {.name = "__builtin_ia32_pcmpestria128",
      .id = cc::CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBiBic"},
     {.name = "__builtin_ia32_pcmpestric128",
      .id = cc::CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBiBic"},
     {.name = "__builtin_ia32_pcmpestrio128",
      .id = cc::CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBiBic"},
     {.name = "__builtin_ia32_pcmpestris128",
      .id = cc::CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBiBic"},
     {.name = "__builtin_ia32_pcmpestriz128",
      .id = cc::CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBiBic"},
     {.name = "__builtin_constant_p",
      .id = cc::CcBuiltinConstantP,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_expect",
      .id = cc::CcBuiltinExpect,
      .flags = 1,
      .sig = "lll"},
     {.name = "__builtin_unpredictable",
      .id = cc::CcBuiltinExpect,
      .flags = 1,
      .sig = "ll"},
     {.name = "__builtin_expect_with_probability",
      .id = cc::CcBuiltinExpectProb,
      .flags = 1,
      .sig = "llld"},
     {.name = "__builtin_va_start",
      .id = cc::CcBuiltinVaStart,
      .flags = 0,
      .sig = "vV."},
     /* MSVC's intrinsic, which vadefs.h declares and calls as __va_start(&ap, last) */
     {.name = "__va_start",
      .id = cc::CcBuiltinVaStart,
      .flags = 0,
      .sig = "vM."},
     {.name = "__builtin_c23_va_start",
      .id = cc::CcBuiltinVaStart,
      .flags = 0,
      .sig = "vV."}});

/* ... these follow C23's stdc_* bit functions (frontend/stdc-builtins.h:
   the rotations are nodes, two counts library bodies; the other spellings
   are the C++ front end's alone) */
static constexpr auto builtin_rows_after_stdc = std::to_array<cc::Builtin>(
    {{.name = "__builtin_va_end",
      .id = cc::CcBuiltinVaEnd,
      .flags = 0,
      .sig = "vV"},
     {.name = "__builtin_va_copy",
      .id = cc::CcBuiltinVaCopy,
      .flags = 0,
      .sig = "vVV"},
     /* x86-64: the Microsoft va_list (a char *) in any function, as clang; the same nodes as the
	   target's own, told apart by the type of the va_list argument (cc_valist_is_ms) */
     {.name = "__builtin_ms_va_start",
      .id = cc::CcBuiltinVaStart,
      .flags = 0,
      .sig = "vM."},
     {.name = "__builtin_ms_va_end",
      .id = cc::CcBuiltinVaEnd,
      .flags = 0,
      .sig = "vM"},
     {.name = "__builtin_ms_va_copy",
      .id = cc::CcBuiltinVaCopy,
      .flags = 0,
      .sig = "vMM"},
     /* x86 fences (MinGW-w64's intrin-impl.h): a full barrier, as __sync_synchronize */
     {.name = "__builtin_ia32_sfence",
      .id = cc::CcBuiltinSyncSynchronize,
      .flags = 0,
      .sig = "s."},
     {.name = "__builtin_ia32_lfence",
      .id = cc::CcBuiltinSyncSynchronize,
      .flags = 0,
      .sig = "s."},
     {.name = "__builtin_ia32_mfence",
      .id = cc::CcBuiltinSyncSynchronize,
      .flags = 0,
      .sig = "s."}});

/* ... and these follow frontend/integer-builtins.h's, with the end */
static constexpr auto builtin_rows_after_integer = std::to_array<cc::Builtin>(
    {{.name = "__builtin_ffs", .id = cc::CcBuiltinFfs, .flags = 1, .sig = "ii"},
     {.name = "__builtin_ffsl",
      .id = cc::CcBuiltinFfsl,
      .flags = 1,
      .sig = "il"},
     {.name = "__builtin_ffsll",
      .id = cc::CcBuiltinFfsll,
      .flags = 1,
      .sig = "iw"},
     {.name = "__builtin_clzg",
      .id = cc::CcBuiltinClzg,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_ctzg",
      .id = cc::CcBuiltinCtzg,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_popcountg",
      .id = cc::CcBuiltinPopcountg,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_unreachable",
      .id = cc::CcBuiltinUnreachable,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_trap",
      .id = cc::CcBuiltinTrap,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_debugtrap",
      .id = cc::CcBuiltinDebugtrap,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin___clear_cache",
      .id = cc::CcBuiltinClearCache,
      .flags = 0,
      .sig = "vpp"},
     {.name = "__builtin_setjmp",
      .id = cc::CcBuiltinSetjmp,
      .flags = 0,
      .sig = "ip"},
     {.name = "__builtin_longjmp",
      .id = cc::CcBuiltinLongjmp,
      .flags = 0,
      .sig = "vpi"},
     {.name = "__builtin_return_address",
      .id = cc::CcBuiltinReturnAddress,
      .flags = 0,
      .sig = "pu"},
     {.name = "__builtin_frame_address",
      .id = cc::CcBuiltinFrameAddress,
      .flags = 0,
      .sig = "pu"},
     {.name = "__builtin_stack_address",
      .id = cc::CcBuiltinStackAddress,
      .flags = 0,
      .sig = "p"},
     {.name = "__builtin_vcc_result_address",
      .id = cc::CcBuiltinResultAddress,
      .flags = 0,
      .sig = "p"},
     /* the DWARF number of the register that passes exception data N to a
       landing pad: N, on x86-64 (rax, rdx) and arm64 (x0, x1) */
     {.name = "__builtin_eh_return_data_regno",
      .id = cc::CcBuiltinEhReturnDataRegno,
      .flags = 1,
      .sig = "ii"},
     {.name = "__builtin_extract_return_addr",
      .id = cc::CcBuiltinExtractReturnAddress,
      .flags = 0,
      .sig = "pp"},
     {.name = "__builtin_add_overflow",
      .id = cc::CcBuiltinAddOverflow,
      .flags = 0,
      .sig = "b."},
     {.name = "__builtin_sub_overflow",
      .id = cc::CcBuiltinSubOverflow,
      .flags = 0,
      .sig = "b."},
     {.name = "__builtin_mul_overflow",
      .id = cc::CcBuiltinMulOverflow,
      .flags = 0,
      .sig = "b."},
     {.name = "__builtin_sadd_overflow",
      .id = cc::CcBuiltinAddOverflow,
      .flags = 0,
      .sig = "bii."},
     {.name = "__builtin_saddl_overflow",
      .id = cc::CcBuiltinAddOverflow,
      .flags = 0,
      .sig = "bll."},
     {.name = "__builtin_saddll_overflow",
      .id = cc::CcBuiltinAddOverflow,
      .flags = 0,
      .sig = "bww."},
     {.name = "__builtin_uadd_overflow",
      .id = cc::CcBuiltinAddOverflow,
      .flags = 0,
      .sig = "buu."},
     {.name = "__builtin_uaddl_overflow",
      .id = cc::CcBuiltinAddOverflow,
      .flags = 0,
      .sig = "bLL."},
     {.name = "__builtin_uaddll_overflow",
      .id = cc::CcBuiltinAddOverflow,
      .flags = 0,
      .sig = "bWW."},
     {.name = "__builtin_ssub_overflow",
      .id = cc::CcBuiltinSubOverflow,
      .flags = 0,
      .sig = "bii."},
     {.name = "__builtin_ssubl_overflow",
      .id = cc::CcBuiltinSubOverflow,
      .flags = 0,
      .sig = "bll."},
     {.name = "__builtin_ssubll_overflow",
      .id = cc::CcBuiltinSubOverflow,
      .flags = 0,
      .sig = "bww."},
     {.name = "__builtin_usub_overflow",
      .id = cc::CcBuiltinSubOverflow,
      .flags = 0,
      .sig = "buu."},
     {.name = "__builtin_usubl_overflow",
      .id = cc::CcBuiltinSubOverflow,
      .flags = 0,
      .sig = "bLL."},
     {.name = "__builtin_usubll_overflow",
      .id = cc::CcBuiltinSubOverflow,
      .flags = 0,
      .sig = "bWW."},
     {.name = "__builtin_smul_overflow",
      .id = cc::CcBuiltinMulOverflow,
      .flags = 0,
      .sig = "bii."},
     {.name = "__builtin_smull_overflow",
      .id = cc::CcBuiltinMulOverflow,
      .flags = 0,
      .sig = "bll."},
     {.name = "__builtin_smulll_overflow",
      .id = cc::CcBuiltinMulOverflow,
      .flags = 0,
      .sig = "bww."},
     {.name = "__builtin_umul_overflow",
      .id = cc::CcBuiltinMulOverflow,
      .flags = 0,
      .sig = "buu."},
     {.name = "__builtin_umull_overflow",
      .id = cc::CcBuiltinMulOverflow,
      .flags = 0,
      .sig = "bLL."},
     {.name = "__builtin_umulll_overflow",
      .id = cc::CcBuiltinMulOverflow,
      .flags = 0,
      .sig = "bWW."},
     {.name = "__builtin_addcb",
      .id = cc::CcBuiltinAddc,
      .flags = 0,
      .sig = "CCCC.",
      .body = 1},
     {.name = "__builtin_addcs",
      .id = cc::CcBuiltinAddc,
      .flags = 0,
      .sig = "hhhh.",
      .body = 1},
     {.name = "__builtin_addc",
      .id = cc::CcBuiltinAddc,
      .flags = 0,
      .sig = "uuuu.",
      .body = 1},
     {.name = "__builtin_addcl",
      .id = cc::CcBuiltinAddc,
      .flags = 0,
      .sig = "LLLL.",
      .body = 1},
     {.name = "__builtin_addcll",
      .id = cc::CcBuiltinAddc,
      .flags = 0,
      .sig = "WWWW.",
      .body = 1},
     {.name = "__builtin_subcb",
      .id = cc::CcBuiltinSubc,
      .flags = 0,
      .sig = "CCCC.",
      .body = 1},
     {.name = "__builtin_subcs",
      .id = cc::CcBuiltinSubc,
      .flags = 0,
      .sig = "hhhh.",
      .body = 1},
     {.name = "__builtin_subc",
      .id = cc::CcBuiltinSubc,
      .flags = 0,
      .sig = "uuuu.",
      .body = 1},
     {.name = "__builtin_subcl",
      .id = cc::CcBuiltinSubc,
      .flags = 0,
      .sig = "LLLL.",
      .body = 1},
     {.name = "__builtin_subcll",
      .id = cc::CcBuiltinSubc,
      .flags = 0,
      .sig = "WWWW.",
      .body = 1},
     {.name = "__builtin_object_size",
      .id = cc::CcBuiltinObjectSize,
      .flags = 0,
      .sig = "zPi"},
     {.name = "__builtin_dynamic_object_size",
      .id = cc::CcBuiltinDynamicObjectSize,
      .flags = 0,
      .sig = "zPi"},
     {.name = "__builtin_counted_by_ref",
      .id = cc::CcBuiltinCountedByRef,
      .flags = 0,
      .sig = "p."},
     {.name = "__builtin_alloca",
      .id = cc::CcBuiltinAlloca,
      .flags = 0,
      .sig = "pz"},
     {.name = "__builtin_alloca_uninitialized",
      .id = cc::CcBuiltinAllocaUninitialized,
      .flags = 0,
      .sig = "pz"},
     {.name = "__builtin_prefetch",
      .id = cc::CcBuiltinPrefetch,
      .flags = 0,
      .sig = "vP."},
     {.name = "__builtin_assume_aligned",
      .id = cc::CcBuiltinAssumeAligned,
      .flags = 0,
      .sig = "pPz."},
     {.name = "__builtin_assume",
      .id = cc::CcBuiltinAssume,
      .flags = 0,
      .sig = "vb"},
     {.name = "__builtin_assume_separate_storage",
      .id = cc::CcBuiltinAssumeSeparateStorage,
      .flags = 0,
      .sig = "vPP"},
     {.name = "__builtin_classify_type",
      .id = cc::CcBuiltinClassifyType,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_is_constant_evaluated",
      .id = cc::CcBuiltinIsConstantEvaluated,
      .flags = 1,
      .sig = "b"},
     {.name = "__builtin_strlen",
      .id = cc::CcBuiltinStrlen,
      .flags = 1,
      .sig = "zS"},
     {.name = "__builtin_huge_val",
      .id = cc::CcBuiltinHugeVal,
      .flags = 1,
      .sig = "d"},
     {.name = "__builtin_huge_valf",
      .id = cc::CcBuiltinHugeValf,
      .flags = 1,
      .sig = "f"},
     {.name = "__builtin_huge_vall",
      .id = cc::CcBuiltinHugeVal,
      .flags = 1,
      .sig = "D"},
     {.name = "__builtin_inf", .id = cc::CcBuiltinInf, .flags = 1, .sig = "d"},
     {.name = "__builtin_inff",
      .id = cc::CcBuiltinInff,
      .flags = 1,
      .sig = "f"},
     {.name = "__builtin_infl", .id = cc::CcBuiltinInf, .flags = 1, .sig = "D"},
     {.name = "__builtin_nan", .id = cc::CcBuiltinNan, .flags = 1, .sig = "dS"},
     {.name = "__builtin_nanf",
      .id = cc::CcBuiltinNanf,
      .flags = 1,
      .sig = "fS"},
     {.name = "__builtin_nanl",
      .id = cc::CcBuiltinNan,
      .flags = 1,
      .sig = "DS"},
     {.name = "__builtin_nans",
      .id = cc::CcBuiltinNans,
      .flags = 1,
      .sig = "dS"},
     {.name = "__builtin_nansf",
      .id = cc::CcBuiltinNans,
      .flags = 1,
      .sig = "fS"},
     {.name = "__builtin_nansl",
      .id = cc::CcBuiltinNans,
      .flags = 1,
      .sig = "DS"},
     {.name = "__builtin_issignaling",
      .id = cc::CcBuiltinIssignaling,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isnan",
      .id = cc::CcBuiltinIsnan,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isinf",
      .id = cc::CcBuiltinIsinf,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isfinite",
      .id = cc::CcBuiltinIsfinite,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_signbit",
      .id = cc::CcBuiltinSignbit,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_signbitf",
      .id = cc::CcBuiltinSignbit,
      .flags = 1,
      .sig = "if"},
     {.name = "__builtin_signbitl",
      .id = cc::CcBuiltinSignbit,
      .flags = 1,
      .sig = "iD"},
     {.name = "__builtin_fpclassify",
      .id = cc::CcBuiltinFpclassify,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isinf_sign",
      .id = cc::CcBuiltinIsinfSign,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isnormal",
      .id = cc::CcBuiltinIsnormal,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isfpclass",
      .id = cc::CcBuiltinIsfpclass,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_issubnormal",
      .id = cc::CcBuiltinBody,
      .flags = 1,
      .sig = "i.",
      .body = 1},
     {.name = "__builtin_iszero",
      .id = cc::CcBuiltinBody,
      .flags = 1,
      .sig = "i.",
      .body = 1},
     {.name = "__builtin_isgreater",
      .id = cc::CcBuiltinIsgreater,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isgreaterequal",
      .id = cc::CcBuiltinIsgreaterequal,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isless",
      .id = cc::CcBuiltinIsless,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_islessequal",
      .id = cc::CcBuiltinIslessequal,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_islessgreater",
      .id = cc::CcBuiltinIslessgreater,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isunordered",
      .id = cc::CcBuiltinIsunordered,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_arm_rsr64",
      .id = cc::CcBuiltinArmRsr,
      .flags = 0,
      .sig = "WS"},
     /* the thread pointer: %fs:0 on x86-64 Linux, TPIDR_EL0 on arm64 Linux
       (thread_pointer_body_build) */
     {.name = "__builtin_thread_pointer",
      .id = cc::CcBuiltinThreadPointer,
      .flags = 0,
      .sig = "p"},
     {.name = "__builtin_readcyclecounter",
      .id = cc::CcBuiltinReadCycleCounter,
      .flags = 0,
      .sig = "W"},
     /* whether a function pointer's function has the type it points to: its
        argument is checked in builtin_wasm_function_test_build */
     {.name = "__builtin_wasm_test_function_pointer_signature",
      .id = cc::CcBuiltinWasmFunctionTest,
      .flags = 0,
      .sig = "i."},
     {.name = "__builtin_flt_rounds",
      .id = cc::CcBuiltinFltRounds,
      .flags = 0,
      .sig = "i"},
     {.name = "__builtin_os_log_format",
      .id = cc::CcBuiltinOsLogFormat,
      .flags = 0,
      .sig = "ppS."},
     {.name = "__builtin_os_log_format_buffer_size",
      .id = cc::CcBuiltinOsLogSize,
      .flags = 0,
      .sig = "zS."},
     /* ACLE (arm_acle.h): hints and barriers */
     {.name = "__builtin_arm_nop",
      .id = cc::CcBuiltinArmNop,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_arm_yield",
      .id = cc::CcBuiltinArmYield,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_arm_wfe",
      .id = cc::CcBuiltinArmWfe,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_arm_wfi",
      .id = cc::CcBuiltinArmWfi,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_arm_sev",
      .id = cc::CcBuiltinArmSev,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_arm_sevl",
      .id = cc::CcBuiltinArmSevl,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_arm_clrex",
      .id = cc::CcBuiltinArmClrex,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_arm_isb",
      .id = cc::CcBuiltinArmIsb,
      .flags = 0,
      .sig = "vu"},
     {.name = "__builtin_arm_dmb",
      .id = cc::CcBuiltinArmDmb,
      .flags = 0,
      .sig = "vu"},
     {.name = "__builtin_arm_dsb",
      .id = cc::CcBuiltinArmDsb,
      .flags = 0,
      .sig = "vu"},
     {.name = "__builtin_arm_trap",
      .id = cc::CcBuiltinArmTrap,
      .flags = 0,
      .sig = "vu"},
     {.name = "__atomic_load_n",
      .id = cc::CcBuiltinAtomicLoadN,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_store_n",
      .id = cc::CcBuiltinAtomicStoreN,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_exchange_n",
      .id = cc::CcBuiltinAtomicExchangeN,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_compare_exchange_n",
      .id = cc::CcBuiltinAtomicCmpxchgN,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_load",
      .id = cc::CcBuiltinAtomicLoad,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_store",
      .id = cc::CcBuiltinAtomicStore,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_exchange",
      .id = cc::CcBuiltinAtomicExchange,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_compare_exchange",
      .id = cc::CcBuiltinAtomicCmpxchg,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_add",
      .id = cc::CcBuiltinAtomicFetchAdd,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_sub",
      .id = cc::CcBuiltinAtomicFetchSub,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_and",
      .id = cc::CcBuiltinAtomicFetchAnd,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_or",
      .id = cc::CcBuiltinAtomicFetchOr,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_xor",
      .id = cc::CcBuiltinAtomicFetchXor,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_add_fetch",
      .id = cc::CcBuiltinAtomicAddFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_sub_fetch",
      .id = cc::CcBuiltinAtomicSubFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_and_fetch",
      .id = cc::CcBuiltinAtomicAndFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_or_fetch",
      .id = cc::CcBuiltinAtomicOrFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_xor_fetch",
      .id = cc::CcBuiltinAtomicXorFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_nand",
      .id = cc::CcBuiltinAtomicFetchNand,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_nand_fetch",
      .id = cc::CcBuiltinAtomicNandFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_max",
      .id = cc::CcBuiltinAtomicFetchMax,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_max_fetch",
      .id = cc::CcBuiltinAtomicMaxFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_min",
      .id = cc::CcBuiltinAtomicFetchMin,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_min_fetch",
      .id = cc::CcBuiltinAtomicMinFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_test_and_set",
      .id = cc::CcBuiltinAtomicTestAndSet,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_clear",
      .id = cc::CcBuiltinAtomicClear,
      .flags = 0,
      .sig = "v."},
     /* legacy __sync_*: the __atomic_* forms with seq_cst (sig "s.": cc_builtin_atomic_build appends the order) */
     {.name = "__sync_fetch_and_add",
      .id = cc::CcBuiltinAtomicFetchAdd,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_fetch_and_sub",
      .id = cc::CcBuiltinAtomicFetchSub,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_fetch_and_and",
      .id = cc::CcBuiltinAtomicFetchAnd,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_fetch_and_or",
      .id = cc::CcBuiltinAtomicFetchOr,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_fetch_and_xor",
      .id = cc::CcBuiltinAtomicFetchXor,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_add_and_fetch",
      .id = cc::CcBuiltinAtomicAddFetch,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_sub_and_fetch",
      .id = cc::CcBuiltinAtomicSubFetch,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_and_and_fetch",
      .id = cc::CcBuiltinAtomicAndFetch,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_or_and_fetch",
      .id = cc::CcBuiltinAtomicOrFetch,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_xor_and_fetch",
      .id = cc::CcBuiltinAtomicXorFetch,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_fetch_and_nand",
      .id = cc::CcBuiltinAtomicFetchNand,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_nand_and_fetch",
      .id = cc::CcBuiltinAtomicNandFetch,
      .flags = 0,
      .sig = "s."},
     /* int and unsigned only (clang: volatile int * / unsigned *): "si", "su" */
     {.name = "__sync_fetch_and_max",
      .id = cc::CcBuiltinAtomicFetchMax,
      .flags = 0,
      .sig = "si"},
     {.name = "__sync_fetch_and_min",
      .id = cc::CcBuiltinAtomicFetchMin,
      .flags = 0,
      .sig = "si"},
     {.name = "__sync_fetch_and_umax",
      .id = cc::CcBuiltinAtomicFetchMax,
      .flags = 0,
      .sig = "su"},
     {.name = "__sync_fetch_and_umin",
      .id = cc::CcBuiltinAtomicFetchMin,
      .flags = 0,
      .sig = "su"},
     {.name = "__sync_lock_test_and_set",
      .id = cc::CcBuiltinAtomicExchangeN,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_val_compare_and_swap",
      .id = cc::CcBuiltinSyncValCas,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_bool_compare_and_swap",
      .id = cc::CcBuiltinSyncBoolCas,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_lock_release",
      .id = cc::CcBuiltinSyncLockRelease,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_synchronize",
      .id = cc::CcBuiltinSyncSynchronize,
      .flags = 0,
      .sig = "s."},
/* the sized forms (clang: the size is the operand's; the generic form checks it) and __sync_swap */
#define CC_BUILTIN_SYNC_SIZES(n, bi)                                           \
    {n "_1", bi, 0, "s."}, {n "_2", bi, 0, "s."}, {n "_4", bi, 0, "s."},       \
        {n "_8", bi, 0, "s."}, {n "_16", bi, 0, "s."}
     CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_add", cc::CcBuiltinAtomicFetchAdd),
     CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_sub", cc::CcBuiltinAtomicFetchSub),
     CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_and", cc::CcBuiltinAtomicFetchAnd),
     CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_or", cc::CcBuiltinAtomicFetchOr),
     CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_xor", cc::CcBuiltinAtomicFetchXor),
     CC_BUILTIN_SYNC_SIZES("__sync_add_and_fetch", cc::CcBuiltinAtomicAddFetch),
     CC_BUILTIN_SYNC_SIZES("__sync_sub_and_fetch", cc::CcBuiltinAtomicSubFetch),
     CC_BUILTIN_SYNC_SIZES("__sync_and_and_fetch", cc::CcBuiltinAtomicAndFetch),
     CC_BUILTIN_SYNC_SIZES("__sync_or_and_fetch", cc::CcBuiltinAtomicOrFetch),
     CC_BUILTIN_SYNC_SIZES("__sync_xor_and_fetch", cc::CcBuiltinAtomicXorFetch),
     CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_nand",
                           cc::CcBuiltinAtomicFetchNand),
     CC_BUILTIN_SYNC_SIZES("__sync_nand_and_fetch",
                           cc::CcBuiltinAtomicNandFetch),
     CC_BUILTIN_SYNC_SIZES("__sync_lock_test_and_set",
                           cc::CcBuiltinAtomicExchangeN),
     CC_BUILTIN_SYNC_SIZES("__sync_val_compare_and_swap",
                           cc::CcBuiltinSyncValCas),
     CC_BUILTIN_SYNC_SIZES("__sync_bool_compare_and_swap",
                           cc::CcBuiltinSyncBoolCas),
     CC_BUILTIN_SYNC_SIZES("__sync_lock_release", cc::CcBuiltinSyncLockRelease),
     CC_BUILTIN_SYNC_SIZES("__sync_swap", cc::CcBuiltinAtomicExchangeN),
#undef CC_BUILTIN_SYNC_SIZES
     {.name = "__sync_swap",
      .id = cc::CcBuiltinAtomicExchangeN,
      .flags = 0,
      .sig = "s."},
     /* C11 _Atomic builtins (stdatomic.h): the __atomic_* forms, orders explicit */
     {.name = "__c11_atomic_load",
      .id = cc::CcBuiltinAtomicLoadN,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_store",
      .id = cc::CcBuiltinAtomicStoreN,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_exchange",
      .id = cc::CcBuiltinAtomicExchangeN,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_add",
      .id = cc::CcBuiltinAtomicFetchAdd,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_sub",
      .id = cc::CcBuiltinAtomicFetchSub,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_and",
      .id = cc::CcBuiltinAtomicFetchAnd,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_or",
      .id = cc::CcBuiltinAtomicFetchOr,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_xor",
      .id = cc::CcBuiltinAtomicFetchXor,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_nand",
      .id = cc::CcBuiltinAtomicFetchNand,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_max",
      .id = cc::CcBuiltinAtomicFetchMax,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_min",
      .id = cc::CcBuiltinAtomicFetchMin,
      .flags = 0,
      .sig = "v."},
     /* (p, expected, desired, success, failure): __atomic_compare_exchange_n with weak inserted ("vc") */
     {.name = "__c11_atomic_compare_exchange_strong",
      .id = cc::CcBuiltinAtomicCmpxchgN,
      .flags = 0,
      .sig = "vc"},
     {.name = "__c11_atomic_compare_exchange_weak",
      .id = cc::CcBuiltinAtomicCmpxchgN,
      .flags = 0,
      .sig = "vc"},
     {.name = "__c11_atomic_is_lock_free",
      .id = cc::CcBuiltinAtomicLockFree,
      .flags = 1,
      .sig = "bz"},
     {.name = "__c11_atomic_init",
      .id = cc::CcBuiltinAtomicStoreN,
      .flags = 0,
      .sig = "s."},
     {.name = "__c11_atomic_thread_fence",
      .id = cc::CcBuiltinAtomicThreadFence,
      .flags = 0,
      .sig = "vi"},
     {.name = "__c11_atomic_signal_fence",
      .id = cc::CcBuiltinAtomicSignalFence,
      .flags = 0,
      .sig = "vi"},
     {.name = "__atomic_thread_fence",
      .id = cc::CcBuiltinAtomicThreadFence,
      .flags = 0,
      .sig = "vi"},
     {.name = "__atomic_signal_fence",
      .id = cc::CcBuiltinAtomicSignalFence,
      .flags = 0,
      .sig = "vi"},
     {.name = "__atomic_always_lock_free",
      .id = cc::CcBuiltinAtomicLockFree,
      .flags = 1,
      .sig = "bzP"},
     {.name = "__atomic_is_lock_free",
      .id = cc::CcBuiltinAtomicLockFree,
      .flags = 1,
      .sig = "bzP"},
     /* library functions */
     {.name = "__builtin_memcpy",
      .id = cc::CcBuiltinLibrary,
      .flags = (cc::CcLibraryKindMemcpy << 1) | 0,
      .sig = "ppPz"},
     {.name = "__builtin_memmove",
      .id = cc::CcBuiltinLibrary,
      .flags = (cc::CcLibraryKindMemmove << 1) | 0,
      .sig = "ppPz"},
     {.name = "__builtin_memset",
      .id = cc::CcBuiltinLibrary,
      .flags = (cc::CcLibraryKindMemset << 1) | 0,
      .sig = "ppiz"},
     {.name = "__builtin_memcmp",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "iPPz"},
     {.name = "__builtin_memchr",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "pPiz"},
     {.name = "__builtin_bzero",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "vpz"},
     {.name = "__builtin_strcmp",
      .id = cc::CcBuiltinLibrary,
      .flags = (cc::CcLibraryKindStrcmp << 1) | 0,
      .sig = "iSS"},
     {.name = "__builtin_strncmp",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "iSSz"},
     {.name = "__builtin_strcpy",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ssS"},
     {.name = "__builtin_strncpy",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ssSz"},
     {.name = "__builtin_strcat",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ssS"},
     {.name = "__builtin_strncat",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ssSz"},
     {.name = "__builtin_strchr",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "sSi"},
     {.name = "__builtin_strrchr",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "sSi"},
     {.name = "__builtin_strstr",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "sSS"},
     {.name = "__builtin_strnlen",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "zSz"},
     {.name = "__builtin_abort",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_exit",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "vi"},
     {.name = "__builtin_malloc",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "pz"},
     {.name = "__builtin_free",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "vp"},
     {.name = "__builtin_calloc",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "pzz"},
     {.name = "__builtin_realloc",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ppz"},
     {.name = "__builtin_printf",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "iS."},
     {.name = "__builtin_sprintf",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "isS."},
     {.name = "__builtin_snprintf",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "iszS."},
     {.name = "__builtin_vsnprintf",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "iszSV"},
     {.name = "__builtin_vsprintf",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "isSV"},
     {.name = "__builtin_puts",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "iS"},
     {.name = "__builtin_abs",
      .id = cc::CcBuiltinLibrary,
      .flags = 1,
      .sig = "ii"},
     {.name = "__builtin_labs",
      .id = cc::CcBuiltinLibrary,
      .flags = 1,
      .sig = "ll"},
     {.name = "__builtin_llabs",
      .id = cc::CcBuiltinLibrary,
      .flags = 1,
      .sig = "ww"},
     {.name = "__builtin_complex",
      .id = cc::CcBuiltinComplex,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_conj",
      .id = cc::CcBuiltinConj,
      .flags = 0,
      .sig = "d."},
     {.name = "__builtin_conjf",
      .id = cc::CcBuiltinConj,
      .flags = 0,
      .sig = "f."},
     {.name = "__builtin_conjl",
      .id = cc::CcBuiltinConj,
      .flags = 0,
      .sig = "D."},
     {.name = "__builtin_creal",
      .id = cc::CcBuiltinCreal,
      .flags = 0,
      .sig = "d."},
     {.name = "__builtin_crealf",
      .id = cc::CcBuiltinCreal,
      .flags = 0,
      .sig = "f."},
     {.name = "__builtin_creall",
      .id = cc::CcBuiltinCreal,
      .flags = 0,
      .sig = "D."},
     {.name = "__builtin_cimag",
      .id = cc::CcBuiltinCimag,
      .flags = 0,
      .sig = "d."},
     {.name = "__builtin_cimagf",
      .id = cc::CcBuiltinCimag,
      .flags = 0,
      .sig = "f."},
     {.name = "__builtin_cimagl",
      .id = cc::CcBuiltinCimag,
      .flags = 0,
      .sig = "D."},
     {.name = "__builtin_fabs",
      .id = cc::CcBuiltinLibrary,
      .flags = 1,
      .sig = "dd"},
     {.name = "__builtin_fabsf",
      .id = cc::CcBuiltinLibrary,
      .flags = 1,
      .sig = "ff"},
     {.name = "__builtin_fabsl",
      .id = cc::CcBuiltinLibrary,
      .flags = (cc::CcLibraryKindFabsl << 1) | 1,
      .sig = "DD"},
     {.name = "__builtin_fabsf128",
      .id = cc::CcBuiltinLibrary,
      .flags = 1,
      .sig = "qq"},
     {.name = "__builtin_copysignf128",
      .id = cc::CcBuiltinLibrary,
      .flags = 1,
      .sig = "qqq"},
     {.name = "__builtin_copysign",
      .id = cc::CcBuiltinLibrary,
      .flags = 1,
      .sig = "ddd"},
     {.name = "__builtin_copysignf",
      .id = cc::CcBuiltinLibrary,
      .flags = 1,
      .sig = "fff"},
     {.name = "__builtin_copysignl",
      .id = cc::CcBuiltinLibrary,
      .flags = 1,
      .sig = "DDD"},
     {.name = "__builtin_pow",
      .id = cc::CcBuiltinLibrary,
      .flags = 1,
      .sig = "ddd"},
     {.name = "__builtin_log2",
      .id = cc::CcBuiltinLibrary,
      .flags = 1,
      .sig = "dd"},
     {.name = "__builtin_sqrt",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "dd"},
     {.name = "__builtin_sqrtf",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ff"},
     {.name = "__builtin_floor",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "dd"},
     {.name = "__builtin_ceil",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "dd"},
     {.name = "__builtin_fmax",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ddd"},
     {.name = "__builtin_fmin",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ddd"},
     {.name = "__builtin_ldexp",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ddi"},
     {.name = "__builtin_ldexpf",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ffi"},
     {.name = "__builtin_ldexpl",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "DDi"},
     {.name = "__builtin_scalbn",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ddi"},
     {.name = "__builtin_floorf",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ff"},
     {.name = "__builtin_ceilf",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ff"},
     {.name = "__builtin_trunc",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "dd"},
     {.name = "__builtin_truncf",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ff"},
     {.name = "__builtin_round",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "dd"},
     {.name = "__builtin_roundf",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ff"},
     {.name = "__builtin_fmaxf",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "fff"},
     {.name = "__builtin_fminf",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "fff"},
     {.name = "__builtin___memcpy_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = cc::CcLibraryKindChecked << 1,
      .sig = "ppPzz"},
     {.name = "__builtin___memmove_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = cc::CcLibraryKindChecked << 1,
      .sig = "ppPzz"},
     {.name = "__builtin___memset_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = cc::CcLibraryKindChecked << 1,
      .sig = "ppizz"},
     {.name = "__builtin___strcpy_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = cc::CcLibraryKindChecked << 1,
      .sig = "ssSz"},
     {.name = "__builtin___stpcpy_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ssSz"},
     {.name = "__builtin___strcat_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = cc::CcLibraryKindChecked << 1,
      .sig = "ssSz"},
     {.name = "__builtin___strncpy_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = cc::CcLibraryKindChecked << 1,
      .sig = "ssSzz"},
     {.name = "__builtin___strncat_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = cc::CcLibraryKindChecked << 1,
      .sig = "ssSzz"},
     {.name = "__builtin___stpncpy_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ssSzz"},
     {.name = "__builtin___strlcpy_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "zsSzz"},
     {.name = "__builtin___strlcat_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "zsSzz"},
     {.name = "__builtin___memccpy_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ppPizz"},
     {.name = "__builtin___sprintf_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "isizS."},
     {.name = "__builtin___snprintf_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "iszizS."},
     {.name = "__builtin___vsprintf_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "isizSV"},
     {.name = "__builtin___vsnprintf_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "iszizSV"},
     {.name = "__builtin___fprintf_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ipiS."},
     {.name = "__builtin___printf_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "iiS."},
     {.name = "__builtin___vfprintf_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "ipiSV"},
     {.name = "__builtin___vprintf_chk",
      .id = cc::CcBuiltinLibrary,
      .flags = 0,
      .sig = "iiSV"},
     {.name = nullptr, .id = 0, .flags = 0, .sig = nullptr}});

/* how many of frontend/stdc-builtins.h's rows the C front end has */
static constexpr uint32_t builtin_stdc_count()
{
    uint32_t count = 0;

    for (const frontend::StdcBuiltin &row : frontend::stdc_builtins)
        if (row.lowering != frontend::StdcLowering::None)
            count++;
    return count;
}

/* the stencils' entries (frontend/x86-stencil-names.h) are together in the
   table, in their rows' order, after the target builtins
   (frontend/c/target-builtins.h) and the instructions
   (frontend/x86-instructions.h) */
constexpr uint32_t stencil_first =
    cc::target_builtins.size() + frontend::x86_instructions.size();
constexpr uint32_t stencil_count = frontend::x86_stencil_names.size();

using BuiltinTable = std::array<
    cc::Builtin,
    stencil_first + stencil_count + builtin_rows_after_stencils.size() +
        builtin_stdc_count() + builtin_rows_after_stdc.size() +
        frontend::integer_builtins.size() + frontend::wasm_builtins.size() +
        builtin_rows_after_integer.size()>;

static constexpr BuiltinTable builtin_table_make()
{
    BuiltinTable table = {};
    size_t n = 0;

    for (const cc::TargetBuiltin &row : cc::target_builtins)
        table[n++] = {.name = row.name,
                      .id = row.id,
                      .flags = row.flags,
                      .sig = row.signature};
    for (const frontend::X86Instruction &row : frontend::x86_instructions)
        table[n++] = {.name = row.name,
                      .id = cc::CcBuiltinX86Instruction,
                      .flags = 0,
                      .sig = row.signature};
    for (const frontend::X86StencilName &stencil : frontend::x86_stencil_names)
        table[n++] = {.name = stencil.name,
                      .id = cc::CcBuiltinX86Stencil,
                      .flags = 0,
                      .sig = stencil.signature};
    for (const cc::Builtin &row : builtin_rows_after_stencils)
        table[n++] = row;
    for (const frontend::StdcBuiltin &row : frontend::stdc_builtins) {
        if (row.lowering == frontend::StdcLowering::None)
            continue;
        table[n] = {.name = row.name,
                    .id = row.id,
                    .flags = row.flags,
                    .sig = row.signature};
        if (row.lowering == frontend::StdcLowering::Body)
            table[n].body = 1;
        n++;
    }
    for (const cc::Builtin &row : builtin_rows_after_stdc)
        table[n++] = row;
    for (const frontend::IntegerBuiltin &row : frontend::integer_builtins)
        table[n++] = {.name = row.name,
                      .id = row.id,
                      .flags = row.flags,
                      .sig = row.signature};
    for (const frontend::WasmBuiltin &row : frontend::wasm_builtins)
        table[n++] = {.name = row.name,
                      .id = cc::CcBuiltinWasm,
                      .flags = 0,
                      .sig = row.signature};
    for (const cc::Builtin &row : builtin_rows_after_integer)
        table[n++] = row;
    return table;
}

static constexpr BuiltinTable builtin_table = builtin_table_make();

/* name of a library builtin (sym val of an AST_SYMBOL_BUILTIN) */
CC_PRIVATE const cc::Builtin *builtin_table_get()
{
    return cc::builtin_table.data();
}
const char *builtin_name_get(int64_t i)
{
    return cc::builtin_table[static_cast<size_t>(i)].name;
}
uint64_t builtin_names_fingerprint()
{
    uint64_t all = common::fnv1a_seed;

    for (const cc::Builtin &row : cc::builtin_table)
        if (row.name)
            all = common::hash_fnv1a(row.name, strlen(row.name) + 1, all);
    return all;
}
int builtin_library_kind(int64_t i)
{
    return cc::builtin_table[static_cast<size_t>(i)].flags >> 1;
}

/* A fortified call (CC_LIBRARY_KIND_CHECKED builtin bi, na arguments, the object size last, the length before it) whose
 * check cannot fail: the object size is unknown ((size_t)-1) or a constant length is within a constant
 * size.  Then the plain builtin's index (call it without the last argument), else -1.  Clang's fortify
 * simplification; its warnings come from the front end. */
int64_t builtin_checked_simplify(int64_t bi, int na, bool osz_const,
                                 uint64_t osz, bool len_const, uint64_t len)
{
    int64_t p = cc::builtin_unchecked(bi);

    if (p < 0 || na < 3 || !osz_const)
        return -1;
    if (osz == ~static_cast<uint64_t>(0) ||
        (na >= 4 && len_const && len <= osz))
        return p;
    return -1;
}

/* __builtin___X_chk -> __builtin_X (fortified call with the object size dropped), -1: none */
int64_t builtin_unchecked(int64_t i)
{
    const char *n = cc::builtin_table[static_cast<size_t>(i)].name;
    size_t len = strlen(n);
    std::array<char, 64> b;

    if (strncmp(n, "__builtin___", 12) || len < 16 || len - 4 >= sizeof b ||
        strcmp(n + len - 4, "_chk"))
        return -1;
    memcpy(b.data(), "__builtin_", 10);
    memcpy(b.data() + 10, n + 12, len - 16);
    b[len - 6] = 0;
    for (int64_t j = 0; cc::builtin_table[static_cast<size_t>(j)].name; j++)
        if (cc::builtin_table[static_cast<size_t>(j)].id ==
                cc::CcBuiltinLibrary &&
            !strcmp(cc::builtin_table[static_cast<size_t>(j)].name, b.data()))
            return j;
    return -1;
}

/* the prototype clang gives an implicitly declared library function name (no
 * declaration made): vcc's signature letters (*clang_enc 0, see sigtype) or
 * Builtins.def's (1); NULL: not one */
const char *builtin_library_signature(const char *name, int *clang_enc)
{
    std::array<char, 128> b;
    size_t n = strlen(name);

    if (n + 11 > sizeof b)
        return nullptr;
    memcpy(b.data(), "__builtin_", 10);
    memcpy(b.data() + 10, name, n + 1);
    for (uint32_t i = 0; cc::builtin_table[i].name; i++)
        if (cc::builtin_table[i].id == cc::CcBuiltinLibrary &&
            !strcmp(cc::builtin_table[i].name, b.data())) {
            *clang_enc = 0;
            return cc::builtin_table[i].sig;
        }
    *clang_enc = 1;
    return cc::library_builtin_signature(b.data());
}

CC_PRIVATE cc::AstQualifiedType builtin_signature_type(cc::Context *c, char ch)
{
    switch (ch) {
    case 'v':
        return cc::type_basic(cc::AstTypeVoid);
    case 'b':
        return cc::type_basic(cc::AstTypeBool);
    case 'a':
        return cc::type_basic(cc::AstTypeSignedChar);
    case 'C':
        return cc::type_basic(cc::AstTypeUnsignedChar);
    case 'h':
        return cc::type_basic(cc::AstTypeUnsignedShort);
    case 'i':
        return cc::type_basic(cc::AstTypeInt);
    case 'u':
        return cc::type_basic(cc::AstTypeUnsignedInt);
    case 'l':
        return cc::type_basic(cc::AstTypeLong);
    case 'L':
        return cc::type_basic(cc::AstTypeUnsignedLong);
    case 'w':
        return cc::type_basic(cc::AstTypeLongLong);
    case 'W':
        return cc::type_basic(cc::AstTypeUnsignedLongLong);
    case 'z':
        return c->t_size;
    case 'd':
        return cc::type_basic(cc::AstTypeDouble);
    case 'f':
        return cc::type_basic(cc::AstTypeFloat);
    case 'e':
        return cc::type_basic(cc::AstTypeFloat16);
    case 'F':
        return cc::type_vector(c, cc::type_basic(cc::AstTypeFloat), 16);
    case 'c':
        return cc::type_basic(cc::AstTypeChar);
    case 'B':
        return cc::type_vector(c, cc::type_basic(cc::AstTypeChar), 16);
    case 'I':
        return cc::type_vector(c, cc::type_basic(cc::AstTypeInt), 16);
    case 'Q':
        return cc::type_vector(c, cc::type_basic(cc::AstTypeLongLong), 16);
    case 'E':
        return cc::type_vector(c, cc::type_basic(cc::AstTypeDouble), 16);
    case 'N':
        return cc::type_basic(cc::AstTypeShort);
    case 'H':
        return cc::type_vector(c, cc::type_basic(cc::AstTypeShort), 16);
    case 'U':
        return cc::type_vector(c, cc::type_basic(cc::AstTypeUnsignedChar), 16);
    case 'G':
        return cc::type_vector(c, cc::type_basic(cc::AstTypeUnsignedShort), 16);
    case 'D':
        return cc::type_basic(cc::AstTypeLongDouble);
    case 'q': /* x86-64's, a long double elsewhere (float128_builtin_name) */
        return cc::type_basic(cc::AstTypeFloat128);
    case 'r': /* __externref_t */
        return cc::type_externref(c);
    case 'y': /* __fp16 in frontend/wasm-builtins.h */
    case 'x': /* _Float16 in the stencils' signatures */
        return cc::type_basic(cc::AstTypeFloat16);
    case 'g':
        return cc::type_basic(cc::AstTypeBfloat16);
    case 'p':
        return cc::type_pointer(c, cc::type_basic(cc::AstTypeVoid));
    case 'P':
        return cc::type_pointer(
            c, AST_QUALIFIED_TYPE(cc::AstTypeVoid, cc::AstQualifierConst));
    case 'R':
        return cc::type_pointer(c, cc::type_basic(cc::AstTypeUnsignedLongLong));
    case 's':
        return cc::type_pointer(c, cc::type_basic(cc::AstTypeChar));
    case 'S':
        return cc::type_pointer(
            c, AST_QUALIFIED_TYPE(cc::AstTypeChar, cc::AstQualifierConst));
    case 'M': /* x86-64: __builtin_ms_va_list, a char * (as Darwin's va_list: the emitter takes the operand's address) */
        return cc::type_pointer(c, cc::type_basic(cc::AstTypeChar));
    case 'V': /* a parameter: x86-64's array type is adjusted to the element pointer */
        return AST_TYPE_KIND(c, c->t_valist) == cc::AstTypeArray
                   ? cc::type_pointer(c, AST_TYPE(c, c->t_valist)->base)
                   : c->t_valist;
    default:
        VBUG("unhandled va_list kind in a builtin signature");
    }
}

/* the next type of a signature: a letter; a vector of 8, 16, 32 or 64 bytes
   as '3', '4', '5' or '6' and its element's letter; '*' or '^' (a pointer to
   const) before the pointed-to type */
CC_PRIVATE cc::AstQualifiedType builtin_signature_next(cc::Context *c,
                                                       const char **s)
{
    char ch = *(*s)++;

    if (ch == '*')
        return cc::type_pointer(c, cc::builtin_signature_next(c, s));
    if (ch == '^')
        return cc::type_pointer(
            c, cc::type_qualify(c, cc::builtin_signature_next(c, s),
                                cc::AstQualifierConst));
    if (ch >= '3' && ch <= '6')
        return cc::type_vector(c, cc::builtin_signature_next(c, s),
                               1u << (ch - '0'));
    return cc::builtin_signature_type(c, ch);
}

/* the function type of a signature in vcc's letters (sigtype) */
CC_PRIVATE cc::AstQualifiedType builtin_signature_function_type(cc::Context *c,
                                                                const char *sig)
{
    std::array<cc::AstQualifiedType, 18> par;
    uint32_t n = 0;
    int fl = 0;

    const char *s = sig;
    cc::AstQualifiedType result = cc::builtin_signature_next(c, &s);
    while (*s) {
        if (*s == '.') {
            fl |= cc::AstTypeFlagVariadic;
            break;
        }
        par[n++] = cc::builtin_signature_next(c, &s);
    }
    return cc::type_function(c, result, par.data(), n, fl);
}

CC_PRIVATE cc::AstQualifiedType builtin_type(cc::Context *c,
                                             const cc::Builtin *b)
{
    return cc::builtin_signature_function_type(c, b->sig);
}

/* ---------------- expressions: builtins ---------------- */

static std::array<uint32_t *, CC_DIRECTORY_COUNT> builtin_directory;

/*
 * The stencils' entries are together in the table, in their rows' order: the
 * __builtin_ia32_ ones first, sorted by name, then the generic ones.  Their
 * names are not interned (nearly 2000 of them, in every C translation unit's
 * start): cc_builtin_lookup searches them by name.
 */
/* how many are __builtin_ia32_ ones; set by cc_builtin_table_init */
static uint32_t stencil_sorted;

static const cc::Builtin *builtin_stencil_first()
{
    cc::builtin_table_init(); /* (C++ reaches here without a C parse) */
    return cc::builtin_table.data() + cc::stencil_first;
}

CC_PRIVATE uint32_t builtin_stencil_row(const cc::Builtin *b)
{
    return static_cast<uint32_t>(b - cc::builtin_stencil_first());
}

CC_PRIVATE const cc::Builtin *builtin_stencil_named(const char *name)
{
    for (const cc::Builtin *b = cc::builtin_stencil_first();
         b->id == cc::CcBuiltinX86Stencil; b++)
        if (!strcmp(b->name, name))
            return b;
    return nullptr;
}

/* __has_builtin for the names the front end implements (the pp asks through pp_builtin_known) */
static int builtin_is_known(const char *n)
{
    /* The target snapshots answer these architecture-specific queries. */
    if (!strncmp(n, "__builtin_ms_va_", 16) ||
        !strcmp(n, "__builtin_cpu_init") || !strcmp(n, "__builtin_cpu_is") ||
        !strcmp(n, "__builtin_ia32_sfence") ||
        !strcmp(n, "__builtin_ia32_lfence") ||
        !strcmp(n, "__builtin_ia32_mfence") ||
        !strcmp(n, "__builtin_ia32_addcarryx_u64") ||
        !strcmp(n, "__builtin_neon_vaddh_f16") ||
        !strcmp(n, "__builtin_neon_vsubh_f16"))
        return 0;
    for (uint32_t i = 0; cc::builtin_table[i].name; i++)
        if (!strcmp(cc::builtin_table[i].name, n))
            return cc::builtin_table[i].id !=
                   cc::CcBuiltinIsConstantEvaluated; /* clang: C++ only */
    return cc::library_builtin_is_known(n);
}

static void builtin_hook_register();
static common::AtStartup builtin_hook_register_startup{builtin_hook_register};

static void builtin_hook_register()
{
    pp::builtin_known = cc::builtin_is_known;
}

CC_PRIVATE void builtin_table_init()
{
    static bool done;

    if (std::atomic_ref(done).load(std::memory_order_acquire))
        return;
    /* the table is shared by all TUs; building it twice is harmless */
    for (uint32_t i = 0; cc::builtin_table[i].name; i++) {
        if (cc::builtin_table[i].id == cc::CcBuiltinX86Stencil) {
            uint32_t sorted = cc::stencil_count;
            while (sorted && strncmp(cc::builtin_table[i + sorted - 1].name,
                                     "__builtin_ia32_", 15))
                sorted--;
            cc::stencil_sorted = sorted;
            i += cc::stencil_count - 1;
            continue;
        }
        size_t l = strlen(cc::builtin_table[i].name);
        char *s = static_cast<char *>(common::allocated(malloc(l + 17)));
        uint32_t id = 0;

        memcpy(s, cc::builtin_table[i].name, l);
        memset(s + l, 0, 17);
        id = port::intern_copy(s, l);
        if (!cc::builtin_directory[id >> CC_DIRECTORY_BITS]) {
            auto *pg = static_cast<uint32_t *>(
                common::allocated(calloc(CC_DIRECTORY_PAGE, sizeof(uint32_t))));

            cc::builtin_directory[id >> CC_DIRECTORY_BITS] = pg;
        }
        cc::builtin_directory[id >> CC_DIRECTORY_BITS]
                             [id & (CC_DIRECTORY_PAGE - 1)] = i + 1;
        free(s);
    }
    std::atomic_ref(done).store(true, std::memory_order_release);
}

/* the stencil entry of an identifier that is a __builtin_ia32_ name */
static const cc::Builtin *builtin_stencil_search(uint32_t id)
{
    /* (not terminated) */
    const char *name = cc::identifier_string(id);
    auto length = static_cast<size_t>(cc::identifier_length(id));

    if (length <= 15 || memcmp(name, "__builtin_ia32_", 15))
        return nullptr;
    uint32_t low = 0, high = cc::stencil_sorted;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        const cc::Builtin *b = cc::builtin_stencil_first() + middle;
        int order = strncmp(name, b->name, length);

        if (!order) {
            if (!b->name[length])
                return b;
            order = -1; /* a longer name sorts after this one */
        }
        if (order < 0)
            high = middle;
        else
            low = middle + 1;
    }
    return nullptr;
}

CC_PRIVATE const cc::Builtin *builtin_lookup(uint32_t id)
{
    uint32_t *pg = cc::builtin_directory[id >> CC_DIRECTORY_BITS];
    uint32_t i = 0;
    if (pg) {
        i = pg[id & (CC_DIRECTORY_PAGE - 1)];
    } else {
        i = 0;
    }

    if (i)
        return &cc::builtin_table[i - 1];
    return cc::builtin_stencil_search(id);
}

/* Search only when a call failed the normal builtin and library lookup. */
CC_PRIVATE bool builtin_stub_known(cc::Context *c, uint32_t id)
{
    static constexpr char prefix[] = "__builtin_";
    const char *name = cc::identifier_string(id);
    auto length = static_cast<size_t>(cc::identifier_length(id));
    size_t skip = sizeof prefix - 1;
    unsigned target = CC_X86_64(c)                        ? 2u
                      : pp::target_is_arm64(c->o->target) ? 1u
                                                          : 0u;
    if (!target || length <= skip || memcmp(name, prefix, skip))
        return false;
    name += skip;
    length -= skip;

    size_t low = 0, high = cc::builtin_stubs.size();
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        cc::BuiltinStub stub = cc::builtin_stubs[middle];
        const char *candidate = cc::builtin_stub_names + stub.name;
        int order = strncmp(name, candidate, length);
        if (!order) {
            if (!candidate[length])
                return (stub.targets & target) != 0;
            order = -1;
        }
        if (order < 0)
            high = middle;
        else
            low = middle + 1;
    }
    return false;
}

bool eval(cc::Unit *unit, uint32_t n, cc::Value *v)
{
    cc::Context *c = cc::context_of(unit);
    return cc::constant_eval(c, n, v);
}
bool cc_is_signed(cc::Unit *unit, cc::AstQualifiedType t)
{
    cc::Context *c = cc::context_of(unit);
    return cc::type_is_signed(c, t);
}

} // namespace cc
