/*
 * The walker's target as a type (doc/PLAN-walker-template.md): what a walker
 * template calls through its `Target` parameter.  Included by walk.h, once per
 * instantiation (guarded once per
 * instantiation): WALK_LOWER(walk_target) is
 * x64_walk_target in the first and virbuild_walk_target in the VIR one.
 *
 * It holds the lowering operations and, while the walker's files move to
 * templates one at a time, the walker functions a template calls that are
 * still compiled twice by prefix.h.
 */
#if (defined(WALK_PREFIX) && !defined(VCC_CODEGEN_WALK_TARGET_VIR)) ||         \
    (!defined(WALK_PREFIX) && !defined(VCC_CODEGEN_WALK_TARGET_X64))
#ifdef WALK_PREFIX
#define VCC_CODEGEN_WALK_TARGET_VIR
#else
#define VCC_CODEGEN_WALK_TARGET_X64
#endif
struct WALK_LOWER(walk_target) {
    /* lowering operations */
    static constexpr auto op_un = &WALK_LOWER(un);
    static constexpr auto op_bin = &WALK_LOWER(bin);
    static constexpr auto op_treg = &WALK_LOWER(treg);
    static constexpr auto op_mov = &WALK_LOWER(mov);
    static constexpr auto op_nfree = &WALK_LOWER(nfree);
    static constexpr auto op_ext = &WALK_LOWER(ext);
    static constexpr auto op_smulhi = &WALK_LOWER(smulhi);
    static constexpr auto op_umulhi = &WALK_LOWER(umulhi);
    static constexpr auto op_tkeep = &WALK_LOWER(tkeep);
    static constexpr auto op_cmp = &WALK_LOWER(cmp);
    static constexpr auto op_cmpbr = &WALK_LOWER(cmpbr);
    static constexpr auto op_laddr = &WALK_LOWER(laddr);
    static constexpr auto op_load = &WALK_LOWER(load);
    static constexpr auto op_jump = &WALK_LOWER(jump);
    static constexpr auto op_toreg = &WALK_LOWER(toreg);
    static constexpr auto op_tfree = &WALK_LOWER(tfree);
    static constexpr auto op_ret = &WALK_LOWER(ret);
    static constexpr auto op_alloca = &WALK_LOWER(alloca);
    static constexpr auto op_asm = &WALK_LOWER(asm);
    static constexpr auto op_atomic = &WALK_LOWER(atomic);
    static constexpr auto op_barrier = &WALK_LOWER(barrier);
    static constexpr auto op_begin = &WALK_LOWER(begin);
    static constexpr auto op_bigbin = &WALK_LOWER(bigbin);
    static constexpr auto op_bigcmp = &WALK_LOWER(bigcmp);
    static constexpr auto op_bigconst = &WALK_LOWER(bigconst);
    static constexpr auto op_bigcvt = &WALK_LOWER(bigcvt);
    static constexpr auto op_bitop = &WALK_LOWER(bitop);
    static constexpr auto op_brz = &WALK_LOWER(brz);
    static constexpr auto op_byref = &WALK_LOWER(byref);
    static constexpr auto op_call = &WALK_LOWER(call);
    static constexpr auto op_classify = &WALK_LOWER(classify);
    static constexpr auto op_copy = &WALK_LOWER(copy);
    static constexpr auto op_cvt = &WALK_LOWER(cvt);
    static constexpr auto op_dbgrow = &WALK_LOWER(dbgrow);
    static constexpr auto op_ecx_free = &WALK_LOWER(ecx_free);
    static constexpr auto op_eh_pads = &WALK_LOWER(eh_pads);
    static constexpr auto op_fbin = &WALK_LOWER(fbin);
    static constexpr auto op_fbits = &WALK_LOWER(fbits);
    static constexpr auto op_fcmp = &WALK_LOWER(fcmp);
    static constexpr auto op_fconst = &WALK_LOWER(fconst);
    static constexpr auto op_finish = &WALK_LOWER(finish);
    static constexpr auto op_fneg = &WALK_LOWER(fneg);
    static constexpr auto op_frame = &WALK_LOWER(frame);
    static constexpr auto op_fsqrt = &WALK_LOWER(fsqrt);
    static constexpr auto op_ftreg = &WALK_LOWER(ftreg);
    static constexpr auto op_i128mem = &WALK_LOWER(i128mem);
    static constexpr auto op_jumpr = &WALK_LOWER(jumpr);
    static constexpr auto op_label = &WALK_LOWER(label);
    static constexpr auto op_ldmem = &WALK_LOWER(ldmem);
    static constexpr auto op_local = &WALK_LOWER(local);
    static constexpr auto op_locals_begin = &WALK_LOWER(locals_begin);
    static constexpr auto op_longjmp = &WALK_LOWER(longjmp);
    static constexpr auto op_named = &WALK_LOWER(named);
    static constexpr auto op_nffree = &WALK_LOWER(nffree);
    static constexpr auto op_params = &WALK_LOWER(params);
    static constexpr auto op_pcmpstr = &WALK_LOWER(pcmpstr);
    static constexpr auto op_prefetch = &WALK_LOWER(prefetch);
    static constexpr auto op_retrec = &WALK_LOWER(retrec);
    static constexpr auto op_root4 = &WALK_LOWER(root4);
    static constexpr auto op_setjmp = &WALK_LOWER(setjmp);
    static constexpr auto op_slot = &WALK_LOWER(slot);
    static constexpr auto op_spget = &WALK_LOWER(spget);
    static constexpr auto op_spset = &WALK_LOWER(spset);
    static constexpr auto op_store = &WALK_LOWER(store);
    static constexpr auto op_switch_bitset = &WALK_LOWER(switch_bitset);
    static constexpr auto op_switch_table = &WALK_LOWER(switch_table);
    static constexpr auto op_tail_return = &WALK_LOWER(tail_return);
    static constexpr auto op_tlsaddr = &WALK_LOWER(tlsaddr);
    static constexpr auto op_trap = &WALK_LOWER(trap);
#ifdef WALK_PREFIX
    static constexpr auto op_undecl = &WALK_LOWER(undecl);
#endif
    static constexpr auto op_va_arg = &WALK_LOWER(va_arg);
    static constexpr auto op_va_start = &WALK_LOWER(va_start);
    static constexpr auto op_vector_operation = &WALK_LOWER(vector_operation);
    static constexpr auto op_vector_shuffle = &WALK_LOWER(vector_shuffle);
    static constexpr auto op_wbin = &WALK_LOWER(wbin);
    static constexpr auto op_wbitint = &WALK_LOWER(wbitint);
    static constexpr auto op_wcmp = &WALK_LOWER(wcmp);
    static constexpr auto op_wconst = &WALK_LOWER(wconst);
    static constexpr auto op_wcvt = &WALK_LOWER(wcvt);
    static constexpr auto op_wun = &WALK_LOWER(wun);
    static constexpr auto op_x86_instruction = &WALK_LOWER(x86_instruction);
    static constexpr auto op_zero = &WALK_LOWER(zero);
    /* walker functions not yet templates */
    static constexpr auto value_to_register = &walk_value_to_register;
    static constexpr auto value_free = &walk_value_free;
    static constexpr auto value_emit = &walk_value_emit;
    static constexpr auto label_new = &walk_label_new;
    static constexpr auto label_place = &walk_label_place;
    static constexpr auto lvalue_emit = &walk_lvalue_emit;
    static constexpr auto lvalue_store = &walk_lvalue_store;
    static constexpr auto type_is_signed = &walk_type_is_signed;
};
#endif
