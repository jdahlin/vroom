/*
 * entities.cpp: the entities of a translation unit and their declarations.
 *
 * [basic.pre]/5: "Every name that denotes an entity is introduced by a
 * declaration."  An entity has one record however often it is declared
 * ([basic.link]/1); each declaration is the syntax node that made it, in
 * the order they appeared.
 */
#include <array>
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/c-headers.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus::sema
{

constinit thread_local const SemanticAnalysis *AmbientAnalysis::current = {};

VNORETURN VCOLD void missing_active_analysis()
{
    VBUG("semantic query without an active SemanticAnalysis binding");
}

} // namespace cplusplus::sema

namespace cplusplus
{

static_assert(sizeof(sema::Class) == 4);
static_assert(sizeof(sema::Declared) == 4);
static_assert(sizeof(Optional<sema::Class>) == 4);
static_assert(sizeof(Optional<sema::Declared>) == 4);
static_assert(sizeof(sema::Base) == 4);
static_assert(sizeof(sema::Scope) == 4);

Entities::Entities()
{
    records.append(Entity());
    declarations.append(EntityDeclaration());
    slots.resize(64);
    for (Binding &slot : slots)
        slot = Binding();
}

namespace
{

uint32_t scope_hash(EntityIndex scope, uint32_t name)
{
    /* OPTIMIZATION: a multiplicative mix of the two words, its high bits */
    uint64_t key = (uint64_t{scope.index()} << 32 | name) * 0x9E3779B97F4A7C15u;
    return static_cast<uint32_t>(key >> 32 ^ key >> 13);
}

} // namespace

Optional<const Entities::Binding &> Entities::binding(EntityIndex scope,
                                                      uint32_t name) const
{
    uint32_t hashed = scope_hash(scope, name);
    const OwnedArray<Binding> *table = &slots;
    for (;;) {
        size_t mask = table->size() - 1;
        for (size_t i = hashed & mask; (*table)[i].entity; i = (i + 1) & mask)
            if ((*table)[i].scope == scope && (*table)[i].name == name)
                return (*table)[i];
        if (!inherited || table == &inherited.value())
            return {};
        table = &inherited.value();
    }
}

EntityIndex Entities::find(EntityIndex scope, uint32_t name) const
{
    if (name >= scopes_by_name.size() ||
        !(scopes_by_name[name] >> (scope.index() & 63) & 1))
        return {};
    Optional<const Binding &> b = binding(scope, name);
    if (b)
        return b.value().entity;
    return 0;
}

/* [dcl.link]/7: the first namespace-scope declaration of this C name. */
EntityIndex Entities::find_c_linkage(uint32_t name, Entity::Kind kind) const
{
    const StableArray<Entity, EntityIndex> &entries = records;
    size_t count = records.size();
    c_linkage_by_name.update(c_linkage,
                             [&](EntityIndex e) { return entries[e].name; });
    /* (the first made of them) */
    EntityIndex found = 0;
    for (uint32_t i = c_linkage_by_name.first(name); i;
         i = c_linkage_by_name.after(i)) {
        EntityIndex at = c_linkage[i - 1];
        const Entity &e = entries[at];
        if (at.index() < count && e.kind == kind &&
            (e.enclosing.is_global() ||
             entries[e.enclosing].kind == Entity::Kind::NamespaceEntity) &&
            (!found || at < found))
            found = at;
    }
    return found;
}

void Entities::give_c_linkage(EntityIndex e)
{
    if ((*this)[e].c_language_linkage)
        return;
    (*this)[e].c_language_linkage = true;
    c_linkage.append(e);
}

bool Entities::bound_by_using(EntityIndex scope, uint32_t name) const
{
    Optional<const Binding &> b = binding(scope, name);
    return b && b.value().by_using_declaration;
}

bool Entities::bound_by_using_access(EntityIndex scope, uint32_t name,
                                     Access &access) const
{
    Optional<const Binding &> b = binding(scope, name);
    if (!b || !b.value().by_using_declaration)
        return false;
    access = b.value().using_access;
    return true;
}

void Entities::grow()
{
    OwnedArray<Binding> old;
    old.resize(slots.size());
    for (size_t i = 0; i < slots.size(); i++)
        old[i] = slots[i];
    slots.resize(slots.size() * 2);
    for (Binding &slot : slots)
        slot = Binding();
    size_t mask = slots.size() - 1;
    for (const Binding &b : old) {
        if (!b.entity)
            continue;
        size_t i = scope_hash(b.scope, b.name) & mask;
        while (slots[i].entity)
            i = (i + 1) & mask;
        slots[i] = b;
    }
}

/* the entity e is what the name refers to in the scope from now on */
void Entities::bind(EntityIndex scope, uint32_t name, EntityIndex e,
                    bool by_using_declaration, Access using_access)
{
    size_t mask = slots.size() - 1;
    size_t i = scope_hash(scope, name) & mask;
    for (; slots[i].entity; i = (i + 1) & mask)
        if (slots[i].scope == scope && slots[i].name == name) {
            slots[i].entity = e;
            slots[i].by_using_declaration = by_using_declaration;
            slots[i].using_access = using_access;
            return;
        }
    if (name >= scopes_by_name.size()) {
        size_t old_size = scopes_by_name.size();
        scopes_by_name.resize(name + 1 + name / 2);
        for (size_t k = old_size; k < scopes_by_name.size(); k++)
            scopes_by_name[k] = 0;
    }
    scopes_by_name[name] |= uint64_t{1} << (scope.index() & 63);
    slots[i].scope = scope;
    slots[i].name = name;
    slots[i].entity = e;
    slots[i].by_using_declaration = by_using_declaration;
    slots[i].using_access = using_access;
    used++;
    if (used * 2 > slots.size())
        grow();
}

EntityIndex Entities::make(Entity::Kind kind, uint32_t name,
                           EntityIndex enclosing)
{
    Entity e;
    e.kind = kind;
    e.name = name;
    e.enclosing = sema::Scope(sema::indexed, enclosing);
    records.append(e);
    return EntityIndex{(records.size() - 1)};
}

void Entities::add_declaration(EntityIndex e, SyntaxRef node,
                               bool after_definition)
{
    Entity &record = (*this)[e];
    if (record.last_declaration &&
        record.last_declaration.index() < frozen_declarations) {
        /* copy the frozen chain into writable storage so frozen declarations
           stay read-only (HU1) */
        DeclarationIndex new_first, new_last;
        for (DeclarationIndex cur = record.first_declaration; cur;
             cur = declarations[cur.index()].next) {
            EntityDeclaration copy;
            copy.node = declarations[cur.index()].node;
            copy.after_definition = declarations[cur.index()].after_definition;
            const DeclarationIndex made{declarations.size()};
            declarations.append(copy);
            if (new_last)
                declarations[new_last.index()].next = made;
            else
                new_first = made;
            new_last = made;
        }
        record.first_declaration = new_first;
        record.last_declaration = new_last;
    }
    EntityDeclaration d;
    d.node = node;
    d.after_definition = after_definition;
    const DeclarationIndex index{declarations.size()};
    declarations.append(d);
    if (record.last_declaration)
        declarations[record.last_declaration.index()].next = index;
    else
        record.first_declaration = index;
    record.last_declaration = index;
    if (record.enclosing.is_global() ||
        records[record.enclosing].kind != Entity::Kind::ClassType)
        visible_changes++;
}

/* [lex.separate]/1: the headers a file includes are part of its translation
   unit.  Here what they declare is the prefix's analysis, which the unit
   takes as its own start, reading its tables where they are ([impl.clang]:
   as a precompiled preamble) */
void SemanticAnalysis::share_from(const SemanticAnalysis &base)
{
    /* every member but the unit's own objects (tree, tokens, parser,
       diagnostics, the syntax scope) and the references into a frame, which
       the boundary has none of: what a fork would carry over.  Also not
       detail_texts (the prefix keeps them alive), and member_name_counts
       and function_state, which are of a class or function being analysed */
    prefix_entities = base.prefix_entities;
    prefix_instantiations = base.prefix_instantiations;
    prefix_tokens = base.prefix_tokens;
    prefix_declared_names = base.prefix_declared_names;
    prefix_lazy = base.prefix_lazy;
    prefix_thread_locals.clone_from(base.prefix_thread_locals);
    allocation_names_answered = base.allocation_names_answered;
    type_table.share_from(base.type_table);
    entity_table.share_from(base.entity_table);
    enum_records.clone_from(base.enum_records);
    lowered_alignments.clone_from(base.lowered_alignments);
    enumerator_lists.clone_from(base.enumerator_lists);
    local_entity_ordinals.clone_from(base.local_entity_ordinals);
    closure_entities.clone_from(base.closure_entities);
    wide_variables.clone_from(base.wide_variables);
    file_asms.clone_from(base.file_asms);
    declarations.clone_from(base.declarations);
    late_undeclared_calls.clone_from(base.late_undeclared_calls);
    late_undeclared_spaces.clone_from(base.late_undeclared_spaces);
    unsupported.clone_from(base.unsupported);
    held_pending.clone_from(base.held_pending);
    declaration_refusals = base.declaration_refusals;
    unknown_scopes_pending.clone_from(base.unknown_scopes_pending);
    body_failures.clone_from(base.body_failures);
    thread_locals_declared = base.thread_locals_declared;
    target_strings.clear();
    if (base.target_strings.size())
        common::buffer_append(target_strings.get(), base.target_strings.data(),
                              base.target_strings.size());
    declared_names.clone_from(base.declared_names);
    expressions.clone_from(base.expressions);
    latest_expression_of_node.clone_from(base.latest_expression_of_node);
    semantics.share_from(base.semantics);
    definitions.clone_from(base.definitions);
    weak_static_members.clone_from(base.weak_static_members);
    class_members.clone_from(base.class_members);
    class_bases.clone_from(base.class_bases);
    class_virtual_bases.clone_from(base.class_virtual_bases);
    vbase_entries.clone_from(base.vbase_entries);
    dynamic_classes.clone_from(base.dynamic_classes);
    vtable_slots.clone_from(base.vtable_slots);
    vtable_adjustments.clone_from(base.vtable_adjustments);
    vtable_returns.clone_from(base.vtable_returns);
    vtable_return_adjustments.clone_from(base.vtable_return_adjustments);
    vtable_groups.clone_from(base.vtable_groups);
    vtable_own.clone_from(base.vtable_own);
    vtable_group_sources.clone_from(base.vtable_group_sources);
    multiversioned_functions.clone_from(base.multiversioned_functions);
    name_uses.clone_from(base.name_uses);
    specialization_names.clone_from(base.specialization_names);
    record_claims = base.record_claims;
    unnumbered_closures.clone_from(base.unnumbered_closures);
    number_closures = base.number_closures;
    constant_stop = base.constant_stop;
    evaluation_trace = base.evaluation_trace;
    function_definition_postponable = base.function_definition_postponable;
    dropped_members.clone_from(base.dropped_members);
    friend_default_functions.clone_from(base.friend_default_functions);
    recovered_errors.clone_from(base.recovered_errors);
    explicitly_instantiating = base.explicitly_instantiating;
    horizon_hidden = base.horizon_hidden;
    spelled_counts.clone_from(base.spelled_counts);
    spelled_scanned = base.spelled_scanned;
    reported_definition_errors.clone_from(base.reported_definition_errors);
    dependent_allocation_errors.clone_from(base.dependent_allocation_errors);
    declarator_template_id = base.declarator_template_id;
    specialization_declarator = base.specialization_declarator;
    specialized_member = base.specialized_member;
    nested_explicit_specialization = base.nested_explicit_specialization;
    member_partial_class = base.member_partial_class;
    c_language = base.c_language;
    linkage_without_braces = base.linkage_without_braces;
    linkage_direct_specifiers = base.linkage_direct_specifiers;
    typeid_class = base.typeid_class;
    pack_declarator = base.pack_declarator;
    template_parameter_declarator = base.template_parameter_declarator;
    parameter_specifiers = base.parameter_specifiers;
    type_id_expansion = base.type_id_expansion;
    declared_pack = base.declared_pack;
    friend_lookup_class = base.friend_lookup_class;
    new_bound_omitted = base.new_bound_omitted;
    swap_hack_class = base.swap_hack_class;
    swap_hack_name = base.swap_hack_name;
    class_definitions.clone_from(base.class_definitions);
    redeclarations.clone_from(base.redeclarations);
    using_sites.clone_from(base.using_sites);
    finishing = base.finishing;
    renamed_member_definitions.clone_from(base.renamed_member_definitions);
    renamed_by_class.clone_from(base.renamed_by_class);
    using_directive_functions.clone_from(base.using_directive_functions);
    qualified_callee_functions.clone_from(base.qualified_callee_functions);
    using_default_views.clone_from(base.using_default_views);
    callee_using_scope = base.callee_using_scope;
    callee_through_using = base.callee_through_using;
    callee_found = base.callee_found;
    several_specializations_at = base.several_specializations_at;
    several_specializations_seen = base.several_specializations_seen;
    elaborated_first.clone_from(base.elaborated_first);
    elaborated_scanned = base.elaborated_scanned;
    template_member_scope = base.template_member_scope;
    latest_use_of_token.clone_from(base.latest_use_of_token);
    block_declared.clone_from(base.block_declared);
    typeid_objects.clone_from(base.typeid_objects);
    parameter_objects.clone_from(base.parameter_objects);
    pass_object_size_seen = base.pass_object_size_seen;
    noescape_parameters = base.noescape_parameters;
    friends.clone_from(base.friends);
    using_accesses.clone_from(base.using_accesses);
    using_conversions.clone_from(base.using_conversions);
    last_function_template = base.last_function_template;
    member_friends.clone_from(base.member_friends);
    distinct_friend_template = base.distinct_friend_template;
    friend_definitions.clone_from(base.friend_definitions);
    c_linkage_definition_scopes.clone_from(base.c_linkage_definition_scopes);
    defaulted_comparison = base.defaulted_comparison;
    declared_constexpr = base.declared_constexpr;
    friends_by_entity.clone_from(base.friends_by_entity);
    friends_by_name.clone_from(base.friends_by_name);
    friends_by_granting.clone_from(base.friends_by_granting);
    declaration_hides = base.declaration_hides;
    block_types.clone_from(base.block_types);
    sole_elaborated = base.sole_elaborated;
    qualified_declarator = base.qualified_declarator;
    declarator_flags = base.declarator_flags;
    declarator_constinit = base.declarator_constinit;
    declarator_constant = base.declarator_constant;
    qualified_scope = base.qualified_scope;
    using_directives.clone_from(base.using_directives);
    using_directives_by_scope.clone_from(base.using_directives_by_scope);
    memcpy(directive_closures, base.directive_closures,
           sizeof(directive_closures));
    directive_closure_pool.clone_from(base.directive_closure_pool);
    scalar_qualifier_allowed = base.scalar_qualifier_allowed;
    dependent_members.clone_from(base.dependent_members);
    dependent_members_by_operand.clone_from(base.dependent_members_by_operand);
    dependent_written_types.clone_from(base.dependent_written_types);
    written_types_by_key.clone_from(base.written_types_by_key);
    written_bindings.clone_from(base.written_bindings);
    enable_if_terms.clone_from(base.enable_if_terms);
    enable_if_chains.clone_from(base.enable_if_chains);
    outer_parameters.clone_from(base.outer_parameters);
    variable_length_declarator = base.variable_length_declarator;
    initialized_declarator = base.initialized_declarator;
    constant_bound_declarator = base.constant_bound_declarator;
    variable_type_id = base.variable_type_id;
    matrix_row_allowed = base.matrix_row_allowed;
    variable_trait_type_id = base.variable_trait_type_id;
    placeholder_deduction = base.placeholder_deduction;
    matched_nondeduced_pattern = base.matched_nondeduced_pattern;
    evaluation_cause = base.evaluation_cause;
    evaluation_failed_body = base.evaluation_failed_body;
    template_default_arguments.clone_from(base.template_default_arguments);
    pending_defaults.clone_from(base.pending_defaults);
    member_default_parameters.clone_from(base.member_default_parameters);
    analysing_member_defaults = base.analysing_member_defaults;
    default_drains = base.default_drains;
    default_argument_function = base.default_argument_function;
    default_argument_entities_from = base.default_argument_entities_from;
    default_argument_param_scope = base.default_argument_param_scope;
    init_capture_in_default = base.init_capture_in_default;
    block_defaults_scope = base.block_defaults_scope;
    block_default_saves.clone_from(base.block_default_saves);
    inherited_defaults.clone_from(base.inherited_defaults);
    default_argument_nodes.clone_from(base.default_argument_nodes);
    default_argument_scopes.clone_from(base.default_argument_scopes);
    typeid_probing = base.typeid_probing;
    default_argument_need_ranges.clone_from(base.default_argument_need_ranges);
    default_argument_needed.clone_from(base.default_argument_needed);
    default_argument_unevaluated = base.default_argument_unevaluated;
    default_argument_substituting = base.default_argument_substituting;
    function_parameters.clone_from(base.function_parameters);
    function_empty_pack = base.function_empty_pack;
    function_cv = base.function_cv;
    function_ref = base.function_ref;
    function_explicit_object = base.function_explicit_object;
    explicit_object_pending = base.explicit_object_pending;
    explicit_object_callee = base.explicit_object_callee;
    function_exceptions = base.function_exceptions;
    exception_types.clone_from(base.exception_types);
    in_member_declarator = base.in_member_declarator;
    special_member_class = base.special_member_class;
    in_member_declaration = base.in_member_declaration;
    reanalysing_member_declarator = base.reanalysing_member_declarator;
    in_member_template_declarator = base.in_member_template_declarator;
    virtual_allowed = base.virtual_allowed;
    mutable_allowed = base.mutable_allowed;
    friend_allowed = base.friend_allowed;
    friend_declarator = base.friend_declarator;
    binary128_value_passes = base.binary128_value_passes;
    atomic_object_operand = base.atomic_object_operand;
    placeholder_allowed = base.placeholder_allowed;
    placeholder_forbidden = base.placeholder_forbidden;
    type_transformations.clone_from(base.type_transformations);
    type_transformations_by_operand.clone_from(
        base.type_transformations_by_operand);
    invented_parameter = base.invented_parameter;
    declaration_deduced = base.declaration_deduced;
    placeholder_group = base.placeholder_group;
    deducing_variable = base.deducing_variable;
    initializing_variable = base.initializing_variable;
    initialized_member = base.initialized_member;
    dmi_enclosing_function = base.dmi_enclosing_function;
    defining_bodies_class = base.defining_bodies_class;
    explicit_allowed = base.explicit_allowed;
    enable_if_allowed = base.enable_if_allowed;
    enable_if_template_allowed = base.enable_if_template_allowed;
    enable_ifs_unanalysed = base.enable_ifs_unanalysed;
    default_argument_from_end = base.default_argument_from_end;
    enable_if_deferral_allowed = base.enable_if_deferral_allowed;
    enable_ifs_deferred = base.enable_ifs_deferred;
    immediate_value_stored = base.immediate_value_stored;
    consteval_branch = base.consteval_branch;
    array_bound_context = base.array_bound_context;
    constructing_base = base.constructing_base;
    unrelated_access_context = base.unrelated_access_context;
    special_member_of_base = base.special_member_of_base;
    second_conversion = base.second_conversion;
    converting_binds = base.converting_binds;
    virt_override = base.virt_override;
    virt_final = base.virt_final;
    virt_pure = base.virt_pure;
    declared_virtuals.clone_from(base.declared_virtuals);
    using_named_members.clone_from(base.using_named_members);
    inaccessible_objects.clone_from(base.inaccessible_objects);
    lambdas.clone_from(base.lambdas);
    lambda_captures.clone_from(base.lambda_captures);
    declared_view_used = base.declared_view_used;
    member_closures.clone_from(base.member_closures);
    member_closure_captures.clone_from(base.member_closure_captures);
    closure_reuse = base.closure_reuse;
    generic_closures.clone_from(base.generic_closures);
    specializing_lambda_this = base.specializing_lambda_this;
    declarator_this = base.declarator_this;
    declarator_static_member = base.declarator_static_member;
    declaring_alias = base.declaring_alias;
    generic_closure_captures.clone_from(base.generic_closure_captures);
    pending_uses.clone_from(base.pending_uses);
    forced_odr_use = base.forced_odr_use;
    vector_builtin_kinds.clone_from(base.vector_builtin_kinds);
    call_site_depth = base.call_site_depth;
    call_site_nodes = base.call_site_nodes;
    source_location_uses = base.source_location_uses;
    defining_defaulted_member = base.defining_defaulted_member;
    needs_deferred_by = base.needs_deferred_by;
    defer_next_body_needs = base.defer_next_body_needs;
    skip_unneeded_member_body = base.skip_unneeded_member_body;
    skipped_member_body = base.skipped_member_body;
    direct_reference_binding = base.direct_reference_binding;
    new_object_made = base.new_object_made;
    deferred_needs.clone_from(base.deferred_needs);
    deferred_needs_by_needed.clone_from(base.deferred_needs_by_needed);
    member_initializer_failed = base.member_initializer_failed;
    source_location_at = base.source_location_at;
    expression_nodes.clone_from(base.expression_nodes);
    expression_node_slots.clone_from(base.expression_node_slots);
    invalid_specialization_called = base.invalid_specialization_called;
    deferred_noexcept = base.deferred_noexcept;
    forming_guide_type = base.forming_guide_type;
    pending_noexcepts.clone_from(base.pending_noexcepts);
    pending_noexcept_parameters.clone_from(base.pending_noexcept_parameters);
    deferred_first_parameter = base.deferred_first_parameter;
    deferred_parameter_count = base.deferred_parameter_count;
    whole_constant_expression = base.whole_constant_expression;
    implicit_destructor_errors.clone_from(base.implicit_destructor_errors);
    ordering_categories.clone_from(base.ordering_categories);
    member_defaults_analysed.clone_from(base.member_defaults_analysed);
    classes_defined_with_errors.clone_from(base.classes_defined_with_errors);
    member_template_name = base.member_template_name;
    member_template_object = base.member_template_object;
    member_template_through = base.member_template_through;
    member_template_written.clone_from(base.member_template_written);
    member_template_written_at = base.member_template_written_at;
    quiet_member_bodies = base.quiet_member_bodies;
    explicit_declaration_names = base.explicit_declaration_names;
    exceptions_unasked = base.exceptions_unasked;
    inheriting.clone_from(base.inheriting);
    inherited_specializations.clone_from(base.inherited_specializations);
    constraints_in_progress.clone_from(base.constraints_in_progress);
    placeholder_constraints.clone_from(base.placeholder_constraints);
    declared_initializer = base.declared_initializer;
    binding_extends = base.binding_extends;
    defining_class_postponed = base.defining_class_postponed;
    lazy_noexcepts.clone_from(base.lazy_noexcepts);
    defining_class = base.defining_class;
    access_class = base.access_class;
    friend_head = base.friend_head;
    friend_function_head = base.friend_function_head;
    defining_members_first = base.defining_members_first;
    defining_members_end = base.defining_members_end;
    member_name_pairs.clone_from(base.member_name_pairs);
    member_name_pairs_used = base.member_name_pairs_used;
    member_name_asks.clone_from(base.member_name_asks);
    trailing_class_alignment = base.trailing_class_alignment;
    trailing_class_flags = base.trailing_class_flags;
    declaration_access = base.declaration_access;
    current_declaration = base.current_declaration;
    current_scope = base.current_scope;
    last_declared = base.last_declared;
    try_entities = base.try_entities;
    claim_place = base.claim_place;
    claim_scope = base.claim_scope;
    declarations_claimable = base.declarations_claimable;
    jump_region_parents.clone_from(base.jump_region_parents);
    switched_enumeration = base.switched_enumeration;
    constexpr_calls = base.constexpr_calls;
    naming_friend = base.naming_friend;
    function_templates.clone_from(base.function_templates);
    written_parameter_names.clone_from(base.written_parameter_names);
    templates_by_held.clone_from(base.templates_by_held);
    templates_by_identifier.clone_from(base.templates_by_identifier);
    instantiations_by_template.clone_from(base.instantiations_by_template);
    templates_by_entity.clone_from(base.templates_by_entity);
    friends_by_function.clone_from(base.friends_by_function);
    late_specializations.clone_from(base.late_specializations);
    instantiations_by_specialization.clone_from(
        base.instantiations_by_specialization);
    late_specializations_by_entity.clone_from(
        base.late_specializations_by_entity);
    template_name_functions.clone_from(base.template_name_functions);
    using_hidden_types.clone_from(base.using_hidden_types);
    using_hidden_latest.clone_from(base.using_hidden_latest);
    using_enumerator_declarations.clone_from(
        base.using_enumerator_declarations);
    using_enumerator_latest.clone_from(base.using_enumerator_latest);
    block_function_scopes.clone_from(base.block_function_scopes);
    template_parameter_entities.clone_from(base.template_parameter_entities);
    parameter_slot_of_entity.clone_from(base.parameter_slot_of_entity);
    parameter_slot_next.clone_from(base.parameter_slot_next);
    template_parameter_nodes.clone_from(base.template_parameter_nodes);
    template_parameter_default_names.clone_from(
        base.template_parameter_default_names);
    bound_template_templates.clone_from(base.bound_template_templates);
    bound_templates_by_name.clone_from(base.bound_templates_by_name);
    templates_by_primary.clone_from(base.templates_by_primary);
    instantiating = base.instantiating;
    instantiation_depth = base.instantiation_depth;
    signature_depth = base.signature_depth;
    overloaded_operator_depth = base.overloaded_operator_depth;
    operator_from_three_way = base.operator_from_three_way;
    unevaluated = base.unevaluated;
    unevaluated_operator = base.unevaluated_operator;
    defaulting_conversions.clone_from(base.defaulting_conversions);
    constant_only = base.constant_only;
    constant_only_temporaries = base.constant_only_temporaries;
    substituting = base.substituting;
    overload_probes = base.overload_probes;
    failed_stage = base.failed_stage;
    enable_if_failed = base.enable_if_failed;
    collecting_candidates = base.collecting_candidates;
    argument_named = base.argument_named;
    argument_names_found = base.argument_names_found;
    in_destructor_name = base.in_destructor_name;
    address_of_set_call = base.address_of_set_call;
    injected_template_id = base.injected_template_id;
    dependent_errors = base.dependent_errors;
    independent_errors = base.independent_errors;
    deleted_references = base.deleted_references;
    deleted_reference_at = base.deleted_reference_at;
    cxx03_ill_formed_defaults.clone_from(base.cxx03_ill_formed_defaults);
    cxx03_ill_formed_copies.clone_from(base.cxx03_ill_formed_copies);
    temporary_references.clone_from(base.temporary_references);
    cxx03_ill_formed_assignments.clone_from(base.cxx03_ill_formed_assignments);
    undefined_explicit_instantiations.clone_from(
        base.undefined_explicit_instantiations);
    undefined_explicit_members.clone_from(base.undefined_explicit_members);
    undefined_class_instantiations.clone_from(
        base.undefined_class_instantiations);
    cxx03_ill_formed_destructors.clone_from(base.cxx03_ill_formed_destructors);
    resolving_calls = base.resolving_calls;
    definition_failures = base.definition_failures;
    pending_definitions.clone_from(base.pending_definitions);
    all_instantiable_early = base.all_instantiable_early;
    early_searched.clone_from(base.early_searched);
    early_found.clone_from(base.early_found);
    record_searches = base.record_searches;
    later_partial_specialization = base.later_partial_specialization;
    lookup_horizon = base.lookup_horizon;
    source_order = base.source_order;
    substituted_alias = base.substituted_alias;
    alias_arguments_kept = base.alias_arguments_kept;
    alias_mangled_expansions.clone_from(base.alias_mangled_expansions);
    deduction_through_alias = base.deduction_through_alias;
    deduction_alias = base.deduction_alias;
    pack_pattern_types.clone_from(base.pack_pattern_types);
    variable_specialization_misplaced = base.variable_specialization_misplaced;
    variable_instantiating = base.variable_instantiating;
    specialization_declares_member = base.specialization_declares_member;
    invented_packs.clone_from(base.invented_packs);
    satisfactions.clone_from(base.satisfactions);
    satisfaction_arguments.clone_from(base.satisfaction_arguments);
    ms_properties.clone_from(base.ms_properties);
    property_write = base.property_write;
    property_put_left = base.property_put_left;
    property_put_whole = base.property_put_whole;
    template_parameter_forms.clone_from(base.template_parameter_forms);
    template_parameter_forms_used = base.template_parameter_forms_used;
    dependent_values.clone_from(base.dependent_values);
    dependent_values_by_structure.clone_from(
        base.dependent_values_by_structure);
    argument_scopes.clone_from(base.argument_scopes);
    argument_scope_keys.clone_from(base.argument_scope_keys);
    argument_scope_slots.clone_from(base.argument_scope_slots);
    explicitly_specialized_enumerations.clone_from(
        base.explicitly_specialized_enumerations);
    deferred_member_enums.clone_from(base.deferred_member_enums);
    defining_deferred_enum = base.defining_deferred_enum;
    deferred_static_initializers.clone_from(base.deferred_static_initializers);
    partial_arguments = base.partial_arguments;
    partial_arguments_taken = base.partial_arguments_taken;
    specialized_arguments = base.specialized_arguments;
    reference_arguments.clone_from(base.reference_arguments);
    composite_concept_arguments = base.composite_concept_arguments;
    declaring_specializations = base.declaring_specializations;
    substituting_function_declarator = base.substituting_function_declarator;
    declaring_member_head = base.declaring_member_head;
    matching_partial = base.matching_partial;
    matching_substituted = base.matching_substituted;
    template_member_definitions.clone_from(base.template_member_definitions);
    defining_for_complete_specialization =
        base.defining_for_complete_specialization;
    specialized_member_owner = base.specialized_member_owner;
    class_instantiating = base.class_instantiating;
    deduction_unknowns = base.deduction_unknowns;
    guide_lvalue_rejections = base.guide_lvalue_rejections;
    deduction_value_type_mismatches = base.deduction_value_type_mismatches;
    deduction_constraint_failures = base.deduction_constraint_failures;
    deduction_argument_failures = base.deduction_argument_failures;
    deduction_default_failures = base.deduction_default_failures;
    deduction_call_failures = base.deduction_call_failures;
    disjunctions_expanded = base.disjunctions_expanded;
    constraint_atoms_truncated = base.constraint_atoms_truncated;
    template_arguments.clone_from(base.template_arguments);
    pack_arguments.clone_from(base.pack_arguments);
    canonical_packs.clone_from(base.canonical_packs);
    canonical_packs_by_key.clone_from(base.canonical_packs_by_key);
    pack_elements.clone_from(base.pack_elements);
    expanding = base.expanding;
    expansion_element = base.expansion_element;
    substituted_pack_type = base.substituted_pack_type;
    instantiations.clone_from(base.instantiations);
    specializations_instantiated.clone_from(base.specializations_instantiated);
    instantiations_by_key.clone_from(base.instantiations_by_key);
    braced_elements.clone_from(base.braced_elements);
    nested_bodies.clone_from(base.nested_bodies);
    postponed_parameters.clone_from(base.postponed_parameters);
    emitted_candidates.clone_from(base.emitted_candidates);
    emitted_inert.clone_from(base.emitted_inert);
    emitted_scanned = base.emitted_scanned;
    postponed_bodies.clone_from(base.postponed_bodies);
    postponed_bodies_by_key.clone_from(base.postponed_bodies_by_key);
    explicit_instantiations.clone_from(base.explicit_instantiations);
    postpone_member_bodies = base.postpone_member_bodies;
    binding_storage = base.binding_storage;
    block_variables.clone_from(base.block_variables);
    in_condition = base.in_condition;
    block_functions.clone_from(base.block_functions);
    pretty_sugar_lost = base.pretty_sugar_lost;
    pretty_texts.clone_from(base.pretty_texts);
    pretty_characters.clear();
    if (base.pretty_characters.size())
        common::buffer_append(pretty_characters.get(),
                              base.pretty_characters.data(),
                              base.pretty_characters.size());
    preferred_names.clone_from(base.preferred_names);
    unit_local_memo.clone_from(base.unit_local_memo);
    unit_local_touched.clone_from(base.unit_local_touched);
    unit_local_depth = base.unit_local_depth;
    label_address_functions.clone_from(base.label_address_functions);
    overloaded_written.clone_from(base.overloaded_written);
    overloaded_written_expansion.clone_from(base.overloaded_written_expansion);
    overloaded_written_at = base.overloaded_written_at;
    adl_template_calls = base.adl_template_calls;
    adl_template_found = base.adl_template_found;
    deferred_class_instantiations.clone_from(
        base.deferred_class_instantiations);
    deferred_member_classes.clone_from(base.deferred_member_classes);
    deferred_member_defining = base.deferred_member_defining;
    ill_formed_member_classes.clone_from(base.ill_formed_member_classes);
    class_matchings.clone_from(base.class_matchings);
    concepts_in_progress.clone_from(base.concepts_in_progress);
    invalid_parameters.clone_from(base.invalid_parameters);
    atom_first = base.atom_first;
    atom_end = base.atom_end;
    require_complete_class = base.require_complete_class;
    explicit_instantiating = base.explicit_instantiating;
    nested_template_id = base.nested_template_id;
    matching_declaration = base.matching_declaration;
    ordering_dependent_noexcept = base.ordering_dependent_noexcept;
    matching_funcaddr = base.matching_funcaddr;
    member_return_type = base.member_return_type;
    refused_conversions.clone_from(base.refused_conversions);
    refused_conversions_at = base.refused_conversions_at;
    querying = base.querying;
    late_candidates_in = base.late_candidates_in;
    pending_diagnose_ifs.clone_from(base.pending_diagnose_ifs);
    diagnose_ifs.clone_from(base.diagnose_ifs);
    diagnose_if_parameters.clone_from(base.diagnose_if_parameters);
    pending_enable_ifs.clone_from(base.pending_enable_ifs);
    enable_ifs_by_call.clone_from(base.enable_ifs_by_call);
    condition_first_parameter = base.condition_first_parameter;
    condition_parameter_count = base.condition_parameter_count;
    overloaded_callee = base.overloaded_callee;
    callee_has_arguments = base.callee_has_arguments;
    declaration_not_parsed_seen = base.declaration_not_parsed_seen;
    unparsed_declarations.clone_from(base.unparsed_declarations);
    ill_formed_instantiated_members.clone_from(
        base.ill_formed_instantiated_members);
    definition_refused_seen = base.definition_refused_seen;
    floating_at = base.floating_at;
    implicit_member_object = base.implicit_member_object;
    member_pointer_operand = base.member_pointer_operand;
    overload_target_token = base.overload_target_token;
    overload_qualifiers.clone_from(base.overload_qualifiers);
    overload_target_choice = base.overload_target_choice;
    operator_names.clone_from(base.operator_names);
    conversion_function_identifier = base.conversion_function_identifier;
    allocation_functions_declared = base.allocation_functions_declared;
    aligned_allocation_declared = base.aligned_allocation_declared;
    allocation_declarations_analysed = base.allocation_declarations_analysed;
    operators_held = base.operators_held;
    operators_held_symbols.clone_from(base.operators_held_symbols);
    operators_held_any = base.operators_held_any;
    operators_held_unknown = base.operators_held_unknown;
    operators_holder = base.operators_holder;
    class_kept_ill_formed = base.class_kept_ill_formed;
    classes_kept_ill_formed.clone_from(base.classes_kept_ill_formed);
    hold_ill_formed = base.hold_ill_formed;
    operators_held_at = base.operators_held_at;
    dynamic_marks.clone_from(base.dynamic_marks);
}

} // namespace cplusplus
