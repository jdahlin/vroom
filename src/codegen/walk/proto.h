#ifndef VCC_CODEGEN_WALK_PROTO_H
#define VCC_CODEGEN_WALK_PROTO_H
/*
 * The walker's prototypes: walk_f for x86-64's lowering, virbuild_walk_f for
 * the VIR builder, each a wrapper of the walker's template walk_f_t.
 */

VPRIV void walk_context_free(codegen_context *e);
VPRIV walk_state *walk_state_get(codegen_context *e);
VPRIV void walk_label_place(codegen_context *e, uint32_t label);
VPRIV bool walk_expression_is_constant(codegen_context *e, uint32_t n);
VPRIV int walk_condition_fold(codegen_context *e, uint32_t n);
VPRIV bool walk_branch_entry_check(cc::Context *c, uint32_t n);
VPRIV bool
walk_symbol_constant_get(codegen_context *e, uint32_t s,
                         codegen_value *v); /* s is bound to the constant *v */
VPRIV void walk_array_elements_clear(codegen_context *e,
                                     uint32_t s); /* UINT32_MAX: every array */
/* inline asm's immediates, the direct emitter's and the VIR builder's (it
   reads only e->walk_state, so the x86-64 copy serves both) */
__attribute__((unused)) VPRIV bool walk_parameter_constant_get(
    codegen_context *e, uint32_t s,
    codegen_value *v); /* a provisional constant of parameter s (wkst.pk) */
VPRIV bool walk_symbol_address_may_be_zero(
    cc::Context *c,
    codegen_value v); /* the address of a weak undefined symbol (may be 0) */
VPRIV codegen_value walk_value_convert(codegen_context *e, codegen_value v,
                                       cc::ast_qualified_type from,
                                       cc::ast_qualified_type to);
VPRIV codegen_value walk_call_inline(
    codegen_context *e, uint32_t n,
    uint32_t s); /* the call n to s, inlined (walk_call_can_inline) */
VPRIV bool walk_call_can_inline(codegen_context *e, uint32_t s, uint32_t call);
VPRIV void walk_function_emit(
    codegen_context *e,
    uint32_t
        s); /* codegen/walk/func.c: what codegen/unit-emit.cpp calls for x86-64 */
VPRIV int64_t walk_slot_temporary(
    codegen_context *e, uint64_t size,
    uint32_t align); /* a temporary: free again after the statement */
VPRIV int64_t walk_slot_permanent(codegen_context *e, uint64_t size,
                                  uint32_t align); /* for the whole function */
VPRIV int64_t walk_slot_permanent_kind(
    codegen_context *e, uint64_t size, uint32_t align,
    int kind); /* walk_slot_permanent, told to WALK_LOWER(slot) as kind (WK_SLOT_*) */
VPRIV int64_t walk_local_slot(
    codegen_context *e,
    uint32_t
        s); /* a local's slot, made on first use (a goto may reach a use first) */
VPRIV uint32_t walk_label_new(codegen_context *e);
VPRIV uint32_t walk_user_label_find(codegen_context *e, uint32_t label);
VPRIV void walk_call_slot_argument(codegen_context *e, uint32_t fn,
                                   int64_t slot);
VPRIV void walk_cleanup_call(codegen_context *e, uint32_t s);
VPRIV uint32_t walk_eh_call_node(
    codegen_context *
        e); /* what a call unwinds into: 0 none, UINT32_MAX terminate, else a cleanup node */
VPRIV codegen_value walk_value_emit(codegen_context *e, uint32_t n);
VPRIV codegen_value walk_value_from_register(int r); /* expression.cpp */
VPRIV codegen_lvalue walk_lvalue_emit(codegen_context *e, uint32_t n);
VPRIV int walk_value_to_register(codegen_context *e, codegen_value *v);
VPRIV void walk_value_free(codegen_context *e, const codegen_value *v);
VPRIV void walk_condition_emit(codegen_context *e, uint32_t n, bool jump_if,
                               uint32_t lbl);
VPRIV void walk_statement_emit(codegen_context *e, uint32_t n);
VPRIV void walk_initializer_emit(codegen_context *e, const codegen_lvalue *dst,
                                 cc::ast_qualified_type t, uint32_t init);
VPRIV void walk_bitfield_initialize(codegen_context *e, const codegen_lvalue *l,
                                    cc::ast_qualified_type t, uint32_t init);
/* a bit-field initialized */ /* an object initialized by init (0: none) */
VPRIV bool walk_type_is_wide(cc::Context *c, cc::ast_qualified_type t);
VPRIV int walk_type_size(cc::Context *c, cc::ast_qualified_type t);
VPRIV bool walk_type_is_in_memory(
    codegen_context *e,
    cc::ast_qualified_type
        t); /* values of t are held by address (records, arrays, x87 long double) */
VPRIV codegen_value walk_value_convert(codegen_context *e, codegen_value v,
                                       cc::ast_qualified_type from,
                                       cc::ast_qualified_type to);
VPRIV void walk_lvalue_store(codegen_context *e, const codegen_lvalue *l,
                             cc::ast_qualified_type t, codegen_value *v);
VPRIV codegen_value walk_lvalue_reload(
    codegen_context *e, const codegen_lvalue *l,
    cc::ast_qualified_type t); /* l's value again (a new register or address) */
VPRIV codegen_value walk_lvalue_store_memory(
    codegen_context *e, codegen_lvalue *l, cc::ast_qualified_type t,
    codegen_value v); /* v's bytes (held by address) into l: l's address */
VPRIV void codegen_constructor_entry_append(
    cc::Context *c, common::tbuf *b, uint32_t s,
    bool fini); /* arch/a64/codegen/func.cpp (shared) */
VPRIV bool walk_type_is_signed(cc::Context *c, cc::ast_qualified_type t);
VPRIV void walk_vla_sizes_evaluate(
    codegen_context *e, cc::ast_qualified_type t,
    bool pure); /* the VLA sizes in t evaluated now, into slots */
VPRIV codegen_value
walk_vla_bytes(codegen_context *e,
               cc::ast_qualified_type t); /* sizeof t (a VLA: computed) */
VPRIV void walk_vla_declare(codegen_context *e, uint32_t s,
                            bool zero); /* a VLA's storage below sp */
VPRIV void walk_lvalue_store_register(codegen_context *e,
                                      const codegen_lvalue *l,
                                      cc::ast_qualified_type t, int r);
VPRIV void walk_goto_emit(codegen_context *e, uint32_t label);
VPRIV void walk_cleanups_run(
    codegen_context *e,
    int to); /* the cleanups above depth `to` run, innermost first (not popped) */

/* ---------------- the lowering interface (layer 2) ---------------- */

/* __builtin_prefetch of the line at register r (x86-64 only): kinds 0-3 are
   the localities, WALK_PREFETCH_WRITE a write with PRFCHW */
#define WALK_PREFETCH_WRITE 4

/* what codegen/vir/ calls */
VPRIV void virbuild_walk_array_elements_clear(codegen_context *e, uint32_t s);
VPRIV void virbuild_walk_call_slot_argument(codegen_context *e, uint32_t fn,
                                            int64_t slot);
VPRIV void virbuild_walk_cleanup_call(codegen_context *e, uint32_t s);
VPRIV void virbuild_walk_context_free(codegen_context *e);
VPRIV uint32_t virbuild_walk_eh_call_node(codegen_context *e);
VPRIV void virbuild_walk_function_emit(codegen_context *e, uint32_t s);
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
