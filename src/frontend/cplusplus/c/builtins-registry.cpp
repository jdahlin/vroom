/* vcc front end: the builtin table (name, id, signature), its name directory and the library-signature decoder. A new builtin's other facts: its id in frontend/cplusplus/c/builtin-ids.h, its typing in builtins-call.cpp or builtins-atomic.cpp, its folding in builtins-fold.cpp, and its code in codegen/walk/expression.cpp */
module;

#include <array>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/fail.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* "too few/many arguments", as clang: the caret after the arguments, the callee's name underlined */
void builtin_arity_check(Context *c, uint32_t loc, unsigned want,
                         const IdList *args)
{
    diag::Span r = {.b = loc, .e = pp::token_end_find(c->p, loc)};
    unsigned have = args->size();

    if (have &&
        node_is_error(
            c,
            args->data()
                [have -
                 1])) /* the ')' was missing (cc_builtin_arguments_parse): said */
        return;

    report(c, "error", c->previous.loc, common::vspan(&r, 1), {},
           "too %s arguments to function call, expected %u, have %u",
           have < want ? "few" : "many", want, have);
}

/* The table's hand-written rows; builtin_table_make puts the generated
   tables' rows between them.  These follow the stencils.  The first are one
   instruction without operands (clang's xmmintrin.h _mm_pause, libstdc++'s
   __thread_relax): the C++ front end lowers them as asm (x86_instructions) */
static constexpr auto builtin_rows_after_stencils = std::to_array<Builtin>(
    {{.name = "__builtin_ia32_pause",
      .id = CcBuiltinX86Instruction,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_ia32_clflush",
      .id = CcBuiltinX86Instruction,
      .flags = 0,
      .sig = "vP"},
     {.name = "__builtin_ia32_rdtsc",
      .id = CcBuiltinX86Instruction,
      .flags = 0,
      .sig = "W"},
     {.name = "__builtin_ia32_pblendvb128",
      .id = CcBuiltinX86Blendvb,
      .flags = 1,
      .sig = "BBBB"},
     {.name = "__builtin_elementwise_fma",
      .id = CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_sqrt",
      .id = CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_fshl",
      .id = CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_fshr",
      .id = CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_popcount",
      .id = CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_bitreverse",
      .id = CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_clzg",
      .id = CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_ctzg",
      .id = CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_reduce_mul",
      .id = CcBuiltinLaneGeneric,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_reduce_add",
      .id = CcBuiltinReduceAdd,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_reduce_max",
      .id = CcBuiltinReduceMax,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_reduce_min",
      .id = CcBuiltinReduceMin,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_reduce_and",
      .id = CcBuiltinReduceAnd,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_reduce_or",
      .id = CcBuiltinReduceOr,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_reduce_xor",
      .id = CcBuiltinReduceXor,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_cpu_supports",
      .id = CcBuiltinCpuSupports,
      .flags = 0,
      .sig = "i."},
     {.name = "__builtin_cpu_is",
      .id = CcBuiltinCpuIs,
      .flags = 0,
      .sig = "i."},
     {.name = "__builtin_cpu_init",
      .id = CcBuiltinCpuInit,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_nondeterministic_value",
      .id = CcBuiltinNondeterministic,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_nontemporal_store",
      .id = CcBuiltinNontemporalStore,
      .flags = 1,
      .sig = "v."},
     {.name = "__builtin_nontemporal_load",
      .id = CcBuiltinNontemporalLoad,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_abs",
      .id = CcBuiltinElementwiseAbs,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_min",
      .id = CcBuiltinElementwiseMin,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_max",
      .id = CcBuiltinElementwiseMax,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_add_sat",
      .id = CcBuiltinElementwiseAddSat,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_elementwise_sub_sat",
      .id = CcBuiltinElementwiseSubSat,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_ia32_vec_ext_v16qi",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "cBi"},
     {.name = "__builtin_ia32_vec_ext_v4si",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "iIi"},
     {.name = "__builtin_ia32_vec_ext_v2di",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "wQi"},
     {.name = "__builtin_ia32_vec_ext_v4sf",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "fFi"},
     {.name = "__builtin_ia32_vec_set_v16qi",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "BBci"},
     {.name = "__builtin_ia32_vec_set_v4si",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "IIii"},
     {.name = "__builtin_ia32_vec_set_v2di",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "QQwi"},
     {.name = "__builtin_ia32_pshufd",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "IIi"},
     {.name = "__builtin_ia32_pshuflw",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "HHi"},
     {.name = "__builtin_ia32_pshufhw",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "HHi"},
     {.name = "__builtin_ia32_pslldqi128_byteshift",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "BBi"},
     {.name = "__builtin_ia32_psrldqi128_byteshift",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "BBi"},
     {.name = "__builtin_ia32_cvttps2dq",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "IF"},
     {.name = "__builtin_ia32_cvttpd2dq",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "IE"},
     {.name = "__builtin_ia32_undef128",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "Q"},
     {.name = "__builtin_ia32_emms",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "v"},
     {.name = "__builtin_ia32_vec_ext_v8hi",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "NHi"},
     {.name = "__builtin_ia32_vec_set_v8hi",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "HHNi"},
     {.name = "__builtin_ia32_pslldi128",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "IIi"},
     {.name = "__builtin_ia32_psllqi128",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "QQi"},
     {.name = "__builtin_ia32_psrldi128",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "IIi"},
     {.name = "__builtin_ia32_psrlqi128",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "QQi"},
     {.name = "__builtin_ia32_psrawi128",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "HHi"},
     {.name = "__builtin_ia32_psradi128",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "IIi"},
     {.name = "__builtin_ia32_shufps",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "FFFi"},
     {.name = "__builtin_ia32_maxps",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "FFF"},
     {.name = "__builtin_ia32_minps",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "FFF"},
     {.name = "__builtin_ia32_cmpnleps",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "FFF"},
     {.name = "__builtin_ia32_psllwi128",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "HHi"},
     {.name = "__builtin_ia32_psrlwi128",
      .id = CcBuiltinX86Simd,
      .flags = 1,
      .sig = "HHi"},
     {.name = "__builtin_ia32_pcmpistri128",
      .id = CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBBc"},
     {.name = "__builtin_ia32_pcmpistrm128",
      .id = CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "BBBc"},
     {.name = "__builtin_ia32_pcmpistria128",
      .id = CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBBc"},
     {.name = "__builtin_ia32_pcmpistric128",
      .id = CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBBc"},
     {.name = "__builtin_ia32_pcmpistrio128",
      .id = CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBBc"},
     {.name = "__builtin_ia32_pcmpistris128",
      .id = CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBBc"},
     {.name = "__builtin_ia32_pcmpistriz128",
      .id = CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBBc"},
     {.name = "__builtin_ia32_pcmpestri128",
      .id = CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBiBic"},
     {.name = "__builtin_ia32_pcmpestrm128",
      .id = CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "BBiBic"},
     {.name = "__builtin_ia32_pcmpestria128",
      .id = CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBiBic"},
     {.name = "__builtin_ia32_pcmpestric128",
      .id = CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBiBic"},
     {.name = "__builtin_ia32_pcmpestrio128",
      .id = CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBiBic"},
     {.name = "__builtin_ia32_pcmpestris128",
      .id = CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBiBic"},
     {.name = "__builtin_ia32_pcmpestriz128",
      .id = CcBuiltinX86Pcmpstr,
      .flags = 1,
      .sig = "iBiBic"},
     {.name = "__builtin_constant_p",
      .id = CcBuiltinConstantP,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_expect",
      .id = CcBuiltinExpect,
      .flags = 1,
      .sig = "lll"},
     {.name = "__builtin_unpredictable",
      .id = CcBuiltinExpect,
      .flags = 1,
      .sig = "ll"},
     {.name = "__builtin_expect_with_probability",
      .id = CcBuiltinExpectProb,
      .flags = 1,
      .sig = "llld"},
     {.name = "__builtin_va_start",
      .id = CcBuiltinVaStart,
      .flags = 0,
      .sig = "vV."},
     /* MSVC's intrinsic, which vadefs.h declares and calls as __va_start(&ap, last) */
     {.name = "__va_start", .id = CcBuiltinVaStart, .flags = 0, .sig = "vM."},
     {.name = "__builtin_c23_va_start",
      .id = CcBuiltinVaStart,
      .flags = 0,
      .sig = "vV."}});

/* ... these follow C23's stdc_* bit functions (frontend/stdc-builtins.h:
   the rotations are nodes, two counts library bodies; the other spellings
   are the C++ front end's alone) */
static constexpr auto builtin_rows_after_stdc = std::to_array<Builtin>(
    {{.name = "__builtin_va_end",
      .id = CcBuiltinVaEnd,
      .flags = 0,
      .sig = "vV"},
     {.name = "__builtin_va_copy",
      .id = CcBuiltinVaCopy,
      .flags = 0,
      .sig = "vVV"},
     /* x86-64: the Microsoft va_list (a char *) in any function, as clang; the same nodes as the
	   target's own, told apart by the type of the va_list argument (cc_valist_is_ms) */
     {.name = "__builtin_ms_va_start",
      .id = CcBuiltinVaStart,
      .flags = 0,
      .sig = "vM."},
     {.name = "__builtin_ms_va_end",
      .id = CcBuiltinVaEnd,
      .flags = 0,
      .sig = "vM"},
     {.name = "__builtin_ms_va_copy",
      .id = CcBuiltinVaCopy,
      .flags = 0,
      .sig = "vMM"},
     /* x86 fences (MinGW-w64's intrin-impl.h): a full barrier, as __sync_synchronize */
     {.name = "__builtin_ia32_sfence",
      .id = CcBuiltinSyncSynchronize,
      .flags = 0,
      .sig = "s."},
     {.name = "__builtin_ia32_lfence",
      .id = CcBuiltinSyncSynchronize,
      .flags = 0,
      .sig = "s."},
     {.name = "__builtin_ia32_mfence",
      .id = CcBuiltinSyncSynchronize,
      .flags = 0,
      .sig = "s."}});

/* ... and these follow frontend/integer-builtins.h's, with the end */
static constexpr auto builtin_rows_after_integer = std::to_array<Builtin>(
    {{.name = "__builtin_ffs", .id = CcBuiltinFfs, .flags = 1, .sig = "ii"},
     {.name = "__builtin_ffsl", .id = CcBuiltinFfsl, .flags = 1, .sig = "il"},
     {.name = "__builtin_ffsll", .id = CcBuiltinFfsll, .flags = 1, .sig = "iw"},
     {.name = "__builtin_clzg", .id = CcBuiltinClzg, .flags = 1, .sig = "i."},
     {.name = "__builtin_ctzg", .id = CcBuiltinCtzg, .flags = 1, .sig = "i."},
     {.name = "__builtin_popcountg",
      .id = CcBuiltinPopcountg,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_unreachable",
      .id = CcBuiltinUnreachable,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_trap", .id = CcBuiltinTrap, .flags = 0, .sig = "v"},
     {.name = "__builtin_debugtrap",
      .id = CcBuiltinDebugtrap,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin___clear_cache",
      .id = CcBuiltinClearCache,
      .flags = 0,
      .sig = "vpp"},
     {.name = "__builtin_setjmp",
      .id = CcBuiltinSetjmp,
      .flags = 0,
      .sig = "ip"},
     {.name = "__builtin_longjmp",
      .id = CcBuiltinLongjmp,
      .flags = 0,
      .sig = "vpi"},
     {.name = "__builtin_return_address",
      .id = CcBuiltinReturnAddress,
      .flags = 0,
      .sig = "pu"},
     {.name = "__builtin_frame_address",
      .id = CcBuiltinFrameAddress,
      .flags = 0,
      .sig = "pu"},
     {.name = "__builtin_stack_address",
      .id = CcBuiltinStackAddress,
      .flags = 0,
      .sig = "p"},
     {.name = "__builtin_vcc_result_address",
      .id = CcBuiltinResultAddress,
      .flags = 0,
      .sig = "p"},
     /* the DWARF number of the register that passes exception data N to a
       landing pad: N, on x86-64 (rax, rdx) and arm64 (x0, x1) */
     {.name = "__builtin_eh_return_data_regno",
      .id = CcBuiltinEhReturnDataRegno,
      .flags = 1,
      .sig = "ii"},
     {.name = "__builtin_extract_return_addr",
      .id = CcBuiltinExtractReturnAddress,
      .flags = 0,
      .sig = "pp"},
     {.name = "__builtin_add_overflow",
      .id = CcBuiltinAddOverflow,
      .flags = 0,
      .sig = "b."},
     {.name = "__builtin_sub_overflow",
      .id = CcBuiltinSubOverflow,
      .flags = 0,
      .sig = "b."},
     {.name = "__builtin_mul_overflow",
      .id = CcBuiltinMulOverflow,
      .flags = 0,
      .sig = "b."},
     {.name = "__builtin_sadd_overflow",
      .id = CcBuiltinAddOverflow,
      .flags = 0,
      .sig = "bii."},
     {.name = "__builtin_saddl_overflow",
      .id = CcBuiltinAddOverflow,
      .flags = 0,
      .sig = "bll."},
     {.name = "__builtin_saddll_overflow",
      .id = CcBuiltinAddOverflow,
      .flags = 0,
      .sig = "bww."},
     {.name = "__builtin_uadd_overflow",
      .id = CcBuiltinAddOverflow,
      .flags = 0,
      .sig = "buu."},
     {.name = "__builtin_uaddl_overflow",
      .id = CcBuiltinAddOverflow,
      .flags = 0,
      .sig = "bLL."},
     {.name = "__builtin_uaddll_overflow",
      .id = CcBuiltinAddOverflow,
      .flags = 0,
      .sig = "bWW."},
     {.name = "__builtin_ssub_overflow",
      .id = CcBuiltinSubOverflow,
      .flags = 0,
      .sig = "bii."},
     {.name = "__builtin_ssubl_overflow",
      .id = CcBuiltinSubOverflow,
      .flags = 0,
      .sig = "bll."},
     {.name = "__builtin_ssubll_overflow",
      .id = CcBuiltinSubOverflow,
      .flags = 0,
      .sig = "bww."},
     {.name = "__builtin_usub_overflow",
      .id = CcBuiltinSubOverflow,
      .flags = 0,
      .sig = "buu."},
     {.name = "__builtin_usubl_overflow",
      .id = CcBuiltinSubOverflow,
      .flags = 0,
      .sig = "bLL."},
     {.name = "__builtin_usubll_overflow",
      .id = CcBuiltinSubOverflow,
      .flags = 0,
      .sig = "bWW."},
     {.name = "__builtin_smul_overflow",
      .id = CcBuiltinMulOverflow,
      .flags = 0,
      .sig = "bii."},
     {.name = "__builtin_smull_overflow",
      .id = CcBuiltinMulOverflow,
      .flags = 0,
      .sig = "bll."},
     {.name = "__builtin_smulll_overflow",
      .id = CcBuiltinMulOverflow,
      .flags = 0,
      .sig = "bww."},
     {.name = "__builtin_umul_overflow",
      .id = CcBuiltinMulOverflow,
      .flags = 0,
      .sig = "buu."},
     {.name = "__builtin_umull_overflow",
      .id = CcBuiltinMulOverflow,
      .flags = 0,
      .sig = "bLL."},
     {.name = "__builtin_umulll_overflow",
      .id = CcBuiltinMulOverflow,
      .flags = 0,
      .sig = "bWW."},
     {.name = "__builtin_addcb",
      .id = CcBuiltinAddc,
      .flags = 0,
      .sig = "CCCC.",
      .body = 1},
     {.name = "__builtin_addcs",
      .id = CcBuiltinAddc,
      .flags = 0,
      .sig = "hhhh.",
      .body = 1},
     {.name = "__builtin_addc",
      .id = CcBuiltinAddc,
      .flags = 0,
      .sig = "uuuu.",
      .body = 1},
     {.name = "__builtin_addcl",
      .id = CcBuiltinAddc,
      .flags = 0,
      .sig = "LLLL.",
      .body = 1},
     {.name = "__builtin_addcll",
      .id = CcBuiltinAddc,
      .flags = 0,
      .sig = "WWWW.",
      .body = 1},
     {.name = "__builtin_subcb",
      .id = CcBuiltinSubc,
      .flags = 0,
      .sig = "CCCC.",
      .body = 1},
     {.name = "__builtin_subcs",
      .id = CcBuiltinSubc,
      .flags = 0,
      .sig = "hhhh.",
      .body = 1},
     {.name = "__builtin_subc",
      .id = CcBuiltinSubc,
      .flags = 0,
      .sig = "uuuu.",
      .body = 1},
     {.name = "__builtin_subcl",
      .id = CcBuiltinSubc,
      .flags = 0,
      .sig = "LLLL.",
      .body = 1},
     {.name = "__builtin_subcll",
      .id = CcBuiltinSubc,
      .flags = 0,
      .sig = "WWWW.",
      .body = 1},
     {.name = "__builtin_object_size",
      .id = CcBuiltinObjectSize,
      .flags = 0,
      .sig = "zPi"},
     {.name = "__builtin_dynamic_object_size",
      .id = CcBuiltinDynamicObjectSize,
      .flags = 0,
      .sig = "zPi"},
     {.name = "__builtin_counted_by_ref",
      .id = CcBuiltinCountedByRef,
      .flags = 0,
      .sig = "p."},
     {.name = "__builtin_alloca",
      .id = CcBuiltinAlloca,
      .flags = 0,
      .sig = "pz"},
     {.name = "__builtin_alloca_uninitialized",
      .id = CcBuiltinAllocaUninitialized,
      .flags = 0,
      .sig = "pz"},
     {.name = "__builtin_prefetch",
      .id = CcBuiltinPrefetch,
      .flags = 0,
      .sig = "vP."},
     {.name = "__builtin_assume_aligned",
      .id = CcBuiltinAssumeAligned,
      .flags = 0,
      .sig = "pPz."},
     {.name = "__builtin_assume",
      .id = CcBuiltinAssume,
      .flags = 0,
      .sig = "vb"},
     {.name = "__builtin_assume_separate_storage",
      .id = CcBuiltinAssumeSeparateStorage,
      .flags = 0,
      .sig = "vPP"},
     {.name = "__builtin_classify_type",
      .id = CcBuiltinClassifyType,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_is_constant_evaluated",
      .id = CcBuiltinIsConstantEvaluated,
      .flags = 1,
      .sig = "b"},
     {.name = "__builtin_strlen",
      .id = CcBuiltinStrlen,
      .flags = 1,
      .sig = "zS"},
     {.name = "__builtin_huge_val",
      .id = CcBuiltinHugeVal,
      .flags = 1,
      .sig = "d"},
     {.name = "__builtin_huge_valf",
      .id = CcBuiltinHugeValf,
      .flags = 1,
      .sig = "f"},
     {.name = "__builtin_huge_vall",
      .id = CcBuiltinHugeVal,
      .flags = 1,
      .sig = "D"},
     {.name = "__builtin_inf", .id = CcBuiltinInf, .flags = 1, .sig = "d"},
     {.name = "__builtin_inff", .id = CcBuiltinInff, .flags = 1, .sig = "f"},
     {.name = "__builtin_infl", .id = CcBuiltinInf, .flags = 1, .sig = "D"},
     {.name = "__builtin_nan", .id = CcBuiltinNan, .flags = 1, .sig = "dS"},
     {.name = "__builtin_nanf", .id = CcBuiltinNanf, .flags = 1, .sig = "fS"},
     {.name = "__builtin_nanl", .id = CcBuiltinNan, .flags = 1, .sig = "DS"},
     {.name = "__builtin_nans", .id = CcBuiltinNans, .flags = 1, .sig = "dS"},
     {.name = "__builtin_nansf", .id = CcBuiltinNans, .flags = 1, .sig = "fS"},
     {.name = "__builtin_nansl", .id = CcBuiltinNans, .flags = 1, .sig = "DS"},
     {.name = "__builtin_issignaling",
      .id = CcBuiltinIssignaling,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isnan", .id = CcBuiltinIsnan, .flags = 1, .sig = "i."},
     {.name = "__builtin_isinf", .id = CcBuiltinIsinf, .flags = 1, .sig = "i."},
     {.name = "__builtin_isfinite",
      .id = CcBuiltinIsfinite,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_signbit",
      .id = CcBuiltinSignbit,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_signbitf",
      .id = CcBuiltinSignbit,
      .flags = 1,
      .sig = "if"},
     {.name = "__builtin_signbitl",
      .id = CcBuiltinSignbit,
      .flags = 1,
      .sig = "iD"},
     {.name = "__builtin_fpclassify",
      .id = CcBuiltinFpclassify,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isinf_sign",
      .id = CcBuiltinIsinfSign,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isnormal",
      .id = CcBuiltinIsnormal,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isfpclass",
      .id = CcBuiltinIsfpclass,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_issubnormal",
      .id = CcBuiltinBody,
      .flags = 1,
      .sig = "i.",
      .body = 1},
     {.name = "__builtin_iszero",
      .id = CcBuiltinBody,
      .flags = 1,
      .sig = "i.",
      .body = 1},
     {.name = "__builtin_isgreater",
      .id = CcBuiltinIsgreater,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isgreaterequal",
      .id = CcBuiltinIsgreaterequal,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isless",
      .id = CcBuiltinIsless,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_islessequal",
      .id = CcBuiltinIslessequal,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_islessgreater",
      .id = CcBuiltinIslessgreater,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_isunordered",
      .id = CcBuiltinIsunordered,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_arm_rsr64",
      .id = CcBuiltinArmRsr,
      .flags = 0,
      .sig = "WS"},
     /* the thread pointer: %fs:0 on x86-64 Linux, TPIDR_EL0 on arm64 Linux
       (thread_pointer_body_build) */
     {.name = "__builtin_thread_pointer",
      .id = CcBuiltinThreadPointer,
      .flags = 0,
      .sig = "p"},
     {.name = "__builtin_readcyclecounter",
      .id = CcBuiltinReadCycleCounter,
      .flags = 0,
      .sig = "W"},
     /* whether a function pointer's function has the type it points to: its
        argument is checked in builtin_wasm_function_test_build */
     {.name = "__builtin_wasm_test_function_pointer_signature",
      .id = CcBuiltinWasmFunctionTest,
      .flags = 0,
      .sig = "i."},
     {.name = "__builtin_flt_rounds",
      .id = CcBuiltinFltRounds,
      .flags = 0,
      .sig = "i"},
     {.name = "__builtin_os_log_format",
      .id = CcBuiltinOsLogFormat,
      .flags = 0,
      .sig = "ppS."},
     {.name = "__builtin_os_log_format_buffer_size",
      .id = CcBuiltinOsLogSize,
      .flags = 0,
      .sig = "zS."},
     /* ACLE (arm_acle.h): hints and barriers */
     {.name = "__builtin_arm_nop",
      .id = CcBuiltinArmNop,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_arm_yield",
      .id = CcBuiltinArmYield,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_arm_wfe",
      .id = CcBuiltinArmWfe,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_arm_wfi",
      .id = CcBuiltinArmWfi,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_arm_sev",
      .id = CcBuiltinArmSev,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_arm_sevl",
      .id = CcBuiltinArmSevl,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_arm_clrex",
      .id = CcBuiltinArmClrex,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_arm_isb",
      .id = CcBuiltinArmIsb,
      .flags = 0,
      .sig = "vu"},
     {.name = "__builtin_arm_dmb",
      .id = CcBuiltinArmDmb,
      .flags = 0,
      .sig = "vu"},
     {.name = "__builtin_arm_dsb",
      .id = CcBuiltinArmDsb,
      .flags = 0,
      .sig = "vu"},
     {.name = "__builtin_arm_trap",
      .id = CcBuiltinArmTrap,
      .flags = 0,
      .sig = "vu"},
     {.name = "__atomic_load_n",
      .id = CcBuiltinAtomicLoadN,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_store_n",
      .id = CcBuiltinAtomicStoreN,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_exchange_n",
      .id = CcBuiltinAtomicExchangeN,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_compare_exchange_n",
      .id = CcBuiltinAtomicCmpxchgN,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_load",
      .id = CcBuiltinAtomicLoad,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_store",
      .id = CcBuiltinAtomicStore,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_exchange",
      .id = CcBuiltinAtomicExchange,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_compare_exchange",
      .id = CcBuiltinAtomicCmpxchg,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_add",
      .id = CcBuiltinAtomicFetchAdd,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_sub",
      .id = CcBuiltinAtomicFetchSub,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_and",
      .id = CcBuiltinAtomicFetchAnd,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_or",
      .id = CcBuiltinAtomicFetchOr,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_xor",
      .id = CcBuiltinAtomicFetchXor,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_add_fetch",
      .id = CcBuiltinAtomicAddFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_sub_fetch",
      .id = CcBuiltinAtomicSubFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_and_fetch",
      .id = CcBuiltinAtomicAndFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_or_fetch",
      .id = CcBuiltinAtomicOrFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_xor_fetch",
      .id = CcBuiltinAtomicXorFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_nand",
      .id = CcBuiltinAtomicFetchNand,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_nand_fetch",
      .id = CcBuiltinAtomicNandFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_max",
      .id = CcBuiltinAtomicFetchMax,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_max_fetch",
      .id = CcBuiltinAtomicMaxFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_fetch_min",
      .id = CcBuiltinAtomicFetchMin,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_min_fetch",
      .id = CcBuiltinAtomicMinFetch,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_test_and_set",
      .id = CcBuiltinAtomicTestAndSet,
      .flags = 0,
      .sig = "v."},
     {.name = "__atomic_clear",
      .id = CcBuiltinAtomicClear,
      .flags = 0,
      .sig = "v."},
     /* legacy __sync_*: the __atomic_* forms with seq_cst (sig "s.": cc_builtin_atomic_build appends the order) */
     {.name = "__sync_fetch_and_add",
      .id = CcBuiltinAtomicFetchAdd,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_fetch_and_sub",
      .id = CcBuiltinAtomicFetchSub,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_fetch_and_and",
      .id = CcBuiltinAtomicFetchAnd,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_fetch_and_or",
      .id = CcBuiltinAtomicFetchOr,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_fetch_and_xor",
      .id = CcBuiltinAtomicFetchXor,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_add_and_fetch",
      .id = CcBuiltinAtomicAddFetch,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_sub_and_fetch",
      .id = CcBuiltinAtomicSubFetch,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_and_and_fetch",
      .id = CcBuiltinAtomicAndFetch,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_or_and_fetch",
      .id = CcBuiltinAtomicOrFetch,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_xor_and_fetch",
      .id = CcBuiltinAtomicXorFetch,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_fetch_and_nand",
      .id = CcBuiltinAtomicFetchNand,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_nand_and_fetch",
      .id = CcBuiltinAtomicNandFetch,
      .flags = 0,
      .sig = "s."},
     /* int and unsigned only (clang: volatile int * / unsigned *): "si", "su" */
     {.name = "__sync_fetch_and_max",
      .id = CcBuiltinAtomicFetchMax,
      .flags = 0,
      .sig = "si"},
     {.name = "__sync_fetch_and_min",
      .id = CcBuiltinAtomicFetchMin,
      .flags = 0,
      .sig = "si"},
     {.name = "__sync_fetch_and_umax",
      .id = CcBuiltinAtomicFetchMax,
      .flags = 0,
      .sig = "su"},
     {.name = "__sync_fetch_and_umin",
      .id = CcBuiltinAtomicFetchMin,
      .flags = 0,
      .sig = "su"},
     {.name = "__sync_lock_test_and_set",
      .id = CcBuiltinAtomicExchangeN,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_val_compare_and_swap",
      .id = CcBuiltinSyncValCas,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_bool_compare_and_swap",
      .id = CcBuiltinSyncBoolCas,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_lock_release",
      .id = CcBuiltinSyncLockRelease,
      .flags = 0,
      .sig = "s."},
     {.name = "__sync_synchronize",
      .id = CcBuiltinSyncSynchronize,
      .flags = 0,
      .sig = "s."},
/* the sized forms (clang: the size is the operand's; the generic form checks it) and __sync_swap */
#define CC_BUILTIN_SYNC_SIZES(n, bi)                                           \
    {n "_1", bi, 0, "s."}, {n "_2", bi, 0, "s."}, {n "_4", bi, 0, "s."},       \
        {n "_8", bi, 0, "s."}, {n "_16", bi, 0, "s."}
     CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_add", CcBuiltinAtomicFetchAdd),
     CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_sub", CcBuiltinAtomicFetchSub),
     CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_and", CcBuiltinAtomicFetchAnd),
     CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_or", CcBuiltinAtomicFetchOr),
     CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_xor", CcBuiltinAtomicFetchXor),
     CC_BUILTIN_SYNC_SIZES("__sync_add_and_fetch", CcBuiltinAtomicAddFetch),
     CC_BUILTIN_SYNC_SIZES("__sync_sub_and_fetch", CcBuiltinAtomicSubFetch),
     CC_BUILTIN_SYNC_SIZES("__sync_and_and_fetch", CcBuiltinAtomicAndFetch),
     CC_BUILTIN_SYNC_SIZES("__sync_or_and_fetch", CcBuiltinAtomicOrFetch),
     CC_BUILTIN_SYNC_SIZES("__sync_xor_and_fetch", CcBuiltinAtomicXorFetch),
     CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_nand", CcBuiltinAtomicFetchNand),
     CC_BUILTIN_SYNC_SIZES("__sync_nand_and_fetch", CcBuiltinAtomicNandFetch),
     CC_BUILTIN_SYNC_SIZES("__sync_lock_test_and_set",
                           CcBuiltinAtomicExchangeN),
     CC_BUILTIN_SYNC_SIZES("__sync_val_compare_and_swap", CcBuiltinSyncValCas),
     CC_BUILTIN_SYNC_SIZES("__sync_bool_compare_and_swap",
                           CcBuiltinSyncBoolCas),
     CC_BUILTIN_SYNC_SIZES("__sync_lock_release", CcBuiltinSyncLockRelease),
     CC_BUILTIN_SYNC_SIZES("__sync_swap", CcBuiltinAtomicExchangeN),
#undef CC_BUILTIN_SYNC_SIZES
     {.name = "__sync_swap",
      .id = CcBuiltinAtomicExchangeN,
      .flags = 0,
      .sig = "s."},
     /* C11 _Atomic builtins (stdatomic.h): the __atomic_* forms, orders explicit */
     {.name = "__c11_atomic_load",
      .id = CcBuiltinAtomicLoadN,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_store",
      .id = CcBuiltinAtomicStoreN,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_exchange",
      .id = CcBuiltinAtomicExchangeN,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_add",
      .id = CcBuiltinAtomicFetchAdd,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_sub",
      .id = CcBuiltinAtomicFetchSub,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_and",
      .id = CcBuiltinAtomicFetchAnd,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_or",
      .id = CcBuiltinAtomicFetchOr,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_xor",
      .id = CcBuiltinAtomicFetchXor,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_nand",
      .id = CcBuiltinAtomicFetchNand,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_max",
      .id = CcBuiltinAtomicFetchMax,
      .flags = 0,
      .sig = "v."},
     {.name = "__c11_atomic_fetch_min",
      .id = CcBuiltinAtomicFetchMin,
      .flags = 0,
      .sig = "v."},
     /* (p, expected, desired, success, failure): __atomic_compare_exchange_n with weak inserted ("vc") */
     {.name = "__c11_atomic_compare_exchange_strong",
      .id = CcBuiltinAtomicCmpxchgN,
      .flags = 0,
      .sig = "vc"},
     {.name = "__c11_atomic_compare_exchange_weak",
      .id = CcBuiltinAtomicCmpxchgN,
      .flags = 0,
      .sig = "vc"},
     {.name = "__c11_atomic_is_lock_free",
      .id = CcBuiltinAtomicLockFree,
      .flags = 1,
      .sig = "bz"},
     {.name = "__c11_atomic_init",
      .id = CcBuiltinAtomicStoreN,
      .flags = 0,
      .sig = "s."},
     {.name = "__c11_atomic_thread_fence",
      .id = CcBuiltinAtomicThreadFence,
      .flags = 0,
      .sig = "vi"},
     {.name = "__c11_atomic_signal_fence",
      .id = CcBuiltinAtomicSignalFence,
      .flags = 0,
      .sig = "vi"},
     {.name = "__atomic_thread_fence",
      .id = CcBuiltinAtomicThreadFence,
      .flags = 0,
      .sig = "vi"},
     {.name = "__atomic_signal_fence",
      .id = CcBuiltinAtomicSignalFence,
      .flags = 0,
      .sig = "vi"},
     {.name = "__atomic_always_lock_free",
      .id = CcBuiltinAtomicLockFree,
      .flags = 1,
      .sig = "bzP"},
     {.name = "__atomic_is_lock_free",
      .id = CcBuiltinAtomicLockFree,
      .flags = 1,
      .sig = "bzP"},
     /* library functions */
     {.name = "__builtin_memcpy",
      .id = CcBuiltinLibrary,
      .flags = library_flags(LibraryKind::Memcpy),
      .sig = "ppPz"},
     {.name = "__builtin_memmove",
      .id = CcBuiltinLibrary,
      .flags = library_flags(LibraryKind::Memmove),
      .sig = "ppPz"},
     {.name = "__builtin_memset",
      .id = CcBuiltinLibrary,
      .flags = library_flags(LibraryKind::Memset),
      .sig = "ppiz"},
     {.name = "__builtin_memcmp",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "iPPz"},
     {.name = "__builtin_memchr",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "pPiz"},
     {.name = "__builtin_bzero",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "vpz"},
     {.name = "__builtin_strcmp",
      .id = CcBuiltinLibrary,
      .flags = library_flags(LibraryKind::Strcmp),
      .sig = "iSS"},
     {.name = "__builtin_strncmp",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "iSSz"},
     {.name = "__builtin_strcpy",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ssS"},
     {.name = "__builtin_strncpy",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ssSz"},
     {.name = "__builtin_strcat",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ssS"},
     {.name = "__builtin_strncat",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ssSz"},
     {.name = "__builtin_strchr",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "sSi"},
     {.name = "__builtin_strrchr",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "sSi"},
     {.name = "__builtin_strstr",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "sSS"},
     {.name = "__builtin_strnlen",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "zSz"},
     {.name = "__builtin_abort",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "v"},
     {.name = "__builtin_exit",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "vi"},
     {.name = "__builtin_malloc",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "pz"},
     {.name = "__builtin_free",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "vp"},
     {.name = "__builtin_calloc",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "pzz"},
     {.name = "__builtin_realloc",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ppz"},
     {.name = "__builtin_printf",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "iS."},
     {.name = "__builtin_sprintf",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "isS."},
     {.name = "__builtin_snprintf",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "iszS."},
     {.name = "__builtin_vsnprintf",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "iszSV"},
     {.name = "__builtin_vsprintf",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "isSV"},
     {.name = "__builtin_puts",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "iS"},
     {.name = "__builtin_abs", .id = CcBuiltinLibrary, .flags = 1, .sig = "ii"},
     {.name = "__builtin_labs",
      .id = CcBuiltinLibrary,
      .flags = 1,
      .sig = "ll"},
     {.name = "__builtin_llabs",
      .id = CcBuiltinLibrary,
      .flags = 1,
      .sig = "ww"},
     {.name = "__builtin_complex",
      .id = CcBuiltinComplex,
      .flags = 1,
      .sig = "i."},
     {.name = "__builtin_conj", .id = CcBuiltinConj, .flags = 0, .sig = "d."},
     {.name = "__builtin_conjf", .id = CcBuiltinConj, .flags = 0, .sig = "f."},
     {.name = "__builtin_conjl", .id = CcBuiltinConj, .flags = 0, .sig = "D."},
     {.name = "__builtin_creal", .id = CcBuiltinCreal, .flags = 0, .sig = "d."},
     {.name = "__builtin_crealf",
      .id = CcBuiltinCreal,
      .flags = 0,
      .sig = "f."},
     {.name = "__builtin_creall",
      .id = CcBuiltinCreal,
      .flags = 0,
      .sig = "D."},
     {.name = "__builtin_cimag", .id = CcBuiltinCimag, .flags = 0, .sig = "d."},
     {.name = "__builtin_cimagf",
      .id = CcBuiltinCimag,
      .flags = 0,
      .sig = "f."},
     {.name = "__builtin_cimagl",
      .id = CcBuiltinCimag,
      .flags = 0,
      .sig = "D."},
     {.name = "__builtin_fabs",
      .id = CcBuiltinLibrary,
      .flags = 1,
      .sig = "dd"},
     {.name = "__builtin_fabsf",
      .id = CcBuiltinLibrary,
      .flags = 1,
      .sig = "ff"},
     {.name = "__builtin_fabsl",
      .id = CcBuiltinLibrary,
      .flags = library_flags(LibraryKind::Fabsl) | 1,
      .sig = "DD"},
     {.name = "__builtin_fabsf128",
      .id = CcBuiltinLibrary,
      .flags = 1,
      .sig = "qq"},
     {.name = "__builtin_copysignf128",
      .id = CcBuiltinLibrary,
      .flags = 1,
      .sig = "qqq"},
     {.name = "__builtin_copysign",
      .id = CcBuiltinLibrary,
      .flags = 1,
      .sig = "ddd"},
     {.name = "__builtin_copysignf",
      .id = CcBuiltinLibrary,
      .flags = 1,
      .sig = "fff"},
     {.name = "__builtin_copysignl",
      .id = CcBuiltinLibrary,
      .flags = 1,
      .sig = "DDD"},
     {.name = "__builtin_pow",
      .id = CcBuiltinLibrary,
      .flags = 1,
      .sig = "ddd"},
     {.name = "__builtin_log2",
      .id = CcBuiltinLibrary,
      .flags = 1,
      .sig = "dd"},
     {.name = "__builtin_sqrt",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "dd"},
     {.name = "__builtin_sqrtf",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ff"},
     {.name = "__builtin_floor",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "dd"},
     {.name = "__builtin_ceil",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "dd"},
     {.name = "__builtin_fmax",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ddd"},
     {.name = "__builtin_fmin",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ddd"},
     {.name = "__builtin_ldexp",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ddi"},
     {.name = "__builtin_ldexpf",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ffi"},
     {.name = "__builtin_ldexpl",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "DDi"},
     {.name = "__builtin_scalbn",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ddi"},
     {.name = "__builtin_floorf",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ff"},
     {.name = "__builtin_ceilf",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ff"},
     {.name = "__builtin_trunc",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "dd"},
     {.name = "__builtin_truncf",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ff"},
     {.name = "__builtin_round",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "dd"},
     {.name = "__builtin_roundf",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ff"},
     {.name = "__builtin_fmaxf",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "fff"},
     {.name = "__builtin_fminf",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "fff"},
     {.name = "__builtin___memcpy_chk",
      .id = CcBuiltinLibrary,
      .flags = library_flags(LibraryKind::Checked),
      .sig = "ppPzz"},
     {.name = "__builtin___memmove_chk",
      .id = CcBuiltinLibrary,
      .flags = library_flags(LibraryKind::Checked),
      .sig = "ppPzz"},
     {.name = "__builtin___memset_chk",
      .id = CcBuiltinLibrary,
      .flags = library_flags(LibraryKind::Checked),
      .sig = "ppizz"},
     {.name = "__builtin___strcpy_chk",
      .id = CcBuiltinLibrary,
      .flags = library_flags(LibraryKind::Checked),
      .sig = "ssSz"},
     {.name = "__builtin___stpcpy_chk",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ssSz"},
     {.name = "__builtin___strcat_chk",
      .id = CcBuiltinLibrary,
      .flags = library_flags(LibraryKind::Checked),
      .sig = "ssSz"},
     {.name = "__builtin___strncpy_chk",
      .id = CcBuiltinLibrary,
      .flags = library_flags(LibraryKind::Checked),
      .sig = "ssSzz"},
     {.name = "__builtin___strncat_chk",
      .id = CcBuiltinLibrary,
      .flags = library_flags(LibraryKind::Checked),
      .sig = "ssSzz"},
     {.name = "__builtin___stpncpy_chk",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ssSzz"},
     {.name = "__builtin___strlcpy_chk",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "zsSzz"},
     {.name = "__builtin___strlcat_chk",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "zsSzz"},
     {.name = "__builtin___memccpy_chk",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ppPizz"},
     {.name = "__builtin___sprintf_chk",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "isizS."},
     {.name = "__builtin___snprintf_chk",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "iszizS."},
     {.name = "__builtin___vsprintf_chk",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "isizSV"},
     {.name = "__builtin___vsnprintf_chk",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "iszizSV"},
     {.name = "__builtin___fprintf_chk",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ipiS."},
     {.name = "__builtin___printf_chk",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "iiS."},
     {.name = "__builtin___vfprintf_chk",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "ipiSV"},
     {.name = "__builtin___vprintf_chk",
      .id = CcBuiltinLibrary,
      .flags = 0,
      .sig = "iiSV"},
     {.name = {}, .id = 0, .flags = 0, .sig = {}}});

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
   (frontend/cplusplus/c/target-builtins.h) and the instructions
   (frontend/x86-instructions.h) */
static constexpr uint32_t stencil_first =
    target_builtins.size() + frontend::x86_instructions.size();
static constexpr uint32_t stencil_count = frontend::x86_stencil_names.size();

using BuiltinTable = std::array<
    Builtin,
    stencil_first + stencil_count + builtin_rows_after_stencils.size() +
        builtin_stdc_count() + builtin_rows_after_stdc.size() +
        frontend::integer_builtins.size() + frontend::wasm_builtins.size() +
        builtin_rows_after_integer.size()>;

static constexpr BuiltinTable builtin_table_make()
{
    BuiltinTable table = {};
    size_t n = 0;

    for (const TargetBuiltin &row : target_builtins)
        table[n++] = {.name = row.name,
                      .id = row.id,
                      .flags = row.flags,
                      .sig = row.signature};
    for (const frontend::X86Instruction &row : frontend::x86_instructions)
        table[n++] = {.name = row.name,
                      .id = CcBuiltinX86Instruction,
                      .flags = 0,
                      .sig = row.signature};
    for (const frontend::X86StencilName &stencil : frontend::x86_stencil_names)
        table[n++] = {.name = stencil.name,
                      .id = CcBuiltinX86Stencil,
                      .flags = 0,
                      .sig = stencil.signature};
    for (const Builtin &row : builtin_rows_after_stencils)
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
    for (const Builtin &row : builtin_rows_after_stdc)
        table[n++] = row;
    for (const frontend::IntegerBuiltin &row : frontend::integer_builtins)
        table[n++] = {.name = row.name,
                      .id = row.id,
                      .flags = row.flags,
                      .sig = row.signature};
    for (const frontend::WasmBuiltin &row : frontend::wasm_builtins)
        table[n++] = {.name = row.name,
                      .id = CcBuiltinWasm,
                      .flags = 0,
                      .sig = row.signature};
    for (const Builtin &row : builtin_rows_after_integer)
        table[n++] = row;
    return table;
}

static constexpr BuiltinTable builtin_table = builtin_table_make();

/* name of a library builtin (sym val of an AST_SYMBOL_BUILTIN) */
const Builtin *builtin_table_get()
{
    return builtin_table.data();
}
const char *builtin_name_get(int64_t i)
{
    return builtin_table[static_cast<size_t>(i)].name;
}
uint64_t builtin_names_fingerprint()
{
    uint64_t all = common::fnv1a_seed;

    for (const Builtin &row : builtin_table)
        if (row.name)
            all = common::hash_fnv1a(row.name, strlen(row.name) + 1, all);
    return all;
}
LibraryKind builtin_library_kind(int64_t i)
{
    return static_cast<LibraryKind>(
        builtin_table[static_cast<size_t>(i)].flags >> 1);
}

/* A fortified call (LibraryKind::Checked builtin bi, na arguments, the object size last, the length before it) whose
 * check cannot fail: the object size is unknown ((size_t)-1) or a constant length is within a constant
 * size.  Then the plain builtin's index (call it without the last argument), else -1.  Clang's fortify
 * simplification; its warnings come from the front end. */
int64_t builtin_checked_simplify(int64_t bi, int na, bool osz_const,
                                 uint64_t osz, bool len_const, uint64_t len)
{
    int64_t p = builtin_unchecked(bi);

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
    const char *n = builtin_table[static_cast<size_t>(i)].name;
    size_t len = strlen(n);
    std::array<char, 64> b;

    if (strncmp(n, "__builtin___", 12) || len < 16 || len - 4 >= sizeof b ||
        strcmp(n + len - 4, "_chk"))
        return -1;
    memcpy(b.data(), "__builtin_", 10);
    memcpy(b.data() + 10, n + 12, len - 16);
    b[len - 6] = 0;
    for (int64_t j = 0; builtin_table[static_cast<size_t>(j)].name; j++)
        if (builtin_table[static_cast<size_t>(j)].id == CcBuiltinLibrary &&
            !strcmp(builtin_table[static_cast<size_t>(j)].name, b.data()))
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
        return {};
    memcpy(b.data(), "__builtin_", 10);
    memcpy(b.data() + 10, name, n + 1);
    for (uint32_t i = 0; builtin_table[i].name; i++)
        if (builtin_table[i].id == CcBuiltinLibrary &&
            !strcmp(builtin_table[i].name, b.data())) {
            *clang_enc = 0;
            return builtin_table[i].sig;
        }
    *clang_enc = 1;
    return library_builtin_signature(b.data());
}

AstQualifiedType builtin_signature_type(Context *c, char ch)
{
    switch (ch) {
    case 'v':
        return type_basic(AstTypeKind::Void);
    case 'b':
        return type_basic(AstTypeKind::Bool);
    case 'a':
        return type_basic(AstTypeKind::SignedChar);
    case 'C':
        return type_basic(AstTypeKind::UnsignedChar);
    case 'h':
        return type_basic(AstTypeKind::UnsignedShort);
    case 'i':
        return type_basic(AstTypeKind::Int);
    case 'u':
        return type_basic(AstTypeKind::UnsignedInt);
    case 'l':
        return type_basic(AstTypeKind::Long);
    case 'L':
        return type_basic(AstTypeKind::UnsignedLong);
    case 'w':
        return type_basic(AstTypeKind::LongLong);
    case 'W':
        return type_basic(AstTypeKind::UnsignedLongLong);
    case 'z':
        return c->t_size;
    case 'd':
        return type_basic(AstTypeKind::Double);
    case 'f':
        return type_basic(AstTypeKind::Float);
    case 'e':
        return type_basic(AstTypeKind::Float16);
    case 'F':
        return type_vector(c, type_basic(AstTypeKind::Float), 16);
    case 'c':
        return type_basic(AstTypeKind::Char);
    case 'B':
        return type_vector(c, type_basic(AstTypeKind::Char), 16);
    case 'I':
        return type_vector(c, type_basic(AstTypeKind::Int), 16);
    case 'Q':
        return type_vector(c, type_basic(AstTypeKind::LongLong), 16);
    case 'E':
        return type_vector(c, type_basic(AstTypeKind::Double), 16);
    case 'N':
        return type_basic(AstTypeKind::Short);
    case 'H':
        return type_vector(c, type_basic(AstTypeKind::Short), 16);
    case 'U':
        return type_vector(c, type_basic(AstTypeKind::UnsignedChar), 16);
    case 'G':
        return type_vector(c, type_basic(AstTypeKind::UnsignedShort), 16);
    case 'D':
        return type_basic(AstTypeKind::LongDouble);
    case 'q': /* x86-64's, a long double elsewhere (float128_builtin_name) */
        return type_basic(AstTypeKind::Float128);
    case 'r': /* __externref_t */
        return type_externref(c);
    case 'y': /* __fp16 in frontend/wasm-builtins.h */
    case 'x': /* _Float16 in the stencils' signatures */
        return type_basic(AstTypeKind::Float16);
    case 'g':
        return type_basic(AstTypeKind::Bfloat16);
    case 'p':
        return type_pointer(c, type_basic(AstTypeKind::Void));
    case 'P':
        return type_pointer(
            c, ast_qualified_type(AstTypeKind::Void, AstQualifierConst));
    case 'R':
        return type_pointer(c, type_basic(AstTypeKind::UnsignedLongLong));
    case 's':
        return type_pointer(c, type_basic(AstTypeKind::Char));
    case 'S':
        return type_pointer(
            c, ast_qualified_type(AstTypeKind::Char, AstQualifierConst));
    case 'M': /* x86-64: __builtin_ms_va_list, a char * (as Darwin's va_list: the emitter takes the operand's address) */
        return type_pointer(c, type_basic(AstTypeKind::Char));
    case 'V': /* a parameter: x86-64's array type is adjusted to the element pointer */
        return type_kind(c, c->t_valist) == AstTypeKind::Array
                   ? type_pointer(c, type_at(c, c->t_valist)->base)
                   : c->t_valist;
    default:
        VBUG("unhandled va_list kind in a builtin signature");
    }
}

/* the next type of a signature: a letter; a vector of 8, 16, 32 or 64 bytes
   as '3', '4', '5' or '6' and its element's letter; '*' or '^' (a pointer to
   const) before the pointed-to type */
AstQualifiedType builtin_signature_next(Context *c, const char **s)
{
    char ch = *(*s)++;

    if (ch == '*')
        return type_pointer(c, builtin_signature_next(c, s));
    if (ch == '^')
        return type_pointer(c, type_qualify(c, builtin_signature_next(c, s),
                                            AstQualifierConst));
    if (ch >= '3' && ch <= '6')
        return type_vector(c, builtin_signature_next(c, s), 1u << (ch - '0'));
    return builtin_signature_type(c, ch);
}

/* the function type of a signature in vcc's letters (sigtype) */
AstQualifiedType builtin_signature_function_type(Context *c, const char *sig)
{
    std::array<AstQualifiedType, 18> par;
    uint32_t n = 0;
    int fl = 0;

    const char *s = sig;
    AstQualifiedType result = builtin_signature_next(c, &s);
    while (*s) {
        if (*s == '.') {
            fl |= AstTypeFlagVariadic;
            break;
        }
        par[n++] = builtin_signature_next(c, &s);
    }
    return type_function(c, result, par.data(), n, fl);
}

AstQualifiedType builtin_type(Context *c, const Builtin *b)
{
    return builtin_signature_function_type(c, b->sig);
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

static const Builtin *builtin_stencil_first()
{
    builtin_table_init(); /* (C++ reaches here without a C parse) */
    return builtin_table.data() + stencil_first;
}

uint32_t builtin_stencil_row(const Builtin *b)
{
    return static_cast<uint32_t>(b - builtin_stencil_first());
}

const Builtin *builtin_stencil_named(const char *name)
{
    for (const Builtin *b = builtin_stencil_first();
         b->id == CcBuiltinX86Stencil; b++)
        if (!strcmp(b->name, name))
            return b;
    return {};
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
    for (uint32_t i = 0; builtin_table[i].name; i++)
        if (!strcmp(builtin_table[i].name, n))
            return builtin_table[i].id !=
                   CcBuiltinIsConstantEvaluated; /* clang: C++ only */
    return library_builtin_is_known(n);
}

static void builtin_hook_register();
static common::AtStartup builtin_hook_register_startup{builtin_hook_register};

static void builtin_hook_register()
{
    pp::builtin_known = builtin_is_known;
}

void builtin_table_init()
{
    static bool done;

    if (std::atomic_ref(done).load(std::memory_order_acquire))
        return;
    /* the table is shared by all TUs; building it twice is harmless */
    LocalArray<char, 128> s;
    for (uint32_t i = 0; builtin_table[i].name; i++) {
        if (builtin_table[i].id == CcBuiltinX86Stencil) {
            uint32_t sorted = stencil_count;
            while (sorted && strncmp(builtin_table[i + sorted - 1].name,
                                     "__builtin_ia32_", 15))
                sorted--;
            stencil_sorted = sorted;
            i += stencil_count - 1;
            continue;
        }
        size_t l = strlen(builtin_table[i].name);

        /* (interning reads 16 bytes past the name) */
        s.assign(l + 17, 0);
        memcpy(s.data(), builtin_table[i].name, l);
        uint32_t id = port::intern_copy(s.data(), l);
        if (!builtin_directory[id >> CC_DIRECTORY_BITS]) {
            auto *pg =
                static_cast<uint32_t *>(common::HeapAllocator::allocate_zeroed(
                    CC_DIRECTORY_PAGE * sizeof(uint32_t)));

            builtin_directory[id >> CC_DIRECTORY_BITS] = pg;
        }
        builtin_directory[id >> CC_DIRECTORY_BITS]
                         [id & (CC_DIRECTORY_PAGE - 1)] = i + 1;
    }
    std::atomic_ref(done).store(true, std::memory_order_release);
}

/* the stencil entry of an identifier that is a __builtin_ia32_ name */
static const Builtin *builtin_stencil_search(uint32_t id)
{
    /* (not terminated) */
    const char *name = identifier_string(id);
    auto length = static_cast<size_t>(identifier_length(id));

    if (length <= 15 || memcmp(name, "__builtin_ia32_", 15))
        return {};
    uint32_t low = 0, high = stencil_sorted;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        const Builtin *b = builtin_stencil_first() + middle;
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
    return {};
}

const Builtin *builtin_lookup(uint32_t id)
{
    uint32_t *pg = builtin_directory[id >> CC_DIRECTORY_BITS];
    uint32_t i = pg ? pg[id & (CC_DIRECTORY_PAGE - 1)] : 0;

    if (i)
        return &builtin_table[i - 1];
    return builtin_stencil_search(id);
}

/* Search only when a call failed the normal builtin and library lookup. */
bool builtin_stub_known(Context *c, uint32_t id)
{
    static constexpr char prefix[] = "__builtin_";
    const char *name = identifier_string(id);
    auto length = static_cast<size_t>(identifier_length(id));
    size_t skip = sizeof prefix - 1;
    unsigned target = target_is_x86_64(c)                 ? 2u
                      : pp::target_is_arm64(c->o->target) ? 1u
                                                          : 0u;
    if (!target || length <= skip || memcmp(name, prefix, skip))
        return false;
    name += skip;
    length -= skip;

    size_t low = 0, high = builtin_stubs.size();
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        BuiltinStub stub = builtin_stubs[middle];
        const char *candidate = builtin_stub_names + stub.name;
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

bool eval(Unit *unit, uint32_t n, Value *v)
{
    Context *c = context_of(unit);
    return constant_eval(c, n, v);
}
bool cc_is_signed(Unit *unit, AstQualifiedType t)
{
    Context *c = context_of(unit);
    return type_is_signed(c, t);
}

} // namespace cc

} // extern "C++"
