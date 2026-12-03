#ifndef VCC_CODEGEN_WALK_PROTO_H
#define VCC_CODEGEN_WALK_PROTO_H
/*
 * The walker's prototypes: walk_f for x86-64's lowering, virbuild_walk_f for
 * the VIR builder, each a wrapper of the walker's template walk_f_t.
 */

VPRIV void walk_array_elements_clear(codegen_context *e,
                                     uint32_t s); /* UINT32_MAX: every array */
/* inline asm's immediates, the direct emitter's and the VIR builder's (it
   reads only e->walk_state, so the x86-64 copy serves both) */
__attribute__((unused)) VPRIV bool walk_parameter_constant_get(
    codegen_context *e, uint32_t s,
    codegen_value *v); /* a provisional constant of parameter s (wkst.pk) */
VPRIV int64_t walk_slot_permanent(codegen_context *e, uint64_t size,
                                  uint32_t align); /* for the whole function */
/* a bit-field initialized */ /* an object initialized by init (0: none) */
VPRIV bool walk_type_is_wide(cc::Context *c, cc::ast_qualified_type t);
VPRIV bool walk_type_is_in_memory(
    codegen_context *e,
    cc::ast_qualified_type
        t); /* values of t are held by address (records, arrays, x87 long double) */
VPRIV void codegen_constructor_entry_append(
    cc::Context *c, common::tbuf *b, uint32_t s,
    bool fini); /* arch/a64/codegen/func.cpp (shared) */
VPRIV bool walk_type_is_signed(cc::Context *c, cc::ast_qualified_type t);

/* ---------------- the lowering interface (layer 2) ---------------- */

/* __builtin_prefetch of the line at register r (x86-64 only): kinds 0-3 are
   the localities, WALK_PREFETCH_WRITE a write with PRFCHW */
#define WALK_PREFETCH_WRITE 4

/* what codegen/vir/ calls */
/* arch/x64/codegen/abi-win64.cpp: an argument by the Microsoft x64 convention */
/* arch/x64/codegen/abi.cpp: a direct call's caller and callee agree on wide vectors */
VPRIV void x64_abi_features_check(codegen_context *e, uint32_t ref,
                                  const walk_argument *a, int n, bool variadic,
                                  cc::ast_qualified_type rt);
VPRIV void x64w_classify(codegen_context *e, cc::ast_qualified_type t,
                         walk_argument *a, bool unnamed);
VPRIV void virbuild_walk_array_elements_clear(codegen_context *e, uint32_t s);
VPRIV void virbuild_walk_call_slot_argument(codegen_context *e, uint32_t fn,
                                            int64_t slot);
VPRIV void virbuild_walk_cleanup_call(codegen_context *e, uint32_t s);
VPRIV void virbuild_walk_context_free(codegen_context *e);
VPRIV uint32_t virbuild_walk_eh_call_node(codegen_context *e);
VPRIV void virbuild_walk_function_emit(codegen_context *e, uint32_t s);
VPRIV uint32_t virbuild_walk_label_new(codegen_context *e);
VPRIV void virbuild_walk_initializer_emit(codegen_context *e,
                                          const codegen_lvalue *d,
                                          cc::ast_qualified_type t,
                                          uint32_t init);
VPRIV bool virbuild_walk_parameter_constant_get(codegen_context *e, uint32_t s,
                                                codegen_value *v);
VPRIV int64_t virbuild_walk_local_slot(codegen_context *e, uint32_t s);
VPRIV codegen_lvalue virbuild_walk_lvalue_emit(codegen_context *e, uint32_t n);
VPRIV codegen_value virbuild_walk_lvalue_reload(codegen_context *e,
                                                const codegen_lvalue *l,
                                                cc::ast_qualified_type t);
VPRIV void virbuild_walk_lvalue_store_register(codegen_context *e,
                                               const codegen_lvalue *l,
                                               cc::ast_qualified_type t, int r);
VPRIV int64_t virbuild_walk_slot_permanent(codegen_context *e, uint64_t size,
                                           uint32_t align);
VPRIV int64_t virbuild_walk_slot_temporary(codegen_context *e, uint64_t size,
                                           uint32_t align);
VPRIV bool virbuild_walk_type_is_in_memory(codegen_context *e,
                                           cc::ast_qualified_type t);
VPRIV bool virbuild_walk_type_is_signed(cc::Context *c,
                                        cc::ast_qualified_type t);
VPRIV int virbuild_walk_type_size(cc::Context *c, cc::ast_qualified_type t);
VPRIV uint32_t virbuild_walk_user_label_find(codegen_context *e, uint32_t l);
VPRIV codegen_value virbuild_walk_value_emit(codegen_context *e, uint32_t n);
VPRIV int virbuild_walk_value_to_register(codegen_context *e, codegen_value *v);
#endif
