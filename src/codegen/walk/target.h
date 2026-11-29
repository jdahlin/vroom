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
    static constexpr auto unary = &WALK_LOWER(un);
    static constexpr auto binary = &WALK_LOWER(bin);
    static constexpr auto temporary_register = &WALK_LOWER(treg);
    static constexpr auto move = &WALK_LOWER(mov);
    /* walker functions not yet templates */
    static constexpr auto value_to_register = &walk_value_to_register;
    static constexpr auto value_free = &walk_value_free;
};
#endif
