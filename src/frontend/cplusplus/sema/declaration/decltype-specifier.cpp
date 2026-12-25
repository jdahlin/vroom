/*
 * decltype-specifier.cpp: [dcl.type.decltype] Decltype specifiers: the type
 * a decltype-specifier denotes (/1).  The grammar is in decl-specifier.cpp.
 *
 * Not analysed: an operand naming a non-type template-parameter (/1's
 * second case, which has no rules yet), and
 * /2's prvalue of incomplete or abstract class type.
 */
#include "common/hash.h"
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"
#include "common/span.h"

namespace cplusplus
{

/* whether operand is an unparenthesized id-expression or class member
   access ([dcl.type.decltype]/1's third case) */
bool SemanticAnalysis::names_entity(SyntaxElement operand) const
{
    if (operand.is_token())
        return operand.is_identifier();
    if (operand.is(SyntaxKind::QualifiedId))
        return true;
    /* (a function template-id, g<int>, is an id-expression as well) */
    if (operand.is(SyntaxKind::SimpleTemplateId))
        return true;
    if (!operand.is(SyntaxKind::PostfixExpression) || operand.size() != 3)
        return false;
    return static_cast<bool>(operand.postfix_operation().member_access());
}

/*
 * [dcl.type.decltype]/1: "otherwise, if E is an unparenthesized
 * id-expression or an unparenthesized class member access, decltype(E) is
 * the type of the entity named by E. ... otherwise, if E is an xvalue,
 * decltype(E) is T&&, where T is the type of E; otherwise, if E is an
 * lvalue, decltype(E) is T&, where T is the type of E; otherwise,
 * decltype(E) is the type of E."
 */
bool SemanticAnalysis::decltype_of(const ExpressionMeaning &m, bool named,
                                   QualifiedType &type)
{
    if (named) {
        if (!m.node)
            return false;
        /* "if E is an unparenthesized id-expression naming a structured
           binding ([dcl.struct.bind]), decltype(E) is the referenced type
           as given in the specification of the structured binding
           declaration" */
        if (m.binding) {
            type = entity_table[m.binding].type;
            return true;
        }
        const SemanticNode &n = semantics[m.node];
        if (n.kind == SemanticNode::Kind::Entity &&
            n.as<SemanticNode::Kind::Entity>().entity()) {
            type = n.declared_a().entity().type;
            /* a class template-parameter's name: its declared type, not
               its object's const one ([temp.param]/8) */
            if (n.declared_a().entity().details().template_parameter_object)
                type = QualifiedType::make(type.unqualified(), cv_none);
            return true;
        }
        if (n.kind == SemanticNode::Kind::Member &&
            n.as<SemanticNode::Kind::Member>().member()) {
            type = n.declared_b().entity().type;
            return true;
        }
        /* [expr.ref]/4: a static member named through an object, e.g.
           obj.kSize: the object evaluated, then the member's own type */
        if (n.kind == SemanticNode::Kind::Comma &&
            n.as<SemanticNode::Kind::Comma>().right() &&
            semantics[n.as<SemanticNode::Kind::Comma>().right()].kind ==
                SemanticNode::Kind::Entity &&
            semantics[n.as<SemanticNode::Kind::Comma>().right()]
                .as<SemanticNode::Kind::Entity>()
                .entity()) {
            type = entity_table
                       [semantics[n.as<SemanticNode::Kind::Comma>().right()]
                            .entity_a()]
                           .type;
            return true;
        }
        /* a function template-id (g<int>, one of a specialization): the
           type of the function it names, not a reference to it */
        if (type_table[m.type.unqualified()].kind == Type::Kind::Function &&
            m.category == ValueCategory::Lvalue) {
            type = m.type;
            return true;
        }
        /* an enumerator, or a non-type template parameter of a non-class
           type, whose argument replaced it ([temp.param]/6: a prvalue; a
           function's or member's address, a null pointer, a constant):
           the prvalue's type, which is the parameter's after any type
           deduction ([dcl.type.decltype]/1.3), the other id-expressions
           being lvalues */
        if (m.category == ValueCategory::Prvalue) {
            type = m.type;
            return true;
        }
        return false;
    }
    const struct Type record = type_table[m.type.unqualified()];
    if (record.kind == Type::Kind::None ||
        record.kind == Type::Kind::Placeholder ||
        record.kind == Type::Kind::Dependent)
        return false;
    TypeIndex reference = 0;
    if (m.category == ValueCategory::Xvalue)
        reference = type_table.rvalue_reference_to(m.type);
    if (m.category == ValueCategory::Lvalue)
        reference = type_table.lvalue_reference_to(m.type);
    type = m.type;
    if (m.xvalue_lane) {
        /* [ext:gnu_vector_size] */
        reference = type_table.rvalue_reference_to(
            QualifiedType::make(m.type.unqualified(), m.xvalue_lane_cv));
    }
    if (reference)
        type = QualifiedType::make(reference, cv_none);
    return true;
}

/*
 * [dcl.type.decltype]:
 *
 *     decltype-specifier:
 *         decltype ( expression )
 *
 * "The operand of the decltype specifier is an unevaluated operand".
 */
AnalysisResult SemanticAnalysis::decltype_type(SyntaxRef n, QualifiedType &type)
{
    if (n.size() != 4)
        return not_supported_because(
            n, "dcl.type.decltype",
            "a decltype-specifier of an unexpected shape");
    SyntaxElement operand = DecltypeSpecifier(n).written().operand();
    /* [ext:clang_pack_indexing] an unparenthesized E...[I] is its element's
       unparenthesized id-expression (not a type-dependent one, below) */
    uint32_t element = 0;
    bool indexed = false;
    if (operand.is_node() && operand.is(SyntaxKind::ClangPackIndexExpression)) {
        bool dependent = false;
        VTRY(r, pack_index(operand, element, dependent));
        if (!dependent) {
            indexed = true;
            operand = first_element(operand.elements());
        }
    }
    ExpansionScope scope(*this, indexed, element);
    if (operand.is_token() && operand.is_identifier()) {
        LookupResult found = lookup_unqualified(
            tokens.identifier(operand.token()), LookupFilter::Any);
        Optional<sema::Declared> named = found.entity;
        if (!named && !found.ambiguous)
            named = found.unknown_entity;
        if (named && entity_table[named].kind == Entity::Kind::None &&
            !entity_table[named].held_by_template &&
            entity_table[named].type.unqualified() &&
            !contains_placeholder(entity_table[named].type) &&
            !depends_on_template_parameter(entity_table[named].type)) {
            type = entity_table[named].type;
            return AnalysisResult::WellFormed;
        }
    }
    /* an operand that names a template parameter (or a type that depends
       on one) is type-dependent ([temp.dep.expr]): not analysed */
    if (!indexed && names_dependent_entity(n.first_token(), n.end_token())) {
        /* [temp.dep.expr]/4: "Expressions of the following forms are never
           type-dependent (because the type of the expression cannot be
           dependent): ... sizeof unary-expression, sizeof ( type-id ),
           sizeof ... ( identifier ), alignof ( type-id )": decltype of one
           is std::size_t, whatever the operand names (sizeof or alignof
           first) */
        SyntaxElement inner = operand;
        while (inner.is_node() && inner.size() == 1)
            inner = first_element(inner.elements());
        /* ([temp.over.link]/5: in the template's own declaration it is
           the expression's decltype all the same, a distinct type the
           mangling spells as written, [abi:mangle.decltype]) */
        if (inner.is_node() && inner.is(SyntaxKind::UnaryExpression) &&
            inner.size() > 1 &&
            (first_element(inner.elements()).is(StandardKeyword::Sizeof) ||
             first_element(inner.elements()).is(StandardKeyword::Alignof)) &&
            (instantiating || class_instantiating || substituting)) {
            type = QualifiedType::make(
                type_table.fundamental(size_fundamental_type()), cv_none);
            return AnalysisResult::WellFormed;
        }
        /* [temp.dep.type]/10.3: "denoted by decltype(expression), where
           expression is type-dependent" a dependent type, in a template's
           own declaration (an instantiation's names are bound to
           arguments) */
        if (instantiating || class_instantiating || substituting)
            return not_supported_because(n, "temp.dep.expr",
                                         "a type-dependent decltype operand "
                                         "while instantiating or substituting");
        type = QualifiedType::make(dependent_written_type(n), cv_none);
        return AnalysisResult::WellFormed;
    }
    ExpressionMeaning m;
    unevaluated++;
    unevaluated_operator++;
    AnalysisResult r = with_value(atomic_object_operand, true,
                                  [&] { return expression(operand, m); });
    unevaluated_operator--;
    unevaluated--;
    if (r != AnalysisResult::WellFormed)
        return r;
    if (m.bit_field_width && !names_entity(operand))
        return not_supported_because(
            n, "class.bit",
            "decltype of a bit-field expression that is no name");
    bool named = names_entity(operand);
    /* [dcl.type.decltype]/1: the name of a variable a lambda captured is the
       entity's, not the closure member's, type */
    if (named && m.node && operand.is_token() && operand.is_identifier() &&
        semantics[m.node].kind == SemanticNode::Kind::Member) {
        sema::Scope owner = semantics[m.node].declared_b().enclosing();
        LookupResult found = lookup_unqualified(
            tokens.identifier(operand.token()), LookupFilter::Any);
        if (!owner.is_global() && entity_table[owner].details().lambda &&
            found.entity &&
            entity_table[found.entity].kind == Entity::Kind::Variable) {
            type = entity_table[found.entity].type;
            return AnalysisResult::WellFormed;
        }
    }
    if (!decltype_of(m, named, type))
        return not_supported_because(
            n, "dcl.type.decltype",
            "an operand whose decltype cannot be determined");
    /* [ext:clang_vla] a variable length array type is the declaration's
       own: clang refuses it as a template argument and in the type traits */
    if (has_variable_bound(type))
        return not_supported_because(n, "dcl.array",
                                     "decltype of a variable length array");
    return AnalysisResult::WellFormed;
}

/* whether one of the arguments a pack is bound to is a type that depends
   on a template parameter ([temp.dep.type]/10.3): an alias template used
   in another template's declaration */
bool SemanticAnalysis::pack_depends(sema::Declared pack) const
{
    for (uint32_t i = 0; i < entity_table[pack].member_count; i++) {
        Optional<sema::Declared> a =
            declared_or_none(pack_elements[entity_table[pack].value + i]);
        if (a && entity_table[a.value()].kind == Entity::Kind::TypedefName &&
            depends_on_template_parameter(entity_table[a.value()].type))
            return true;
    }
    return false;
}

/* whether a name in [first, end) denotes a template parameter, or a
   variable or type whose type depends on one ([temp.dep.expr]); a
   function template's type depends on its own parameters, not the
   call's: only parameters, packs, variables and type names count */
bool SemanticAnalysis::names_dependent_entity(TokenIndex first,
                                              TokenIndex end) const
{
    for (TokenIndex t = first; t < end; t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        LookupResult found =
            lookup_unqualified(tokens.identifier(t), LookupFilter::Any);
        Optional<sema::Declared> e = found.entity;
        if (!e && !found.ambiguous && found.unknown_entity &&
            !entity_table[found.unknown_entity].held_by_template)
            e = found.unknown_entity;
        if (!e) {
            /* (lookup leaves a pack's name unknown outside a pattern) */
            Optional<sema::Pack> pack = find_pack(tokens.identifier(t));
            if (pack && pack_depends(pack.value()))
                return true;
            continue;
        }
        Entity::Kind k = entity_table[e].kind;
        /* [temp.dep.constexpr]/2: a template parameter bound to a
           value-dependent argument (an alias template's, N = sizeof...(T))
           names that expression */
        if (k == Entity::Kind::DependentValue)
            return true;
        /* (an instantiation's pointer or reference parameter is its
           argument, [temp.dep.expr]) */
        if (k == Entity::Kind::None && entity_table[e].argument_bound &&
            address_parameter_type(entity_table[e].type) &&
            !depends_on_template_parameter(entity_table[e].type))
            continue;
        if ((k == Entity::Kind::None &&
             (entity_table[e].template_record ||
              (entity_table[e].argument_bound &&
               depends_on_template_parameter(entity_table[e].type)))) ||
            is_template_template_parameter(e.value()))
            return true;
        if ((k == Entity::Kind::Variable || k == Entity::Kind::TypedefName) &&
            depends_on_template_parameter(entity_table[e].type))
            return true;
    }
    return false;
}

bool SemanticAnalysis::names_keyword(TokenIndex first, TokenIndex end,
                                     StandardKeyword keyword) const
{
    for (TokenIndex t = first; t < end; t++)
        if (tokens[t].kind == TokenKind::Keyword &&
            syntax_parser.keyword_of(tokens[t]) == keyword)
            return true;
    return false;
}

/* [temp.dep.type]: whether the decl-specifier-seq or type written names a
   template argument, or a class of the instantiation; false also where it is
   not known (an operand within the type) */
bool SemanticAnalysis::specifiers_name_argument(SyntaxElement written,
                                                unsigned depth) const
{
    if (!written || depth >= 8)
        return false;
    TokenIndex end = first_token(written) + 1;
    if (written.is_node())
        end = written.end_token();
    if (names_keyword(first_token(written), end, StandardKeyword::Decltype) ||
        names_keyword(first_token(written), end, StandardKeyword::Sizeof))
        return false;
    bool named = false;
    for (TokenIndex t = first_token(written); t < end; t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        const Optional<sema::Declared> e =
            lookup_unqualified(tokens.identifier(t), LookupFilter::Any).entity;
        if (!e)
            continue;
        const Entity &x = entity_table[e];
        if (x.argument_bound ||
            (x.kind == Entity::Kind::ClassType &&
             (x.instantiation || entity_table[x.enclosing].instantiation)))
            named = true;
        else if (x.kind == Entity::Kind::TypedefName && x.first_declaration)
            named = named ||
                    specifiers_name_argument(
                        aliased_type(
                            entity_table.declaration(x.first_declaration).node),
                        depth + 1);
    }
    return named;
}

/* the parameter-declaration of name in function-definition or
   lambda-expression within, before its body */
SyntaxElement SemanticAnalysis::parameter_declared(SyntaxElement within,
                                                   uint32_t name) const
{
    if (!within.is_node() ||
        within.is(SyntaxKind::FunctionBody, SyntaxKind::CompoundStatement))
        return {};
    const bool parameter = within.is(SyntaxKind::ParameterDeclaration);
    for (SyntaxElement part : within.elements()) {
        if (!parameter) {
            if (SyntaxElement found = parameter_declared(part, name))
                return found;
            continue;
        }
        if (part.is(SyntaxKind::DeclSpecifierSeq,
                    SyntaxKind::AttributeSpecifierSeq))
            continue;
        const TokenIndex id = declarator_id(part);
        if (id && tokens.identifier(id) == name)
            return within;
    }
    return {};
}

/* [temp.dep.expr]: whether expression a, analysed in an instantiation, is
   type-dependent in the template: this, a variable whose type is declared
   with a template argument (T *p; one of a placeholder type by its
   initializer), an operator's result on one, a function's called by its
   unqualified name with one.  False also where it is not known */
bool SemanticAnalysis::names_template_argument(SyntaxElement a,
                                               unsigned depth) const
{
    while (
        a.is(SyntaxKind::PrimaryExpression) && a.size() == 3 &&
        first_element(a.elements()).is(PreprocessingOpOrPunc::LeftParenthesis))
        a = first_element(a.elements(1));
    if (depth >= 8)
        return false;
    if (a.is(StandardKeyword::This)) {
        const Optional<sema::Class> c = current_class();
        return c && entity_table[*c].instantiation;
    }
    if (a.is(SyntaxKind::UnaryExpression) && a.size() == 2 &&
        !first_element(a.elements()).is(StandardKeyword::Sizeof))
        return names_template_argument(last_element(a.elements()), depth + 1);
    if (a.is(SyntaxKind::PostfixExpression)) {
        const PostfixOperationCall call =
            SyntaxRef(a).postfix_operation().call();
        if (!call || !call.callee().is_identifier() || !call.arguments())
            return false;
        const Optional<sema::Declared> f =
            lookup_unqualified(tokens.identifier(call.callee().token()),
                               LookupFilter::Any)
                .entity;
        if (!f || entity_table[f].kind != Entity::Kind::Function)
            return false;
        if (!call.arguments().is(SyntaxKind::InitializerList))
            return names_template_argument(call.arguments(), depth + 1);
        bool named = false;
        for (SyntaxElement argument : call.arguments().elements())
            named = named || names_template_argument(argument, depth + 1);
        return named;
    }
    if (!a.is_identifier())
        return false;
    const Optional<sema::Declared> e =
        lookup_unqualified(tokens.identifier(a.token()), LookupFilter::Any)
            .entity;
    if (!e || entity_table[e].kind != Entity::Kind::Variable ||
        !entity_table[e].first_declaration)
        return false;
    SyntaxElement d(
        entity_table.declaration(entity_table[e].first_declaration).node);
    if (!d.is(SyntaxKind::SimpleDeclaration))
        d = parameter_declared(d, entity_table[e].name);
    if (!d)
        return false;
    SyntaxElement specifiers;
    OwnedArray<SyntaxElement> declarators;
    for (SyntaxElement part : d.elements()) {
        if (part.is(SyntaxKind::DeclSpecifierSeq))
            specifiers = part;
        if (part.is(SyntaxKind::InitDeclarator))
            declarators.append(part);
        if (part.is(SyntaxKind::InitDeclaratorList))
            for (SyntaxElement one : part.elements())
                if (one.is(SyntaxKind::InitDeclarator))
                    declarators.append(one);
    }
    SyntaxElement initializer;
    for (SyntaxElement one : declarators) {
        const TokenIndex id = declarator_id(first_element(one.elements()));
        if (id && tokens.identifier(id) == entity_table[e].name)
            initializer = last_element(one.elements());
    }
    if (specifiers_name_argument(specifiers, 0))
        return true;
    if (!specifiers.is_node() ||
        !names_keyword(specifiers.first_token(), specifiers.end_token(),
                       StandardKeyword::Auto))
        return false;
    /* ([dcl.spec.auto]/2: a parameter's is an invented template parameter) */
    if (d.is(SyntaxKind::ParameterDeclaration))
        return true;
    return initializer.is(SyntaxKind::BraceOrEqualInitializer) &&
           first_element(initializer.elements())
               .is(PreprocessingOpOrPunc::Equal) &&
           names_template_argument(last_element(initializer.elements()),
                                   depth + 1);
}

/* whether no name in x names a template parameter or a type that depends
   on one: x can be analysed where it is written */
bool SemanticAnalysis::names_nothing_dependent(SyntaxRef x)
{
    for (TokenIndex t = x.first_token(); t < x.end_token(); t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        uint32_t id = tokens.identifier(t);
        Optional<sema::Declared> e =
            lookup_unqualified(id, LookupFilter::Any).entity;
        if (find_pack(id))
            return false;
        if (e && depends_on_template_parameter(entity_table[e].type))
            return false;
    }
    return true;
}

bool SemanticAnalysis::ends_in_ellipsis(SyntaxElement a) const
{
    return a.is_node() &&
           last_element(a.elements()).is(PreprocessingOpOrPunc::Ellipsis);
}

/* a pack of values an instantiation bound (empty: any bound pack that
   does not depend, whose expansion is nothing either way) */
bool SemanticAnalysis::value_pack(sema::Declared pack) const
{
    for (uint32_t i = 0; i < entity_table[pack].member_count; i++) {
        Optional<sema::Declared> a =
            declared_or_none(pack_elements[entity_table[pack].value + i]);
        if (!a || entity_table[a.value()].kind != Entity::Kind::Enumerator)
            return false;
    }
    return true;
}

/* [impl.clang] a call of a function named by a qualified-id or an
   identifier (dragonbox's min_(-max_k, min_k)) none of whose
   operands depends on a template parameter (libc++'s
   std::get<_Idx>(__bound_args_) in a call wrapper's member): the
   specialization it calls, which clang names (L _Z <encoding> E); in an
   expansion over an index pack of the class, one for each element */
void SemanticAnalysis::collect_written_calls(SyntaxElement x, uint32_t element,
                                             OwnedArray<WrittenBinding> &found)
{
    if (!x.is_node())
        return;
    if (x.is(SyntaxKind::InitializerList)) {
        OwnedArray<SyntaxElement> items;
        for (auto item : x.items(SyntaxKind::InitializerList))
            items.append(item);
        for (size_t i = 0; i < items.size(); i++) {
            if (items[i].is(PreprocessingOpOrPunc::Ellipsis))
                continue;
            bool expanded = i + 1 < items.size() &&
                            items[i + 1].is(PreprocessingOpOrPunc::Ellipsis);
            if (!expanded) {
                collect_written_calls(items[i], element, found);
                continue;
            }
            if (!items[i].is_node())
                continue;
            uint32_t count = 0;
            bool own = false;
            if (!expansion_count(items[i].first_token(), items[i].end_token(),
                                 count, own) ||
                own)
                continue;
            for (uint32_t k = 0; k < count; k++)
                collect_written_calls(items[i], k, found);
        }
        return;
    }
    PostfixOperationCall call = x.postfix_operation().call();
    if (call &&
        (call.callee().is(SyntaxKind::QualifiedId) ||
         call.callee().is_identifier() ||
         call.callee().is(SyntaxKind::SimpleTemplateId)) &&
        !names_dependent_entity(x.first_token(), x.end_token())) {
        size_t unsupported_before = unsupported.size();
        ExpressionMeaning m;
        AnalysisResult r = AnalysisResult::WellFormed;
        {
            ExpansionScope expanding_pattern(*this, element != UINT32_MAX,
                                             element);
            unevaluated++;
            r = expression(x, m);
            unevaluated--;
        }
        unsupported.resize(unsupported_before);
        if (r == AnalysisResult::WellFormed && m.node &&
            semantics[m.node].kind == SemanticNode::Kind::Call) {
            SemanticIndex callee =
                semantics[m.node].as<SemanticNode::Kind::Call>().callee();
            if (callee &&
                semantics[callee].kind == SemanticNode::Kind::Entity) {
                WrittenBinding b;
                SyntaxRef whole = x;
                b.cast = whole.index().index();
                b.element = element;
                b.specialization =
                    semantics[callee].as<SemanticNode::Kind::Entity>().entity();
                b.type = m.type;
                found.append(b);
            }
        }
    }
    /* C<args>::name of a class known once the enclosing class template's
       arguments are (fp<R>::value in a member of D<long>), a static data
       member */
    if (x.is(SyntaxKind::QualifiedId) &&
        !names_dependent_entity(x.first_token(), x.end_token())) {
        QualifiedIdWritten id = x.qualified_id().written();
        QualifierSegments path(id.qualifier());
        size_t unsupported_before = unsupported.size();
        NominatedScope scope;
        LookupResult member;
        if (id.name().is_identifier() && !path.names.empty() &&
            path.names.back().is(SyntaxKind::SimpleTemplateId) &&
            nested_name_specifier(id.qualifier()).into(scope) ==
                AnalysisResult::WellFormed &&
            !scope.entity.is_global())
            member = lookup_qualified(scope.entity,
                                      tokens.identifier(id.name().token()),
                                      LookupFilter::Any);
        unsupported.resize(unsupported_before);
        if (member.entity &&
            entity_table[member.entity].kind == Entity::Kind::Variable &&
            !entity_table[member.entity].nonstatic_member) {
            WrittenBinding b;
            b.cast = SyntaxRef(x).index().index();
            b.element = element;
            b.specialization = index_of(member.entity);
            found.append(b);
        }
    }
    for (SyntaxElement c : x.elements())
        collect_written_calls(c, element, found);
}

/* [impl.clang] a pack expansion among a template-id's written arguments whose pattern
   names a pack an enclosing instantiation bound (libc++'s
   _And<_IsDefault<_Tp>...> in tuple's constructors): the pattern's type for
   each element, which the mangler spells one after another as clang does
   (cast the type-id's node).  False when no such pack, or a type does not
   analyse */
bool SemanticAnalysis::collect_written_expansion(
    SyntaxElement a, OwnedArray<WrittenBinding> &found)
{
    OwnedArray<sema::Pack> packs;
    for (TokenIndex k = a.first_token(); k < a.end_token(); k++) {
        if (tokens[k].kind != TokenKind::Identifier)
            continue;
        Optional<sema::Pack> pack = find_pack(tokens.identifier(k));
        if (!pack || pack_depends(pack.value()))
            continue;
        bool seen = false;
        for (sema::Pack p : packs)
            seen = seen || p == pack.value();
        if (!seen)
            packs.append(pack.value());
    }
    if (packs.empty())
        return false;
    uint32_t count = entity_table[packs[0]].member_count;
    for (sema::Pack p : packs)
        if (entity_table[p].member_count != count)
            return false;
    if (!count) {
        /* (empty: its node alone) */
        WrittenBinding b;
        b.cast = SyntaxRef(a).index().index();
        b.element = UINT32_MAX - 1;
        found.append(b);
        return true;
    }
    OwnedArray<Entity> saved;
    for (sema::Pack p : packs)
        saved.append(entity_table[p]);
    OwnedArray<WrittenBinding> made;
    bool ok = true;
    for (uint32_t i = 0; i < count && ok; i++) {
        for (size_t k = 0; k < packs.size(); k++) {
            Optional<sema::Declared> element =
                declared_or_none(pack_elements[saved[k].value + i]);
            ok =
                ok && element &&
                entity_table[element.value()].kind == Entity::Kind::TypedefName;
            if (!ok)
                break;
            entity_table[packs[k]].kind = Entity::Kind::TypedefName;
            entity_table[packs[k]].type = entity_table[element.value()].type;
        }
        if (!ok)
            break;
        size_t unsupported_before = unsupported.size();
        QualifiedType t;
        {
            ExpansionScope expanding_pattern(*this, true, 0, true);
            ok = type_id(a).into(t) == AnalysisResult::WellFormed;
        }
        unsupported.resize(unsupported_before);
        WrittenBinding b;
        SyntaxRef ar = a;
        b.cast = ar.index().index();
        b.element = i;
        b.type = t;
        made.append(b);
    }
    for (size_t k = 0; k < packs.size(); k++)
        entity_table[packs[k]] = saved[k];
    if (!ok)
        return false;
    for (const WrittenBinding &b : made)
        found.append(b);
    return true;
}

/* the types of the casts written in x, analysed with the alias template's
   names bound ([expr.cast]: ( type-id ) cast-expression); a type that does
   not analyse is left out (the mangler then has no encoding) */
/* the class template a simple-type-specifier with no template arguments
   names, C or N::C; none for another form */
Optional<sema::Declared>
SemanticAnalysis::placeholder_template_named(SyntaxElement x, bool alias)
{
    LookupResult named;
    if (x.is_token()) {
        if (!x.is_identifier())
            return {};
        named =
            lookup_unqualified(tokens.identifier(x.token()), LookupFilter::Any);
    } else {
        SyntaxElement qualifier, name;
        if (x.is(SyntaxKind::SimpleTypeSpecifier) && x.size() == 2) {
            qualifier = first_element(x.elements());
            name = last_element(x.elements());
        }
        if (!qualifier || !qualifier.is(SyntaxKind::NestedNameSpecifier) ||
            !name.is_token() || !name.is_identifier())
            return {};
        NominatedScope scope;
        size_t unsupported_before = unsupported.size();
        AnalysisResult r = nested_name_specifier(qualifier, false).into(scope);
        unsupported.resize(unsupported_before);
        if (r != AnalysisResult::WellFormed || scope.entity.is_global())
            return {};
        named = lookup_qualified(scope.entity, tokens.identifier(name.token()),
                                 LookupFilter::Any);
    }
    Optional<sema::Declared> e = named.unknown_entity;
    if (!e)
        e = named.entity;
    TemplateRef ct = class_template_of(e);
    if (!ct && alias)
        ct = alias_template_of(e);
    if (named.ambiguous || !ct || (!alias && function_templates[ct].is_alias))
        return {};
    /* (the template's name, not a specialization's) */
    const Entity &k = entity_table[e];
    if (k.kind == Entity::Kind::ClassType && k.instantiation)
        return {};
    return declared_or_none(function_templates[ct].entity);
}

void SemanticAnalysis::collect_written_casts(SyntaxElement x,
                                             OwnedArray<WrittenBinding> &found)
{
    if (!x.is_node())
        return;
    /* sizeof ( type-id ), alignof ( type-id ) and the named casts
       (static_cast < type-id > ( e )): the type-id's type, for the mangler
       (cast the type-id's node) */
    SyntaxElement operand_type_id;
    UnaryOperationOfType measured = x.unary_operation().of_type();
    if (measured && measured.type().is(SyntaxKind::TypeId))
        operand_type_id = measured.type();
    PostfixOperationNamedCast converted = x.postfix_operation().named_cast();
    if (converted && converted.type_id().is(SyntaxKind::TypeId))
        operand_type_id = converted.type_id();
    if (operand_type_id) {
        size_t unsupported_before = unsupported.size();
        QualifiedType t;
        AnalysisResult r = type_id(operand_type_id).into(t);
        unsupported.resize(unsupported_before);
        if (r == AnalysisResult::WellFormed) {
            WrittenBinding b;
            SyntaxRef ar = operand_type_id;
            b.cast = ar.index().index();
            b.type = t;
            found.append(b);
        }
    }
    /* f<A>() (std::declval<const T &>()): which specialization it calls,
       for a mangler that names it ([abi:expressions] L_Z) */
    PostfixOperationCall called = x.postfix_operation().call();
    if (called && x.size() == 3 &&
        called.callee().is(SyntaxKind::SimpleTemplateId) &&
        names_nothing_dependent(SyntaxRef(called.callee()))) {
        size_t unsupported_before = unsupported.size();
        ExpressionMeaning m;
        unevaluated++;
        AnalysisResult r = expression(x, m);
        unevaluated--;
        unsupported.resize(unsupported_before);
        if (r == AnalysisResult::WellFormed && m.node &&
            semantics[m.node].kind == SemanticNode::Kind::Call) {
            SemanticIndex callee =
                semantics[m.node].as<SemanticNode::Kind::Call>().callee();
            if (callee &&
                semantics[callee].kind == SemanticNode::Kind::Entity) {
                WrittenBinding b;
                SyntaxRef named = called.callee();
                b.cast = named.index().index();
                b.specialization = semantics[callee].entity_a();
                b.type = m.type;
                found.append(b);
            }
        }
    }
    /* S<A>{...}: the class it makes, for tl <type>; S<T>{} of a dependent
       specialization ([temp.dep.type]), the type the name denotes */
    PostfixOperationTypeConversion made_by =
        x.postfix_operation().type_conversion();
    SyntaxElement braced;
    SyntaxElement made_type;
    if (made_by) {
        braced = made_by.braced();
        made_type = made_by.type();
    }
    if (braced && made_type.is(SyntaxKind::SimpleTemplateId,
                               SyntaxKind::SimpleTypeSpecifier)) {
        SyntaxRef named = made_type;
        bool dependent =
            !names_nothing_dependent(named) ||
            names_dependent_entity(named.first_token(), named.end_token());
        size_t unsupported_before = unsupported.size();
        QualifiedType t;
        bool ok = false;
        if (!dependent) {
            ExpressionMeaning m;
            unevaluated++;
            ok = expression(x, m) == AnalysisResult::WellFormed;
            unevaluated--;
            t = m.type;
        } else if (braced.size() == 2) {
            if (made_type.is(SyntaxKind::SimpleTemplateId)) {
                TypeIndex q = 0;
                ok = template_type(made_type, {}, false, q) ==
                     AnalysisResult::WellFormed;
                t = QualifiedType::make(q, cv_none);
            } else {
                ok = qualified_type_name(made_type).into(t) ==
                     AnalysisResult::WellFormed;
            }
            ok = ok && t.unqualified();
        }
        unsupported.resize(unsupported_before);
        if (ok) {
            WrittenBinding b;
            SyntaxRef whole = x;
            b.cast = whole.index().index();
            b.type = t;
            found.append(b);
        }
    }
    CastNotationCast cast = x.cast_notation().cast();
    if (cast && cast.type().is(SyntaxKind::TypeId)) {
        size_t unsupported_before = unsupported.size();
        QualifiedType t;
        AnalysisResult r = type_id(cast.type()).into(t);
        unsupported.resize(unsupported_before);
        if (r == AnalysisResult::WellFormed) {
            WrittenBinding b;
            SyntaxRef r2 = x;
            b.cast = r2.index().index();
            b.type = t;
            found.append(b);
        }
    }
    /* T{}, T a class's name alone: its type, for the mangler (cast the
       postfix-expression's node).  Only the empty one of a class: other
       forms, mangled, would let redefinitions through that are not told
       apart yet */
    if (braced && made_type.is_identifier() && braced.size() == 2) {
        LookupResult named = lookup_unqualified(
            tokens.identifier(made_type.token()), LookupFilter::Any);
        Optional<sema::Declared> e = named.entity;
        if (e && !named.ambiguous && !named.unknown &&
            entity_table[e].kind == Entity::Kind::ClassType) {
            WrittenBinding b;
            SyntaxRef ar = x;
            b.cast = ar.index().index();
            b.type = entity_table[e].type;
            found.append(b);
        }
    }
    /* size_t{1}, a typedef-name of a fundamental type: that type, for
       tl <type> */
    if (braced && made_type.is_identifier()) {
        Optional<sema::Declared> e =
            lookup_unqualified(tokens.identifier(made_type.token()),
                               LookupFilter::Any)
                .entity;
        if (e && entity_table[e].kind == Entity::Kind::TypedefName &&
            type_table[entity_table[e].type.unqualified()].kind ==
                Type::Kind::Fundamental) {
            WrittenBinding b;
            SyntaxRef ar = x;
            b.cast = ar.index().index();
            b.type = entity_table[e].type;
            found.append(b);
        }
    }
    /* C(e...) and N::C(e...), C a class template with no arguments: a
       placeholder for a deduced class type ([dcl.type.class.deduct]), which
       [abi:expressions] cv <type> names as the template */
    SyntaxElement head = first_element(x.elements());
    bool parenthesized =
        x.is(SyntaxKind::PostfixExpression) && x.size() >= 3 &&
        first_element(x.elements(1)).is(PreprocessingOpOrPunc::LeftParenthesis);
    if (parenthesized) {
        if (Optional<sema::Declared> ct = placeholder_template_named(head)) {
            WrittenBinding b;
            SyntaxRef whole = x;
            b.cast = whole.index().index();
            b.placeholder = ct;
            found.append(b);
        }
    }
    /* N::C() and N::C(x), a class named by a qualified name: that class, for
       cv <type> (cast the simple-type-specifier's node) */
    if (parenthesized && head.is(SyntaxKind::SimpleTypeSpecifier)) {
        size_t unsupported_before = unsupported.size();
        QualifiedType named;
        AnalysisResult r = qualified_type_name(head).into(named);
        unsupported.resize(unsupported_before);
        if (r == AnalysisResult::WellFormed && named.unqualified()) {
            WrittenBinding b;
            SyntaxRef ar = head;
            b.cast = ar.index().index();
            b.type = named;
            found.append(b);
        }
    }
    /* N::A and C<args>::A as a template-argument, A a class or alias
       template ([temp.arg.template]): the template, for the mangler's
       <template-template-arg> (cast the type-id's node) */
    SyntaxElement sole_specifier;
    if (x.is(SyntaxKind::TypeId) && x.size() == 1 &&
        head.is(SyntaxKind::TypeSpecifierSeq) && head.size() == 1)
        sole_specifier = first_element(head.elements());
    if (sole_specifier &&
        (sole_specifier.is_identifier() ||
         sole_specifier.is(SyntaxKind::SimpleTypeSpecifier))) {
        if (Optional<sema::Declared> ct =
                placeholder_template_named(sole_specifier, true)) {
            WrittenBinding b;
            SyntaxRef ar = x;
            b.cast = ar.index().index();
            b.placeholder = ct;
            found.append(b);
        }
    }
    /* Q<args>:: in a nested-name-specifier, Q a class template: its
       (dependent) specialization, for the mangler (cast the template-id's
       node) */
    OwnedArray<SyntaxElement> names;
    bool global = false;
    if (x.is(SyntaxKind::NestedNameSpecifier)) {
        QualifierSegments path(x);
        global = path.global;
        for (SyntaxElement name : path.names)
            names.append(name);
    }
    if (!global && names.size() == 1 &&
        names[0].is(SyntaxKind::SimpleTemplateId)) {
        size_t unsupported_before = unsupported.size();
        TypeIndex q = 0;
        AnalysisResult r = template_type(names[0], {}, false, q);
        unsupported.resize(unsupported_before);
        if (r == AnalysisResult::WellFormed) {
            WrittenBinding b;
            SyntaxRef ar = names[0];
            b.cast = ar.index().index();
            b.type = QualifiedType::make(q, cv_none);
            found.append(b);
        }
    }
    /* ns::A<args>::, the template-id after namespaces (and before the
       names of its members, ns::A<args>::B::): the type it names, for the
       same */
    uint32_t template_at = 0;
    if (!global)
        for (uint32_t i = 1; i < names.size() && !template_at; i++)
            if (names[i].is(SyntaxKind::SimpleTemplateId))
                template_at = i;
    if (template_at && names[0].is_identifier()) {
        Optional<sema::Declared> scope =
            lookup_unqualified(tokens.identifier(names[0].token()),
                               LookupFilter::Any)
                .entity;
        for (uint32_t i = 1; i < template_at && scope; i++)
            scope = declared_or_none(entity_table.find(
                scope.value(), tokens.identifier(names[i].token())));
        if (scope) {
            size_t unsupported_before = unsupported.size();
            TypeIndex made = 0;
            AnalysisResult r = template_type(
                names[template_at], scope_at(scope.value()), true, made);
            unsupported.resize(unsupported_before);
            if (r == AnalysisResult::WellFormed) {
                WrittenBinding b;
                SyntaxRef ar = names[template_at];
                b.cast = ar.index().index();
                b.type = QualifiedType::make(made, cv_none);
                found.append(b);
            }
        }
    }
    /* typename Q::template X<args> ([temp.dep.type]/9): the qualifier's
       type (element 0) and the type arguments, for the mangler */
    SyntaxElement second, last;
    if (x.is(SyntaxKind::TypenameSpecifier) && x.size() >= 3) {
        second = first_element(x.elements(1));
        last = last_element(x.elements());
    }
    /* typename Q::name: the qualifier's type alone */
    if (second && second.is(SyntaxKind::NestedNameSpecifier) &&
        last.is_identifier()) {
        size_t unsupported_before = unsupported.size();
        /* (a pack of an enclosing alias template that the qualifier names:
           the qualifier once per element, the pack standing for it) */
        Optional<sema::Pack> pack;
        for (TokenIndex k = x.first_token(); k < x.end_token() && !pack; k++) {
            /* (Ts... expanded in the qualifier is all of it) */
            if (tokens[k].kind == TokenKind::Identifier &&
                !SyntaxElement::from_token(k + 1).is(
                    PreprocessingOpOrPunc::Ellipsis))
                pack = find_pack(tokens.identifier(k));
        }
        uint32_t count = 1;
        if (pack)
            count = entity_table[pack.value()].member_count;
        for (uint32_t i = 0; i < count; i++) {
            Entity saved_pack;
            if (pack) {
                saved_pack = entity_table[pack.value()];
                Optional<sema::Declared> element = declared_or_none(
                    pack_elements[entity_table[pack.value()].value + i]);
                if (!element)
                    break;
                entity_table[pack.value()].kind = Entity::Kind::TypedefName;
                entity_table[pack.value()].type =
                    entity_table[element.value()].type;
            }
            NominatedScope scope;
            bool ok = nested_name_specifier(second, true).into(scope) ==
                          AnalysisResult::WellFormed &&
                      scope.dependent;
            if (pack)
                entity_table[pack.value()] = saved_pack;
            unsupported.resize(unsupported_before);
            if (!ok)
                continue;
            WrittenBinding b;
            b.cast = SyntaxRef(x).index().index();
            b.element = UINT32_MAX;
            if (pack)
                b.element = i;
            b.type = QualifiedType::make(scope.dependent, cv_none);
            found.append(b);
        }
    }
    if (second && second.is(SyntaxKind::NestedNameSpecifier) &&
        last.is(SyntaxKind::SimpleTemplateId)) {
        size_t before = found.size();
        size_t unsupported_before = unsupported.size();
        SyntaxRef r = x;
        NominatedScope scope;
        bool ok = nested_name_specifier(second, true).into(scope) ==
                      AnalysisResult::WellFormed &&
                  scope.dependent;
        if (ok) {
            WrittenBinding b;
            b.cast = r.index().index();
            b.element = 0;
            b.type = QualifiedType::make(scope.dependent, cv_none);
            found.append(b);
            SyntaxElement id = last;
            uint32_t count = 0;
            /* the arguments, a pack expansion of a pack an alias
               template's instantiation bound (Rest...) one per element, as
               clang lists them */
            OwnedArray<SyntaxElement> written;
            OwnedArray<bool> expansion;
            OwnedArray<SyntaxElement> angled;
            between_angles(id, angled);
            for (SyntaxElement part : angled) {
                if (!ok)
                    break;
                if (part.is(SyntaxKind::TemplateArgumentList)) {
                    ok = expansion_list(part, written, expansion);
                } else if (part.is(PreprocessingOpOrPunc::Ellipsis)) {
                    if (written.empty() || expansion.back())
                        ok = false;
                    else
                        expansion.back() = true;
                } else if (!part.is(PreprocessingOpOrPunc::Comma)) {
                    written.append(part);
                    expansion.append(false);
                }
            }
            for (size_t w = 0; w < written.size() && ok; w++) {
                SyntaxElement a = written[w];
                bool expanded = expansion[w];
                /* (a non-type argument: the mangler spells it from what is
                   written, an expression) */
                if (!a.is(SyntaxKind::TypeId)) {
                    ok = !expanded;
                    continue;
                }
                if (a.is(SyntaxKind::TypeId) && a.size() == 2 &&
                    last_element(a.elements())
                        .is(PreprocessingOpOrPunc::Ellipsis))
                    expanded = true;
                uint32_t times = 1;
                if (expanded) {
                    TokenIndex first = a.first_token();
                    TokenIndex end = a.end_token();
                    if (end > first + 1 &&
                        SyntaxElement::from_token(end - 1).is(
                            PreprocessingOpOrPunc::Ellipsis))
                        end--;
                    bool own = false;
                    ok = expansion_count(first, end, times, own) && !own;
                }
                for (uint32_t k = 0; k < times && ok; k++) {
                    QualifiedType t;
                    {
                        ExpansionScope expanding_scope(*this, expanded, k,
                                                       true);
                        ok = type_id(a).into(t) == AnalysisResult::WellFormed;
                    }
                    if (ok) {
                        WrittenBinding a2;
                        a2.cast = r.index().index();
                        a2.element = ++count;
                        a2.type = t;
                        found.append(a2);
                    }
                }
            }
        }
        unsupported.resize(unsupported_before);
        if (!ok)
            found.resize(before);
    }
    /* A<args>() and A<args>(e...), A a class or alias template: the type it
       names, for cv <type> (cast the template-id's node) */
    if (parenthesized && (x.size() == 3 || x.size() == 4) &&
        head.is(SyntaxKind::SimpleTemplateId) &&
        last_element(x.elements())
            .is(PreprocessingOpOrPunc::RightParenthesis) &&
        first_element(head.elements()).is_identifier()) {
        LookupResult named = lookup_unqualified(
            tokens.identifier(head.first_token()), LookupFilter::Any);
        if (named.unknown_entity && !names_function_template(declared_or_none(
                                        index_of(named.unknown_entity)))) {
            size_t unsupported_before = unsupported.size();
            TypeIndex made = 0;
            AnalysisResult r = template_type(head, {}, false, made);
            unsupported.resize(unsupported_before);
            if (r == AnalysisResult::WellFormed) {
                WrittenBinding b;
                SyntaxRef id = head;
                b.cast = id.index().index();
                b.type = QualifiedType::make(made, cv_none);
                found.append(b);
            }
        }
    }
    /* a template argument written as a type-id that is not a name
       (std::declval<_Iter&>()): its type, for the mangler (cast the
       type-id's node) */
    if (x.is(SyntaxKind::SimpleTemplateId) && x.size() >= 3) {
        OwnedArray<SyntaxElement> written;
        OwnedArray<SyntaxElement> angled;
        between_angles(x, angled);
        for (SyntaxElement part : angled) {
            if (part.is(SyntaxKind::TemplateArgumentList))
                for (SyntaxElement y : part.elements())
                    written.append(y);
            else
                written.append(part);
        }
        for (SyntaxElement a : written) {
            if (!a.is(SyntaxKind::TypeId))
                continue;
            if (ends_in_ellipsis(a) && collect_written_expansion(a, found))
                continue;
            /* a pack of the template's own (A...): its pattern's pack
               expansion type, Dp <type> */
            if (ends_in_ellipsis(a)) {
                size_t before_pack = unsupported.size();
                QualifiedType pattern;
                AnalysisResult pr = AnalysisResult::WellFormed;
                {
                    ExpansionScope expanding_pattern(*this, true, 0, true);
                    pr = type_id(a).into(pattern);
                }
                unsupported.resize(before_pack);
                if (pr == AnalysisResult::WellFormed) {
                    WrittenBinding pack_binding;
                    SyntaxRef pack_node = a;
                    pack_binding.cast = pack_node.index().index();
                    pack_binding.type = QualifiedType::make(
                        type_table.pack_expansion_of(pattern), cv_none);
                    found.append(pack_binding);
                }
                continue;
            }
            SyntaxElement inner = a;
            while (inner.is_node() && inner.size() == 1 &&
                   inner.is(SyntaxKind::TypeId, SyntaxKind::TypeSpecifierSeq))
                inner = first_element(inner.elements());
            /* (a keyword or a name: a class's, which the mangler cannot
               look up where the signature is written) */
            if (inner.is_token() && !inner.is_identifier() &&
                inner.keyword() == StandardKeyword::None)
                continue;
            size_t unsupported_before = unsupported.size();
            QualifiedType t;
            bool expansion = ends_in_ellipsis(a);
            AnalysisResult r = AnalysisResult::WellFormed;
            {
                ExpansionScope expanding_pattern(*this, expansion, 0, true);
                r = type_id(a).into(t);
            }
            unsupported.resize(unsupported_before);
            if (r != AnalysisResult::WellFormed)
                continue;
            if (expansion)
                t = QualifiedType::make(type_table.pack_expansion_of(t),
                                        cv_none);
            WrittenBinding b;
            SyntaxRef ar = a;
            b.cast = ar.index().index();
            b.type = t;
            found.append(b);
        }
    }
    for (SyntaxElement c : x.elements())
        collect_written_casts(c, found);
}

/* [impl.clang] a pack of an enclosing instantiation, expanded with one of
   the template's own, stands for itself in the pattern n: each such pack is
   made a type for the analysis of n, its entity kept in saved */
void SemanticAnalysis::stand_in_packs(SyntaxRef n,
                                      OwnedArray<sema::Pack> &packs,
                                      OwnedArray<Entity> &saved)
{
    for (TokenIndex k = n.first_token(); k < n.end_token(); k++) {
        if (tokens[k].kind != TokenKind::Identifier)
            continue;
        Optional<sema::Pack> found_pack = find_pack(tokens.identifier(k));
        if (!found_pack || pack_depends(found_pack.value()))
            continue;
        sema::Pack pack = found_pack.value();
        if (!substituted_pack_type) {
            const sema::TypedefDeclaration e = new_typedef(0, global_scope());
            substituted_pack_type =
                type_table.of_entity(Type::Kind::TemplateParameter, e);
        }
        packs.append(pack);
        saved.append(entity_table[pack]);
        entity_table[pack].kind = Entity::Kind::TypedefName;
        entity_table[pack].type =
            QualifiedType::make(substituted_pack_type, cv_none);
    }
}

void SemanticAnalysis::restore_packs(OwnedArray<sema::Pack> &packs,
                                     OwnedArray<Entity> &saved)
{
    for (size_t k = packs.size(); k-- > 0;)
        entity_table[packs[k]] = saved[k];
}

/* [temp.dep.type]/10.3: the names in n that an alias template's
   instantiation bound to a type that depends on a template parameter (an
   alias template used in another template's declaration), or to a pack of
   such types */
void SemanticAnalysis::collect_written_bindings(
    SyntaxRef n, OwnedArray<WrittenBinding> &found, bool every_name)
{
    /* a pack expansion's pattern written as a type-id (tuple<_Tp&&...>):
       the pack expansion of its type, the pack's name standing for the
       pack's type (the mangler's Dp <type>, a substitution candidate; cast
       the type-id's node) */
    if (n.is(SyntaxKind::TypeId)) {
        size_t unsupported_before = unsupported.size();
        QualifiedType t;
        /* [impl.clang] a pack of an enclosing instantiation, expanded with
           one of the template's own: it stands for itself in the pattern,
           which clang mangles _SUBSTPACK_ */
        OwnedArray<sema::Pack> packs;
        OwnedArray<Entity> saved;
        stand_in_packs(n, packs, saved);
        AnalysisResult r = AnalysisResult::WellFormed;
        {
            bool ellipsis = is_operator(tokens[n.end_token() - 1],
                                        PreprocessingOpOrPunc::Ellipsis);
            ExpansionScope expanding_pattern(*this, !packs.empty() || ellipsis,
                                             0, true);
            r = type_id(n).into(t);
        }
        restore_packs(packs, saved);
        unsupported.resize(unsupported_before);
        if (r == AnalysisResult::WellFormed) {
            WrittenBinding b;
            b.cast = n.index().index();
            b.type =
                QualifiedType::make(type_table.pack_expansion_of(t), cv_none);
            found.append(b);
        }
    }
    collect_written_casts(n, found);
    collect_written_calls(n, UINT32_MAX, found);
    for (TokenIndex t = n.first_token(); t < n.end_token(); t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        uint32_t id = tokens.identifier(t);
        bool seen = false;
        for (const WrittenBinding &b : found)
            seen = seen || b.identifier == id;
        if (seen)
            continue;
        LookupResult x = lookup_unqualified(id, LookupFilter::Any);
        Optional<sema::Declared> e = x.entity;
        /* a non-type parameter an alias template bound to a value-dependent
           argument, or to a parameter of the template using it, which
           mangling spells in its place */
        Optional<sema::Declared> value = e;
        if (!value)
            value = x.unknown_entity;
        if (value &&
            (entity_table[value.value()].kind == Entity::Kind::DependentValue ||
             (entity_table[value.value()].kind == Entity::Kind::None &&
              entity_table[value.value()].template_record &&
              entity_table[value.value()].name != id))) {
            WrittenBinding b;
            b.identifier = id;
            b.specialization = index_of(value);
            found.append(b);
            continue;
        }
        /* a non-type parameter an alias template bound to a value
           (enumerator_value's), which mangling spells as its value
           ([impl.clang] Impl<N + 1> of N = 3: plLi3ELi1E) */
        if (e && entity_table[e.value()].kind == Entity::Kind::Enumerator &&
            entity_table[e.value()].argument_bound) {
            WrittenBinding b;
            b.identifier = id;
            b.type = entity_table[e.value()].type;
            b.specialization = index_of(e);
            found.append(b);
            continue;
        }
        if (e) {
            /* (a template parameter's own name is no binding) */
            const struct Type &r =
                type_table[entity_table[e.value()].type.unqualified()];
            bool own = r.kind == Type::Kind::TemplateParameter &&
                       entity_table[r.entity].name == id &&
                       !entity_table[e.value()].type.cv();
            if (entity_table[e.value()].kind == Entity::Kind::TypedefName &&
                (every_name || (!own && depends_on_template_parameter(
                                            entity_table[e.value()].type)))) {
                WrittenBinding b;
                b.identifier = id;
                b.type = entity_table[e.value()].type;
                found.append(b);
            }
            continue;
        }
        /* an instantiation's pointer or reference parameter: the object
           its argument names, which the mangler spells
           (specialization) */
        if (x.unknown_entity) {
            const Entity &u = entity_table[x.unknown_entity];
            if (u.kind == Entity::Kind::None && u.argument_bound && u.value &&
                address_parameter_type(u.type)) {
                WrittenBinding b;
                b.identifier = id;
                b.type = u.type;
                b.specialization = entity_index_in(u.value);
                found.append(b);
                continue;
            }
        }
        Optional<sema::Pack> pack = find_pack(id);
        /* [impl.clang] a class template's index pack: each element's value,
           which the mangler expands */
        if (pack && value_pack(pack.value())) {
            for (uint32_t i = 0; i < entity_table[pack.value()].member_count;
                 i++) {
                WrittenBinding b;
                b.identifier = id;
                b.element = i;
                b.pack_position = entity_table[pack.value()].first_member;
                b.specialization =
                    pack_elements[entity_table[pack.value()].value + i];
                b.type = entity_table[b.specialization].type;
                found.append(b);
            }
            if (!entity_table[pack.value()].member_count) {
                WrittenBinding b;
                b.identifier = id;
                b.element = UINT32_MAX - 1;
                b.pack_position = entity_table[pack.value()].first_member;
                b.specialization = index_of(pack);
                found.append(b);
            }
            continue;
        }
        /* (sizeof...(P) is mangled by P's position whatever P is; P...[I]
           names the pack whatever its elements are) */
        bool indexed =
            t.index() + 2 < n.end_token().index() &&
            tokens[t + 1].kind == TokenKind::OperatorOrPunctuator &&
            is_operator(tokens[t + 1], PreprocessingOpOrPunc::Ellipsis) &&
            tokens[t + 2].kind == TokenKind::OperatorOrPunctuator &&
            is_operator(tokens[t + 2], PreprocessingOpOrPunc::LeftBracket);
        bool measured =
            t.index() >= 2 &&
            tokens[t - 2].kind == TokenKind::OperatorOrPunctuator &&
            is_operator(tokens[t - 2], PreprocessingOpOrPunc::Ellipsis);
        if (!pack || (!pack_depends(pack.value()) && !measured && !indexed))
            continue;
        for (uint32_t i = 0; i < entity_table[pack.value()].member_count; i++) {
            Optional<sema::Declared> a = declared_or_none(
                pack_elements[entity_table[pack.value()].value + i]);
            WrittenBinding b;
            b.identifier = id;
            b.element = i;
            b.pack_position = entity_table[pack.value()].first_member;
            if (a)
                b.type = entity_table[a.value()].type;
            found.append(b);
        }
        if (!entity_table[pack.value()].member_count) {
            /* (an empty pack: its name and position alone) */
            WrittenBinding b;
            b.identifier = id;
            b.element = UINT32_MAX - 1;
            b.pack_position = entity_table[pack.value()].first_member;
            found.append(b);
        }
    }
}

/* [temp.names]/4: the end of written type n without the > that closes a
   template-id, which is another template-id's too when it is half of a >> */
static TokenIndex written_end(SyntaxRef n)
{
    if (n.is(SyntaxKind::SimpleTemplateId) &&
        last_element(n.elements()).is_token())
        return last_element(n.elements()).token();
    return n.end_token();
}

/* the dependent type of decltype-specifier n: one for the operands of the
   same tokens and the same bindings of its names */
TypeIndex SemanticAnalysis::dependent_written_type(
    SyntaxRef n, bool every_name,
    Optional<const OwnedArray<WrittenBinding> &> also)
{
    OwnedArray<WrittenBinding> bindings;
    collect_written_bindings(n, bindings, every_name);
    if (also)
        for (const WrittenBinding &b : also.value())
            bindings.append(b);
    /* (chained by a hash of the operand's length and its bindings) */
    auto hashed = [&](uint64_t length, const WrittenBinding *b,
                      uint32_t count) {
        uint64_t h = common::hash_combine(length, count);
        for (const auto &binding : common::vspan(b, count)) {
            h = common::hash_combine(
                h, static_cast<uint64_t>(binding.identifier) << 32 |
                       binding.type.bits);
            h = common::hash_combine(h, static_cast<uint64_t>(binding.element)
                                                << 32 |
                                            binding.pack_position);
            h = common::hash_combine(h, index_of(binding.placeholder).index());
        }
        return static_cast<size_t>(h >> 48);
    };
    written_types_by_key.update(dependent_written_types, [&](sema::Declared e) {
        auto y =
            SyntaxRef(NodeIndex(static_cast<uint32_t>(entity_table[e].value)));
        return hashed(written_end(y) - y.first_token(),
                      written_bindings.data() + entity_table[e].first_member,
                      entity_table[e].member_count);
    });
    for (uint32_t k = written_types_by_key.first(
             hashed(written_end(n) - n.first_token(), bindings.data(),
                    bindings.size()));
         k; k = written_types_by_key.after(k)) {
        sema::Declared e = dependent_written_types[k - 1];
        auto y =
            SyntaxRef(NodeIndex(static_cast<uint32_t>(entity_table[e].value)));
        bool same = written_end(y) - y.first_token() ==
                    written_end(n) - n.first_token();
        /* [dcl.type.elab]/3: class and struct are the same class-key's
           kind (struct T::X<int> is class T::X<int>) */
        auto class_or_struct = [&](TokenIndex token) {
            StandardKeyword key = syntax_parser.keyword_of(tokens[token]);
            return key == StandardKeyword::Class ||
                   key == StandardKeyword::Struct;
        };
        for (uint32_t i = 0; same && i < written_end(n) - n.first_token(); i++)
            same =
                same_token_spelling(n.first_token() + i, y.first_token() + i) ||
                (class_or_struct(n.first_token() + i) &&
                 class_or_struct(y.first_token() + i));
        same = same && entity_table[e].member_count == bindings.size();
        /* a binding's node (cast) is the other declaration's own: the
           same node is the one at the same tokens of the operand */
        auto same_node = [&](uint32_t x, uint32_t z) {
            if (!x || !z)
                return x == z;
            auto a = SyntaxRef(NodeIndex(x)), b = SyntaxRef(NodeIndex(z));
            return a.first_token() - y.first_token() ==
                       b.first_token() - n.first_token() &&
                   written_end(a) - y.first_token() ==
                       written_end(b) - n.first_token() &&
                   a.kind() == b.kind();
        };
        for (uint32_t i = 0; same && i < bindings.size(); i++) {
            const WrittenBinding &a =
                written_bindings[entity_table[e].first_member + i];
            same = a.identifier == bindings[i].identifier &&
                   same_node(a.cast, bindings[i].cast) &&
                   a.pack_position == bindings[i].pack_position &&
                   a.element == bindings[i].element &&
                   a.specialization == bindings[i].specialization &&
                   a.placeholder == bindings[i].placeholder &&
                   a.type == bindings[i].type;
        }
        if (same)
            return entity_table[e].type.unqualified();
    }
    /* (the scope it is written in: the names of its expression are looked up
       there when it is mangled, an alias template's own scope) */
    sema::DependentWrittenDeclaration e =
        new_dependent_written(0, current_scope);
    entity_table[e].value = n.index().index();
    entity_table[e].first_member = written_bindings.size();
    entity_table[e].member_count = bindings.size();
    for (const WrittenBinding &b : bindings)
        written_bindings.append(b);
    entity_table[e].type = QualifiedType::make(
        type_table.of_entity(Type::Kind::Dependent, e), cv_none);
    dependent_written_types.append(e);
    return entity_table[e].type.unqualified();
}

/*
 * [temp.over.link]/5: whether the dependent types of two decltype operands
 * (written_types) are written with the same tokens and bind the same names,
 * their types equivalent in the sense of deduce_type (a template parameter
 * of the other declaration deduced from the first's).
 */
bool SemanticAnalysis::written_types_correspond(
    sema::Declared x, sema::Declared y, OwnedArray<TemplateArgument> &deduced,
    OwnedArray<bool> &set)
{
    auto nx =
        SyntaxRef(NodeIndex(static_cast<uint32_t>(entity_table[x].value)));
    auto ny =
        SyntaxRef(NodeIndex(static_cast<uint32_t>(entity_table[y].value)));
    uint32_t length = written_end(nx) - nx.first_token();
    if (length != written_end(ny) - ny.first_token() ||
        entity_table[x].member_count != entity_table[y].member_count)
        return false;
    for (uint32_t i = 0; i < length; i++)
        if (!same_token_spelling(nx.first_token() + i, ny.first_token() + i))
            return false;
    auto same_node = [&](uint32_t u, uint32_t v) {
        if (!u || !v)
            return u == v;
        auto a = SyntaxRef(NodeIndex(u)), b = SyntaxRef(NodeIndex(v));
        return a.first_token() - nx.first_token() ==
                   b.first_token() - ny.first_token() &&
               written_end(a) - nx.first_token() ==
                   written_end(b) - ny.first_token() &&
               a.kind() == b.kind();
    };
    for (uint32_t i = 0; i < entity_table[x].member_count; i++) {
        const WrittenBinding &a =
            written_bindings[entity_table[x].first_member + i];
        const WrittenBinding &b =
            written_bindings[entity_table[y].first_member + i];
        if (a.identifier != b.identifier || !same_node(a.cast, b.cast) ||
            a.pack_position != b.pack_position || a.element != b.element ||
            a.placeholder != b.placeholder)
            return false;
        /* the specializations the two named: of one template, with
           equivalent arguments (the same template-id in each declaration's
           own parameters) */
        /* (a value-dependent expression a name is bound to, Br<R>: of one
           structure in both, [temp.over.link]/5) */
        bool values =
            a.specialization && b.specialization &&
            entity_table[a.specialization].kind ==
                Entity::Kind::DependentValue &&
            entity_table[b.specialization].kind == Entity::Kind::DependentValue;
        if (values && a.specialization != b.specialization) {
            /* (no name: no structure known, like no other) */
            if (!entity_table[a.specialization].name ||
                entity_table[a.specialization].name !=
                    entity_table[b.specialization].name)
                return false;
        } else if (a.specialization != b.specialization) {
            if (!a.specialization || !b.specialization ||
                !entity_table[a.specialization].instantiation ||
                !entity_table[b.specialization].instantiation ||
                specialized_template(a.specialization) !=
                    specialized_template(b.specialization) ||
                specialization_argument_count(declared_of(a.specialization)) !=
                    specialization_argument_count(
                        declared_of(b.specialization)))
                return false;
            for (uint32_t k = 0; k < specialization_argument_count(
                                         declared_of(a.specialization));
                 k++) {
                const TemplateArgument &u = specialization_template_argument(
                    declared_of(a.specialization), k);
                const TemplateArgument &w = specialization_template_argument(
                    declared_of(b.specialization), k);
                if (u.kind == TemplateArgument::KindT::Type) {
                    if (!deduce_type(u.type, w.type, deduced, set, true))
                        return false;
                } else if (!deduce_argument(u, w, deduced, set)) {
                    return false;
                }
            }
        }
        if (a.type == b.type)
            continue;
        if (!deduce_type(a.type, b.type, deduced, set, true))
            return false;
    }
    return true;
}

} // namespace cplusplus
