/*
 * mangling/expressions-written.cpp: [abi:expressions] of an expression as written in a dependent type, with
 * the names an alias template's instantiation bound in it (sema.h:
 * written_bindings).
 */
#include <algorithm>
#include "common/keep-extremum.h"

#include "mangling-internal.h"

namespace cplusplus
{

/* the binding of name to an instantiation's pointer or reference
   parameter, whose argument's object or function is mangled for it */
Optional<const SemanticAnalysis::WrittenBinding &>
ItaniumMangler::written_object_binding(SyntaxElement name) const
{
    if (!name.is_token() || !name.is_identifier())
        return none_value;
    uint32_t id = analysis.token_identifier(name.token());
    for (const auto &binding :
         analysis.written_bindings.run(written_first, written_count)) {
        const auto &b = binding;
        if (b.identifier == id && b.specialization &&
            analysis.entity_table[b.specialization].kind !=
                Entity::Kind::Enumerator &&
            analysis.entity_table[b.specialization].kind !=
                Entity::Kind::None &&
            analysis.entity_table[b.specialization].kind !=
                Entity::Kind::Pack &&
            analysis.entity_table[b.specialization].kind !=
                Entity::Kind::DependentValue)
            return b;
    }
    return none_value;
}

/* the element being expanded of the index pack name (value_pack) */
Optional<const SemanticAnalysis::WrittenBinding &>
ItaniumMangler::written_value_binding(SyntaxElement name) const
{
    if (!name.is_token() || !name.is_identifier())
        return none_value;
    uint32_t id = analysis.token_identifier(name.token());
    for (const auto &binding :
         analysis.written_bindings.run(written_first, written_count)) {
        const auto &b = binding;
        if (b.identifier == id && b.specialization &&
            b.element == pack_element &&
            analysis.entity_table[b.specialization].kind ==
                Entity::Kind::Enumerator)
            return b;
    }
    return none_value;
}

/* the number of elements the pattern of a pack expansion is expanded
   into, as clang does, for the index packs of the class it names and the
   type packs an alias template bound; false when it names none (then sp <expression>) */
bool ItaniumMangler::value_expansion(SyntaxElement pattern,
                                     uint32_t &count) const
{
    TokenIndex first = 0, end = 0;
    if (pattern.is_node()) {
        first = pattern.first_token();
        end = pattern.end_token();
    } else {
        first = pattern.token();
        end = first + 1;
    }
    bool found = false;
    count = 0;
    /* [impl.clang] a call pattern whose pack an enclosing instantiation
       bound (std::declval<P>()... in a member of fn<R(P...)>): one resolved
       call per element (collect_written_calls), each an <expr-primary> */
    if (pattern.is_node()) {
        uint32_t node = SyntaxRef(pattern).index().index();
        for (const auto &binding :
             analysis.written_bindings.run(written_first, written_count)) {
            const auto &b = binding;
            if (!b.identifier && b.specialization && b.cast == node &&
                b.element != UINT32_MAX) {
                found = true;
                common::keep_max(count, b.element + 1);
            }
        }
        if (found)
            return true;
    }
    for (TokenIndex t = first; t < end; t++) {
        uint32_t id = analysis.token_identifier(t);
        if (!id)
            continue;
        for (const auto &binding :
             analysis.written_bindings.run(written_first, written_count)) {
            const auto &b = binding;
            if (b.identifier != id)
                continue;
            /* (a type pack an alias template bound, each element a type of
               its own: R<A, B> of template <class... V> using R = ...) */
            if (!b.specialization) {
                if (b.element == UINT32_MAX)
                    continue;
                found = true;
                if (b.element != UINT32_MAX - 1)
                    common::keep_max(count, b.element + 1);
                continue;
            }
            Entity::Kind kind = analysis.entity_table[b.specialization].kind;
            if (kind == Entity::Kind::Pack) {
                found = true;
            } else if (kind == Entity::Kind::Enumerator) {
                found = true;
                common::keep_max(count, b.element + 1);
            }
        }
    }
    return found;
}

/* whether elements of the pattern's expansion by an alias template's type
   pack make a call one lookup resolves: sizeof (V)..., of no dependent
   type, or in a requires-clause an element that does not depend */
bool ItaniumMangler::expansion_resolves_call(SyntaxElement pattern) const
{
    if (!pattern.is_node())
        return false;
    const SyntaxElement head = first_element(SyntaxRef(pattern).elements());
    const bool typed = head.is(StandardKeyword::Sizeof) ||
                       head.is(StandardKeyword::Alignof) ||
                       head.is(StandardKeyword::Noexcept);
    for (TokenIndex t = pattern.first_token(); t < pattern.end_token(); t++) {
        const uint32_t id = analysis.token_identifier(t);
        for (const auto &b :
             analysis.written_bindings.run(written_first, written_count))
            if (id && b.identifier == id && !b.specialization &&
                b.element < UINT32_MAX - 1 &&
                (typed ||
                 (in_constraint() &&
                  !analysis.type_depends_on_template_parameter(b.type))))
                return true;
    }
    return false;
}

/* the specialization the call node calls, when none of its operands
   depends (collect_written_calls) */
EntityIndex ItaniumMangler::written_call(SyntaxElement call) const
{
    SyntaxRef r = call;
    for (const auto &binding :
         analysis.written_bindings.run(written_first, written_count)) {
        const auto &b = binding;
        if (!b.identifier && b.specialization && b.cast == r.index().index() &&
            (b.element == UINT32_MAX || b.element == pack_element))
            return b.specialization;
    }
    return 0;
}

/* the type an alias template's instantiation bound the identifier name to,
   for the dependent_written type being mangled (the pack's element being
   mangled for a name bound to a pack) */
Optional<const SemanticAnalysis::WrittenBinding &>
ItaniumMangler::written_binding(SyntaxElement name) const
{
    if (!name.is_token() || !name.is_identifier())
        return none_value;
    uint32_t id = analysis.token_identifier(name.token());
    for (const auto &binding :
         analysis.written_bindings.run(written_first, written_count)) {
        const auto &b = binding;
        /* (a specialization: a value, no type) */
        if (b.identifier == id && !b.specialization &&
            (b.element == UINT32_MAX || b.element == pack_element))
            return b;
    }
    return none_value;
}

/* the type the analysis recorded with node a (collect_written_casts) */
bool ItaniumMangler::recorded_type(SyntaxElement a, QualifiedType &t) const
{
    if (!a.is_node())
        return false;
    for (const auto &b :
         analysis.written_bindings.run(written_first, written_count))
        /* (a called specialization's binding is no type written) */
        if (!b.identifier && !b.specialization && !b.placeholder &&
            b.cast == SyntaxRef(a).index().index()) {
            t = b.type;
            return true;
        }
    return false;
}

/* the <type> of a type-id written in a dependent expression: a name an
   alias template bound, one of the template's type parameters, or another
   type-id the analysis recorded with its node (collect_written_casts) */
bool ItaniumMangler::type_of_written_operand(
    SyntaxElement a, QualifiedType &t, FundamentalType &keyword_type) const
{
    t = QualifiedType();
    keyword_type = FundamentalType::None;
    SyntaxElement inner = a;
    while (inner.is(SyntaxKind::TypeId, SyntaxKind::TypeSpecifierSeq) &&
           only_child(inner))
        inner = only_child(inner);
    if (inner.is_token()) {
        if (auto b = written_binding(inner)) {
            t = b->type;
            return true;
        }
    }
    if (recorded_type(a, t))
        return true;
    if (inner.is_token()) {
        /* a simple-type-specifier keyword alone (unsigned(4), int()) */
        keyword_type = simple_type_keyword_alone(inner.keyword());
        if (keyword_type != FundamentalType::None && !in_constraint())
            return true;
        if (!inner.is_identifier() && !in_constraint())
            return false;
        Optional<sema::Declared> pe = analysis.constraint_parameter(
            analysis.template_name_of(encoding_template), inner.token());
        /* a template parameter of a class template whose specialization
           the template is a member of: the argument it is bound to there
           (clang mangles the member's signature with the class's
           arguments substituted) */
        if (pe && !in_constraint() &&
            !analysis.constraint_parameter_is_own(
                analysis.template_name_of(encoding_template), pe.value()))
            for (EntityIndex sc =
                     analysis.entity_table[encoding_template].enclosing;
                 sc; sc = analysis.entity_table[sc].enclosing) {
                const Entity &k = analysis.entity_table[sc];
                if (k.kind != Entity::Kind::ClassType || !k.instantiation)
                    continue;
                EntityIndex held = analysis.entity_table.find(
                    sc, analysis.token_identifier(inner.token()));
                if (held &&
                    analysis.entity_table[held].kind ==
                        Entity::Kind::TypedefName &&
                    analysis.entity_table[held].argument_bound) {
                    t = analysis.entity_table[held].type;
                    return true;
                }
                break;
            }
        if (pe && analysis.entity_table[pe].kind == Entity::Kind::TypedefName &&
            record(analysis.entity_table[pe].type).kind ==
                Type::Kind::TemplateParameter) {
            t = analysis.entity_table[pe].type;
            return true;
        }
        /* a member typedef or alias of the class the template is a member
           of, used by its name (`iterator{x}` in std::set::find's return
           type): the type it names, as clang mangles it */
        for (EntityIndex sc =
                 analysis.entity_table[encoding_template].enclosing;
             sc; sc = analysis.entity_table[sc].enclosing) {
            if (analysis.entity_table[sc].kind != Entity::Kind::ClassType)
                continue;
            EntityIndex held = analysis.entity_table.find(
                sc, analysis.token_identifier(inner.token()));
            if (held &&
                analysis.entity_table[held].kind == Entity::Kind::TypedefName) {
                t = analysis.entity_table[held].type;
                return true;
            }
            break;
        }
        /* another name: the type recorded with the type-id's node */
    }
    /* in a requires-clause, whose names the template's declaration binds, no
       type is recorded */
    if (in_constraint()) {
        keyword_type = FundamentalType::None;
        return analysis.constraint_type(
            analysis.template_name_of(encoding_template), a, t,
            analysis.class_or_none(constraint_members));
    }
    return false;
}

/* the <type> of a type-id written in a dependent expression: a name an
   alias template bound, one of the template's type parameters, or another
   type-id the analysis recorded with its node (collect_written_casts);
   whether it depends on a template parameter in operand_dependent */
bool ItaniumMangler::type_operand_of_written(SyntaxElement a)
{
    if (in_constraint())
        return type_argument_of_constraint(
            analysis.declared_of(encoding_template), a);
    QualifiedType t;
    FundamentalType keyword_type = FundamentalType::None;
    if (!type_of_written_operand(a, t, keyword_type))
        return false;
    if (keyword_type != FundamentalType::None)
        return builtin_type(keyword_type);
    if (analysis.type_depends_on_template_parameter(t))
        operand_dependent = true;
    /* [abi:mangle.array-type]: a bound the structure does not spell
       (T::value ? -1 : +1) is the written expression */
    if (SyntaxElement bound = written_array_bound(a, t))
        return array_type_of_written(t, bound);
    return type(t);
}

/* the bound of the type-id T[bound] whose array type t has an
   instantiation-dependent expression for a bound, else none */
SyntaxElement ItaniumMangler::written_array_bound(SyntaxElement a,
                                                  QualifiedType t) const
{
    const struct Type &r = record(t);
    if (r.kind != Type::Kind::Array || !r.entity || !r.bound ||
        !a.is(SyntaxKind::TypeId))
        return {};
    for (SyntaxElement part : a.elements()) {
        if (!part.is(SyntaxKind::NoptrAbstractDeclarator))
            continue;
        OwnedArray<SyntaxElement> children;
        for (SyntaxElement child : part.elements())
            children.append(child);
        if (children.size() == 3 &&
            children[0].is(PreprocessingOpOrPunc::LeftBracket))
            return children[1];
    }
    return {};
}

bool ItaniumMangler::array_type_of_written(QualifiedType t, SyntaxElement bound)
{
    if (substitution(t, EntityIndex()))
        return true;
    enc.write(Terminal::AArrayType);
    if (!expression_of_written(bound))
        return false;
    enc.write(Terminal::Underscore);
    if (!type(record(t).operand))
        return false;
    add_candidate(t, EntityIndex());
    return true;
}

/* [impl.clang] a cast's <type> is its result's: a cast to a reference
   type names the referenced type */
bool ItaniumMangler::type_of_cast(QualifiedType t)
{
    const struct Type &r = record(t);
    if (r.kind == Type::Kind::LvalueReference ||
        r.kind == Type::Kind::RvalueReference)
        return type(r.operand);
    return type(t);
}

bool ItaniumMangler::type_operand_of_cast(SyntaxElement a)
{
    QualifiedType t;
    FundamentalType keyword_type = FundamentalType::None;
    if (!type_of_written_operand(a, t, keyword_type))
        return false;
    if (keyword_type != FundamentalType::None)
        return builtin_type(keyword_type);
    if (analysis.type_depends_on_template_parameter(t))
        operand_dependent = true;
    return type_of_cast(t);
}

/* [abi:expressions] of a unary fold over a pack bound by an alias
   template: expanded, as clang does, for the elements: ( pattern op ... )
   is op e0 (op e1 (... en)), ( ... op pattern ) is ((e0 op e1) op ...) */
bool ItaniumMangler::fold_of_written(SyntaxElement fold)
{
    if (!fold.is(SyntaxKind::FoldExpression))
        return false;
    FoldExpression folded(fold);
    SyntaxElement pattern, op;
    bool right = false;
    if (FoldExpressionUnaryRightFold r = folded.unary_right_fold()) {
        right = true;
        pattern = r.pattern();
        op = r.op();
    } else if (FoldExpressionUnaryLeftFold l = folded.unary_left_fold()) {
        pattern = l.pattern();
        op = l.op();
    } else {
        return false;
    }
    ItaniumOperator code = operator_written(op, 2);
    if (code == ItaniumOperator::None || pack_element != UINT32_MAX)
        return false;
    /* the elements of the packs bound (one pack, or packs of one size) */
    uint32_t count = 0;
    for (const auto &binding :
         analysis.written_bindings.run(written_first, written_count)) {
        const auto &b = binding;
        /* (UINT32_MAX - 1 marks an empty pack's expansion) */
        if (b.element < UINT32_MAX - 1 && b.element + 1 > count)
            count = b.element + 1;
    }
    if (count < 2) {
        /* [abi:expressions] a fold over a pack of the template itself, not
           expanded: <expression> ::= fl|fr <operator-name> <expression>
           (the pattern names the pack by its position, T_) */
        if (right)
            enc.write(Terminal::FrRightFold);
        else
            enc.write(Terminal::FlLeftFold);
        enc.write(code);
        return expression_of_written(pattern);
    }
    bool ok = true;
    if (right) {
        for (uint32_t k = 0; k < count && ok; k++) {
            if (k + 1 < count)
                enc.write(code);
            pack_element = k;
            ok = expression_of_written(pattern);
        }
    } else {
        for (uint32_t k = 1; k < count; k++)
            enc.write(code);
        for (uint32_t k = 0; k < count && ok; k++) {
            pack_element = k;
            ok = expression_of_written(pattern);
        }
    }
    pack_element = UINT32_MAX;
    return ok;
}

/* the types of an expanded pattern (collect_written_expansion), one after
   another; expanded false when none were recorded */
bool ItaniumMangler::expansion_of_written(SyntaxElement a, bool &expanded)
{
    SyntaxRef ar = a;
    for (const auto &binding :
         analysis.written_bindings.run(written_first, written_count)) {
        const auto &w = binding;
        if (w.identifier || w.specialization || w.element == UINT32_MAX ||
            w.cast != ar.index().index())
            continue;
        expanded = true;
        if (w.element == UINT32_MAX - 1)
            continue;
        QualifiedType t = w.type;
        if (analysis.type_depends_on_template_parameter(t))
            operand_dependent = true;
        if (!type(t))
            return false;
    }
    return true;
}

/* whether a template argument written in a dependent expression is an
   <expr-primary> ([abi:mangle.template-arg]: no X ... E): a literal, an
   element of the class's index pack, an enumerator or a variable that is
   not a non-static member (max_k: L_ZN...5max_kEE) */
bool ItaniumMangler::written_argument_is_primary(SyntaxElement a) const
{
    if (!a.is_token())
        return false;
    if (!a.is_identifier() || written_value_binding(a))
        return true;
    if (analysis.constraint_parameter(
            analysis.template_name_of(encoding_template), a.token()))
        return false;
    Optional<sema::Declared> named = analysis.constraint_name(
        analysis.declaring_scope(encoding_template), a.token());
    if (!named)
        return false;
    const Entity &x = analysis.entity_table[named];
    return x.kind == Entity::Kind::Enumerator ||
           (x.kind == Entity::Kind::Variable && !x.nonstatic_member);
}

/* the <template-args> of template-id id written in a dependent expression:
   I, each argument a type (type_operand_of_written), a literal or X <expression> E,
   E; dependent whether one depends on a template parameter */
bool ItaniumMangler::template_args_of_written(SyntaxElement id, bool &dependent)
{
    if (in_constraint()) {
        dependent = true;
        return template_args_of_constraint(
            analysis.declared_of(encoding_template), id);
    }
    bool saved_dependent = operand_dependent;
    operand_dependent = false;
    bool value_argument = false;
    enc.write(Terminal::ITemplateArgs);
    OwnedArray<SyntaxElement> written;
    template_arguments_written(id, written);
    for (auto a : written) {
        if (a.is(SyntaxKind::TypeId)) {
            bool expanded = false;
            if (!expansion_of_written(a, expanded))
                return false;
            if (expanded)
                continue;
            /* a template named alone, N::A ([temp.arg.template]): its
               <template-template-arg> */
            QualifiedType named_type;
            FundamentalType keyword_type = FundamentalType::None;
            if (!type_of_written_operand(a, named_type, keyword_type)) {
                SyntaxRef ar = a;
                EntityIndex named_template{};
                for (const auto &binding : analysis.written_bindings.run(
                         written_first, written_count)) {
                    const auto &b = binding;
                    if (b.placeholder && b.cast == ar.index().index())
                        named_template = analysis.index_of(b.placeholder);
                }
                if (named_template) {
                    if (!template_template_arg(
                            analysis.declared_of(named_template), 0))
                        return false;
                    continue;
                }
            }
            if (!type_operand_of_written(a))
                return false;
            continue;
        }
        bool literal = written_argument_is_primary(a);
        if (!literal) {
            enc.write(Terminal::XTemplateArgExpression);
            value_argument = true;
        }
        if (!expression_of_written(a))
            return false;
        if (!literal)
            enc.write(Terminal::EEnd);
    }
    enc.write(Terminal::EEnd);
    dependent = operand_dependent || value_argument;
    operand_dependent = saved_dependent || dependent;
    return true;
}

/* the qualifier Q of Q::name written in a dependent expression, a name (a
   template parameter, one an alias template bound) or a template-id
   (collect_written_casts gave its type): [abi:expressions]'
   <unresolved-type> for a template parameter, or the
   <unresolved-qualifier-level> of a class template's dependent
   specialization, or of an alias template's as written ([impl.clang]
   libc++'s _CheckOptionalArgsCtor<_Up>::), its <source-name> and
   <template-args>, which E closes; none not mangled.  t its type */
ItaniumMangler::QualifierLevel
ItaniumMangler::unresolved_qualifier_form(SyntaxElement q,
                                          QualifiedType &t) const
{
    FundamentalType keyword_type = FundamentalType::None;
    if (q.is(SyntaxKind::SimpleTemplateId)) {
        if (!recorded_type(q, t))
            return QualifierLevel::None;
    } else if (!q.is_token() || !q.is_identifier() ||
               !type_of_written_operand(q, t, keyword_type)) {
        return QualifierLevel::None;
    }
    const struct Type &r = record(t);
    /* (an alias template's template-id naming a parameter is mangled as
       written, below, as clang does) */
    if (r.kind == Type::Kind::TemplateParameter && !t.cv() &&
        !q.is(SyntaxKind::SimpleTemplateId))
        return QualifierLevel::TemplateParam;
    SimpleTemplateIdTemplateId id = template_id_written(q);
    if (r.kind == Type::Kind::Dependent && !t.cv() &&
        analysis.entity_table[r.entity].kind ==
            Entity::Kind::TemplateSpecialization &&
        analysis.entity_table[r.entity].instantiation) {
        if (analysis.template_template_parameter(
                analysis.specialized_template(r.entity).value()))
            return QualifierLevel::TemplateParam;
        if (!id || analysis.token_identifier(id.name().token()) ==
                       analysis.entity_table[r.entity].name)
            return QualifierLevel::Specialization;
    }
    if (id && id.name().is_identifier())
        return QualifierLevel::AliasTemplateId;
    return QualifierLevel::None;
}

/* and writes it */
bool ItaniumMangler::unresolved_qualifier_level(SyntaxElement q,
                                                QualifierLevel level,
                                                QualifiedType t)
{
    if (level == QualifierLevel::TemplateParam)
        return type(t);
    if (level == QualifierLevel::Specialization) {
        /* [impl.clang] the arguments written, not the defaulted ones */
        OwnedArray<SyntaxElement> written;
        if (q.is(SyntaxKind::SimpleTemplateId))
            template_arguments_written(q, written);
        uint32_t count = UINT32_MAX;
        if (!written.empty())
            count = written.size();
        EntityIndex s = record(t).entity;
        return source_name(analysis.entity_table[s].name) &&
               template_args(s, 0, false, count);
    }
    bool dependent = false;
    return source_name(analysis.token_identifier(
               template_id_written(q).name().token())) &&
           template_args_of_written(q, dependent);
}

/* [abi:expressions] <expression> ::= sp <expression>, a pack expansion */
bool ItaniumMangler::expression_list_of_written(SyntaxElement list)
{
    OwnedArray<SyntaxElement> items;
    for (auto item : list.items(SyntaxKind::InitializerList))
        items.append(item);
    for (size_t i = 0; i < items.size(); i++) {
        if (items[i].is(PreprocessingOpOrPunc::Ellipsis))
            continue;
        if (i + 1 < items.size() &&
            items[i + 1].is(PreprocessingOpOrPunc::Ellipsis)) {
            uint32_t count = 0;
            if (value_expansion(items[i], count)) {
                if (expansion_resolves_call(items[i]))
                    return refuse("a call whose expanded operands resolve it "
                                  "(clang's L _Z <encoding> E)");
                ScopedValue<uint32_t> element(pack_element, pack_element);
                for (uint32_t k = 0; k < count; k++) {
                    pack_element = k;
                    if (!expression_of_written(items[i]))
                        return false;
                }
                continue;
            }
            enc.write(Terminal::SpPackExpansionExpression);
        }
        if (!expression_of_written(items[i]))
            return false;
    }
    return true;
}

bool ItaniumMangler::expression_of_written(SyntaxElement expression)
{
    if (expression_of_written_forms(expression))
        return true;
    refuse_expression(expression);
    return false;
}

bool ItaniumMangler::expression_of_written_forms(SyntaxElement expression)
{
    if (expression.is_token())
        return primary_of_written(expression) == Form::Mangled;
    /* dispatch directly by syntax kind where unambiguous; fall through to
       the full list only for kinds with multiple possible ABI forms */
    switch (expression.kind()) {
    case SyntaxKind::RequiresExpression:
        return requires_expression_of_written(expression) == Form::Mangled;
    case SyntaxKind::FoldExpression:
        return fold_of_written(expression);
    case SyntaxKind::NewExpression:
        return new_of_written(expression) == Form::Mangled;
    case SyntaxKind::PostfixExpression: {
        Form r = cast_of_written(expression);
        if (r != Form::None)
            return r == Form::Mangled;
        return postfix_of_written(expression) == Form::Mangled;
    }
    case SyntaxKind::UnaryExpression: {
        Form r = sizeof_of_written(expression);
        if (r != Form::None)
            return r == Form::Mangled;
        return prefix_operator_of_written(expression) == Form::Mangled;
    }
    case SyntaxKind::CastExpression:
        return cast_of_written(expression) == Form::Mangled;
    default:
        break;
    }
    /* the forms in the order they are tried: a later one may match what an
       earlier one could not mangle (T(e) as a call) */
    Form (ItaniumMangler::*const forms[])(SyntaxElement) = {
        &ItaniumMangler::vendor_type_trait_of_written,
        &ItaniumMangler::sizeof_of_written,
        &ItaniumMangler::template_id_of_written,
        &ItaniumMangler::cast_of_written,
        &ItaniumMangler::prefix_operator_of_written,
        &ItaniumMangler::operator_of_written,
        &ItaniumMangler::unresolved_name_of_written,
        &ItaniumMangler::postfix_of_written,
        &ItaniumMangler::primary_of_written,
    };
    for (auto f : forms) {
        Form r = (this->*f)(expression);
        if (r != Form::None)
            return r == Form::Mangled;
    }
    return false;
}

ItaniumMangler::Form
ItaniumMangler::vendor_type_trait_of_written(SyntaxElement expression)
{
    /* [abi:expressions] a clang type trait of types, as clang mangles it:
       a vendor extended expression, u <source-name> <template-arg>* E
       (__is_same(T, U): u9__is_same <T> <U> E) */
    SyntaxElement trait;
    OwnedArray<SyntaxElement> arguments;
    if (type_trait_parts(expression, trait, arguments) && !arguments.empty()) {
        OwnedBuffer name;
        analysis.token_spelling(trait.token(), name.get());
        enc.write(Terminal::UVendorType);
        enc.source_name(name.data(), name.size());
        for (SyntaxElement a : arguments) {
            if (in_constraint()) {
                if (!type_argument_of_constraint(
                        analysis.declared_of(encoding_template), a))
                    return written_form(false);
                continue;
            }
            if (!a.is(SyntaxKind::TypeId))
                return written_form(false);
            while (a.is(SyntaxKind::TypeId, SyntaxKind::TypeSpecifierSeq) &&
                   only_child(a))
                a = only_child(a);
            auto b = written_binding(a);
            if (!b)
                return written_form(false);
            if (!type(b->type))
                return written_form(false);
        }
        enc.write(Terminal::EEnd);
        return written_form(true);
    }
    return Form::None;
}

ItaniumMangler::Form ItaniumMangler::sizeof_of_written(SyntaxElement expression)
{
    /* [abi:expressions] sizeof ... ( P ), P a template parameter pack of
       the template or of the class template it is a member of:

           <expression> ::= sZ <template-param>
                        ::= sZ <function-param>

       the second of a function parameter pack; [impl.clang] the parameter's position alone, T_ or T <n> _, at any
       depth */
    if (!expression.is(SyntaxKind::UnaryExpression))
        return Form::None;
    UnaryOperation unary(expression);
    if (UnaryOperationSizeofPack of = unary.sizeof_pack()) {
        /* (a pack an alias template's instantiation bound: [impl.clang]
           the alias's parameter's position) */
        uint32_t pack_id = analysis.token_identifier(of.pack().token());
        for (const auto &binding :
             analysis.written_bindings.run(written_first, written_count)) {
            const auto &b = binding;
            if (b.identifier == pack_id && b.pack_position) {
                sizeof_pack(b.pack_position - 1);
                return written_form(true);
            }
        }
        Optional<sema::Declared> pe = analysis.constraint_parameter(
            analysis.template_name_of(encoding_template), of.pack().token());
        if (!pe) {
            uint32_t parameter = analysis.function_parameter_position(
                analysis.template_name_of(encoding_template),
                of.pack().token());
            if (!parameter)
                return written_form(false);
            enc.write(Terminal::SZSizeofPack);
            referenced_function_param(parameter);
            return written_form(true);
        }
        sizeof_pack(analysis.entity_table[pe].value);
        return written_form(true);
    }
    /* [abi:expressions] sizeof and alignof of a type or an expression:

           <expression> ::= st <type>
                        ::= sz <expression>
                        ::= at <type>
                        ::= az <expression>

       [impl.clang] __alignof__ a vendor extended expression, u11__alignof__
       and its operand (a type, or X <expression> E), E */
    SyntaxElement keyword, operand;
    bool of_type = false;
    if (UnaryOperationOfType of = unary.of_type()) {
        keyword = of.keyword();
        operand = of.type();
        of_type = operand.is(SyntaxKind::TypeId);
    } else if (UnaryOperationOfExpression of_value = unary.of_expression()) {
        keyword = of_value.keyword();
        operand = of_value.operand();
    }
    if (keyword) {
        bool size = keyword.is(StandardKeyword::Sizeof);
        OwnedBuffer spelling;
        analysis.token_spelling(keyword.token(), spelling.get());
        bool vendor = !size && spelling.size() == 11 &&
                      !memcmp(spelling.data(), "__alignof__", 11);
        if (vendor) {
            enc.write(Terminal::UVendorType);
            enc.source_name("__alignof__");
            if (of_type) {
                if (!type_operand_of_written(operand))
                    return written_form(false);
            } else {
                enc.write(Terminal::XTemplateArgExpression);
                if (!expression_of_written(operand))
                    return written_form(false);
                enc.write(Terminal::EEnd);
            }
            enc.write(Terminal::EEnd);
            return written_form(true);
        }
        /* [abi:expressions] "If the operand of a sizeof or alignof
           operator is not instantiation-dependent it is encoded as an
           integer literal reflecting the result of the operator" (a type
           an alias template's instantiation bound, sizeof(R) of R = int:
           Lm4E) */
        if (of_type) {
            QualifiedType known;
            FundamentalType keyword_type = FundamentalType::None;
            if (type_of_written_operand(operand, known, keyword_type) &&
                known.bits &&
                !analysis.type_depends_on_template_parameter(known)) {
                uint64_t bytes = analysis.size_of_type(known);
                if (!size)
                    bytes = analysis.alignment_of_type(known);
                if (bytes)
                    return written_form(expr_primary_value(
                        FundamentalType::UnsignedLongInt, false, bytes));
            }
        }
        if (of_type) {
            if (size)
                enc.write(Terminal::StSizeofType);
            else
                enc.write(Terminal::AtAlignofType);
            return written_form(type_operand_of_written(operand));
        }
        if (size)
            enc.write(Terminal::SzSizeofExpression);
        else
            enc.write(Terminal::AzAlignofExpression);
        return written_form(expression_of_written(operand));
    }
    return Form::None;
}

ItaniumMangler::Form
ItaniumMangler::template_id_of_written(SyntaxElement expression)
{
    /* [abi:expressions] f<args> named unqualified (a callee): an
       <unresolved-name>'s <simple-id>, <source-name> <template-args>,
       each argument a type or X <expression> E */
    SimpleTemplateIdTemplateId template_id = template_id_written(expression);
    bool dependent = false;
    if (template_id && in_constraint()) {
        const Form known = known_specialization_of_constraint(expression, 0);
        if (known != Form::None)
            return known;
        return written_form(simple_id_of_written(expression, dependent));
    }
    if (template_id && template_id.name().is_identifier()) {
        SyntaxRef id = expression;
        for (const auto &binding :
             analysis.written_bindings.run(written_first, written_count)) {
            const auto &b = binding;
            if (!b.specialization || b.cast != id.index().index())
                continue;
            if (!expr_primary_external(analysis.declared_of(b.specialization)))
                return written_form(false);
            return written_form(true);
        }
        /* (a function template's name; an alias or class template's
           names a type, a functional cast: not mangled yet) */
        /* (the scope that wrote it first: an unrelated name of the same
           spelling in the declaring scope does not take its place) */
        Optional<sema::Declared> named = {};
        if (written_scope)
            named = analysis.constraint_name(analysis.scope_at(written_scope),
                                             template_id.name().token());
        if (!named)
            named = analysis.constraint_name(
                analysis.declaring_scope(encoding_template),
                template_id.name().token());
        /* (one only the scope of the alias template that wrote it sees, or a
           base class's: with no operands after it, not a cast) */
        SyntaxElement next = SyntaxElement::from_token(id.end_token());
        const bool operands = next.is(PreprocessingOpOrPunc::LeftParenthesis) ||
                              next.is(PreprocessingOpOrPunc::LeftBrace);
        if ((!named && operands) ||
            (named && !analysis.names_function_template(named.value()) &&
             !analysis.names_member_template(named.value()) &&
             !analysis.names_variable_template(named.value())))
            return written_form(false);
        if (!source_name(analysis.token_identifier(template_id.name().token())))
            return written_form(false);
        /* (with no argument that depends on a template parameter the
           specialization is known, and clang names it, L _Z <encoding> E:
           not mangled yet) */
        /* (the flag is this callee's alone: not its arguments') */
        const bool callee = callee_of_dependent_call;
        ScopedValue<bool> nested(callee_of_dependent_call, false);
        if (!template_args_of_written(expression, dependent))
            return written_form(false);
        if (!dependent && !callee)
            return written_form(
                refuse("a call of a specialization its arguments "
                       "resolve (clang's L _Z <encoding> E)"));
        return written_form(true);
    }
    return Form::None;
}

/* [abi:expressions] cv <type>'s operands: one expression, or _
   <expression>* E */
bool ItaniumMangler::cast_arguments_of_written(SyntaxElement list)
{
    uint32_t count = 0;
    for (auto argument : list.items(SyntaxKind::InitializerList)) {
        (void)argument;
        count++;
    }
    if (count != 1)
        enc.write(Terminal::Underscore);
    if (!expression_list_of_written(list))
        return false;
    if (count != 1)
        enc.write(Terminal::EEnd);
    return true;
}

/* [abi:expressions] the casts and the explicit type conversions, ( type-id ) e, the named casts, T(e), T{e}, T() */
ItaniumMangler::Form ItaniumMangler::cast_of_written(SyntaxElement expression)
{
    /* [abi:expressions]: ( type-id ) cast-expression, cv <type>
       <expression>, the type analysed with the alias's names bound */
    CastNotationCast cast;
    if (expression.is(SyntaxKind::CastExpression))
        cast = CastNotation(expression).cast();
    if (cast) {
        SyntaxRef r = expression;
        for (const auto &binding :
             analysis.written_bindings.run(written_first, written_count)) {
            const auto &b = binding;
            if (b.cast != r.index().index())
                continue;
            enc.write(Terminal::CvCast);
            return written_form(type_of_cast(b.type) &&
                                expression_of_written(cast.operand()));
        }
        /* a cast in a template's own requires-clause or noexcept-specifier:
           its type-id, analysed in the template's scope */
        QualifiedType written_type;
        if (encoding_template && cast.type().is(SyntaxKind::TypeId) &&
            analysis.constraint_type(
                analysis.template_name_of(encoding_template), cast.type(),
                written_type, analysis.class_or_none(constraint_members))) {
            enc.write(Terminal::CvCast);
            if (analysis.type_depends_on_template_parameter(written_type))
                operand_dependent = true;
            return written_form(type_of_cast(written_type) &&
                                expression_of_written(cast.operand()));
        }
        return written_form(false);
    }
    /* [abi:expressions] the named casts,

           <expression> ::= dc <type> <expression>
                        ::= sc <type> <expression>
                        ::= cc <type> <expression>
                        ::= rc <type> <expression>
     */
    PostfixOperationNamedCast named;
    if (expression.is(SyntaxKind::PostfixExpression))
        named =
            expression.postfix_expression().postfix_operation().named_cast();
    if (named && named.type_id().is(SyntaxKind::TypeId)) {
        Terminal named_cast = Terminal::EEnd;
        switch (named.keyword().keyword()) {
        case StandardKeyword::DynamicCast:
            named_cast = Terminal::DcDynamicCast;
            break;
        case StandardKeyword::StaticCast:
            named_cast = Terminal::ScStaticCast;
            break;
        case StandardKeyword::ConstCast:
            named_cast = Terminal::CcConstCast;
            break;
        case StandardKeyword::ReinterpretCast:
            named_cast = Terminal::RcReinterpretCast;
            break;
        default:
            break;
        }
        if (named_cast != Terminal::EEnd) {
            enc.write(named_cast);
            return written_form(type_operand_of_cast(named.type_id()) &&
                                expression_of_written(named.operand()));
        }
    }
    /* [abi:expressions] T(e), T(e, ...), T a type: a functional cast,

           <expression> ::= cv <type> <expression>
                        ::= cv <type> _ <expression>* E
     */
    WrittenCallParts parenthesized = parenthesized_of(expression);
    if (parenthesized.head && parenthesized.arguments) {
        SyntaxRef whole = expression;
        for (const auto &binding :
             analysis.written_bindings.run(written_first, written_count)) {
            const auto &b = binding;
            if (!b.placeholder || b.cast != whole.index().index())
                continue;
            enc.write(Terminal::CvCast);
            if (!template_template_arg(b.placeholder.value(), 0))
                return written_form(false);
            return written_form(
                cast_arguments_of_written(parenthesized.arguments));
        }
    }
    /* (T a name, a keyword, a template-id or a simple-type-specifier) */
    SyntaxElement head = parenthesized.head;
    bool type_head =
        (head.is_token() &&
         (head.is_identifier() || head.keyword() != StandardKeyword::None)) ||
        head.is(SyntaxKind::SimpleTemplateId, SyntaxKind::SimpleTypeSpecifier);
    if (head && type_head && parenthesized.arguments) {
        QualifiedType operand;
        FundamentalType keyword_type = FundamentalType::None;
        if (type_of_written_operand(head, operand, keyword_type)) {
            enc.write(Terminal::CvCast);
            if (!type_operand_of_written(head))
                return written_form(false);
            return written_form(
                cast_arguments_of_written(parenthesized.arguments));
        }
    }
    /* [abi:expressions] T{}, T a class the analysis recorded:

           <expression> ::= tl <type> <braced-expression>* E
     */
    SyntaxElement braced_type;
    BracedInitListBraced braced = braced_conversion_of(expression, braced_type);
    if (braced && braced_type.is_identifier()) {
        QualifiedType operand;
        FundamentalType keyword_type = FundamentalType::None;
        if (type_of_written_operand(braced_type, operand, keyword_type)) {
            enc.write(Terminal::TlBracedCast);
            if (!type_operand_of_written(braced_type))
                return written_form(false);
            /* (T{e, ...}: tl <type> <expression>* E) */
            if (braced.elements()) {
                if (!expression_list_of_written(braced.elements()))
                    return written_form(false);
            } else if (!default_constructor_arguments(operand)) {
                return written_form(false);
            }
            enc.write(Terminal::EEnd);
            return written_form(true);
        }
    }
    /* typename Q::name(...) and typename Q::name(): cv <type> ... */
    SyntaxElement typename_head = head;
    while (typename_head && typename_head.is_node() &&
           !typename_head.is(SyntaxKind::TypenameSpecifier) &&
           only_child(typename_head))
        typename_head = only_child(typename_head);
    if (typename_head && typename_head.is(SyntaxKind::TypenameSpecifier)) {
        enc.write(Terminal::CvCast);
        if (!typename_head_of_written(typename_head))
            return written_form(false);
        if (parenthesized.arguments)
            return written_form(
                cast_arguments_of_written(parenthesized.arguments));
        enc.write(Terminal::Underscore);
        enc.write(Terminal::EEnd);
        return written_form(true);
    }
    /* T(), T an alias template's parameter or the template's own type
       parameter: cv <type> _ E */
    if (head && type_head && !parenthesized.arguments) {
        QualifiedType operand;
        FundamentalType keyword_type = FundamentalType::None;
        if (type_of_written_operand(head, operand, keyword_type)) {
            enc.write(Terminal::CvCast);
            if (!type_operand_of_written(head))
                return written_form(false);
            enc.write(Terminal::Underscore);
            enc.write(Terminal::EEnd);
            return written_form(true);
        }
    }
    if (head.is_token() && head.keyword() == StandardKeyword::Void &&
        !parenthesized.arguments) {
        enc.write(Terminal::CvCast);
        enc.builtin_type(FundamentalType::Void);
        enc.write(Terminal::Underscore);
        enc.write(Terminal::EEnd);
        return written_form(true);
    }

    /* S<A>{x, y}: tl <type> <braced-expression>* E */
    if (braced) {
        SyntaxRef whole = expression;
        for (const auto &binding :
             analysis.written_bindings.run(written_first, written_count)) {
            const auto &b = binding;
            if (b.identifier || b.cast != whole.index().index())
                continue;
            enc.write(Terminal::TlBracedCast);
            if (!type(b.type))
                return written_form(false);
            if (braced.elements() &&
                !expression_list_of_written(braced.elements()))
                return written_form(false);
            if (!braced.elements() && !default_constructor_arguments(b.type))
                return written_form(false);
            enc.write(Terminal::EEnd);
            return written_form(true);
        }
    }
    return Form::None;
}

/* the expressions between the parentheses of a new-placement or a
   new-initializer: one expression, or a list of them */
bool ItaniumMangler::new_arguments_of_written(SyntaxElement parenthesized)
{
    bool mangled = true;

    for (SyntaxElement child : parenthesized.elements()) {
        if (!mangled || child.is(PreprocessingOpOrPunc::LeftParenthesis) ||
            child.is(PreprocessingOpOrPunc::RightParenthesis))
            continue;
        if (child.is(SyntaxKind::InitializerList))
            mangled = expression_list_of_written(child);
        else
            mangled = expression_of_written(child);
    }
    return mangled;
}

/* [abi:expressions] a new-expression of a single object,

       <expression> ::= [gs] nw <expression>* _ <type> E
                    ::= [gs] nw <expression>* _ <type> <initializer>

   (<initializer> ::= pi <expression>* E)

   the placement and the type as written ( ::new((void*)0) T(args...) ) */
ItaniumMangler::Form ItaniumMangler::new_of_written(SyntaxElement expression)
{
    if (!expression.is(SyntaxKind::NewExpression))
        return Form::None;
    OwnedArray<SyntaxElement> part;
    listed_elements(expression, part);
    size_t i = 0;
    bool global = false;
    if (i < part.size() && part[i].is(PreprocessingOpOrPunc::ColonColon)) {
        global = true;
        i++;
    }
    i++; /* new */
    SyntaxElement placement{};
    if (i < part.size() && part[i].is(SyntaxKind::NewPlacement))
        placement = part[i++];
    if (i >= part.size() || !part[i].is(SyntaxKind::NewTypeId))
        return written_form(false);
    SyntaxElement type_id = only_child(part[i++]);
    if (!type_id)
        return written_form(false);
    SyntaxElement initializer{};
    if (i < part.size())
        initializer = part[i++];
    if (i < part.size())
        return written_form(false);
    if (global)
        enc.write(Terminal::GsGlobalScope);
    enc.write(ItaniumOperator::NwNew);
    if (placement && !new_arguments_of_written(placement))
        return written_form(false);
    enc.write(Terminal::Underscore);
    if (!type_operand_of_written(type_id))
        return written_form(false);
    if (initializer) {
        if (!initializer.is(SyntaxKind::NewInitializer))
            return written_form(false);
        enc.write(Terminal::PiParenthesizedInitializer);
        if (!new_arguments_of_written(initializer))
            return written_form(false);
    }
    enc.write(Terminal::EEnd);
    return written_form(true);
}

/* [impl.clang] T{} of a class whose default constructor has parameters
   (Result(bool b = false)): clang mangles the constructor call's
   arguments, the default arguments as written (tlNS0_6ResultELb0EE; = 0
   for a bool is Li0E, = -1 ngLi1E); a class with no such constructor (an
   aggregate, X() with no parameter) has none.  A default argument other
   than a literal or a negated one is refused */
bool ItaniumMangler::default_constructor_arguments(QualifiedType t)
{
    const struct Type r = record(t);
    if (r.kind != Type::Kind::ClassType || !r.entity)
        return true;
    const Entity &c = analysis.entity_table[r.entity];
    if (c.kind != Entity::Kind::ClassType)
        return true;
    for (sema::Function k : analysis.constructors_of(c)) {
        const Entity &f = analysis.entity_table[k];
        const struct Type &ft = analysis.type_table[f.type.unqualified()];
        if (ft.kind != Type::Kind::Function || !ft.parameter_count ||
            ft.variadic || f.details().default_arguments != ft.parameter_count)
            continue;
        for (uint32_t i = 0; i < ft.parameter_count; i++) {
            SemanticAnalysis::WrittenDefaultLiteral w =
                analysis.default_argument_literal(analysis.function_of(k), i);
            if (w.literal == LiteralKind::None)
                return refuse("a default constructor's default argument "
                              "other than a literal or a negated one");
            if (w.negated)
                enc.write(ItaniumOperator::NgNegate);
            if (w.literal == LiteralKind::PointerLiteral)
                expr_primary_nullptr();
            else if (!expr_primary_value(w.type, false, w.value))
                return false;
        }
        return true;
    }
    return true;
}

ItaniumMangler::Form
ItaniumMangler::prefix_operator_of_written(SyntaxElement expression)
{
    /* [abi:expressions] <unary operator-name> <expression> */
    UnaryOperationPrefix prefix;
    if (expression.is(SyntaxKind::UnaryExpression))
        prefix = UnaryOperation(expression).prefix();
    if (prefix) {
        ItaniumOperator o = prefix_operator(operator_written(prefix.op(), 1));
        if (o != ItaniumOperator::None) {
            enc.write(o);
            return written_form(expression_of_written(prefix.operand()));
        }
    }
    return Form::None;
}

/* [abi:expressions] the conditional, comma and binary operators, and parentheses, which are not mangled */
ItaniumMangler::Form
ItaniumMangler::operator_of_written(SyntaxElement expression)
{
    /* [abi:expressions] c ? a : b is qu <expression> <expression>
       <expression> */
    ConditionalOperationConditional conditional;
    if (expression.is(SyntaxKind::ConditionalExpression))
        conditional = ConditionalOperation(expression).conditional();
    if (conditional && conditional.then()) {
        enc.write(ItaniumOperator::QuConditional);
        return written_form(expression_of_written(conditional.condition()) &&
                            expression_of_written(conditional.then()) &&
                            expression_of_written(conditional.otherwise()));
    }
    CommaExpressionComma comma;
    if (expression.is(SyntaxKind::Expression))
        comma = CommaExpression(expression).comma();
    if (comma) {
        enc.write(ItaniumOperator::CmComma);
        return written_form(expression_of_written(comma.left()) &&
                            expression_of_written(comma.right()));
    }
    /* [abi:expressions] a = b, a += b: aS, pL, ... */
    if (expression.is(SyntaxKind::AssignmentExpression) &&
        SyntaxRef(expression).size() == 3) {
        SyntaxRef n = expression;
        ItaniumOperator op = operator_written(
            syntax_operator(n.kind(), first_element(n.elements(1))), 2);
        if (op == ItaniumOperator::None)
            return written_form(false);
        enc.write(op);
        return written_form(
            expression_of_written(first_element(n.elements())) &&
            expression_of_written(first_element(n.elements(2))));
    }
    BinaryParts binary = binary_of(expression);
    if (binary && (expression.is(SyntaxKind::ConstraintLogicalOrExpression,
                                 SyntaxKind::ConstraintLogicalAndExpression) ||
                   expression.kind() == SyntaxKind::PmExpression ||
                   expression.kind() == SyntaxKind::AdditiveExpression ||
                   expression.kind() == SyntaxKind::MultiplicativeExpression ||
                   expression.kind() == SyntaxKind::ShiftExpression ||
                   expression.kind() == SyntaxKind::RelationalExpression ||
                   expression.kind() == SyntaxKind::EqualityExpression ||
                   expression.kind() == SyntaxKind::AndExpression ||
                   expression.kind() == SyntaxKind::ExclusiveOrExpression ||
                   expression.kind() == SyntaxKind::InclusiveOrExpression ||
                   expression.kind() == SyntaxKind::LogicalAndExpression ||
                   expression.kind() == SyntaxKind::LogicalOrExpression)) {
        ItaniumOperator op =
            operator_written(syntax_operator(expression.kind(), binary.op), 2);
        if (op == ItaniumOperator::None)
            return written_form(false);
        enc.write(op);
        return written_form(expression_of_written(binary.left) &&
                            expression_of_written(binary.right));
    }
    ParenthesizedOrThisParenthesized parenthesized;
    if (expression.is(SyntaxKind::PrimaryExpression))
        parenthesized = ParenthesizedOrThis(expression).parenthesized();
    if (parenthesized)
        return written_form(expression_of_written(parenthesized.expression()));

    return Form::None;
}

/* [abi:expressions] <simple-id> ::= <source-name> [ <template-args> ];
   dependent set when a template-arg depends on a template parameter */
bool ItaniumMangler::simple_id_of_written(SyntaxElement id, bool &dependent)
{
    SyntaxElement name = id;
    SimpleTemplateIdTemplateId written = template_id_written(id);
    if (written)
        name = written.name();
    if (!name.is_identifier() ||
        !source_name(analysis.token_identifier(name.token())))
        return false;
    bool of_arguments = false;
    if (written && !template_args_of_written(id, of_arguments))
        return false;
    dependent |= of_arguments;
    return true;
}

/* [abi:expressions] <unresolved-name> of names:: member, as it is written:

       sr <unresolved-type> <base-unresolved-name>
       srN <unresolved-type> <unresolved-qualifier-level>+ E <base-unresolved-name>
       [gs] sr <unresolved-qualifier-level>+ E <base-unresolved-name>

   the <unresolved-type> a template parameter T, or TT<args> of a template
   template-parameter; a level each other name, with its template-args (a
   namespace as written: std, not its inline namespace).  None: names alone,
   which lookup resolves (a namespace's member, an enumerator) */
ItaniumMangler::Form ItaniumMangler::unresolved_name_as_written(
    const OwnedArray<SyntaxElement> &names, bool global, SyntaxElement member)
{
    if (names.empty())
        return Form::None;
    SyntaxElement first = names[0];
    if (SimpleTemplateIdTemplateId id = template_id_written(first))
        first = id.name();
    if (!first.is_identifier())
        return written_form(false);
    EntityIndex t = encoding_template;
    QualifiedType first_type;
    QualifierLevel first_level = QualifierLevel::None;
    Optional<sema::Declared> parameter = {};
    if (!global && !in_constraint())
        first_level = unresolved_qualifier_form(names[0], first_type);
    if (!global && first_level == QualifierLevel::None)
        parameter = analysis.constraint_parameter(analysis.template_name_of(t),
                                                  first.token());
    bool as_written = static_cast<bool>(template_id_written(member)) ||
                      first_level != QualifierLevel::None || parameter;
    for (SyntaxElement name : names)
        as_written |= name.is(SyntaxKind::SimpleTemplateId);
    /* a member typedef, named in a requires-clause, of the class template
       t is a member of */
    if (!as_written && in_constraint() && names.size() == 1) {
        Optional<sema::Declared> alias = analysis.constraint_name(
            analysis.declaring_scope(t), first.token());
        as_written =
            alias &&
            analysis.entity_table[alias].kind == Entity::Kind::TypedefName &&
            analysis.entity_table[analysis.entity_table[alias].enclosing]
                .instantiation;
    }
    if (!as_written)
        return Form::None;
    if (global)
        enc.write(Terminal::GsGlobalScope);
    enc.write(Terminal::SrUnresolvedScope);
    size_t levels_from = 0;
    if (parameter || first_level == QualifierLevel::TemplateParam) {
        levels_from = 1;
        if (names.size() > 1)
            enc.write(Terminal::NNestedName);
        bool written = false;
        if (in_constraint())
            written =
                type_argument_of_constraint(analysis.declared_of(t), names[0]);
        else if (parameter)
            written = type(analysis.entity_table[parameter].type);
        else
            written = type(first_type);
        if (!written)
            return written_form(false);
    }
    bool dependent = in_constraint() || levels_from;
    for (size_t i = levels_from; i < names.size(); i++) {
        QualifiedType level_type;
        QualifierLevel level = QualifierLevel::None;
        if (!in_constraint())
            level = unresolved_qualifier_form(names[i], level_type);
        if (level != QualifierLevel::None) {
            dependent = true;
            if (!unresolved_qualifier_level(names[i], level, level_type))
                return written_form(false);
        } else if (!simple_id_of_written(names[i], dependent)) {
            return written_form(false);
        }
    }
    /* (with no dependent argument the member is known, and clang names it,
       L _Z <encoding> E: not mangled yet) */
    if (!dependent && member.is_identifier())
        return written_form(refuse("a member of a specialization its arguments "
                                   "resolve (clang's L _Z <encoding> E)"));
    if (names.size() > levels_from)
        enc.write(Terminal::EEnd);
    return written_form(simple_id_of_written(member, dependent));
}

ItaniumMangler::Form
ItaniumMangler::unresolved_name_of_written(SyntaxElement expression)
{
    /* a member whose qualifier does not depend (collect_written_calls):
       L _Z <encoding> E */
    if (expression.is(SyntaxKind::QualifiedId))
        if (EntityIndex member = written_call(expression))
            return written_form(
                expr_primary_external(analysis.declared_of(member)));
    /* (Q::template f<args>: the template keyword changes nothing mangled) */
    QualifiedIdWritten qualified;
    if (expression.is(SyntaxKind::QualifiedId))
        qualified = QualifiedId(expression).written();
    if (qualified && in_constraint() &&
        qualified.qualifier().is(SyntaxKind::NestedNameSpecifier) &&
        !constraint_depends(analysis.declared_of(encoding_template), expression,
                            0))
        for (NestedNameSpecifier::Part part :
             qualified.qualifier().nested_name_specifier().parts())
            if (part.name.is(SyntaxKind::SimpleTemplateId))
                return written_form(
                    refuse("a member of a known specialization in a "
                           "requires-clause (clang's L _Z <encoding> E)"));
    if (qualified &&
        qualified.qualifier().is(SyntaxKind::NestedNameSpecifier)) {
        NestedNameSpecifier qual =
            qualified.qualifier().nested_name_specifier();
        SyntaxElement member = qualified.name();
        bool global = qual.global();
        EntityIndex space = 0;
        if (in_constraint() && !global &&
            constraint_namespace(analysis.declared_of(encoding_template),
                                 qualified.qualifier(), space) &&
            space) {
            const Form known =
                known_specialization_of_constraint(member, space);
            if (known != Form::None)
                return known;
        }
        OwnedArray<SyntaxElement> names;
        for (NestedNameSpecifier::Part part : qual.parts())
            names.append(part.name);
        Form form = unresolved_name_as_written(names, global, member);
        if (form != Form::None)
            return form;
        if (member.is_identifier()) {
            EntityIndex scope = 0;
            bool first_lookup = !global;
            bool all_namespaces = true;
            for (SyntaxElement name : names) {
                if (!name.is_identifier())
                    return written_form(false);
                uint32_t id = analysis.token_identifier(name.token());
                EntityIndex next = 0;
                if (first_lookup) {
                    EntityIndex s =
                        analysis.entity_table[encoding_template].enclosing;
                    next =
                        analysis.constraint_qualifier(analysis.scope_at(s), id);
                    /* (a name written where the template is not: in an alias
                       template's default argument the signature names,
                       v::as of std::__detail's __get_t; the one namespace
                       of that name is meant, its names being all that is
                       mangled) */
                    if (!next) {
                        for (size_t i = 0; i < analysis.entity_table.size();
                             i++) {
                            auto k = EntityIndex(static_cast<uint32_t>(i));
                            if (analysis.entity_table[k].kind !=
                                    Entity::Kind::NamespaceEntity ||
                                analysis.entity_table[k].name != id)
                                continue;
                            if (next) {
                                next = 0;
                                break;
                            }
                            next = k;
                        }
                    }
                    first_lookup = false;
                } else {
                    next = analysis.entity_table.find(scope, id);
                }
                if (!next)
                    return written_form(false);
                scope = next;
                /* (a class that is no specialization, Utils::f, is a
                   qualifier level as a namespace is) */
                all_namespaces =
                    all_namespaces &&
                    (analysis.entity_table[scope].kind ==
                         Entity::Kind::NamespaceEntity ||
                     (analysis.entity_table[scope].kind ==
                          Entity::Kind::ClassType &&
                      !analysis.entity_table[scope].instantiation));
            }
            EntityIndex target = analysis.entity_table.find(
                scope, analysis.token_identifier(member.token()));
            /* ([namespace.unnamed]/1: a member of the namespace's unnamed
               namespace is found as the namespace's, json's
               ::nlohmann::to_json) */
            if (!target && analysis.entity_table[scope].kind ==
                               Entity::Kind::NamespaceEntity)
                target = analysis.namespace_member(
                    scope, analysis.token_identifier(member.token()));
            if (target &&
                analysis.entity_table[target].kind == Entity::Kind::Enumerator)
                return written_form(
                    expr_primary_of_enumerator(analysis.declared_of(target)));
            if (target &&
                analysis.entity_table[target].kind == Entity::Kind::Variable) {
                if (!expr_primary_external(analysis.declared_of(target)))
                    return written_form(false);
                return written_form(true);
            }
            /* [impl.clang] ns::f, a single function that is no template:
               lookup resolves it where the template is defined, and clang
               names it, L _Z <encoding> E */
            if (target && all_namespaces &&
                analysis.entity_table[target].kind == Entity::Kind::Function &&
                !analysis.entity_table[target].details().next_overload &&
                !analysis.names_function_template(
                    analysis.declared_or_none(target)))
                return written_form(
                    expr_primary_external(analysis.declared_of(target)));
            /* ns::f as a callee: [gs] sr <source-name of ns>+ E
               <source-name>, the namespaces as written (a function, or a
               name an inline namespace of ns holds); ::ns::f with gs */
            if (scope && all_namespaces &&
                (!target || analysis.entity_table[target].kind !=
                                Entity::Kind::Variable)) {
                if (global)
                    enc.write(Terminal::GsGlobalScope);
                enc.write(Terminal::SrUnresolvedScope);
                for (SyntaxElement name : names)
                    if (!source_name(analysis.token_identifier(name.token())))
                        return written_form(false);
                enc.write(Terminal::EEnd);
                return written_form(
                    source_name(analysis.token_identifier(member.token())));
            }
            return written_form(false);
        }
        return written_form(false);
    }

    return Form::None;
}

/* [abi:mangle.template-param] a non-type template parameter named in an
   expression: [impl.clang] a requires-clause is mangled unsubstituted and
   keeps the parameter's level; a specialization's signature is substituted,
   which leaves the template's own parameters as T_ */
bool ItaniumMangler::template_param_of_written(sema::Declared parameter)
{
    if (in_specialization_signature && !leveled_template &&
        analysis.constraint_parameter_is_own(
            analysis.template_name_of(encoding_template), parameter)) {
        template_param(analysis.entity_table[parameter].value);
        return true;
    }
    return template_param_of_constraint(encoding_template, parameter);
}

/* whether a type-id written in a cast names anything: (int)t does not, and
   is not type-dependent whatever t is */
bool ItaniumMangler::mentions_identifier(SyntaxElement e) const
{
    if (!e.is_node())
        return e.is_identifier();
    bool found = false;
    for (SyntaxElement part : SyntaxRef(e).elements())
        found = found || mentions_identifier(part);
    return found;
}

/* whether e names a function parameter of a dependent type */
bool ItaniumMangler::names_dependent_parameter(SyntaxElement e) const
{
    if (e.is_node()) {
        /* (sizeof x and alignof x are never type-dependent,
           [temp.dep.expr]/4) */
        SyntaxElement head = first_element(SyntaxRef(e).elements());
        if (head.is(StandardKeyword::Sizeof) ||
            head.is(StandardKeyword::Alignof))
            return false;
        /* a cast depends on its type alone, [temp.dep.expr]/3 */
        const bool cast = e.is(SyntaxKind::CastExpression) ||
                          head.is(StandardKeyword::StaticCast) ||
                          head.is(StandardKeyword::ReinterpretCast) ||
                          head.is(StandardKeyword::ConstCast) ||
                          head.is(StandardKeyword::DynamicCast);
        bool found = false;
        for (SyntaxElement part : SyntaxRef(e).elements()) {
            if (cast && part.is(PreprocessingOpOrPunc::RightParenthesis))
                break;
            if (cast && part.is(PreprocessingOpOrPunc::Greater))
                break;
            if (cast)
                found = found || mentions_identifier(part);
            else
                found = found || names_dependent_parameter(part);
        }
        return found;
    }
    if (!e.is_identifier())
        return false;
    uint32_t position = analysis.function_parameter_position(
        analysis.template_name_of(encoding_template), e.token());
    if (!position)
        return false;
    QualifiedType f = analysis.entity_table[encoding_template].type;
    /* (an enclosing class's expanded pack puts more or fewer entries in
       the list than the parameters written) */
    if (record(f).kind != Type::Kind::Function ||
        position > record(f).parameter_count)
        return false;
    return analysis.type_depends_on_template_parameter(
        analysis.type_table.parameters(f.unqualified())[position - 1]);
}

/* [abi:expressions] a call, a subscript and a member access */
ItaniumMangler::Form
ItaniumMangler::postfix_of_written(SyntaxElement expression)
{
    if (!expression.is(SyntaxKind::PostfixExpression))
        return Form::None;
    /* [abi:expressions] f(args): cl <expression> <expression>* E */
    WrittenCallParts call = parenthesized_of(expression);
    if (SyntaxElement base = call.head) {
        enc.write(ItaniumOperator::ClCall);
        EntityIndex resolved = written_call(expression);
        if (!resolved)
            resolved = constraint_callee(base);
        uint32_t unresolved_name = 0;
        if (!resolved && base.is_token() && !written_object_binding(base) &&
            !analysis.function_parameter_position(
                analysis.template_name_of(encoding_template), base.token()))
            unresolved_name = analysis.token_identifier(base.token());
        if (resolved) {
            if (!expr_primary_external(analysis.declared_of(resolved)))
                return written_form(false);
        } else if (unresolved_name &&
                   analysis.builtin_spelled(unresolved_name)) {
            /* [lex.name]/3 a __builtin_ function is one declaration, no
               overload set for argument-dependent lookup: clang's
               <expr-primary> L _Z <source-name> E, as of a function it
               resolved (L_Z16__builtin_invokeE) */
            enc.write(Terminal::LExprPrimary);
            enc.write(Terminal::UnderscoreZMangledName);
            if (!source_name(unresolved_name))
                return written_form(false);
            enc.write(Terminal::EEnd);
        } else if (unresolved_name) {
            /* [class.mfct.non-static]/2: a non-static member function
               named alone is (*this).name: dt de fpT <source-name> */
            EntityIndex member = analysis.entity_table.find(
                analysis.entity_table[encoding_template].enclosing,
                unresolved_name);
            if (member &&
                analysis.entity_table[member].kind == Entity::Kind::Function &&
                analysis.entity_table[member].nonstatic_member) {
                enc.write(Terminal::DtMemberAccess);
                enc.write(ItaniumOperator::DeDereference);
                enc.write(Terminal::FpTThisParameter);
            }
            if (!source_name(unresolved_name))
                return written_form(false);
        } else {
            const sema::Declared t = analysis.declared_of(encoding_template);
            if (in_constraint() && template_id_written(base) &&
                !constraint_depends(t, base, 0) &&
                (!call.arguments || !constraint_depends(t, call.arguments, 0)))
                return written_form(
                    refuse("a call of a known specialization in a "
                           "requires-clause (clang's L _Z <encoding> E)"));
            /* (with dependent arguments the call is unresolved, and its
               callee is named as written, [impl.clang]) */
            ScopedValue<bool> open(
                callee_of_dependent_call,
                call.arguments && names_dependent_parameter(call.arguments));
            if (!expression_of_written(base))
                return written_form(false);
        }
        ScopedValue<bool> nested(callee_of_dependent_call, false);
        if (call.arguments && !expression_list_of_written(call.arguments))
            return written_form(false);
        enc.write(Terminal::EEnd);
        return written_form(true);
    }
    PostfixOperation operation =
        expression.postfix_expression().postfix_operation();
    /* [abi:expressions] e1[e2]: ix <expression> <expression> */
    if (PostfixOperationSubscript subscript = operation.subscript()) {
        if (!subscript.index())
            return Form::None;
        enc.write(ItaniumOperator::IxSubscript);
        if (!expression_of_written(subscript.operand()))
            return written_form(false);
        ScopedValue<bool> nested(callee_of_dependent_call, false);
        return written_form(expression_of_written(subscript.index()));
    }
    PostfixOperationMemberAccess access = operation.member_access();
    if (!access)
        return Form::None;
    SyntaxElement member = access.member();
    auto member_access = [&] {
        if (access.op().is(PreprocessingOpOrPunc::Dot))
            enc.write(Terminal::DtMemberAccess);
        else
            enc.write(ItaniumOperator::PtArrow);
    };
    /* e.template f<A>: dt <expression> <source-name> <template-args> */
    if (access.template_keyword()) {
        SimpleTemplateIdTemplateId id = template_id_written(member);
        if (!id)
            return Form::None;
        if (!id.name().is_identifier())
            return written_form(false);
        member_access();
        bool dependent = false;
        return written_form(
            expression_of_written(access.object()) &&
            source_name(analysis.token_identifier(id.name().token())) &&
            template_args_of_written(member, dependent));
    }
    /* e.operator->: dt <expression> on <operator-name>, an operator
       token that names one operator whatever its operands (not (), []
       nor the array new and delete) */
    if (member.is(SyntaxKind::OperatorFunctionId)) {
        OperatorFunctionId id = member.operator_function_id();
        SyntaxElement symbol = id.symbol();
        if (id.is_array_form() ||
            symbol.is(PreprocessingOpOrPunc::LeftParenthesis) ||
            symbol.is(PreprocessingOpOrPunc::LeftBracket))
            return Form::None;
        ItaniumOperator named = operator_written(symbol, 2);
        if (named == ItaniumOperator::None ||
            operator_written(symbol, 1) != ItaniumOperator::None)
            return written_form(false);
        member_access();
        if (!expression_of_written(access.object()))
            return written_form(false);
        enc.write(Terminal::OnOperatorFunctionId);
        enc.write(named);
        return written_form(true);
    }
    if (member.is_token()) {
        member_access();
        return written_form(
            expression_of_written(access.object()) &&
            source_name(analysis.token_identifier(member.token())));
    }
    return Form::None;
}

/* [abi:expressions] an <expression> that is one token: a function parameter, a template parameter, an object or enumerator named, a literal */
ItaniumMangler::Form
ItaniumMangler::primary_of_written(SyntaxElement expression)
{
    if (!expression.is_token())
        return written_form(false);
    /* [abi:expressions] this: fpT.  Not in the "Tn" type before a
       template argument: [impl.clang] clang writes no Tn for a lambda's
       decltype(TT()(this)) parameter (PR45881) */
    if (expression.is(StandardKeyword::This) && !in_argument_parameter_type) {
        enc.write(Terminal::FpTThisParameter);
        return written_form(true);
    }
    if (requirement_parameters && expression.is_identifier()) {
        uint32_t id = analysis.token_identifier(expression.token());
        for (uint32_t i = 0; i < requirement_parameters->size(); i++) {
            if ((*requirement_parameters)[i].name != id)
                continue;
            function_param(i + 1, (*requirement_parameters)[i].cv,
                           in_head_constraint);
            return written_form(true);
        }
    }
    uint32_t parameter = analysis.function_parameter_position(
        analysis.template_name_of(encoding_template), expression.token());
    if (parameter) {
        referenced_function_param(parameter);
        return written_form(true);
    }
    /* an instantiation's pointer or reference parameter: the argument,
       [abi:expressions] [ad] L _Z <encoding> E */
    if (auto b = written_object_binding(expression)) {
        if (record(b->type).kind != Type::Kind::LvalueReference)
            enc.write(ItaniumOperator::AdAddressOf);
        if (!expr_primary_external(analysis.declared_of(b->specialization)))
            return written_form(false);
        return written_form(true);
    }
    /* a name an alias template bound to a value-dependent argument or a
       parameter */
    if (expression.is_identifier()) {
        uint32_t id = analysis.token_identifier(expression.token());
        for (const auto &binding :
             analysis.written_bindings.run(written_first, written_count)) {
            const auto &b = binding;
            if (b.identifier != id || !b.specialization)
                continue;
            Entity::Kind kind = analysis.entity_table[b.specialization].kind;
            if (kind == Entity::Kind::DependentValue)
                return written_form(dependent_value(
                    analysis.declared_of(b.specialization), false));
            if (kind == Entity::Kind::None) {
                template_param(analysis.entity_table[b.specialization].value);
                return written_form(true);
            }
        }
    }
    /* an element of the class's index pack: its value */
    if (auto b = written_value_binding(expression))
        return written_form(expr_primary_of_enumerator(
            analysis.declared_of(b->specialization)));
    if (in_constraint() &&
        !analysis.constraint_parameter(
            analysis.template_name_of(encoding_template), expression.token()) &&
        expr_primary_of_variable(encoding_template, expression))
        return Form::Mangled;
    /* [expr.prim.id] a non-static data member named in a member's
       signature, (*this).name: dt de fpT <source-name> */
    if (expression.is_identifier()) {
        EntityIndex member = analysis.entity_table.find(
            analysis.entity_table[encoding_template].enclosing,
            analysis.token_identifier(expression.token()));
        if (member && analysis.entity_table[member].nonstatic_member &&
            analysis.entity_table[member].kind == Entity::Kind::Variable) {
            enc.write(Terminal::DtMemberAccess);
            enc.write(ItaniumOperator::DeDereference);
            enc.write(Terminal::FpTThisParameter);
            return written_form(
                source_name(analysis.token_identifier(expression.token())));
        }
    }
    /* a non-type template parameter: its <template-param>
       ([abi:mangle.template-param]) */
    if (expression.is_identifier())
        if (Optional<sema::Declared> pe = analysis.constraint_parameter(
                analysis.template_name_of(encoding_template),
                expression.token()))
            return written_form(template_param_of_written(pe.value()));
    if (expression.is_identifier()) {
        Optional<sema::Declared> named = analysis.constraint_name(
            analysis.declaring_scope(encoding_template), expression.token());
        if (named &&
            analysis.entity_table[named].kind == Entity::Kind::Enumerator)
            return written_form(expr_primary_of_enumerator(named.value()));
        /* [abi:expressions] a variable of a namespace or a static member of
           the template's scope, named in a dependent expression: its
           <expr-primary>, L _Z <encoding> E (a constant k: L_ZL1kE) */
        if (named &&
            analysis.entity_table[named].kind == Entity::Kind::Variable &&
            !analysis.entity_table[named].nonstatic_member)
            return written_form(expr_primary_external(named.value()));
    }

    /* [abi:expressions] true and false: L b 1 E, L b 0 E */
    if (expression.is(StandardKeyword::True) ||
        expression.is(StandardKeyword::False)) {
        expr_primary_value(FundamentalType::Bool, false,
                           expression.is(StandardKeyword::True));
        return written_form(true);
    }
    /* [abi:mangling.literal]: nullptr is its type alone */
    if (expression.is(StandardKeyword::Nullptr)) {
        expr_primary_nullptr();
        return written_form(true);
    }
    return written_form(expr_primary_of_integer_literal(expression.token()));
}

} // namespace cplusplus
