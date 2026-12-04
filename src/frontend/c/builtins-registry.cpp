/* vcc front end: the builtin table (name, id, signature), its name directory and the library-signature decoder. A new builtin's other facts: its BI_ id in ccint.h, its row in builtin-table.c, its typing in builtin-call.c, its folding in builtin-fold.c, and its code in the three generator switches (gen_builtin in arch/a64/codegen/builtin.cpp, wk_builtin in codegen/walk/expr.c, wbuiltin in arch/wasm/codegen/wcall.cpp) */
#include "cc-internal.h"

namespace cc
{

/* "too few/many arguments", as clang: the caret after the arguments, the callee's name underlined */
CC_PRIVATE void builtin_arity_check(cc::Context *c, uint32_t loc, unsigned want,
                                    const cc::IdList *args)
{
    pp::diag_span r = {loc, pp::token_end_find(c->p, loc)};
    unsigned have = args->n;

    if (have &&
        AST_NODE_IS_ERROR(
            args->v
                [have -
                 1])) /* the ')' was missing (cc_builtin_arguments_parse): said */
        return;

    const char *selected;
    if (have < want) {
        selected = "few";
    } else {
        selected = "many";
    }
    cc::report(c, "error", c->prevloc, &r, 1, nullptr, 0,
               "too %s arguments to function call, expected %u, have %u",
               selected, want, have);
}

static const cc::Builtin builtin_table[] = {
#include "frontend/c/target-builtins.inc"
#define X86_INSTRUCTION(name, signature, mnemonic, form, feature)              \
    {name, cc::CC_BUILTIN_X86_INSTRUCTION, 0, signature},
#include "frontend/x86-instructions.inc"
#undef X86_INSTRUCTION
#define X86_STENCIL(name, signature)                                           \
    {"__builtin_" name, cc::CC_BUILTIN_X86_STENCIL, 0, signature},
#include "frontend/x86-stencil-names.inc"
#undef X86_STENCIL
    {"__builtin_ia32_pblendvb128", cc::CC_BUILTIN_X86_BLENDVB, 1, "BBBB"},
    {"__builtin_elementwise_fma", cc::CC_BUILTIN_X86_GENERIC, 1, "i."},
    {"__builtin_elementwise_sqrt", cc::CC_BUILTIN_X86_GENERIC, 1, "i."},
    {"__builtin_elementwise_fshl", cc::CC_BUILTIN_X86_GENERIC, 1, "i."},
    {"__builtin_elementwise_fshr", cc::CC_BUILTIN_X86_GENERIC, 1, "i."},
    {"__builtin_elementwise_popcount", cc::CC_BUILTIN_X86_GENERIC, 1, "i."},
    {"__builtin_elementwise_bitreverse", cc::CC_BUILTIN_X86_GENERIC, 1, "i."},
    {"__builtin_elementwise_clzg", cc::CC_BUILTIN_X86_GENERIC, 1, "i."},
    {"__builtin_elementwise_ctzg", cc::CC_BUILTIN_X86_GENERIC, 1, "i."},
    {"__builtin_reduce_mul", cc::CC_BUILTIN_X86_GENERIC, 1, "i."},
    {"__builtin_reduce_add", cc::CC_BUILTIN_REDUCE_ADD, 1, "i."},
    {"__builtin_reduce_max", cc::CC_BUILTIN_REDUCE_MAX, 1, "i."},
    {"__builtin_reduce_min", cc::CC_BUILTIN_REDUCE_MIN, 1, "i."},
    {"__builtin_reduce_and", cc::CC_BUILTIN_REDUCE_AND, 1, "i."},
    {"__builtin_reduce_or", cc::CC_BUILTIN_REDUCE_OR, 1, "i."},
    {"__builtin_reduce_xor", cc::CC_BUILTIN_REDUCE_XOR, 1, "i."},
    {"__builtin_cpu_supports", cc::CC_BUILTIN_CPU_SUPPORTS, 0, "i."},
    {"__builtin_cpu_is", cc::CC_BUILTIN_CPU_IS, 0, "i."},
    {"__builtin_cpu_init", cc::CC_BUILTIN_CPU_INIT, 0, "v"},
    {"__builtin_nondeterministic_value", cc::CC_BUILTIN_NONDETERMINISTIC, 1,
     "i."},
    {"__builtin_nontemporal_store", cc::CC_BUILTIN_NONTEMPORAL_STORE, 1, "v."},
    {"__builtin_nontemporal_load", cc::CC_BUILTIN_NONTEMPORAL_LOAD, 1, "i."},
    {"__builtin_elementwise_abs", cc::CC_BUILTIN_ELEMENTWISE_ABS, 1, "i."},
    {"__builtin_elementwise_min", cc::CC_BUILTIN_ELEMENTWISE_MIN, 1, "i."},
    {"__builtin_elementwise_max", cc::CC_BUILTIN_ELEMENTWISE_MAX, 1, "i."},
    {"__builtin_elementwise_add_sat", cc::CC_BUILTIN_ELEMENTWISE_ADD_SAT, 1,
     "i."},
    {"__builtin_elementwise_sub_sat", cc::CC_BUILTIN_ELEMENTWISE_SUB_SAT, 1,
     "i."},
    {"__builtin_ia32_vec_ext_v16qi", cc::CC_BUILTIN_X86_SIMD, 1, "cBi"},
    {"__builtin_ia32_vec_ext_v4si", cc::CC_BUILTIN_X86_SIMD, 1, "iIi"},
    {"__builtin_ia32_vec_ext_v2di", cc::CC_BUILTIN_X86_SIMD, 1, "wQi"},
    {"__builtin_ia32_vec_ext_v4sf", cc::CC_BUILTIN_X86_SIMD, 1, "fFi"},
    {"__builtin_ia32_vec_set_v16qi", cc::CC_BUILTIN_X86_SIMD, 1, "BBci"},
    {"__builtin_ia32_vec_set_v4si", cc::CC_BUILTIN_X86_SIMD, 1, "IIii"},
    {"__builtin_ia32_vec_set_v2di", cc::CC_BUILTIN_X86_SIMD, 1, "QQwi"},
    {"__builtin_ia32_pshufd", cc::CC_BUILTIN_X86_SIMD, 1, "IIi"},
    {"__builtin_ia32_pshuflw", cc::CC_BUILTIN_X86_SIMD, 1, "HHi"},
    {"__builtin_ia32_pshufhw", cc::CC_BUILTIN_X86_SIMD, 1, "HHi"},
    {"__builtin_ia32_pslldqi128_byteshift", cc::CC_BUILTIN_X86_SIMD, 1, "BBi"},
    {"__builtin_ia32_psrldqi128_byteshift", cc::CC_BUILTIN_X86_SIMD, 1, "BBi"},
    {"__builtin_ia32_cvttps2dq", cc::CC_BUILTIN_X86_SIMD, 1, "IF"},
    {"__builtin_ia32_cvttpd2dq", cc::CC_BUILTIN_X86_SIMD, 1, "IE"},
    {"__builtin_ia32_undef128", cc::CC_BUILTIN_X86_SIMD, 1, "Q"},
    {"__builtin_ia32_emms", cc::CC_BUILTIN_X86_SIMD, 1, "v"},
    {"__builtin_ia32_vec_ext_v8hi", cc::CC_BUILTIN_X86_SIMD, 1, "NHi"},
    {"__builtin_ia32_vec_set_v8hi", cc::CC_BUILTIN_X86_SIMD, 1, "HHNi"},
    {"__builtin_ia32_pslldi128", cc::CC_BUILTIN_X86_SIMD, 1, "IIi"},
    {"__builtin_ia32_psllqi128", cc::CC_BUILTIN_X86_SIMD, 1, "QQi"},
    {"__builtin_ia32_psrldi128", cc::CC_BUILTIN_X86_SIMD, 1, "IIi"},
    {"__builtin_ia32_psrlqi128", cc::CC_BUILTIN_X86_SIMD, 1, "QQi"},
    {"__builtin_ia32_psrawi128", cc::CC_BUILTIN_X86_SIMD, 1, "HHi"},
    {"__builtin_ia32_psradi128", cc::CC_BUILTIN_X86_SIMD, 1, "IIi"},
    {"__builtin_ia32_shufps", cc::CC_BUILTIN_X86_SIMD, 1, "FFFi"},
    {"__builtin_ia32_maxps", cc::CC_BUILTIN_X86_SIMD, 1, "FFF"},
    {"__builtin_ia32_minps", cc::CC_BUILTIN_X86_SIMD, 1, "FFF"},
    {"__builtin_ia32_cmpnleps", cc::CC_BUILTIN_X86_SIMD, 1, "FFF"},
    {"__builtin_ia32_psllwi128", cc::CC_BUILTIN_X86_SIMD, 1, "HHi"},
    {"__builtin_ia32_psrlwi128", cc::CC_BUILTIN_X86_SIMD, 1, "HHi"},
    {"__builtin_ia32_pcmpistri128", cc::CC_BUILTIN_X86_PCMPSTR, 1, "iBBc"},
    {"__builtin_ia32_pcmpistrm128", cc::CC_BUILTIN_X86_PCMPSTR, 1, "BBBc"},
    {"__builtin_ia32_pcmpistria128", cc::CC_BUILTIN_X86_PCMPSTR, 1, "iBBc"},
    {"__builtin_ia32_pcmpistric128", cc::CC_BUILTIN_X86_PCMPSTR, 1, "iBBc"},
    {"__builtin_ia32_pcmpistrio128", cc::CC_BUILTIN_X86_PCMPSTR, 1, "iBBc"},
    {"__builtin_ia32_pcmpistris128", cc::CC_BUILTIN_X86_PCMPSTR, 1, "iBBc"},
    {"__builtin_ia32_pcmpistriz128", cc::CC_BUILTIN_X86_PCMPSTR, 1, "iBBc"},
    {"__builtin_ia32_pcmpestri128", cc::CC_BUILTIN_X86_PCMPSTR, 1, "iBiBic"},
    {"__builtin_ia32_pcmpestrm128", cc::CC_BUILTIN_X86_PCMPSTR, 1, "BBiBic"},
    {"__builtin_ia32_pcmpestria128", cc::CC_BUILTIN_X86_PCMPSTR, 1, "iBiBic"},
    {"__builtin_ia32_pcmpestric128", cc::CC_BUILTIN_X86_PCMPSTR, 1, "iBiBic"},
    {"__builtin_ia32_pcmpestrio128", cc::CC_BUILTIN_X86_PCMPSTR, 1, "iBiBic"},
    {"__builtin_ia32_pcmpestris128", cc::CC_BUILTIN_X86_PCMPSTR, 1, "iBiBic"},
    {"__builtin_ia32_pcmpestriz128", cc::CC_BUILTIN_X86_PCMPSTR, 1, "iBiBic"},
    {"__builtin_constant_p", cc::CC_BUILTIN_CONSTANT_P, 1, "i."},
    {"__builtin_expect", cc::CC_BUILTIN_EXPECT, 1, "lll"},
    {"__builtin_expect_with_probability", cc::CC_BUILTIN_EXPECT_PROB, 1,
     "llld"},
    {"__builtin_va_start", cc::CC_BUILTIN_VA_START, 0, "vV."},
    {"__builtin_c23_va_start", cc::CC_BUILTIN_VA_START, 0, "vV."},
/* C23's stdc_* bit functions: the rotations are nodes, two counts library
   bodies; the other spellings are the C++ front end's alone */
#define STDC_NODE(name, op, id, flags, signature) {name, id, flags, signature},
#define STDC_BODY(name, op, flags, signature)                                  \
    {name, cc::CC_BUILTIN_BODY, flags, signature, 1},
#define STDC_OP(name, op)
#include "frontend/stdc-builtins.inc"
#undef STDC_NODE
#undef STDC_BODY
#undef STDC_OP
    {"__builtin_va_end", cc::CC_BUILTIN_VA_END, 0, "vV"},
    {"__builtin_va_copy", cc::CC_BUILTIN_VA_COPY, 0, "vVV"},
    /* x86-64: the Microsoft va_list (a char *) in any function, as clang; the same nodes as the
	   target's own, told apart by the type of the va_list argument (cc_valist_is_ms) */
    {"__builtin_ms_va_start", cc::CC_BUILTIN_VA_START, 0, "vM."},
    {"__builtin_ms_va_end", cc::CC_BUILTIN_VA_END, 0, "vM"},
    {"__builtin_ms_va_copy", cc::CC_BUILTIN_VA_COPY, 0, "vMM"},
    /* x86 fences (MinGW-w64's intrin-impl.h): a full barrier, as __sync_synchronize */
    {"__builtin_ia32_sfence", cc::CC_BUILTIN_SYNC_SYNCHRONIZE, 0, "v"},
    {"__builtin_ia32_lfence", cc::CC_BUILTIN_SYNC_SYNCHRONIZE, 0, "v"},
    {"__builtin_ia32_mfence", cc::CC_BUILTIN_SYNC_SYNCHRONIZE, 0, "v"},
#define INTEGER_BUILTIN(name, id, flags, signature, fold)                      \
    {name, id, flags, signature},
#include "frontend/integer-builtins.inc"
#undef INTEGER_BUILTIN
    {"__builtin_ffs", cc::CC_BUILTIN_FFS, 1, "ii"},
    {"__builtin_ffsl", cc::CC_BUILTIN_FFSL, 1, "il"},
    {"__builtin_ffsll", cc::CC_BUILTIN_FFSLL, 1, "iw"},
    {"__builtin_clzg", cc::CC_BUILTIN_CLZG, 1, "i."},
    {"__builtin_ctzg", cc::CC_BUILTIN_CTZG, 1, "i."},
    {"__builtin_popcountg", cc::CC_BUILTIN_POPCOUNTG, 1, "i."},
    {"__builtin_unreachable", cc::CC_BUILTIN_UNREACHABLE, 0, "v"},
    {"__builtin_trap", cc::CC_BUILTIN_TRAP, 0, "v"},
    {"__builtin_debugtrap", cc::CC_BUILTIN_DEBUGTRAP, 0, "v"},
    {"__builtin_setjmp", cc::CC_BUILTIN_SETJMP, 0, "ip"},
    {"__builtin_longjmp", cc::CC_BUILTIN_LONGJMP, 0, "vpi"},
    {"__builtin_return_address", cc::CC_BUILTIN_RETURN_ADDRESS, 0, "pu"},
    {"__builtin_frame_address", cc::CC_BUILTIN_FRAME_ADDRESS, 0, "pu"},
    {"__builtin_stack_address", cc::CC_BUILTIN_STACK_ADDRESS, 0, "p"},
    {"__builtin_vcc_result_address", cc::CC_BUILTIN_RESULT_ADDRESS, 0, "p"},
    /* the DWARF number of the register that passes exception data N to a
       landing pad: N, on x86-64 (rax, rdx) and arm64 (x0, x1) */
    {"__builtin_eh_return_data_regno", cc::CC_BUILTIN_EH_RETURN_DATA_REGNO, 1,
     "ii"},
    {"__builtin_extract_return_addr", cc::CC_BUILTIN_EXTRACT_RETURN_ADDRESS, 0,
     "pp"},
    {"__builtin_add_overflow", cc::CC_BUILTIN_ADD_OVERFLOW, 0, "b."},
    {"__builtin_sub_overflow", cc::CC_BUILTIN_SUB_OVERFLOW, 0, "b."},
    {"__builtin_mul_overflow", cc::CC_BUILTIN_MUL_OVERFLOW, 0, "b."},
    {"__builtin_sadd_overflow", cc::CC_BUILTIN_ADD_OVERFLOW, 0, "bii."},
    {"__builtin_saddl_overflow", cc::CC_BUILTIN_ADD_OVERFLOW, 0, "bll."},
    {"__builtin_saddll_overflow", cc::CC_BUILTIN_ADD_OVERFLOW, 0, "bww."},
    {"__builtin_uadd_overflow", cc::CC_BUILTIN_ADD_OVERFLOW, 0, "buu."},
    {"__builtin_uaddl_overflow", cc::CC_BUILTIN_ADD_OVERFLOW, 0, "bLL."},
    {"__builtin_uaddll_overflow", cc::CC_BUILTIN_ADD_OVERFLOW, 0, "bWW."},
    {"__builtin_ssub_overflow", cc::CC_BUILTIN_SUB_OVERFLOW, 0, "bii."},
    {"__builtin_ssubl_overflow", cc::CC_BUILTIN_SUB_OVERFLOW, 0, "bll."},
    {"__builtin_ssubll_overflow", cc::CC_BUILTIN_SUB_OVERFLOW, 0, "bww."},
    {"__builtin_usub_overflow", cc::CC_BUILTIN_SUB_OVERFLOW, 0, "buu."},
    {"__builtin_usubl_overflow", cc::CC_BUILTIN_SUB_OVERFLOW, 0, "bLL."},
    {"__builtin_usubll_overflow", cc::CC_BUILTIN_SUB_OVERFLOW, 0, "bWW."},
    {"__builtin_smul_overflow", cc::CC_BUILTIN_MUL_OVERFLOW, 0, "bii."},
    {"__builtin_smull_overflow", cc::CC_BUILTIN_MUL_OVERFLOW, 0, "bll."},
    {"__builtin_smulll_overflow", cc::CC_BUILTIN_MUL_OVERFLOW, 0, "bww."},
    {"__builtin_umul_overflow", cc::CC_BUILTIN_MUL_OVERFLOW, 0, "buu."},
    {"__builtin_umull_overflow", cc::CC_BUILTIN_MUL_OVERFLOW, 0, "bLL."},
    {"__builtin_umulll_overflow", cc::CC_BUILTIN_MUL_OVERFLOW, 0, "bWW."},
    {"__builtin_addcb", cc::CC_BUILTIN_ADDC, 0, "CCCC.", 1},
    {"__builtin_addcs", cc::CC_BUILTIN_ADDC, 0, "hhhh.", 1},
    {"__builtin_addc", cc::CC_BUILTIN_ADDC, 0, "uuuu.", 1},
    {"__builtin_addcl", cc::CC_BUILTIN_ADDC, 0, "LLLL.", 1},
    {"__builtin_addcll", cc::CC_BUILTIN_ADDC, 0, "WWWW.", 1},
    {"__builtin_subcb", cc::CC_BUILTIN_SUBC, 0, "CCCC.", 1},
    {"__builtin_subcs", cc::CC_BUILTIN_SUBC, 0, "hhhh.", 1},
    {"__builtin_subc", cc::CC_BUILTIN_SUBC, 0, "uuuu.", 1},
    {"__builtin_subcl", cc::CC_BUILTIN_SUBC, 0, "LLLL.", 1},
    {"__builtin_subcll", cc::CC_BUILTIN_SUBC, 0, "WWWW.", 1},
    {"__builtin_object_size", cc::CC_BUILTIN_OBJECT_SIZE, 0, "zPi"},
    {"__builtin_dynamic_object_size", cc::CC_BUILTIN_DYNAMIC_OBJECT_SIZE, 0,
     "zPi"},
    {"__builtin_counted_by_ref", cc::CC_BUILTIN_COUNTED_BY_REF, 0, "p."},
    {"__builtin_alloca", cc::CC_BUILTIN_ALLOCA, 0, "pz"},
    {"__builtin_alloca_uninitialized", cc::CC_BUILTIN_ALLOCA_UNINITIALIZED, 0,
     "pz"},
    {"__builtin_prefetch", cc::CC_BUILTIN_PREFETCH, 0, "vP."},
    {"__builtin_assume_aligned", cc::CC_BUILTIN_ASSUME_ALIGNED, 0, "pPz."},
    {"__builtin_assume", cc::CC_BUILTIN_ASSUME, 0, "vb"},
    {"__builtin_assume_separate_storage",
     cc::CC_BUILTIN_ASSUME_SEPARATE_STORAGE, 0, "vPP"},
    {"__builtin_classify_type", cc::CC_BUILTIN_CLASSIFY_TYPE, 1, "i."},
    {"__builtin_is_constant_evaluated", cc::CC_BUILTIN_IS_CONSTANT_EVALUATED, 1,
     "b"},
    {"__builtin_strlen", cc::CC_BUILTIN_STRLEN, 1, "zS"},
    {"__builtin_huge_val", cc::CC_BUILTIN_HUGE_VAL, 1, "d"},
    {"__builtin_huge_valf", cc::CC_BUILTIN_HUGE_VALF, 1, "f"},
    {"__builtin_huge_vall", cc::CC_BUILTIN_HUGE_VAL, 1, "D"},
    {"__builtin_inf", cc::CC_BUILTIN_INF, 1, "d"},
    {"__builtin_inff", cc::CC_BUILTIN_INFF, 1, "f"},
    {"__builtin_infl", cc::CC_BUILTIN_INF, 1, "D"},
    {"__builtin_nan", cc::CC_BUILTIN_NAN, 1, "dS"},
    {"__builtin_nanf", cc::CC_BUILTIN_NANF, 1, "fS"},
    {"__builtin_nanl", cc::CC_BUILTIN_NAN, 1, "DS"},
    {"__builtin_nans", cc::CC_BUILTIN_NANS, 1, "dS"},
    {"__builtin_nansf", cc::CC_BUILTIN_NANS, 1, "fS"},
    {"__builtin_nansl", cc::CC_BUILTIN_NANS, 1, "DS"},
    {"__builtin_issignaling", cc::CC_BUILTIN_ISSIGNALING, 1, "i."},
    {"__builtin_isnan", cc::CC_BUILTIN_ISNAN, 1, "i."},
    {"__builtin_isinf", cc::CC_BUILTIN_ISINF, 1, "i."},
    {"__builtin_isfinite", cc::CC_BUILTIN_ISFINITE, 1, "i."},
    {"__builtin_signbit", cc::CC_BUILTIN_SIGNBIT, 1, "i."},
    {"__builtin_fpclassify", cc::CC_BUILTIN_FPCLASSIFY, 1, "i."},
    {"__builtin_isinf_sign", cc::CC_BUILTIN_ISINF_SIGN, 1, "i."},
    {"__builtin_isnormal", cc::CC_BUILTIN_ISNORMAL, 1, "i."},
    {"__builtin_isfpclass", cc::CC_BUILTIN_ISFPCLASS, 1, "i."},
    {"__builtin_issubnormal", cc::CC_BUILTIN_BODY, 1, "i.", 1},
    {"__builtin_iszero", cc::CC_BUILTIN_BODY, 1, "i.", 1},
    {"__builtin_isgreater", cc::CC_BUILTIN_ISGREATER, 1, "i."},
    {"__builtin_isgreaterequal", cc::CC_BUILTIN_ISGREATEREQUAL, 1, "i."},
    {"__builtin_isless", cc::CC_BUILTIN_ISLESS, 1, "i."},
    {"__builtin_islessequal", cc::CC_BUILTIN_ISLESSEQUAL, 1, "i."},
    {"__builtin_islessgreater", cc::CC_BUILTIN_ISLESSGREATER, 1, "i."},
    {"__builtin_isunordered", cc::CC_BUILTIN_ISUNORDERED, 1, "i."},
    {"__builtin_arm_rsr64", cc::CC_BUILTIN_ARM_RSR, 0, "WS"},
    /* the thread pointer: %fs:0 on x86-64 Linux, TPIDR_EL0 on arm64 Linux
       (thread_pointer_body_build) */
    {"__builtin_thread_pointer", cc::CC_BUILTIN_THREAD_POINTER, 0, "p"},
    {"__builtin_flt_rounds", cc::CC_BUILTIN_FLT_ROUNDS, 0, "i"},
    {"__builtin_os_log_format", cc::CC_BUILTIN_OS_LOG_FORMAT, 0, "ppS."},
    {"__builtin_os_log_format_buffer_size", cc::CC_BUILTIN_OS_LOG_SIZE, 0,
     "zS."},
    /* ACLE (arm_acle.h): hints and barriers */
    {"__builtin_arm_nop", cc::CC_BUILTIN_ARM_NOP, 0, "v"},
    {"__builtin_arm_yield", cc::CC_BUILTIN_ARM_YIELD, 0, "v"},
    {"__builtin_arm_wfe", cc::CC_BUILTIN_ARM_WFE, 0, "v"},
    {"__builtin_arm_wfi", cc::CC_BUILTIN_ARM_WFI, 0, "v"},
    {"__builtin_arm_sev", cc::CC_BUILTIN_ARM_SEV, 0, "v"},
    {"__builtin_arm_sevl", cc::CC_BUILTIN_ARM_SEVL, 0, "v"},
    {"__builtin_arm_clrex", cc::CC_BUILTIN_ARM_CLREX, 0, "v"},
    {"__builtin_arm_isb", cc::CC_BUILTIN_ARM_ISB, 0, "vu"},
    {"__builtin_arm_dmb", cc::CC_BUILTIN_ARM_DMB, 0, "vu"},
    {"__builtin_arm_dsb", cc::CC_BUILTIN_ARM_DSB, 0, "vu"},
    {"__builtin_arm_trap", cc::CC_BUILTIN_ARM_TRAP, 0, "vu"},
    {"__atomic_load_n", cc::CC_BUILTIN_ATOMIC_LOAD_N, 0, "v."},
    {"__atomic_store_n", cc::CC_BUILTIN_ATOMIC_STORE_N, 0, "v."},
    {"__atomic_exchange_n", cc::CC_BUILTIN_ATOMIC_EXCHANGE_N, 0, "v."},
    {"__atomic_compare_exchange_n", cc::CC_BUILTIN_ATOMIC_CMPXCHG_N, 0, "v."},
    {"__atomic_load", cc::CC_BUILTIN_ATOMIC_LOAD, 0, "v."},
    {"__atomic_store", cc::CC_BUILTIN_ATOMIC_STORE, 0, "v."},
    {"__atomic_exchange", cc::CC_BUILTIN_ATOMIC_EXCHANGE, 0, "v."},
    {"__atomic_compare_exchange", cc::CC_BUILTIN_ATOMIC_CMPXCHG, 0, "v."},
    {"__atomic_fetch_add", cc::CC_BUILTIN_ATOMIC_FETCH_ADD, 0, "v."},
    {"__atomic_fetch_sub", cc::CC_BUILTIN_ATOMIC_FETCH_SUB, 0, "v."},
    {"__atomic_fetch_and", cc::CC_BUILTIN_ATOMIC_FETCH_AND, 0, "v."},
    {"__atomic_fetch_or", cc::CC_BUILTIN_ATOMIC_FETCH_OR, 0, "v."},
    {"__atomic_fetch_xor", cc::CC_BUILTIN_ATOMIC_FETCH_XOR, 0, "v."},
    {"__atomic_add_fetch", cc::CC_BUILTIN_ATOMIC_ADD_FETCH, 0, "v."},
    {"__atomic_sub_fetch", cc::CC_BUILTIN_ATOMIC_SUB_FETCH, 0, "v."},
    {"__atomic_and_fetch", cc::CC_BUILTIN_ATOMIC_AND_FETCH, 0, "v."},
    {"__atomic_or_fetch", cc::CC_BUILTIN_ATOMIC_OR_FETCH, 0, "v."},
    {"__atomic_xor_fetch", cc::CC_BUILTIN_ATOMIC_XOR_FETCH, 0, "v."},
    {"__atomic_fetch_nand", cc::CC_BUILTIN_ATOMIC_FETCH_NAND, 0, "v."},
    {"__atomic_nand_fetch", cc::CC_BUILTIN_ATOMIC_NAND_FETCH, 0, "v."},
    {"__atomic_fetch_max", cc::CC_BUILTIN_ATOMIC_FETCH_MAX, 0, "v."},
    {"__atomic_max_fetch", cc::CC_BUILTIN_ATOMIC_MAX_FETCH, 0, "v."},
    {"__atomic_fetch_min", cc::CC_BUILTIN_ATOMIC_FETCH_MIN, 0, "v."},
    {"__atomic_min_fetch", cc::CC_BUILTIN_ATOMIC_MIN_FETCH, 0, "v."},
    {"__atomic_test_and_set", cc::CC_BUILTIN_ATOMIC_TEST_AND_SET, 0, "v."},
    {"__atomic_clear", cc::CC_BUILTIN_ATOMIC_CLEAR, 0, "v."},
    /* legacy __sync_*: the __atomic_* forms with seq_cst (sig "s.": cc_builtin_atomic_build appends the order) */
    {"__sync_fetch_and_add", cc::CC_BUILTIN_ATOMIC_FETCH_ADD, 0, "s."},
    {"__sync_fetch_and_sub", cc::CC_BUILTIN_ATOMIC_FETCH_SUB, 0, "s."},
    {"__sync_fetch_and_and", cc::CC_BUILTIN_ATOMIC_FETCH_AND, 0, "s."},
    {"__sync_fetch_and_or", cc::CC_BUILTIN_ATOMIC_FETCH_OR, 0, "s."},
    {"__sync_fetch_and_xor", cc::CC_BUILTIN_ATOMIC_FETCH_XOR, 0, "s."},
    {"__sync_add_and_fetch", cc::CC_BUILTIN_ATOMIC_ADD_FETCH, 0, "s."},
    {"__sync_sub_and_fetch", cc::CC_BUILTIN_ATOMIC_SUB_FETCH, 0, "s."},
    {"__sync_and_and_fetch", cc::CC_BUILTIN_ATOMIC_AND_FETCH, 0, "s."},
    {"__sync_or_and_fetch", cc::CC_BUILTIN_ATOMIC_OR_FETCH, 0, "s."},
    {"__sync_xor_and_fetch", cc::CC_BUILTIN_ATOMIC_XOR_FETCH, 0, "s."},
    {"__sync_fetch_and_nand", cc::CC_BUILTIN_ATOMIC_FETCH_NAND, 0, "s."},
    {"__sync_nand_and_fetch", cc::CC_BUILTIN_ATOMIC_NAND_FETCH, 0, "s."},
    /* int and unsigned only (clang: volatile int * / unsigned *): "si", "su" */
    {"__sync_fetch_and_max", cc::CC_BUILTIN_ATOMIC_FETCH_MAX, 0, "si"},
    {"__sync_fetch_and_min", cc::CC_BUILTIN_ATOMIC_FETCH_MIN, 0, "si"},
    {"__sync_fetch_and_umax", cc::CC_BUILTIN_ATOMIC_FETCH_MAX, 0, "su"},
    {"__sync_fetch_and_umin", cc::CC_BUILTIN_ATOMIC_FETCH_MIN, 0, "su"},
    {"__sync_lock_test_and_set", cc::CC_BUILTIN_ATOMIC_EXCHANGE_N, 0, "s."},
    {"__sync_val_compare_and_swap", cc::CC_BUILTIN_SYNC_VAL_CAS, 0, "s."},
    {"__sync_bool_compare_and_swap", cc::CC_BUILTIN_SYNC_BOOL_CAS, 0, "s."},
    {"__sync_lock_release", cc::CC_BUILTIN_SYNC_LOCK_RELEASE, 0, "s."},
    {"__sync_synchronize", cc::CC_BUILTIN_SYNC_SYNCHRONIZE, 0, "s."},
/* the sized forms (clang: the size is the operand's; the generic form checks it) and __sync_swap */
#define CC_BUILTIN_SYNC_SIZES(n, bi)                                           \
    {n "_1", bi, 0, "s."}, {n "_2", bi, 0, "s."}, {n "_4", bi, 0, "s."},       \
        {n "_8", bi, 0, "s."}, {n "_16", bi, 0, "s."}
    CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_add",
                          cc::CC_BUILTIN_ATOMIC_FETCH_ADD),
    CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_sub",
                          cc::CC_BUILTIN_ATOMIC_FETCH_SUB),
    CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_and",
                          cc::CC_BUILTIN_ATOMIC_FETCH_AND),
    CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_or",
                          cc::CC_BUILTIN_ATOMIC_FETCH_OR),
    CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_xor",
                          cc::CC_BUILTIN_ATOMIC_FETCH_XOR),
    CC_BUILTIN_SYNC_SIZES("__sync_add_and_fetch",
                          cc::CC_BUILTIN_ATOMIC_ADD_FETCH),
    CC_BUILTIN_SYNC_SIZES("__sync_sub_and_fetch",
                          cc::CC_BUILTIN_ATOMIC_SUB_FETCH),
    CC_BUILTIN_SYNC_SIZES("__sync_and_and_fetch",
                          cc::CC_BUILTIN_ATOMIC_AND_FETCH),
    CC_BUILTIN_SYNC_SIZES("__sync_or_and_fetch",
                          cc::CC_BUILTIN_ATOMIC_OR_FETCH),
    CC_BUILTIN_SYNC_SIZES("__sync_xor_and_fetch",
                          cc::CC_BUILTIN_ATOMIC_XOR_FETCH),
    CC_BUILTIN_SYNC_SIZES("__sync_fetch_and_nand",
                          cc::CC_BUILTIN_ATOMIC_FETCH_NAND),
    CC_BUILTIN_SYNC_SIZES("__sync_nand_and_fetch",
                          cc::CC_BUILTIN_ATOMIC_NAND_FETCH),
    CC_BUILTIN_SYNC_SIZES("__sync_lock_test_and_set",
                          cc::CC_BUILTIN_ATOMIC_EXCHANGE_N),
    CC_BUILTIN_SYNC_SIZES("__sync_val_compare_and_swap",
                          cc::CC_BUILTIN_SYNC_VAL_CAS),
    CC_BUILTIN_SYNC_SIZES("__sync_bool_compare_and_swap",
                          cc::CC_BUILTIN_SYNC_BOOL_CAS),
    CC_BUILTIN_SYNC_SIZES("__sync_lock_release",
                          cc::CC_BUILTIN_SYNC_LOCK_RELEASE),
    CC_BUILTIN_SYNC_SIZES("__sync_swap", cc::CC_BUILTIN_ATOMIC_EXCHANGE_N),
#undef CC_BUILTIN_SYNC_SIZES
    {"__sync_swap", cc::CC_BUILTIN_ATOMIC_EXCHANGE_N, 0, "s."},
    /* C11 _Atomic builtins (stdatomic.h): the __atomic_* forms, orders explicit */
    {"__c11_atomic_load", cc::CC_BUILTIN_ATOMIC_LOAD_N, 0, "v."},
    {"__c11_atomic_store", cc::CC_BUILTIN_ATOMIC_STORE_N, 0, "v."},
    {"__c11_atomic_exchange", cc::CC_BUILTIN_ATOMIC_EXCHANGE_N, 0, "v."},
    {"__c11_atomic_fetch_add", cc::CC_BUILTIN_ATOMIC_FETCH_ADD, 0, "v."},
    {"__c11_atomic_fetch_sub", cc::CC_BUILTIN_ATOMIC_FETCH_SUB, 0, "v."},
    {"__c11_atomic_fetch_and", cc::CC_BUILTIN_ATOMIC_FETCH_AND, 0, "v."},
    {"__c11_atomic_fetch_or", cc::CC_BUILTIN_ATOMIC_FETCH_OR, 0, "v."},
    {"__c11_atomic_fetch_xor", cc::CC_BUILTIN_ATOMIC_FETCH_XOR, 0, "v."},
    {"__c11_atomic_fetch_nand", cc::CC_BUILTIN_ATOMIC_FETCH_NAND, 0, "v."},
    {"__c11_atomic_fetch_max", cc::CC_BUILTIN_ATOMIC_FETCH_MAX, 0, "v."},
    {"__c11_atomic_fetch_min", cc::CC_BUILTIN_ATOMIC_FETCH_MIN, 0, "v."},
    /* (p, expected, desired, success, failure): __atomic_compare_exchange_n with weak inserted ("vc") */
    {"__c11_atomic_compare_exchange_strong", cc::CC_BUILTIN_ATOMIC_CMPXCHG_N, 0,
     "vc"},
    {"__c11_atomic_compare_exchange_weak", cc::CC_BUILTIN_ATOMIC_CMPXCHG_N, 0,
     "vc"},
    {"__c11_atomic_is_lock_free", cc::CC_BUILTIN_ATOMIC_LOCK_FREE, 1, "bz"},
    {"__c11_atomic_init", cc::CC_BUILTIN_ATOMIC_STORE_N, 0, "s."},
    {"__c11_atomic_thread_fence", cc::CC_BUILTIN_ATOMIC_THREAD_FENCE, 0, "vi"},
    {"__c11_atomic_signal_fence", cc::CC_BUILTIN_ATOMIC_SIGNAL_FENCE, 0, "vi"},
    {"__atomic_thread_fence", cc::CC_BUILTIN_ATOMIC_THREAD_FENCE, 0, "vi"},
    {"__atomic_signal_fence", cc::CC_BUILTIN_ATOMIC_SIGNAL_FENCE, 0, "vi"},
    {"__atomic_always_lock_free", cc::CC_BUILTIN_ATOMIC_LOCK_FREE, 1, "bzP"},
    {"__atomic_is_lock_free", cc::CC_BUILTIN_ATOMIC_LOCK_FREE, 1, "bzP"},
    /* library functions */
    {"__builtin_memcpy", cc::CC_BUILTIN_LIBRARY,
     (cc::CC_LIBRARY_KIND_MEMCPY << 1) | 0, "ppPz"},
    {"__builtin_memmove", cc::CC_BUILTIN_LIBRARY,
     (cc::CC_LIBRARY_KIND_MEMMOVE << 1) | 0, "ppPz"},
    {"__builtin_memset", cc::CC_BUILTIN_LIBRARY,
     (cc::CC_LIBRARY_KIND_MEMSET << 1) | 0, "ppiz"},
    {"__builtin_memcmp", cc::CC_BUILTIN_LIBRARY, 0, "iPPz"},
    {"__builtin_memchr", cc::CC_BUILTIN_LIBRARY, 0, "pPiz"},
    {"__builtin_bzero", cc::CC_BUILTIN_LIBRARY, 0, "vpz"},
    {"__builtin_strcmp", cc::CC_BUILTIN_LIBRARY,
     (cc::CC_LIBRARY_KIND_STRCMP << 1) | 0, "iSS"},
    {"__builtin_strncmp", cc::CC_BUILTIN_LIBRARY, 0, "iSSz"},
    {"__builtin_strcpy", cc::CC_BUILTIN_LIBRARY, 0, "ssS"},
    {"__builtin_strncpy", cc::CC_BUILTIN_LIBRARY, 0, "ssSz"},
    {"__builtin_strcat", cc::CC_BUILTIN_LIBRARY, 0, "ssS"},
    {"__builtin_strncat", cc::CC_BUILTIN_LIBRARY, 0, "ssSz"},
    {"__builtin_strchr", cc::CC_BUILTIN_LIBRARY, 0, "sSi"},
    {"__builtin_strrchr", cc::CC_BUILTIN_LIBRARY, 0, "sSi"},
    {"__builtin_strstr", cc::CC_BUILTIN_LIBRARY, 0, "sSS"},
    {"__builtin_strnlen", cc::CC_BUILTIN_LIBRARY, 0, "zSz"},
    {"__builtin_abort", cc::CC_BUILTIN_LIBRARY, 0, "v"},
    {"__builtin_exit", cc::CC_BUILTIN_LIBRARY, 0, "vi"},
    {"__builtin_malloc", cc::CC_BUILTIN_LIBRARY, 0, "pz"},
    {"__builtin_free", cc::CC_BUILTIN_LIBRARY, 0, "vp"},
    {"__builtin_calloc", cc::CC_BUILTIN_LIBRARY, 0, "pzz"},
    {"__builtin_realloc", cc::CC_BUILTIN_LIBRARY, 0, "ppz"},
    {"__builtin_printf", cc::CC_BUILTIN_LIBRARY, 0, "iS."},
    {"__builtin_sprintf", cc::CC_BUILTIN_LIBRARY, 0, "isS."},
    {"__builtin_snprintf", cc::CC_BUILTIN_LIBRARY, 0, "iszS."},
    {"__builtin_vsnprintf", cc::CC_BUILTIN_LIBRARY, 0, "iszSV"},
    {"__builtin_vsprintf", cc::CC_BUILTIN_LIBRARY, 0, "isSV"},
    {"__builtin_puts", cc::CC_BUILTIN_LIBRARY, 0, "iS"},
    {"__builtin_abs", cc::CC_BUILTIN_LIBRARY, 1, "ii"},
    {"__builtin_labs", cc::CC_BUILTIN_LIBRARY, 1, "ll"},
    {"__builtin_llabs", cc::CC_BUILTIN_LIBRARY, 1, "ww"},
    {"__builtin_complex", cc::CC_BUILTIN_COMPLEX, 1, "i."},
    {"__builtin_conj", cc::CC_BUILTIN_CONJ, 0, "d."},
    {"__builtin_conjf", cc::CC_BUILTIN_CONJ, 0, "f."},
    {"__builtin_conjl", cc::CC_BUILTIN_CONJ, 0, "D."},
    {"__builtin_creal", cc::CC_BUILTIN_CREAL, 0, "d."},
    {"__builtin_crealf", cc::CC_BUILTIN_CREAL, 0, "f."},
    {"__builtin_creall", cc::CC_BUILTIN_CREAL, 0, "D."},
    {"__builtin_cimag", cc::CC_BUILTIN_CIMAG, 0, "d."},
    {"__builtin_cimagf", cc::CC_BUILTIN_CIMAG, 0, "f."},
    {"__builtin_cimagl", cc::CC_BUILTIN_CIMAG, 0, "D."},
    {"__builtin_fabs", cc::CC_BUILTIN_LIBRARY, 1, "dd"},
    {"__builtin_fabsf", cc::CC_BUILTIN_LIBRARY, 1, "ff"},
    {"__builtin_fabsl", cc::CC_BUILTIN_LIBRARY,
     (cc::CC_LIBRARY_KIND_FABSL << 1) | 1, "DD"},
    {"__builtin_copysign", cc::CC_BUILTIN_LIBRARY, 1, "ddd"},
    {"__builtin_copysignf", cc::CC_BUILTIN_LIBRARY, 1, "fff"},
    {"__builtin_copysignl", cc::CC_BUILTIN_LIBRARY, 1, "DDD"},
    {"__builtin_pow", cc::CC_BUILTIN_LIBRARY, 1, "ddd"},
    {"__builtin_log2", cc::CC_BUILTIN_LIBRARY, 1, "dd"},
    {"__builtin_sqrt", cc::CC_BUILTIN_LIBRARY, 0, "dd"},
    {"__builtin_sqrtf", cc::CC_BUILTIN_LIBRARY, 0, "ff"},
    {"__builtin_floor", cc::CC_BUILTIN_LIBRARY, 0, "dd"},
    {"__builtin_ceil", cc::CC_BUILTIN_LIBRARY, 0, "dd"},
    {"__builtin_fmax", cc::CC_BUILTIN_LIBRARY, 0, "ddd"},
    {"__builtin_fmin", cc::CC_BUILTIN_LIBRARY, 0, "ddd"},
    {"__builtin_ldexp", cc::CC_BUILTIN_LIBRARY, 0, "ddi"},
    {"__builtin_ldexpf", cc::CC_BUILTIN_LIBRARY, 0, "ffi"},
    {"__builtin_ldexpl", cc::CC_BUILTIN_LIBRARY, 0, "DDi"},
    {"__builtin_scalbn", cc::CC_BUILTIN_LIBRARY, 0, "ddi"},
    {"__builtin_floorf", cc::CC_BUILTIN_LIBRARY, 0, "ff"},
    {"__builtin_ceilf", cc::CC_BUILTIN_LIBRARY, 0, "ff"},
    {"__builtin_trunc", cc::CC_BUILTIN_LIBRARY, 0, "dd"},
    {"__builtin_truncf", cc::CC_BUILTIN_LIBRARY, 0, "ff"},
    {"__builtin_round", cc::CC_BUILTIN_LIBRARY, 0, "dd"},
    {"__builtin_roundf", cc::CC_BUILTIN_LIBRARY, 0, "ff"},
    {"__builtin_fmaxf", cc::CC_BUILTIN_LIBRARY, 0, "fff"},
    {"__builtin_fminf", cc::CC_BUILTIN_LIBRARY, 0, "fff"},
    {"__builtin___memcpy_chk", cc::CC_BUILTIN_LIBRARY,
     cc::CC_LIBRARY_KIND_CHECKED << 1, "ppPzz"},
    {"__builtin___memmove_chk", cc::CC_BUILTIN_LIBRARY,
     cc::CC_LIBRARY_KIND_CHECKED << 1, "ppPzz"},
    {"__builtin___memset_chk", cc::CC_BUILTIN_LIBRARY,
     cc::CC_LIBRARY_KIND_CHECKED << 1, "ppizz"},
    {"__builtin___strcpy_chk", cc::CC_BUILTIN_LIBRARY,
     cc::CC_LIBRARY_KIND_CHECKED << 1, "ssSz"},
    {"__builtin___stpcpy_chk", cc::CC_BUILTIN_LIBRARY, 0, "ssSz"},
    {"__builtin___strcat_chk", cc::CC_BUILTIN_LIBRARY,
     cc::CC_LIBRARY_KIND_CHECKED << 1, "ssSz"},
    {"__builtin___strncpy_chk", cc::CC_BUILTIN_LIBRARY,
     cc::CC_LIBRARY_KIND_CHECKED << 1, "ssSzz"},
    {"__builtin___strncat_chk", cc::CC_BUILTIN_LIBRARY,
     cc::CC_LIBRARY_KIND_CHECKED << 1, "ssSzz"},
    {"__builtin___stpncpy_chk", cc::CC_BUILTIN_LIBRARY, 0, "ssSzz"},
    {"__builtin___strlcpy_chk", cc::CC_BUILTIN_LIBRARY, 0, "zsSzz"},
    {"__builtin___strlcat_chk", cc::CC_BUILTIN_LIBRARY, 0, "zsSzz"},
    {"__builtin___memccpy_chk", cc::CC_BUILTIN_LIBRARY, 0, "ppPizz"},
    {"__builtin___sprintf_chk", cc::CC_BUILTIN_LIBRARY, 0, "isizS."},
    {"__builtin___snprintf_chk", cc::CC_BUILTIN_LIBRARY, 0, "iszizS."},
    {"__builtin___vsprintf_chk", cc::CC_BUILTIN_LIBRARY, 0, "isizSV"},
    {"__builtin___vsnprintf_chk", cc::CC_BUILTIN_LIBRARY, 0, "iszizSV"},
    {"__builtin___fprintf_chk", cc::CC_BUILTIN_LIBRARY, 0, "ipiS."},
    {"__builtin___printf_chk", cc::CC_BUILTIN_LIBRARY, 0, "iiS."},
    {"__builtin___vfprintf_chk", cc::CC_BUILTIN_LIBRARY, 0, "ipiSV"},
    {"__builtin___vprintf_chk", cc::CC_BUILTIN_LIBRARY, 0, "iiSV"},
    {nullptr, 0, 0, nullptr}};

/* name of a library builtin (sym val of an AST_SYMBOL_BUILTIN) */
CC_PRIVATE const cc::Builtin *builtin_table_get(void)
{
    return cc::builtin_table;
}
const char *builtin_name_get(int64_t i)
{
    return cc::builtin_table[i].name;
}
int builtin_library_kind(int64_t i)
{
    return cc::builtin_table[i].flags >> 1;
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
    const char *n = cc::builtin_table[i].name;
    size_t len = strlen(n);
    char b[64];

    if (strncmp(n, "__builtin___", 12) || len < 16 || len - 4 >= sizeof b ||
        strcmp(n + len - 4, "_chk"))
        return -1;
    memcpy(b, "__builtin_", 10);
    memcpy(b + 10, n + 12, len - 16);
    b[len - 6] = 0;
    for (int64_t j = 0; cc::builtin_table[j].name; j++)
        if (cc::builtin_table[j].id == cc::CC_BUILTIN_LIBRARY &&
            !strcmp(cc::builtin_table[j].name, b))
            return j;
    return -1;
}

/* the prototype clang gives an implicitly declared library function name (no
 * declaration made): vcc's signature letters (*clang_enc 0, see sigtype) or
 * Builtins.def's (1); NULL: not one */
const char *builtin_library_signature(const char *name, int *clang_enc)
{
    char b[128];
    size_t n = strlen(name);

    if (n + 11 > sizeof b)
        return nullptr;
    memcpy(b, "__builtin_", 10);
    memcpy(b + 10, name, n + 1);
    for (uint32_t i = 0; cc::builtin_table[i].name; i++)
        if (cc::builtin_table[i].id == cc::CC_BUILTIN_LIBRARY &&
            !strcmp(cc::builtin_table[i].name, b)) {
            *clang_enc = 0;
            return cc::builtin_table[i].sig;
        }
    *clang_enc = 1;
    return cc::library_builtin_signature(b);
}

CC_PRIVATE cc::ast_qualified_type builtin_signature_type(cc::Context *c,
                                                         char ch)
{
    switch (ch) {
    case 'v':
        return cc::type_basic(cc::AST_TYPE_VOID);
    case 'b':
        return cc::type_basic(cc::AST_TYPE_BOOL);
    case 'C':
        return cc::type_basic(cc::AST_TYPE_UNSIGNED_CHAR);
    case 'h':
        return cc::type_basic(cc::AST_TYPE_UNSIGNED_SHORT);
    case 'i':
        return cc::type_basic(cc::AST_TYPE_INT);
    case 'u':
        return cc::type_basic(cc::AST_TYPE_UNSIGNED_INT);
    case 'l':
        return cc::type_basic(cc::AST_TYPE_LONG);
    case 'L':
        return cc::type_basic(cc::AST_TYPE_UNSIGNED_LONG);
    case 'w':
        return cc::type_basic(cc::AST_TYPE_LONG_LONG);
    case 'W':
        return cc::type_basic(cc::AST_TYPE_UNSIGNED_LONG_LONG);
    case 'z':
        return c->t_size;
    case 'd':
        return cc::type_basic(cc::AST_TYPE_DOUBLE);
    case 'f':
        return cc::type_basic(cc::AST_TYPE_FLOAT);
    case 'e':
        return cc::type_basic(cc::AST_TYPE_FLOAT16);
    case 'F':
        return cc::type_vector(c, cc::type_basic(cc::AST_TYPE_FLOAT), 16);
    case 'c':
        return cc::type_basic(cc::AST_TYPE_CHAR);
    case 'B':
        return cc::type_vector(c, cc::type_basic(cc::AST_TYPE_CHAR), 16);
    case 'I':
        return cc::type_vector(c, cc::type_basic(cc::AST_TYPE_INT), 16);
    case 'Q':
        return cc::type_vector(c, cc::type_basic(cc::AST_TYPE_LONG_LONG), 16);
    case 'E':
        return cc::type_vector(c, cc::type_basic(cc::AST_TYPE_DOUBLE), 16);
    case 'N':
        return cc::type_basic(cc::AST_TYPE_SHORT);
    case 'H':
        return cc::type_vector(c, cc::type_basic(cc::AST_TYPE_SHORT), 16);
    case 'U':
        return cc::type_vector(c, cc::type_basic(cc::AST_TYPE_UNSIGNED_CHAR),
                               16);
    case 'G':
        return cc::type_vector(c, cc::type_basic(cc::AST_TYPE_UNSIGNED_SHORT),
                               16);
    case 'D':
        return cc::type_basic(cc::AST_TYPE_LONG_DOUBLE);
    case 'x': /* _Float16 in the stencils' signatures */
        return cc::type_basic(cc::AST_TYPE_FLOAT16);
    case 'g':
        return cc::type_basic(cc::AST_TYPE_BFLOAT16);
    case 'p':
        return cc::type_pointer(c, cc::type_basic(cc::AST_TYPE_VOID));
    case 'P':
        return cc::type_pointer(
            c, AST_QUALIFIED_TYPE(cc::AST_TYPE_VOID, cc::AST_QUALIFIER_CONST));
    case 'R':
        return cc::type_pointer(
            c, cc::type_basic(cc::AST_TYPE_UNSIGNED_LONG_LONG));
    case 's':
        return cc::type_pointer(c, cc::type_basic(cc::AST_TYPE_CHAR));
    case 'S':
        return cc::type_pointer(
            c, AST_QUALIFIED_TYPE(cc::AST_TYPE_CHAR, cc::AST_QUALIFIER_CONST));
    case 'M': /* x86-64: __builtin_ms_va_list, a char * (as Darwin's va_list: the emitter takes the operand's address) */
        return cc::type_pointer(c, cc::type_basic(cc::AST_TYPE_CHAR));
    case 'V': /* a parameter: x86-64's array type is adjusted to the element pointer */
        return AST_TYPE_KIND(c, c->t_valist) == cc::AST_TYPE_ARRAY
                   ? cc::type_pointer(c, AST_TYPE(c, c->t_valist)->base)
                   : c->t_valist;
    default:
        abort();
    }
}

/* the next type of a signature: a letter; a vector of 8, 16, 32 or 64 bytes
   as '3', '4', '5' or '6' and its element's letter; '*' or '^' (a pointer to
   const) before the pointed-to type */
CC_PRIVATE cc::ast_qualified_type builtin_signature_next(cc::Context *c,
                                                         const char **s)
{
    char ch = *(*s)++;

    if (ch == '*')
        return cc::type_pointer(c, cc::builtin_signature_next(c, s));
    if (ch == '^')
        return cc::type_pointer(
            c, cc::type_qualify(c, cc::builtin_signature_next(c, s),
                                cc::AST_QUALIFIER_CONST));
    if (ch >= '3' && ch <= '6')
        return cc::type_vector(c, cc::builtin_signature_next(c, s),
                               1u << (ch - '0'));
    return cc::builtin_signature_type(c, ch);
}

/* the function type of a signature in vcc's letters (sigtype) */
CC_PRIVATE cc::ast_qualified_type
builtin_signature_function_type(cc::Context *c, const char *sig)
{
    cc::ast_qualified_type par[16];
    uint32_t n = 0;
    int fl = 0;

    const char *s = sig;
    cc::ast_qualified_type result = cc::builtin_signature_next(c, &s);
    while (*s) {
        if (*s == '.') {
            fl |= cc::AST_TYPE_FLAG_VARIADIC;
            break;
        }
        par[n++] = cc::builtin_signature_next(c, &s);
    }
    return cc::type_function(c, result, par, n, fl);
}

CC_PRIVATE cc::ast_qualified_type builtin_type(cc::Context *c,
                                               const cc::Builtin *b)
{
    return cc::builtin_signature_function_type(c, b->sig);
}

/* ---------------- expressions: builtins ---------------- */

static uint32_t *builtin_directory[CC_DIRECTORY_COUNT];

/*
 * The stencils' entries are together in the table, in their rows' order: the
 * __builtin_ia32_ ones first, sorted by name, then the generic ones.  Their
 * names are not interned (nearly 2000 of them, in every C translation unit's
 * start): cc_builtin_lookup searches them by name.
 */
enum {
    CC_STENCIL_COUNT = 0
#define X86_STENCIL(name, signature) +1
#include "frontend/x86-stencil-names.inc"
#undef X86_STENCIL
};

/* the first one's index and how many are __builtin_ia32_ ones; set by
   cc_builtin_table_init */
static uint32_t stencil_first, stencil_sorted;

static const cc::Builtin *builtin_stencil_first(void)
{
    cc::builtin_table_init(); /* (C++ reaches here without a C parse) */
    return cc::builtin_table + cc::stencil_first;
}

CC_PRIVATE uint32_t builtin_stencil_row(const cc::Builtin *b)
{
    return static_cast<uint32_t>(b - cc::builtin_stencil_first());
}

CC_PRIVATE const cc::Builtin *builtin_stencil_named(const char *name)
{
    for (const cc::Builtin *b = cc::builtin_stencil_first();
         b->id == cc::CC_BUILTIN_X86_STENCIL; b++)
        if (!strcmp(b->name, name))
            return b;
    return nullptr;
}

/* __has_builtin for the names the front end implements (the pp asks through pp_builtin_known) */
static int builtin_is_known(const char *n)
{
    /* The target snapshots answer these architecture-specific queries. */
    if (!strncmp(n, "__builtin_ms_va_", 16) ||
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
                   cc::CC_BUILTIN_IS_CONSTANT_EVALUATED; /* clang: C++ only */
    return cc::library_builtin_is_known(n);
}

__attribute__((constructor)) static void builtin_hook_register(void)
{
    pp::builtin_known = cc::builtin_is_known;
}

CC_PRIVATE void builtin_table_init(void)
{
    static bool done;

    if (__atomic_load_n(&done, __ATOMIC_ACQUIRE))
        return;
    /* the table is shared by all TUs; building it twice is harmless */
    for (uint32_t i = 0; cc::builtin_table[i].name; i++) {
        if (cc::builtin_table[i].id == cc::CC_BUILTIN_X86_STENCIL) {
            uint32_t sorted = cc::CC_STENCIL_COUNT;
            while (sorted && strncmp(cc::builtin_table[i + sorted - 1].name,
                                     "__builtin_ia32_", 15))
                sorted--;
            cc::stencil_first = i;
            cc::stencil_sorted = sorted;
            i += cc::CC_STENCIL_COUNT - 1;
            continue;
        }
        size_t l = strlen(cc::builtin_table[i].name);
        char *s = static_cast<char *>(malloc(l + 17));
        uint32_t id;

        memcpy(s, cc::builtin_table[i].name, l);
        memset(s + l, 0, 17);
        id = common::intern_copy(s, l);
        if (!cc::builtin_directory[id >> CC_DIRECTORY_BITS]) {
            uint32_t *pg = static_cast<uint32_t *>(
                calloc(CC_DIRECTORY_PAGE, sizeof(uint32_t)));

            cc::builtin_directory[id >> CC_DIRECTORY_BITS] = pg;
        }
        cc::builtin_directory[id >> CC_DIRECTORY_BITS]
                             [id & (CC_DIRECTORY_PAGE - 1)] = i + 1;
        free(s);
    }
    __atomic_store_n(&done, true, __ATOMIC_RELEASE);
}

/* the stencil entry of an identifier that is a __builtin_ia32_ name */
static const cc::Builtin *builtin_stencil_search(uint32_t id)
{
    /* (not terminated) */
    const char *name = cc::identifier_string(id);
    size_t length = static_cast<size_t>(cc::identifier_length(id));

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
    uint32_t i;
    if (pg) {
        i = pg[id & (CC_DIRECTORY_PAGE - 1)];
    } else {
        i = 0;
    }

    if (i)
        return &cc::builtin_table[i - 1];
    return cc::builtin_stencil_search(id);
}

#include "frontend/c/builtin-stubs.inc"

/* Search only when a call failed the normal builtin and library lookup. */
CC_PRIVATE bool builtin_stub_known(cc::Context *c, uint32_t id)
{
    static const char prefix[] = "__builtin_";
    const char *name = cc::identifier_string(id);
    size_t length = static_cast<size_t>(cc::identifier_length(id));
    size_t skip = sizeof prefix - 1;
    unsigned target = CC_X86_64(c) ? 2u
                      : (c->o->target == pp::PP_LINUX_AARCH64 ||
                         c->o->target == pp::PP_DARWIN)
                          ? 1u
                          : 0u;
    if (!target || length <= skip || memcmp(name, prefix, skip))
        return false;
    name += skip;
    length -= skip;

    size_t low = 0, high = sizeof cc_builtin_stub_offsets /
                           sizeof cc_builtin_stub_offsets[0];
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        uint32_t offset = cc_builtin_stub_offsets[middle];
        const char *candidate = cc_builtin_stub_names + (offset >> 2);
        int order = strncmp(name, candidate, length);
        if (!order) {
            if (!candidate[length])
                return (offset & target) != 0;
            order = -1;
        }
        if (order < 0)
            high = middle;
        else
            low = middle + 1;
    }
    return false;
}

bool eval(cc::Context *c, uint32_t n, cc::Value *v)
{
    return cc::constant_eval(c, n, v);
}
bool cc_is_signed(cc::Context *c, cc::ast_qualified_type t)
{
    return cc::type_is_signed(c, t);
}

} // namespace cc
