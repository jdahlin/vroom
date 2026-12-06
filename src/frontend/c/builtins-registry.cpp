/* vcc front end: the builtin table (name, id, signature), its name directory and the library-signature decoder. A new builtin's other facts: its BI_ id in ccint.h, its row in builtin-table.c, its typing in builtin-call.c, its folding in builtin-fold.c, and its code in the three generator switches (gen_builtin in arch/a64/codegen/builtin.cpp, wk_builtin in codegen/walk/expr.c, wbuiltin in arch/wasm/codegen/wcall.cpp) */
#include <array>
#include "cc-internal.h"

namespace cc
{

/* "too few/many arguments", as clang: the caret after the arguments, the callee's name underlined */
CC_PRIVATE void builtin_arity_check(cc::Context *c, uint32_t loc, unsigned want,
                                    const cc::IdList *args)
{
    pp::diag_span r = {.b = loc, .e = pp::token_end_find(c->p, loc)};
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
    {.name = "__builtin_ia32_pblendvb128",
     .id = cc::CC_BUILTIN_X86_BLENDVB,
     .flags = 1,
     .sig = "BBBB"},
    {.name = "__builtin_elementwise_fma",
     .id = cc::CC_BUILTIN_X86_GENERIC,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_elementwise_sqrt",
     .id = cc::CC_BUILTIN_X86_GENERIC,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_elementwise_fshl",
     .id = cc::CC_BUILTIN_X86_GENERIC,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_elementwise_fshr",
     .id = cc::CC_BUILTIN_X86_GENERIC,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_elementwise_popcount",
     .id = cc::CC_BUILTIN_X86_GENERIC,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_elementwise_bitreverse",
     .id = cc::CC_BUILTIN_X86_GENERIC,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_elementwise_clzg",
     .id = cc::CC_BUILTIN_X86_GENERIC,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_elementwise_ctzg",
     .id = cc::CC_BUILTIN_X86_GENERIC,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_reduce_mul",
     .id = cc::CC_BUILTIN_X86_GENERIC,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_reduce_add",
     .id = cc::CC_BUILTIN_REDUCE_ADD,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_reduce_max",
     .id = cc::CC_BUILTIN_REDUCE_MAX,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_reduce_min",
     .id = cc::CC_BUILTIN_REDUCE_MIN,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_reduce_and",
     .id = cc::CC_BUILTIN_REDUCE_AND,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_reduce_or",
     .id = cc::CC_BUILTIN_REDUCE_OR,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_reduce_xor",
     .id = cc::CC_BUILTIN_REDUCE_XOR,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_cpu_supports",
     .id = cc::CC_BUILTIN_CPU_SUPPORTS,
     .flags = 0,
     .sig = "i."},
    {.name = "__builtin_cpu_is",
     .id = cc::CC_BUILTIN_CPU_IS,
     .flags = 0,
     .sig = "i."},
    {.name = "__builtin_cpu_init",
     .id = cc::CC_BUILTIN_CPU_INIT,
     .flags = 0,
     .sig = "v"},
    {.name = "__builtin_nondeterministic_value",
     .id = cc::CC_BUILTIN_NONDETERMINISTIC,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_nontemporal_store",
     .id = cc::CC_BUILTIN_NONTEMPORAL_STORE,
     .flags = 1,
     .sig = "v."},
    {.name = "__builtin_nontemporal_load",
     .id = cc::CC_BUILTIN_NONTEMPORAL_LOAD,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_elementwise_abs",
     .id = cc::CC_BUILTIN_ELEMENTWISE_ABS,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_elementwise_min",
     .id = cc::CC_BUILTIN_ELEMENTWISE_MIN,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_elementwise_max",
     .id = cc::CC_BUILTIN_ELEMENTWISE_MAX,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_elementwise_add_sat",
     .id = cc::CC_BUILTIN_ELEMENTWISE_ADD_SAT,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_elementwise_sub_sat",
     .id = cc::CC_BUILTIN_ELEMENTWISE_SUB_SAT,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_ia32_vec_ext_v16qi",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "cBi"},
    {.name = "__builtin_ia32_vec_ext_v4si",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "iIi"},
    {.name = "__builtin_ia32_vec_ext_v2di",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "wQi"},
    {.name = "__builtin_ia32_vec_ext_v4sf",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "fFi"},
    {.name = "__builtin_ia32_vec_set_v16qi",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "BBci"},
    {.name = "__builtin_ia32_vec_set_v4si",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "IIii"},
    {.name = "__builtin_ia32_vec_set_v2di",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "QQwi"},
    {.name = "__builtin_ia32_pshufd",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "IIi"},
    {.name = "__builtin_ia32_pshuflw",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "HHi"},
    {.name = "__builtin_ia32_pshufhw",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "HHi"},
    {.name = "__builtin_ia32_pslldqi128_byteshift",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "BBi"},
    {.name = "__builtin_ia32_psrldqi128_byteshift",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "BBi"},
    {.name = "__builtin_ia32_cvttps2dq",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "IF"},
    {.name = "__builtin_ia32_cvttpd2dq",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "IE"},
    {.name = "__builtin_ia32_undef128",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "Q"},
    {.name = "__builtin_ia32_emms",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "v"},
    {.name = "__builtin_ia32_vec_ext_v8hi",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "NHi"},
    {.name = "__builtin_ia32_vec_set_v8hi",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "HHNi"},
    {.name = "__builtin_ia32_pslldi128",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "IIi"},
    {.name = "__builtin_ia32_psllqi128",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "QQi"},
    {.name = "__builtin_ia32_psrldi128",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "IIi"},
    {.name = "__builtin_ia32_psrlqi128",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "QQi"},
    {.name = "__builtin_ia32_psrawi128",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "HHi"},
    {.name = "__builtin_ia32_psradi128",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "IIi"},
    {.name = "__builtin_ia32_shufps",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "FFFi"},
    {.name = "__builtin_ia32_maxps",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "FFF"},
    {.name = "__builtin_ia32_minps",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "FFF"},
    {.name = "__builtin_ia32_cmpnleps",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "FFF"},
    {.name = "__builtin_ia32_psllwi128",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "HHi"},
    {.name = "__builtin_ia32_psrlwi128",
     .id = cc::CC_BUILTIN_X86_SIMD,
     .flags = 1,
     .sig = "HHi"},
    {.name = "__builtin_ia32_pcmpistri128",
     .id = cc::CC_BUILTIN_X86_PCMPSTR,
     .flags = 1,
     .sig = "iBBc"},
    {.name = "__builtin_ia32_pcmpistrm128",
     .id = cc::CC_BUILTIN_X86_PCMPSTR,
     .flags = 1,
     .sig = "BBBc"},
    {.name = "__builtin_ia32_pcmpistria128",
     .id = cc::CC_BUILTIN_X86_PCMPSTR,
     .flags = 1,
     .sig = "iBBc"},
    {.name = "__builtin_ia32_pcmpistric128",
     .id = cc::CC_BUILTIN_X86_PCMPSTR,
     .flags = 1,
     .sig = "iBBc"},
    {.name = "__builtin_ia32_pcmpistrio128",
     .id = cc::CC_BUILTIN_X86_PCMPSTR,
     .flags = 1,
     .sig = "iBBc"},
    {.name = "__builtin_ia32_pcmpistris128",
     .id = cc::CC_BUILTIN_X86_PCMPSTR,
     .flags = 1,
     .sig = "iBBc"},
    {.name = "__builtin_ia32_pcmpistriz128",
     .id = cc::CC_BUILTIN_X86_PCMPSTR,
     .flags = 1,
     .sig = "iBBc"},
    {.name = "__builtin_ia32_pcmpestri128",
     .id = cc::CC_BUILTIN_X86_PCMPSTR,
     .flags = 1,
     .sig = "iBiBic"},
    {.name = "__builtin_ia32_pcmpestrm128",
     .id = cc::CC_BUILTIN_X86_PCMPSTR,
     .flags = 1,
     .sig = "BBiBic"},
    {.name = "__builtin_ia32_pcmpestria128",
     .id = cc::CC_BUILTIN_X86_PCMPSTR,
     .flags = 1,
     .sig = "iBiBic"},
    {.name = "__builtin_ia32_pcmpestric128",
     .id = cc::CC_BUILTIN_X86_PCMPSTR,
     .flags = 1,
     .sig = "iBiBic"},
    {.name = "__builtin_ia32_pcmpestrio128",
     .id = cc::CC_BUILTIN_X86_PCMPSTR,
     .flags = 1,
     .sig = "iBiBic"},
    {.name = "__builtin_ia32_pcmpestris128",
     .id = cc::CC_BUILTIN_X86_PCMPSTR,
     .flags = 1,
     .sig = "iBiBic"},
    {.name = "__builtin_ia32_pcmpestriz128",
     .id = cc::CC_BUILTIN_X86_PCMPSTR,
     .flags = 1,
     .sig = "iBiBic"},
    {.name = "__builtin_constant_p",
     .id = cc::CC_BUILTIN_CONSTANT_P,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_expect",
     .id = cc::CC_BUILTIN_EXPECT,
     .flags = 1,
     .sig = "lll"},
    {.name = "__builtin_expect_with_probability",
     .id = cc::CC_BUILTIN_EXPECT_PROB,
     .flags = 1,
     .sig = "llld"},
    {.name = "__builtin_va_start",
     .id = cc::CC_BUILTIN_VA_START,
     .flags = 0,
     .sig = "vV."},
    {.name = "__builtin_c23_va_start",
     .id = cc::CC_BUILTIN_VA_START,
     .flags = 0,
     .sig = "vV."},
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
    {.name = "__builtin_va_end",
     .id = cc::CC_BUILTIN_VA_END,
     .flags = 0,
     .sig = "vV"},
    {.name = "__builtin_va_copy",
     .id = cc::CC_BUILTIN_VA_COPY,
     .flags = 0,
     .sig = "vVV"},
    /* x86-64: the Microsoft va_list (a char *) in any function, as clang; the same nodes as the
	   target's own, told apart by the type of the va_list argument (cc_valist_is_ms) */
    {.name = "__builtin_ms_va_start",
     .id = cc::CC_BUILTIN_VA_START,
     .flags = 0,
     .sig = "vM."},
    {.name = "__builtin_ms_va_end",
     .id = cc::CC_BUILTIN_VA_END,
     .flags = 0,
     .sig = "vM"},
    {.name = "__builtin_ms_va_copy",
     .id = cc::CC_BUILTIN_VA_COPY,
     .flags = 0,
     .sig = "vMM"},
    /* x86 fences (MinGW-w64's intrin-impl.h): a full barrier, as __sync_synchronize */
    {.name = "__builtin_ia32_sfence",
     .id = cc::CC_BUILTIN_SYNC_SYNCHRONIZE,
     .flags = 0,
     .sig = "v"},
    {.name = "__builtin_ia32_lfence",
     .id = cc::CC_BUILTIN_SYNC_SYNCHRONIZE,
     .flags = 0,
     .sig = "v"},
    {.name = "__builtin_ia32_mfence",
     .id = cc::CC_BUILTIN_SYNC_SYNCHRONIZE,
     .flags = 0,
     .sig = "v"},
#define INTEGER_BUILTIN(name, id, flags, signature, fold)                      \
    {name, id, flags, signature},
#include "frontend/integer-builtins.inc"
#undef INTEGER_BUILTIN
    {.name = "__builtin_ffs",
     .id = cc::CC_BUILTIN_FFS,
     .flags = 1,
     .sig = "ii"},
    {.name = "__builtin_ffsl",
     .id = cc::CC_BUILTIN_FFSL,
     .flags = 1,
     .sig = "il"},
    {.name = "__builtin_ffsll",
     .id = cc::CC_BUILTIN_FFSLL,
     .flags = 1,
     .sig = "iw"},
    {.name = "__builtin_clzg",
     .id = cc::CC_BUILTIN_CLZG,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_ctzg",
     .id = cc::CC_BUILTIN_CTZG,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_popcountg",
     .id = cc::CC_BUILTIN_POPCOUNTG,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_unreachable",
     .id = cc::CC_BUILTIN_UNREACHABLE,
     .flags = 0,
     .sig = "v"},
    {.name = "__builtin_trap",
     .id = cc::CC_BUILTIN_TRAP,
     .flags = 0,
     .sig = "v"},
    {.name = "__builtin_debugtrap",
     .id = cc::CC_BUILTIN_DEBUGTRAP,
     .flags = 0,
     .sig = "v"},
    {.name = "__builtin_setjmp",
     .id = cc::CC_BUILTIN_SETJMP,
     .flags = 0,
     .sig = "ip"},
    {.name = "__builtin_longjmp",
     .id = cc::CC_BUILTIN_LONGJMP,
     .flags = 0,
     .sig = "vpi"},
    {.name = "__builtin_return_address",
     .id = cc::CC_BUILTIN_RETURN_ADDRESS,
     .flags = 0,
     .sig = "pu"},
    {.name = "__builtin_frame_address",
     .id = cc::CC_BUILTIN_FRAME_ADDRESS,
     .flags = 0,
     .sig = "pu"},
    {.name = "__builtin_stack_address",
     .id = cc::CC_BUILTIN_STACK_ADDRESS,
     .flags = 0,
     .sig = "p"},
    {.name = "__builtin_vcc_result_address",
     .id = cc::CC_BUILTIN_RESULT_ADDRESS,
     .flags = 0,
     .sig = "p"},
    /* the DWARF number of the register that passes exception data N to a
       landing pad: N, on x86-64 (rax, rdx) and arm64 (x0, x1) */
    {.name = "__builtin_eh_return_data_regno",
     .id = cc::CC_BUILTIN_EH_RETURN_DATA_REGNO,
     .flags = 1,
     .sig = "ii"},
    {.name = "__builtin_extract_return_addr",
     .id = cc::CC_BUILTIN_EXTRACT_RETURN_ADDRESS,
     .flags = 0,
     .sig = "pp"},
    {.name = "__builtin_add_overflow",
     .id = cc::CC_BUILTIN_ADD_OVERFLOW,
     .flags = 0,
     .sig = "b."},
    {.name = "__builtin_sub_overflow",
     .id = cc::CC_BUILTIN_SUB_OVERFLOW,
     .flags = 0,
     .sig = "b."},
    {.name = "__builtin_mul_overflow",
     .id = cc::CC_BUILTIN_MUL_OVERFLOW,
     .flags = 0,
     .sig = "b."},
    {.name = "__builtin_sadd_overflow",
     .id = cc::CC_BUILTIN_ADD_OVERFLOW,
     .flags = 0,
     .sig = "bii."},
    {.name = "__builtin_saddl_overflow",
     .id = cc::CC_BUILTIN_ADD_OVERFLOW,
     .flags = 0,
     .sig = "bll."},
    {.name = "__builtin_saddll_overflow",
     .id = cc::CC_BUILTIN_ADD_OVERFLOW,
     .flags = 0,
     .sig = "bww."},
    {.name = "__builtin_uadd_overflow",
     .id = cc::CC_BUILTIN_ADD_OVERFLOW,
     .flags = 0,
     .sig = "buu."},
    {.name = "__builtin_uaddl_overflow",
     .id = cc::CC_BUILTIN_ADD_OVERFLOW,
     .flags = 0,
     .sig = "bLL."},
    {.name = "__builtin_uaddll_overflow",
     .id = cc::CC_BUILTIN_ADD_OVERFLOW,
     .flags = 0,
     .sig = "bWW."},
    {.name = "__builtin_ssub_overflow",
     .id = cc::CC_BUILTIN_SUB_OVERFLOW,
     .flags = 0,
     .sig = "bii."},
    {.name = "__builtin_ssubl_overflow",
     .id = cc::CC_BUILTIN_SUB_OVERFLOW,
     .flags = 0,
     .sig = "bll."},
    {.name = "__builtin_ssubll_overflow",
     .id = cc::CC_BUILTIN_SUB_OVERFLOW,
     .flags = 0,
     .sig = "bww."},
    {.name = "__builtin_usub_overflow",
     .id = cc::CC_BUILTIN_SUB_OVERFLOW,
     .flags = 0,
     .sig = "buu."},
    {.name = "__builtin_usubl_overflow",
     .id = cc::CC_BUILTIN_SUB_OVERFLOW,
     .flags = 0,
     .sig = "bLL."},
    {.name = "__builtin_usubll_overflow",
     .id = cc::CC_BUILTIN_SUB_OVERFLOW,
     .flags = 0,
     .sig = "bWW."},
    {.name = "__builtin_smul_overflow",
     .id = cc::CC_BUILTIN_MUL_OVERFLOW,
     .flags = 0,
     .sig = "bii."},
    {.name = "__builtin_smull_overflow",
     .id = cc::CC_BUILTIN_MUL_OVERFLOW,
     .flags = 0,
     .sig = "bll."},
    {.name = "__builtin_smulll_overflow",
     .id = cc::CC_BUILTIN_MUL_OVERFLOW,
     .flags = 0,
     .sig = "bww."},
    {.name = "__builtin_umul_overflow",
     .id = cc::CC_BUILTIN_MUL_OVERFLOW,
     .flags = 0,
     .sig = "buu."},
    {.name = "__builtin_umull_overflow",
     .id = cc::CC_BUILTIN_MUL_OVERFLOW,
     .flags = 0,
     .sig = "bLL."},
    {.name = "__builtin_umulll_overflow",
     .id = cc::CC_BUILTIN_MUL_OVERFLOW,
     .flags = 0,
     .sig = "bWW."},
    {.name = "__builtin_addcb",
     .id = cc::CC_BUILTIN_ADDC,
     .flags = 0,
     .sig = "CCCC.",
     .body = 1},
    {.name = "__builtin_addcs",
     .id = cc::CC_BUILTIN_ADDC,
     .flags = 0,
     .sig = "hhhh.",
     .body = 1},
    {.name = "__builtin_addc",
     .id = cc::CC_BUILTIN_ADDC,
     .flags = 0,
     .sig = "uuuu.",
     .body = 1},
    {.name = "__builtin_addcl",
     .id = cc::CC_BUILTIN_ADDC,
     .flags = 0,
     .sig = "LLLL.",
     .body = 1},
    {.name = "__builtin_addcll",
     .id = cc::CC_BUILTIN_ADDC,
     .flags = 0,
     .sig = "WWWW.",
     .body = 1},
    {.name = "__builtin_subcb",
     .id = cc::CC_BUILTIN_SUBC,
     .flags = 0,
     .sig = "CCCC.",
     .body = 1},
    {.name = "__builtin_subcs",
     .id = cc::CC_BUILTIN_SUBC,
     .flags = 0,
     .sig = "hhhh.",
     .body = 1},
    {.name = "__builtin_subc",
     .id = cc::CC_BUILTIN_SUBC,
     .flags = 0,
     .sig = "uuuu.",
     .body = 1},
    {.name = "__builtin_subcl",
     .id = cc::CC_BUILTIN_SUBC,
     .flags = 0,
     .sig = "LLLL.",
     .body = 1},
    {.name = "__builtin_subcll",
     .id = cc::CC_BUILTIN_SUBC,
     .flags = 0,
     .sig = "WWWW.",
     .body = 1},
    {.name = "__builtin_object_size",
     .id = cc::CC_BUILTIN_OBJECT_SIZE,
     .flags = 0,
     .sig = "zPi"},
    {.name = "__builtin_dynamic_object_size",
     .id = cc::CC_BUILTIN_DYNAMIC_OBJECT_SIZE,
     .flags = 0,
     .sig = "zPi"},
    {.name = "__builtin_counted_by_ref",
     .id = cc::CC_BUILTIN_COUNTED_BY_REF,
     .flags = 0,
     .sig = "p."},
    {.name = "__builtin_alloca",
     .id = cc::CC_BUILTIN_ALLOCA,
     .flags = 0,
     .sig = "pz"},
    {.name = "__builtin_alloca_uninitialized",
     .id = cc::CC_BUILTIN_ALLOCA_UNINITIALIZED,
     .flags = 0,
     .sig = "pz"},
    {.name = "__builtin_prefetch",
     .id = cc::CC_BUILTIN_PREFETCH,
     .flags = 0,
     .sig = "vP."},
    {.name = "__builtin_assume_aligned",
     .id = cc::CC_BUILTIN_ASSUME_ALIGNED,
     .flags = 0,
     .sig = "pPz."},
    {.name = "__builtin_assume",
     .id = cc::CC_BUILTIN_ASSUME,
     .flags = 0,
     .sig = "vb"},
    {.name = "__builtin_assume_separate_storage",
     .id = cc::CC_BUILTIN_ASSUME_SEPARATE_STORAGE,
     .flags = 0,
     .sig = "vPP"},
    {.name = "__builtin_classify_type",
     .id = cc::CC_BUILTIN_CLASSIFY_TYPE,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_is_constant_evaluated",
     .id = cc::CC_BUILTIN_IS_CONSTANT_EVALUATED,
     .flags = 1,
     .sig = "b"},
    {.name = "__builtin_strlen",
     .id = cc::CC_BUILTIN_STRLEN,
     .flags = 1,
     .sig = "zS"},
    {.name = "__builtin_huge_val",
     .id = cc::CC_BUILTIN_HUGE_VAL,
     .flags = 1,
     .sig = "d"},
    {.name = "__builtin_huge_valf",
     .id = cc::CC_BUILTIN_HUGE_VALF,
     .flags = 1,
     .sig = "f"},
    {.name = "__builtin_huge_vall",
     .id = cc::CC_BUILTIN_HUGE_VAL,
     .flags = 1,
     .sig = "D"},
    {.name = "__builtin_inf", .id = cc::CC_BUILTIN_INF, .flags = 1, .sig = "d"},
    {.name = "__builtin_inff",
     .id = cc::CC_BUILTIN_INFF,
     .flags = 1,
     .sig = "f"},
    {.name = "__builtin_infl",
     .id = cc::CC_BUILTIN_INF,
     .flags = 1,
     .sig = "D"},
    {.name = "__builtin_nan",
     .id = cc::CC_BUILTIN_NAN,
     .flags = 1,
     .sig = "dS"},
    {.name = "__builtin_nanf",
     .id = cc::CC_BUILTIN_NANF,
     .flags = 1,
     .sig = "fS"},
    {.name = "__builtin_nanl",
     .id = cc::CC_BUILTIN_NAN,
     .flags = 1,
     .sig = "DS"},
    {.name = "__builtin_nans",
     .id = cc::CC_BUILTIN_NANS,
     .flags = 1,
     .sig = "dS"},
    {.name = "__builtin_nansf",
     .id = cc::CC_BUILTIN_NANS,
     .flags = 1,
     .sig = "fS"},
    {.name = "__builtin_nansl",
     .id = cc::CC_BUILTIN_NANS,
     .flags = 1,
     .sig = "DS"},
    {.name = "__builtin_issignaling",
     .id = cc::CC_BUILTIN_ISSIGNALING,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_isnan",
     .id = cc::CC_BUILTIN_ISNAN,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_isinf",
     .id = cc::CC_BUILTIN_ISINF,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_isfinite",
     .id = cc::CC_BUILTIN_ISFINITE,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_signbit",
     .id = cc::CC_BUILTIN_SIGNBIT,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_fpclassify",
     .id = cc::CC_BUILTIN_FPCLASSIFY,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_isinf_sign",
     .id = cc::CC_BUILTIN_ISINF_SIGN,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_isnormal",
     .id = cc::CC_BUILTIN_ISNORMAL,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_isfpclass",
     .id = cc::CC_BUILTIN_ISFPCLASS,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_issubnormal",
     .id = cc::CC_BUILTIN_BODY,
     .flags = 1,
     .sig = "i.",
     .body = 1},
    {.name = "__builtin_iszero",
     .id = cc::CC_BUILTIN_BODY,
     .flags = 1,
     .sig = "i.",
     .body = 1},
    {.name = "__builtin_isgreater",
     .id = cc::CC_BUILTIN_ISGREATER,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_isgreaterequal",
     .id = cc::CC_BUILTIN_ISGREATEREQUAL,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_isless",
     .id = cc::CC_BUILTIN_ISLESS,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_islessequal",
     .id = cc::CC_BUILTIN_ISLESSEQUAL,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_islessgreater",
     .id = cc::CC_BUILTIN_ISLESSGREATER,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_isunordered",
     .id = cc::CC_BUILTIN_ISUNORDERED,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_arm_rsr64",
     .id = cc::CC_BUILTIN_ARM_RSR,
     .flags = 0,
     .sig = "WS"},
    /* the thread pointer: %fs:0 on x86-64 Linux, TPIDR_EL0 on arm64 Linux
       (thread_pointer_body_build) */
    {.name = "__builtin_thread_pointer",
     .id = cc::CC_BUILTIN_THREAD_POINTER,
     .flags = 0,
     .sig = "p"},
    {.name = "__builtin_flt_rounds",
     .id = cc::CC_BUILTIN_FLT_ROUNDS,
     .flags = 0,
     .sig = "i"},
    {.name = "__builtin_os_log_format",
     .id = cc::CC_BUILTIN_OS_LOG_FORMAT,
     .flags = 0,
     .sig = "ppS."},
    {.name = "__builtin_os_log_format_buffer_size",
     .id = cc::CC_BUILTIN_OS_LOG_SIZE,
     .flags = 0,
     .sig = "zS."},
    /* ACLE (arm_acle.h): hints and barriers */
    {.name = "__builtin_arm_nop",
     .id = cc::CC_BUILTIN_ARM_NOP,
     .flags = 0,
     .sig = "v"},
    {.name = "__builtin_arm_yield",
     .id = cc::CC_BUILTIN_ARM_YIELD,
     .flags = 0,
     .sig = "v"},
    {.name = "__builtin_arm_wfe",
     .id = cc::CC_BUILTIN_ARM_WFE,
     .flags = 0,
     .sig = "v"},
    {.name = "__builtin_arm_wfi",
     .id = cc::CC_BUILTIN_ARM_WFI,
     .flags = 0,
     .sig = "v"},
    {.name = "__builtin_arm_sev",
     .id = cc::CC_BUILTIN_ARM_SEV,
     .flags = 0,
     .sig = "v"},
    {.name = "__builtin_arm_sevl",
     .id = cc::CC_BUILTIN_ARM_SEVL,
     .flags = 0,
     .sig = "v"},
    {.name = "__builtin_arm_clrex",
     .id = cc::CC_BUILTIN_ARM_CLREX,
     .flags = 0,
     .sig = "v"},
    {.name = "__builtin_arm_isb",
     .id = cc::CC_BUILTIN_ARM_ISB,
     .flags = 0,
     .sig = "vu"},
    {.name = "__builtin_arm_dmb",
     .id = cc::CC_BUILTIN_ARM_DMB,
     .flags = 0,
     .sig = "vu"},
    {.name = "__builtin_arm_dsb",
     .id = cc::CC_BUILTIN_ARM_DSB,
     .flags = 0,
     .sig = "vu"},
    {.name = "__builtin_arm_trap",
     .id = cc::CC_BUILTIN_ARM_TRAP,
     .flags = 0,
     .sig = "vu"},
    {.name = "__atomic_load_n",
     .id = cc::CC_BUILTIN_ATOMIC_LOAD_N,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_store_n",
     .id = cc::CC_BUILTIN_ATOMIC_STORE_N,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_exchange_n",
     .id = cc::CC_BUILTIN_ATOMIC_EXCHANGE_N,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_compare_exchange_n",
     .id = cc::CC_BUILTIN_ATOMIC_CMPXCHG_N,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_load",
     .id = cc::CC_BUILTIN_ATOMIC_LOAD,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_store",
     .id = cc::CC_BUILTIN_ATOMIC_STORE,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_exchange",
     .id = cc::CC_BUILTIN_ATOMIC_EXCHANGE,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_compare_exchange",
     .id = cc::CC_BUILTIN_ATOMIC_CMPXCHG,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_fetch_add",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_ADD,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_fetch_sub",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_SUB,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_fetch_and",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_AND,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_fetch_or",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_OR,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_fetch_xor",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_XOR,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_add_fetch",
     .id = cc::CC_BUILTIN_ATOMIC_ADD_FETCH,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_sub_fetch",
     .id = cc::CC_BUILTIN_ATOMIC_SUB_FETCH,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_and_fetch",
     .id = cc::CC_BUILTIN_ATOMIC_AND_FETCH,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_or_fetch",
     .id = cc::CC_BUILTIN_ATOMIC_OR_FETCH,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_xor_fetch",
     .id = cc::CC_BUILTIN_ATOMIC_XOR_FETCH,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_fetch_nand",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_NAND,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_nand_fetch",
     .id = cc::CC_BUILTIN_ATOMIC_NAND_FETCH,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_fetch_max",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_MAX,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_max_fetch",
     .id = cc::CC_BUILTIN_ATOMIC_MAX_FETCH,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_fetch_min",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_MIN,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_min_fetch",
     .id = cc::CC_BUILTIN_ATOMIC_MIN_FETCH,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_test_and_set",
     .id = cc::CC_BUILTIN_ATOMIC_TEST_AND_SET,
     .flags = 0,
     .sig = "v."},
    {.name = "__atomic_clear",
     .id = cc::CC_BUILTIN_ATOMIC_CLEAR,
     .flags = 0,
     .sig = "v."},
    /* legacy __sync_*: the __atomic_* forms with seq_cst (sig "s.": cc_builtin_atomic_build appends the order) */
    {.name = "__sync_fetch_and_add",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_ADD,
     .flags = 0,
     .sig = "s."},
    {.name = "__sync_fetch_and_sub",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_SUB,
     .flags = 0,
     .sig = "s."},
    {.name = "__sync_fetch_and_and",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_AND,
     .flags = 0,
     .sig = "s."},
    {.name = "__sync_fetch_and_or",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_OR,
     .flags = 0,
     .sig = "s."},
    {.name = "__sync_fetch_and_xor",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_XOR,
     .flags = 0,
     .sig = "s."},
    {.name = "__sync_add_and_fetch",
     .id = cc::CC_BUILTIN_ATOMIC_ADD_FETCH,
     .flags = 0,
     .sig = "s."},
    {.name = "__sync_sub_and_fetch",
     .id = cc::CC_BUILTIN_ATOMIC_SUB_FETCH,
     .flags = 0,
     .sig = "s."},
    {.name = "__sync_and_and_fetch",
     .id = cc::CC_BUILTIN_ATOMIC_AND_FETCH,
     .flags = 0,
     .sig = "s."},
    {.name = "__sync_or_and_fetch",
     .id = cc::CC_BUILTIN_ATOMIC_OR_FETCH,
     .flags = 0,
     .sig = "s."},
    {.name = "__sync_xor_and_fetch",
     .id = cc::CC_BUILTIN_ATOMIC_XOR_FETCH,
     .flags = 0,
     .sig = "s."},
    {.name = "__sync_fetch_and_nand",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_NAND,
     .flags = 0,
     .sig = "s."},
    {.name = "__sync_nand_and_fetch",
     .id = cc::CC_BUILTIN_ATOMIC_NAND_FETCH,
     .flags = 0,
     .sig = "s."},
    /* int and unsigned only (clang: volatile int * / unsigned *): "si", "su" */
    {.name = "__sync_fetch_and_max",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_MAX,
     .flags = 0,
     .sig = "si"},
    {.name = "__sync_fetch_and_min",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_MIN,
     .flags = 0,
     .sig = "si"},
    {.name = "__sync_fetch_and_umax",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_MAX,
     .flags = 0,
     .sig = "su"},
    {.name = "__sync_fetch_and_umin",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_MIN,
     .flags = 0,
     .sig = "su"},
    {.name = "__sync_lock_test_and_set",
     .id = cc::CC_BUILTIN_ATOMIC_EXCHANGE_N,
     .flags = 0,
     .sig = "s."},
    {.name = "__sync_val_compare_and_swap",
     .id = cc::CC_BUILTIN_SYNC_VAL_CAS,
     .flags = 0,
     .sig = "s."},
    {.name = "__sync_bool_compare_and_swap",
     .id = cc::CC_BUILTIN_SYNC_BOOL_CAS,
     .flags = 0,
     .sig = "s."},
    {.name = "__sync_lock_release",
     .id = cc::CC_BUILTIN_SYNC_LOCK_RELEASE,
     .flags = 0,
     .sig = "s."},
    {.name = "__sync_synchronize",
     .id = cc::CC_BUILTIN_SYNC_SYNCHRONIZE,
     .flags = 0,
     .sig = "s."},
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
    {.name = "__sync_swap",
     .id = cc::CC_BUILTIN_ATOMIC_EXCHANGE_N,
     .flags = 0,
     .sig = "s."},
    /* C11 _Atomic builtins (stdatomic.h): the __atomic_* forms, orders explicit */
    {.name = "__c11_atomic_load",
     .id = cc::CC_BUILTIN_ATOMIC_LOAD_N,
     .flags = 0,
     .sig = "v."},
    {.name = "__c11_atomic_store",
     .id = cc::CC_BUILTIN_ATOMIC_STORE_N,
     .flags = 0,
     .sig = "v."},
    {.name = "__c11_atomic_exchange",
     .id = cc::CC_BUILTIN_ATOMIC_EXCHANGE_N,
     .flags = 0,
     .sig = "v."},
    {.name = "__c11_atomic_fetch_add",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_ADD,
     .flags = 0,
     .sig = "v."},
    {.name = "__c11_atomic_fetch_sub",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_SUB,
     .flags = 0,
     .sig = "v."},
    {.name = "__c11_atomic_fetch_and",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_AND,
     .flags = 0,
     .sig = "v."},
    {.name = "__c11_atomic_fetch_or",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_OR,
     .flags = 0,
     .sig = "v."},
    {.name = "__c11_atomic_fetch_xor",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_XOR,
     .flags = 0,
     .sig = "v."},
    {.name = "__c11_atomic_fetch_nand",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_NAND,
     .flags = 0,
     .sig = "v."},
    {.name = "__c11_atomic_fetch_max",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_MAX,
     .flags = 0,
     .sig = "v."},
    {.name = "__c11_atomic_fetch_min",
     .id = cc::CC_BUILTIN_ATOMIC_FETCH_MIN,
     .flags = 0,
     .sig = "v."},
    /* (p, expected, desired, success, failure): __atomic_compare_exchange_n with weak inserted ("vc") */
    {.name = "__c11_atomic_compare_exchange_strong",
     .id = cc::CC_BUILTIN_ATOMIC_CMPXCHG_N,
     .flags = 0,
     .sig = "vc"},
    {.name = "__c11_atomic_compare_exchange_weak",
     .id = cc::CC_BUILTIN_ATOMIC_CMPXCHG_N,
     .flags = 0,
     .sig = "vc"},
    {.name = "__c11_atomic_is_lock_free",
     .id = cc::CC_BUILTIN_ATOMIC_LOCK_FREE,
     .flags = 1,
     .sig = "bz"},
    {.name = "__c11_atomic_init",
     .id = cc::CC_BUILTIN_ATOMIC_STORE_N,
     .flags = 0,
     .sig = "s."},
    {.name = "__c11_atomic_thread_fence",
     .id = cc::CC_BUILTIN_ATOMIC_THREAD_FENCE,
     .flags = 0,
     .sig = "vi"},
    {.name = "__c11_atomic_signal_fence",
     .id = cc::CC_BUILTIN_ATOMIC_SIGNAL_FENCE,
     .flags = 0,
     .sig = "vi"},
    {.name = "__atomic_thread_fence",
     .id = cc::CC_BUILTIN_ATOMIC_THREAD_FENCE,
     .flags = 0,
     .sig = "vi"},
    {.name = "__atomic_signal_fence",
     .id = cc::CC_BUILTIN_ATOMIC_SIGNAL_FENCE,
     .flags = 0,
     .sig = "vi"},
    {.name = "__atomic_always_lock_free",
     .id = cc::CC_BUILTIN_ATOMIC_LOCK_FREE,
     .flags = 1,
     .sig = "bzP"},
    {.name = "__atomic_is_lock_free",
     .id = cc::CC_BUILTIN_ATOMIC_LOCK_FREE,
     .flags = 1,
     .sig = "bzP"},
    /* library functions */
    {.name = "__builtin_memcpy",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = (cc::CC_LIBRARY_KIND_MEMCPY << 1) | 0,
     .sig = "ppPz"},
    {.name = "__builtin_memmove",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = (cc::CC_LIBRARY_KIND_MEMMOVE << 1) | 0,
     .sig = "ppPz"},
    {.name = "__builtin_memset",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = (cc::CC_LIBRARY_KIND_MEMSET << 1) | 0,
     .sig = "ppiz"},
    {.name = "__builtin_memcmp",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "iPPz"},
    {.name = "__builtin_memchr",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "pPiz"},
    {.name = "__builtin_bzero",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "vpz"},
    {.name = "__builtin_strcmp",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = (cc::CC_LIBRARY_KIND_STRCMP << 1) | 0,
     .sig = "iSS"},
    {.name = "__builtin_strncmp",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "iSSz"},
    {.name = "__builtin_strcpy",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ssS"},
    {.name = "__builtin_strncpy",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ssSz"},
    {.name = "__builtin_strcat",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ssS"},
    {.name = "__builtin_strncat",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ssSz"},
    {.name = "__builtin_strchr",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "sSi"},
    {.name = "__builtin_strrchr",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "sSi"},
    {.name = "__builtin_strstr",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "sSS"},
    {.name = "__builtin_strnlen",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "zSz"},
    {.name = "__builtin_abort",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "v"},
    {.name = "__builtin_exit",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "vi"},
    {.name = "__builtin_malloc",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "pz"},
    {.name = "__builtin_free",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "vp"},
    {.name = "__builtin_calloc",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "pzz"},
    {.name = "__builtin_realloc",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ppz"},
    {.name = "__builtin_printf",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "iS."},
    {.name = "__builtin_sprintf",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "isS."},
    {.name = "__builtin_snprintf",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "iszS."},
    {.name = "__builtin_vsnprintf",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "iszSV"},
    {.name = "__builtin_vsprintf",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "isSV"},
    {.name = "__builtin_puts",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "iS"},
    {.name = "__builtin_abs",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 1,
     .sig = "ii"},
    {.name = "__builtin_labs",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 1,
     .sig = "ll"},
    {.name = "__builtin_llabs",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 1,
     .sig = "ww"},
    {.name = "__builtin_complex",
     .id = cc::CC_BUILTIN_COMPLEX,
     .flags = 1,
     .sig = "i."},
    {.name = "__builtin_conj",
     .id = cc::CC_BUILTIN_CONJ,
     .flags = 0,
     .sig = "d."},
    {.name = "__builtin_conjf",
     .id = cc::CC_BUILTIN_CONJ,
     .flags = 0,
     .sig = "f."},
    {.name = "__builtin_conjl",
     .id = cc::CC_BUILTIN_CONJ,
     .flags = 0,
     .sig = "D."},
    {.name = "__builtin_creal",
     .id = cc::CC_BUILTIN_CREAL,
     .flags = 0,
     .sig = "d."},
    {.name = "__builtin_crealf",
     .id = cc::CC_BUILTIN_CREAL,
     .flags = 0,
     .sig = "f."},
    {.name = "__builtin_creall",
     .id = cc::CC_BUILTIN_CREAL,
     .flags = 0,
     .sig = "D."},
    {.name = "__builtin_cimag",
     .id = cc::CC_BUILTIN_CIMAG,
     .flags = 0,
     .sig = "d."},
    {.name = "__builtin_cimagf",
     .id = cc::CC_BUILTIN_CIMAG,
     .flags = 0,
     .sig = "f."},
    {.name = "__builtin_cimagl",
     .id = cc::CC_BUILTIN_CIMAG,
     .flags = 0,
     .sig = "D."},
    {.name = "__builtin_fabs",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 1,
     .sig = "dd"},
    {.name = "__builtin_fabsf",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 1,
     .sig = "ff"},
    {.name = "__builtin_fabsl",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = (cc::CC_LIBRARY_KIND_FABSL << 1) | 1,
     .sig = "DD"},
    {.name = "__builtin_copysign",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 1,
     .sig = "ddd"},
    {.name = "__builtin_copysignf",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 1,
     .sig = "fff"},
    {.name = "__builtin_copysignl",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 1,
     .sig = "DDD"},
    {.name = "__builtin_pow",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 1,
     .sig = "ddd"},
    {.name = "__builtin_log2",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 1,
     .sig = "dd"},
    {.name = "__builtin_sqrt",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "dd"},
    {.name = "__builtin_sqrtf",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ff"},
    {.name = "__builtin_floor",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "dd"},
    {.name = "__builtin_ceil",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "dd"},
    {.name = "__builtin_fmax",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ddd"},
    {.name = "__builtin_fmin",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ddd"},
    {.name = "__builtin_ldexp",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ddi"},
    {.name = "__builtin_ldexpf",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ffi"},
    {.name = "__builtin_ldexpl",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "DDi"},
    {.name = "__builtin_scalbn",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ddi"},
    {.name = "__builtin_floorf",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ff"},
    {.name = "__builtin_ceilf",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ff"},
    {.name = "__builtin_trunc",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "dd"},
    {.name = "__builtin_truncf",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ff"},
    {.name = "__builtin_round",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "dd"},
    {.name = "__builtin_roundf",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ff"},
    {.name = "__builtin_fmaxf",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "fff"},
    {.name = "__builtin_fminf",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "fff"},
    {.name = "__builtin___memcpy_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = cc::CC_LIBRARY_KIND_CHECKED << 1,
     .sig = "ppPzz"},
    {.name = "__builtin___memmove_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = cc::CC_LIBRARY_KIND_CHECKED << 1,
     .sig = "ppPzz"},
    {.name = "__builtin___memset_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = cc::CC_LIBRARY_KIND_CHECKED << 1,
     .sig = "ppizz"},
    {.name = "__builtin___strcpy_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = cc::CC_LIBRARY_KIND_CHECKED << 1,
     .sig = "ssSz"},
    {.name = "__builtin___stpcpy_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ssSz"},
    {.name = "__builtin___strcat_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = cc::CC_LIBRARY_KIND_CHECKED << 1,
     .sig = "ssSz"},
    {.name = "__builtin___strncpy_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = cc::CC_LIBRARY_KIND_CHECKED << 1,
     .sig = "ssSzz"},
    {.name = "__builtin___strncat_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = cc::CC_LIBRARY_KIND_CHECKED << 1,
     .sig = "ssSzz"},
    {.name = "__builtin___stpncpy_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ssSzz"},
    {.name = "__builtin___strlcpy_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "zsSzz"},
    {.name = "__builtin___strlcat_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "zsSzz"},
    {.name = "__builtin___memccpy_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ppPizz"},
    {.name = "__builtin___sprintf_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "isizS."},
    {.name = "__builtin___snprintf_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "iszizS."},
    {.name = "__builtin___vsprintf_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "isizSV"},
    {.name = "__builtin___vsnprintf_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "iszizSV"},
    {.name = "__builtin___fprintf_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ipiS."},
    {.name = "__builtin___printf_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "iiS."},
    {.name = "__builtin___vfprintf_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "ipiSV"},
    {.name = "__builtin___vprintf_chk",
     .id = cc::CC_BUILTIN_LIBRARY,
     .flags = 0,
     .sig = "iiSV"},
    {.name = nullptr, .id = 0, .flags = 0, .sig = nullptr}};

/* name of a library builtin (sym val of an AST_SYMBOL_BUILTIN) */
CC_PRIVATE const cc::Builtin *builtin_table_get()
{
    return cc::builtin_table;
}
const char *builtin_name_get(int64_t i)
{
    return cc::builtin_table[static_cast<size_t>(i)].name;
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
        if (cc::builtin_table[j].id == cc::CC_BUILTIN_LIBRARY &&
            !strcmp(cc::builtin_table[j].name, b.data()))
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
        if (cc::builtin_table[i].id == cc::CC_BUILTIN_LIBRARY &&
            !strcmp(cc::builtin_table[i].name, b.data())) {
            *clang_enc = 0;
            return cc::builtin_table[i].sig;
        }
    *clang_enc = 1;
    return cc::library_builtin_signature(b.data());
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
        VBUG("unhandled va_list kind in a builtin signature");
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
    std::array<cc::ast_qualified_type, 16> par;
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
    return cc::type_function(c, result, par.data(), n, fl);
}

CC_PRIVATE cc::ast_qualified_type builtin_type(cc::Context *c,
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
enum {
    CC_STENCIL_COUNT = 0
#define X86_STENCIL(name, signature) +1
#include "frontend/x86-stencil-names.inc"
#undef X86_STENCIL
};

/* the first one's index and how many are __builtin_ia32_ ones; set by
   cc_builtin_table_init */
static uint32_t stencil_first, stencil_sorted;

static const cc::Builtin *builtin_stencil_first()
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

__attribute__((constructor)) static void builtin_hook_register()
{
    pp::builtin_known = cc::builtin_is_known;
}

CC_PRIVATE void builtin_table_init()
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
            auto *pg = static_cast<uint32_t *>(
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
#include "common/fail.h"

/* Search only when a call failed the normal builtin and library lookup. */
CC_PRIVATE bool builtin_stub_known(cc::Context *c, uint32_t id)
{
    static const char prefix[] = "__builtin_";
    const char *name = cc::identifier_string(id);
    auto length = static_cast<size_t>(cc::identifier_length(id));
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
