/*
 * semantic-tree.cpp: the semantic tree of a translation unit
 * (doc/PLAN-cxx-sema.md 3.2).
 *
 * Analysis builds it as it checks: each expression's node is made where
 * its meaning is, and each conversion analysis applies to an operand wraps
 * the operand's node in a conversion node, so the tree says every implicit
 * step the standard describes ([conv]/1: "Standard conversions are
 * implicit conversions with built-in meaning").  Nodes of a declaration
 * that turned out unsupported stay in the table, unused.
 */
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

SemanticTree::SemanticTree()
{
    /* node 0 and list index 0 are none */
    records.append(SemanticNode());
    lists.append(0);
    list_rest.append(0);
}

const char *semantic_kind_name(SemanticNode::Kind kind)
{
    static constexpr auto names = enum_table<SemanticNode::Kind, const char *>({
#define SEMANTIC_KIND(name, text) text,
#include "semantic-kinds.inc"
#undef SEMANTIC_KIND
    });
    return names[kind];
}

SemanticIndex SemanticTree::add(const SemanticNode &n)
{
    auto index = records.size();
    records.append(n);
    return SemanticIndex(index);
}

uint32_t SemanticTree::list(CheckedSpan<const uint32_t> items)
{
    auto first = lists.size();
    size_t count = items.size();
    for (size_t i = 0; i < count; i++) {
        lists.append(items[i]);
        list_rest.append(static_cast<uint32_t>(count - i));
    }
    return first;
}

uint32_t SemanticTree::list(CheckedSpan<const SemanticIndex> nodes)
{
    auto first = lists.size();
    size_t count = nodes.size();
    for (size_t i = 0; i < count; i++) {
        lists.append(nodes[i].index());
        list_rest.append(static_cast<uint32_t>(count - i));
    }
    return first;
}

void SemanticAnalysis::require_destructor_definition(QualifiedType type)
{
    type = element_type(type);
    const auto &object = type_table[type.unqualified()];
    if (object.kind != Type::Kind::ClassType)
        return;
    Optional<sema::Declared> destructor =
        declared_or_none(entity_table[object.entity].details().destructor);
    /* (a requirement deferred with an unused implicit member's definition,
       mark_needed, is no first use yet: the error stays for the use) */
    for (size_t i = 0;
         !needs_deferred_by && i < implicit_destructor_errors.size(); i++) {
        if (implicit_destructor_errors[i] != object.entity)
            continue;
        size_t last = implicit_destructor_errors.size() - 1;
        implicit_destructor_errors[i] = implicit_destructor_errors[last];
        implicit_destructor_errors.resize(last);
        (void)recovered_error_at(current_declaration.first_token(),
                                 "the implicit destructor this declaration "
                                 "needs first is ill-formed",
                                 "class.dtor");
        break;
    }
    if (destructor) {
        /* (a postponed destructor body ill-formed for these arguments is
           this declaration's error, instantiate_pending) */
        sema::Declared d = destructor.value();
        if (!instantiation_depth && !entity_table[d].member_needed_by)
            entity_table[d].member_needed_by = current_declaration;
        mark_needed(function_or_variable_of(d));
    }
}

void SemanticAnalysis::mark_needed(sema::FunctionOrVariable function)
{
    if (needs_deferred_by) {
        /* ([basic.def.odr]: a recursive function's use of itself in a
           body nothing is known to use makes it no more used) */
        if (function == needs_deferred_by.value())
            return;
        DeferredNeed d;
        d.by = needs_deferred_by.value();
        d.needed = function;
        deferred_needs.append(d);
        return;
    }
    entity_table[function].member_definition_needed = true;
}

void SemanticAnalysis::default_argument_used(SemanticIndex node)
{
    /* -fcxx-prefix-checked: the declaration that gave it is one the file
       includes */
    if (node && tokens.pp.hides() && !instantiation_depth && !finishing &&
        !querying && !in_hidden_code() &&
        tokens.pp.hidden(tokens[semantics[node].at].location))
        tokens.pp.note_hidden_use("a default argument", 18);
    /* [basic.def.odr]/4: a call in an unevaluated operand odr-uses nothing
       its default arguments name */
    if (unevaluated) {
        /* ([dcl.fct.default]/5: a default argument that calls a function
           with default arguments of its own, Pass(Options o = Options()):
           what those need, the call that uses this one needs) */
        if (default_argument_unevaluated &&
            unevaluated == default_argument_unevaluated &&
            substituting == default_argument_substituting)
            for (const DefaultArgumentNeedRange &r :
                 default_argument_need_ranges)
                if (r.node == node)
                    for (uint32_t i = 0; i < r.count; i++) {
                        /* (a copy: the append may move the elements) */
                        sema::Function needed =
                            default_argument_needed[r.first + i];
                        default_argument_needed.append(needed);
                    }
        return;
    }
    for (const DefaultArgumentNeedRange &r : default_argument_need_ranges)
        if (r.node == node)
            for (uint32_t i = 0; i < r.count; i++) {
                sema::Function f = default_argument_needed[r.first + i];
                mark_needed(function_or_variable_of(f));
                /* [temp.inst]/12: the default argument was analysed
                   unevaluated; its use in a call needs a function
                   template specialization's definition.  Constructors'
                   only: the list also has functions named in operands not
                   evaluated (std::declval, whose definition is ill-formed) */
                if (entity_table[f].special ==
                        Entity::SpecialMember::Constructor &&
                    need_specialization_definition(current_declaration, f) !=
                        AnalysisResult::WellFormed)
                    return;
                /* another function template's specialization (V8's
                   Maybe<ShouldThrow> should_throw = Nothing<ShouldThrow>()):
                   its definition wanted at the end of the translation unit,
                   as a needed member's; without it the call named a weak
                   undefined symbol, 0 at run time */
                if (entity_table[f].special !=
                        Entity::SpecialMember::Constructor &&
                    entity_table[f].instantiation) {
                    uint32_t idx = entity_table[f].instantiation.index();
                    InstantiationRecord &rec = instantiations.at_index(idx);
                    /* ([impl.clang] [expr.const]: a constexpr one is defined
                       now, for a constant evaluation of the call:
                       want_definition otherwise) */
                    if (!rec.defined && !rec.defining && !rec.pending &&
                        need_specialization_definition(current_declaration,
                                                       function_of(f)) !=
                            AnalysisResult::WellFormed)
                        return;
                }
            }
}

/* [class.virtual]/17 with [basic.def.odr]/5: a class's virtual functions
   are needed by its virtual table, which an object of the class (or of a
   class derived from it, whose constructor uses the base's) wants: some
   constructor of the class is needed and defined here, or its key function
   is [impl.clang] (clang emits the table, or uses its entries, where a
   constructor is defined; a constructor only declared here leaves that to
   the translation unit that defines it) */
bool SemanticAnalysis::virtual_table_needed(sema::Class c) const
{
    /* [temp.explicit]/10 [impl.clang]: an explicit instantiation definition
       of the class emits the table whatever its constructors do */
    if (entity_table[c].details().explicitly_instantiated ==
        EntityDetails::InstantiationKind::Definition)
        return true;
    for (sema::Function ctor : c.constructors()) {
        const Entity &x = entity_table[ctor];
        if (x.member_definition_needed && (x.defined || x.implicit))
            return true;
    }
    Optional<const DynamicClass &> d = c.dynamic_record();
    return d && d->key_function && entity_table[d->key_function].defined;
}

/* the needs of a defaulted special member now needed (or virtual: its
   vtable needs it, [temp.inst]/11), passed on; whether any was */
bool SemanticAnalysis::pass_deferred_needs()
{
    /* (reads through the const table: a non-const access to a prefix's
       entity copies its record into the unit's overlay) */
    const Entities &entities = entity_table;
    bool passed = false;
    for (const DeferredNeed &d : deferred_needs) {
        const Entity &by = entities[d.by];
        if ((by.member_definition_needed ||
             (by.virtual_ && virtual_table_needed(by.enclosing.to_class()))) &&
            !entities[d.needed].member_definition_needed) {
            entity_table[d.needed].member_definition_needed = true;
            if (entities[d.needed].instantiation) {
                uint32_t idx = entities[d.needed].instantiation.index();
                InstantiationRecord &rec = instantiations.at_index(idx);
                if (!rec.defined && !rec.defining && !rec.pending)
                    want_definition(rec, idx);
            }
            passed = true;
        }
    }
    return passed;
}

SemanticIndex SemanticAnalysis::expression_node(SemanticNode::Kind kind,
                                                const ExpressionMeaning &m,
                                                TokenIndex at, NodeSlot a_slot,
                                                NodeSlot b_slot, uint8_t op,
                                                const NodeOperands *operands)
{
    uint32_t a = a_slot.bits, b = b_slot.bits;
    /* -fcxx-prefix-checked: the function named or called, evaluated or
       not, is one the file includes */
    if (tokens.pp.hides()) {
        Optional<sema::Declared> named_entity;
        bool overloaded_too = false;
        if (kind == SemanticNode::Kind::Entity ||
            kind == SemanticNode::Kind::MemberPointer)
            named_entity = declared_in_field(a);
        else if (kind == SemanticNode::Kind::BoundMemberFunction)
            named_entity = declared_in_field(b);
        else if (kind == SemanticNode::Kind::Construct ||
                 kind == SemanticNode::Kind::Destroy) {
            named_entity = declared_in_field(b);
            overloaded_too = true;
        }
        if (named_entity) {
            const Entity &x = entity_table[named_entity.value()];
            /* (a variable template's specialization too) */
            bool variable = kind == SemanticNode::Kind::Entity &&
                            x.instantiation && x.kind == Entity::Kind::Variable;
            bool function = x.kind == Entity::Kind::Function ||
                            kind == SemanticNode::Kind::BoundMemberFunction;
            if (overloaded_too || variable ||
                (function && !x.details().next_overload))
                note_chosen(named_entity);
        }
    }
    if (!unevaluated) {
        Optional<sema::Declared> function;
        Optional<sema::Declared> entity_a;
        Optional<sema::Declared> entity_b;
        if (kind == SemanticNode::Kind::Entity ||
            kind == SemanticNode::Kind::MemberPointer)
            entity_a = declared_in_field(a);
        if (kind == SemanticNode::Kind::Construct ||
            kind == SemanticNode::Kind::Destroy ||
            kind == SemanticNode::Kind::BoundMemberFunction)
            entity_b = declared_in_field(b);
        /* ([basic.def.odr]/4: an overload set of static or non-member
           functions named before overload resolution, C<T>::f, is no use
           of its first function either: the call's node of the one chosen
           is (an implicit member's call of a member is no such call).  A default constructor deleted
           for these arguments in an overload no call chose: LLVM's
           df_iterator<..., true>::end(const GraphT &)) */
        if ((kind == SemanticNode::Kind::Entity ||
             kind == SemanticNode::Kind::MemberPointer) &&
            entity_a &&
            entity_table[entity_a.value()].kind == Entity::Kind::Function &&
            !(kind == SemanticNode::Kind::Entity &&
              !entity_table[entity_a.value()].nonstatic_member &&
              entity_table[entity_a.value()].details().next_overload))
            function = entity_a;
        else if ((kind == SemanticNode::Kind::Construct ||
                  kind == SemanticNode::Kind::Destroy) &&
                 entity_b)
            function = entity_b;
        /* ([basic.def.odr]/4: an overload set named before overload
           resolution is no use of its first function; the call's node
           of the one chosen is) */
        else if (kind == SemanticNode::Kind::BoundMemberFunction && entity_b &&
                 !entity_table[entity_b.value()].details().next_overload)
            function = entity_b;
        else if ((kind == SemanticNode::Kind::Entity) && entity_a &&
                 entity_table[entity_a.value()].kind == Entity::Kind::Variable)
            function = entity_a;
        /* [basic.def.odr]/7: a pure virtual function is odr-used only by a
           call through an explicitly qualified name, which the call marks
           (postfix_expression's call); a virtual call or a pointer to
           member is no use of it (a destructor is: [class.dtor]/12) */
        if (function && entity_table[function.value()].pure &&
            entity_table[function.value()].virtual_ &&
            entity_table[entity_table[function.value()].enclosing]
                    .details()
                    .destructor != function.value())
            function = {};
        if (function) {
            sema::Declared used = function.value();
            if (!instantiation_depth && !entity_table[used].member_needed_by)
                entity_table[used].member_needed_by = current_declaration;
            mark_needed(function_or_variable_of(used));
        }
        /* (to instantiate it where it can be: naming an object requires
           no complete type of the file, -fcxx-prefix-checked) */
        with_value(querying, querying + 1,
                   [&] { return require_complete(m.type); });
        /* [class.dtor]/15 and [expr.new]/10: the object a non-array
           new-expression makes is not destroyed by it: no use of its
           destructor */
        if (m.category == ValueCategory::Prvalue &&
            !(kind == SemanticNode::Kind::Construct && a &&
              SemanticIndex(a) == new_object_made))
            require_destructor_definition(m.type);
    } else if (default_argument_unevaluated &&
               unevaluated == default_argument_unevaluated &&
               substituting == default_argument_substituting) {
        /* (a default argument's: needed by the call that uses it) */
        Optional<sema::Declared> function;
        Optional<sema::Declared> entity_a;
        Optional<sema::Declared> entity_b;
        if (kind == SemanticNode::Kind::Entity ||
            kind == SemanticNode::Kind::MemberPointer)
            entity_a = declared_in_field(a);
        if (kind == SemanticNode::Kind::Construct ||
            kind == SemanticNode::Kind::Destroy ||
            kind == SemanticNode::Kind::BoundMemberFunction)
            entity_b = declared_in_field(b);
        if (entity_a &&
            entity_table[entity_a.value()].kind == Entity::Kind::Function)
            function = entity_a;
        else if (entity_b)
            function = entity_b;
        if (function)
            default_argument_needed.append(function_of(function.value()));
        if (m.category == ValueCategory::Prvalue) {
            QualifiedType object = m.type;
            object = element_type(object);
            /* [expr.call]/7: a prvalue's type is complete (its class
               instantiated, its destructor declared) */
            if (type_table[object.unqualified()].kind == Type::Kind::ClassType)
                require_complete(object);
            const struct Type &record = type_table[object.unqualified()];
            if (record.kind == Type::Kind::ClassType &&
                entity_table[record.entity].details().destructor)
                default_argument_needed.append(function_of(
                    entity_table[record.entity].details().destructor));
        }
    }
    SemanticNode n;
    n.kind = kind;
    n.op = op;
    n.category = m.category;
    n.evaluation = m.evaluation;
    n.type = m.type;
    n.at = at;
    n.set_slots({.a = a_slot, .b = b_slot, .c = operands->c, .d = operands->d});
    n.set_computation(operands->computation);

    n.value = m.value;

    if (operands->value)
        n.value = operands->value;
    return semantics.add(n);
}

void SemanticAnalysis::converted(ExpressionMeaning &m, ConversionKind kind,
                                 Optional<sema::Field> step_field)
{
    uint32_t step = 0;
    if (step_field)
        step = step_field.value().index().index();
    /* the value of another type is no bit-field's */
    if (kind != ConversionKind::LvalueToRvalue)
        m.bit_field_width = 0;
    if (!m.node)
        return;
    m.node =
        expression_node(SemanticNode::Kind::Conversion, m, semantics[m.node].at,
                        m.node, step, static_cast<uint8_t>(kind));
}

SemanticIndex SemanticAnalysis::statement_node(SemanticNode::Kind kind,
                                               TokenIndex at, NodeSlot a,
                                               NodeSlot b, NodeSlot c,
                                               NodeSlot d,
                                               const NodeOperands *operands)
{
    if (kind == SemanticNode::Kind::DeclarationStatement)
        require_destructor_definition(
            entity_table[declared_of_field(a.bits)].type);
    SemanticNode n;
    n.kind = kind;
    n.at = at;
    n.set_slots({.a = a, .b = b, .c = c, .d = d});
    n.set_computation(operands->computation);

    n.op = operands->op;
    n.value = operands->value;

    return semantics.add(n);
}

/* [stmt.pre]/6: the declaration runs before its converted value is used. */
SemanticIndex SemanticAnalysis::condition_value(SemanticIndex condition) const
{
    const SemanticNode &node = semantics[condition];
    if (node.kind == SemanticNode::Kind::ConditionDeclaration)
        return node.as<SemanticNode::Kind::ConditionDeclaration>().condition();
    return condition;
}

/* [stmt.if]/2: keep the initialization, replacing only the conversion. */
SemanticIndex
SemanticAnalysis::fold_declared_condition(SemanticIndex declaration,
                                          ExpressionMeaning value)
{
    using Kind = SemanticNode::Kind;
    value.evaluation = Constness::Constant;
    const auto folded =
        expression_node(Kind::Constant, value, semantics[declaration].at);
    return semantics.with(declaration, [&](SemanticNode &node) {
        node.edit<Kind::ConditionDeclaration>().set_condition(folded);
    });
}

SemanticIndex SemanticAnalysis::if_node(TokenIndex at, const SelectionNodes &n,
                                        Optional<IfBranch> selected)
{
    NodeOperands operands;
    if (selected)
        operands = {.value = *selected == IfBranch::First, .op = 1};
    return statement_node(SemanticNode::Kind::IfStatement, at, n.condition.node,
                          n.body, n.otherwise, n.init, &operands);
}

SemanticIndex SemanticAnalysis::consteval_if_node(TokenIndex at,
                                                  SemanticIndex immediate,
                                                  SemanticIndex runtime)
{
    const NodeOperands form = {.op = 2};
    return statement_node(SemanticNode::Kind::IfStatement, at, {}, immediate,
                          runtime, {}, &form);
}

/* [impl.clang] Emission can use a folded value, but constant evaluation
   still needs the original condition for is_constant_evaluated(). */
SemanticIndex SemanticAnalysis::switch_node(TokenIndex at,
                                            const SelectionNodes &n,
                                            Optional<uint64_t> constant)
{
    using Kind = SemanticNode::Kind;
    const auto node = statement_node(Kind::SwitchStatement, at,
                                     n.condition.node, n.body, {}, n.init);
    if (!constant)
        return node;
    ExpressionMeaning value = n.condition;
    value.node = condition_value(n.condition.node);
    value.entity = {};
    value.value = *constant;
    value.evaluation = Constness::Constant;
    const auto folded =
        expression_node(Kind::Constant, value, semantics[n.condition.node].at);
    return semantics.with(node, [&](SemanticNode &changed) {
        changed.edit<Kind::SwitchStatement>().set_constant_condition(folded);
    });
}

TokenIndex SemanticAnalysis::first_token(SyntaxElement c) const
{
    if (c.is_token())
        return c.token();
    return c.first_token();
}

} // namespace cplusplus
