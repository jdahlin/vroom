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
    static constexpr auto un = &WALK_LOWER(un);
    static constexpr auto bin = &WALK_LOWER(bin);
    static constexpr auto treg = &WALK_LOWER(treg);
    static constexpr auto mov = &WALK_LOWER(mov);
    static constexpr auto nfree = &WALK_LOWER(nfree);
    static constexpr auto ext = &WALK_LOWER(ext);
    static constexpr auto smulhi = &WALK_LOWER(smulhi);
    static constexpr auto umulhi = &WALK_LOWER(umulhi);
    static constexpr auto tkeep = &WALK_LOWER(tkeep);
    static constexpr auto cmp = &WALK_LOWER(cmp);
    static constexpr auto cmpbr = &WALK_LOWER(cmpbr);
    static constexpr auto laddr = &WALK_LOWER(laddr);
    static constexpr auto load = &WALK_LOWER(load);
    static constexpr auto jump = &WALK_LOWER(jump);
    static constexpr auto toreg = &WALK_LOWER(toreg);
    static constexpr auto tfree = &WALK_LOWER(tfree);
    static constexpr auto ret = &WALK_LOWER(ret);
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
