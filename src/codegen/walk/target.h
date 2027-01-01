/*
 * The walker's two targets: what a walker
 * template calls through its `Target` parameter: the VIR builder.  Included by walk.cppm.
 */
#ifndef VCC_CODEGEN_WALK_TARGET_H
#define VCC_CODEGEN_WALK_TARGET_H
namespace codegen
{
/* __builtin_flt_rounds, the call n */
CodegenValue virbuild_flt_rounds(CodegenContext *e, uint32_t n);
/* arm64's hint and barrier builtins: the instruction word */
void virbuild_hint(CodegenContext *e, uint32_t word);

struct VirbuildWalkTarget {
    static constexpr auto op_un = &virbuild_un;
    static constexpr auto op_bin = &virbuild_bin;
    static constexpr auto op_treg = &virbuild_treg;
    static constexpr auto op_mov = &virbuild_mov;
    static constexpr auto op_nfree = &virbuild_nfree;
    static constexpr auto op_ext = &virbuild_ext;
    static constexpr auto op_tkeep = &virbuild_tkeep;
    static constexpr auto op_cmp = &virbuild_cmp;
    static constexpr auto op_cmpbr = &virbuild_cmpbr;
    static constexpr auto op_laddr = &virbuild_laddr;
    static constexpr auto op_load = &virbuild_load;
    static constexpr auto op_jump = &virbuild_jump;
    static constexpr auto op_toreg = &virbuild_toreg;
    static constexpr auto op_number = &virbuild_number;
    static constexpr auto op_is_pointer = &virbuild_is_pointer;
    static constexpr auto op_tfree = &virbuild_tfree;
    static constexpr auto op_ret = &virbuild_ret;
    static constexpr auto op_alloca = &virbuild_stack_allocate;
    static constexpr auto op_asm = &virbuild_asm;
    static constexpr auto op_atomic = &virbuild_atomic;
    static constexpr auto op_barrier = &virbuild_barrier;
    static constexpr auto op_begin = &virbuild_begin;
    static constexpr auto op_bigbin = &virbuild_bigbin;
    static constexpr auto op_bigcmp = &virbuild_bigcmp;
    static constexpr auto op_bigconst = &virbuild_bigconst;
    static constexpr auto op_bigcvt = &virbuild_bigcvt;
    static constexpr auto op_bitop = &virbuild_bitop;
    static constexpr auto op_brz = &virbuild_brz;
    static constexpr auto op_byref = &virbuild_byref;
    static constexpr auto op_call = &virbuild_call;
    static constexpr auto op_classify = &virbuild_classify;
    static constexpr auto op_copy = &virbuild_copy;
    static constexpr auto op_cvt = &virbuild_cvt;
    static constexpr auto op_dbgrow = &virbuild_dbgrow;
    static constexpr auto op_ecx_free = &virbuild_ecx_free;
    static constexpr auto op_eh_pads = &virbuild_eh_pads;
    static constexpr auto op_fbin = &virbuild_fbin;
    static constexpr auto op_fbits = &virbuild_fbits;
    static constexpr auto op_product_forget = &virbuild_product_forget;
    static constexpr auto op_fcmp = &virbuild_fcmp;
    static constexpr auto op_fconst = &virbuild_fconst;
    static constexpr auto op_finish = &virbuild_finish;
    static constexpr auto op_fneg = &virbuild_fneg;
    static constexpr auto op_fabs = &virbuild_fabs;
    static constexpr auto op_frame = &virbuild_frame;
    static constexpr auto op_fsqrt = &virbuild_fsqrt;
    static constexpr auto op_is_known = &virbuild_is_known;
    static constexpr auto op_object_size = &virbuild_object_size;
    static constexpr auto op_ftreg = &virbuild_ftreg;
    static constexpr auto op_i128mem = &virbuild_i128mem;
    static constexpr auto op_jumpr = &virbuild_jumpr;
    static constexpr auto op_label = &virbuild_label;
    static constexpr auto op_ldmem = &virbuild_ldmem;
    static constexpr auto op_local = &virbuild_local;
    static constexpr auto op_locals_begin = &virbuild_locals_begin;
    static constexpr auto op_long_jump = &virbuild_long_jump;
    static constexpr auto op_named = &virbuild_named;
    static constexpr auto op_nffree = &virbuild_nffree;
    static constexpr auto op_params = &virbuild_params;
    static constexpr auto op_pcmpstr = &virbuild_pcmpstr;
    static constexpr auto op_prefetch = &virbuild_prefetch;
    static constexpr auto op_retrec = &virbuild_retrec;
    static constexpr auto op_root4 = &virbuild_root4;
    static constexpr auto op_set_jump = &virbuild_set_jump;
    static constexpr auto op_slot = &virbuild_slot;
    static constexpr auto op_slot_holds = &virbuild_slot_holds;
    static constexpr auto op_spget = &virbuild_spget;
    static constexpr auto op_spset = &virbuild_spset;
    static constexpr auto op_store = &virbuild_store;
    static constexpr auto op_switch_bitset = &virbuild_switch_bitset;
    static constexpr auto op_switch_table = &virbuild_switch_table;
    static constexpr auto op_tail_return = &virbuild_tail_return;
    static constexpr auto op_tlsaddr = &virbuild_tlsaddr;
    static constexpr auto op_trap = &virbuild_trap;
    static constexpr auto op_debugtrap = &codegen::virbuild_debugtrap;
    static constexpr auto op_flt_rounds = &codegen::virbuild_flt_rounds;
    static constexpr auto op_hint = &codegen::virbuild_hint;
    static constexpr auto op_undecl = &virbuild_undecl;
    static constexpr auto op_variadic_next = &virbuild_variadic_next;
    static constexpr auto op_variadic_start = &virbuild_variadic_start;
    static constexpr auto op_vector_operation = &virbuild_vector_operation;
    static constexpr auto op_vector_shuffle = &virbuild_vector_shuffle;
    static constexpr auto op_vector_pick = &virbuild_vector_pick;
    static constexpr auto op_vector_choice = &virbuild_vector_choice;
    static constexpr auto op_vector_convert = &virbuild_vector_convert;
    static constexpr auto op_wasm_builtin = &virbuild_wasm_builtin;
    static constexpr auto op_atomic_bits = &virbuild_atomic_bits;
    static constexpr auto op_wasm_function_test = &virbuild_wasm_function_test;
    static constexpr auto op_wbin = &virbuild_wbin;
    static constexpr auto op_wbitint = &virbuild_wbitint;
    static constexpr auto op_wcmp = &virbuild_wcmp;
    static constexpr auto op_wconst = &virbuild_wconst;
    static constexpr auto op_wcvt = &virbuild_wcvt;
    static constexpr auto op_wun = &virbuild_wun;
    static constexpr auto op_x86_instruction = &virbuild_x86_instruction;
    static constexpr auto op_zero = &virbuild_zero;
};
} // namespace codegen
#endif
