/*
 * mangling/expressions-constraint.cpp: [abi:expressions] of a requires-clause, as written.
 */
#include "mangling-internal.h"

namespace cplusplus
{

/* the bytes of a type written with simple-type-specifier keywords alone
   ([tab:dcl.type.simple]; the sign does not change them), or 0: another
   type, or a floating one */
uint64_t ItaniumMangler::size_of_keyword_type(SyntaxElement type)
{
    uint32_t longs = 0;
    FundamentalType named = FundamentalType::None;
    if (!read_type_keywords(type, longs, named))
        return 0;
    if (longs && named == FundamentalType::Int)
        named = FundamentalType::LongInt;
    if (longs > 1 && named == FundamentalType::LongInt)
        named = FundamentalType::LongLongInt;
    return (fundamental_type_width(analysis.behavior(), named) + 7) / 8;
}

/* type's keywords: the longs counted, and what else names it, int when
   only int, signed and unsigned do */
bool ItaniumMangler::read_type_keywords(SyntaxElement type, uint32_t &longs,
                                        FundamentalType &named) const
{
    if (!type.is_token()) {
        for (SyntaxElement part : type.elements())
            if (!read_type_keywords(part, longs, named))
                return false;
        return true;
    }
    FundamentalType t = simple_type_keyword_alone(type.keyword());
    if (t == FundamentalType::None)
        return false;
    if (t == FundamentalType::LongInt) {
        longs++;
        t = FundamentalType::Int;
    } else if (t == FundamentalType::UnsignedInt) {
        t = FundamentalType::Int;
    }
    /* (int beside char or short adds nothing) */
    if (named == FundamentalType::None || named == FundamentalType::Int)
        named = t;
    return true;
}

/*
 * [abi:expressions] of a requires-clause, as far as it is written
 * with concept-ids of the template's parameters (each an
 * <unresolved-name> with its <template-args>), !, && and ||: an
 * operator's name (nt, aa, oo), then its one or two operands.
 *
 * Parentheses are not mangled.  Anything else: not mangled yet.
 */
bool ItaniumMangler::expression_of_constraint(EntityIndex t, SyntaxElement c)
{
    if (c.is_token()) {
        if (EntityIndex parameter = analysis.constraint_parameter(t, c.token()))
            return template_param_of_constraint(t, parameter);
        if (expr_primary_of_variable(t, c))
            return true;
        /* an enumerator of the template's scope: its value */
        if (EntityIndex named = analysis.constraint_name(
                analysis.entity_table[t].enclosing, c.token());
            named &&
            analysis.entity_table[named].kind == Entity::Kind::Enumerator)
            return expr_primary_of_enumerator(named);
        /* a decimal integer-literal of type int: Li <value> E */
        OwnedBuffer spelling;
        analysis.token_spelling(c.token(), spelling.get());
        if (!spelling.size() || spelling.size() > 9 ||
            (spelling.data()[0] == '0' && spelling.size() > 1))
            return false;
        for (size_t i = 0; i < spelling.size(); i++)
            if (spelling.data()[i] < '0' || spelling.data()[i] > '9')
                return false;
        uint64_t value = 0;
        for (size_t i = 0; i < spelling.size(); i++)
            value =
                value * 10 + static_cast<uint64_t>(spelling.data()[i] - '0');
        expr_primary_value(FundamentalType::Int, false, value);
        return true;
    }
    switch (c.kind()) {
    case SyntaxKind::ConstraintLogicalOrExpression:
    case SyntaxKind::ConstraintLogicalAndExpression:
    case SyntaxKind::LogicalOrExpression:
    case SyntaxKind::LogicalAndExpression: {
        BinaryParts b = binary_of(c);
        if (!b)
            return false;
        if (c.kind() == SyntaxKind::ConstraintLogicalOrExpression ||
            c.kind() == SyntaxKind::LogicalOrExpression)
            enc.write(ItaniumOperator::OoLogicalOr);
        else
            enc.write(ItaniumOperator::AaLogicalAnd);
        return expression_of_constraint(t, b.left) &&
               expression_of_constraint(t, b.right);
    }
    case SyntaxKind::ConditionalExpression: {
        /* [abi:expressions] c ? a : b is qu <expression> <expression>
           <expression> */
        ConditionalOperationConditional conditional =
            ConditionalOperation(c).conditional();
        if (!conditional || !conditional.then())
            return false;
        enc.write(ItaniumOperator::QuConditional);
        return expression_of_constraint(t, conditional.condition()) &&
               expression_of_constraint(t, conditional.then()) &&
               expression_of_constraint(t, conditional.otherwise());
    }
    case SyntaxKind::PrimaryExpression: {
        ParenthesizedOrThisParenthesized p =
            ParenthesizedOrThis(c).parenthesized();
        if (!p)
            return false;
        return expression_of_constraint(t, p.expression());
    }
    case SyntaxKind::UnaryExpression: {
        UnaryOperation u(c);
        if (UnaryOperationOfType of = u.of_type()) {
            /* sizeof ( T ), T a template parameter: st <type> */
            SyntaxElement a = of.type();
            while (a.is(SyntaxKind::TypeId, SyntaxKind::TypeSpecifierSeq) &&
                   only_child(a))
                a = only_child(a);
            if (!of.keyword().is(StandardKeyword::Sizeof))
                return false;
            /* of a built-in type (sizeof(unsigned long long)): its size */
            if (uint64_t size = size_of_keyword_type(a))
                return expr_primary_value(FundamentalType::UnsignedLongInt,
                                          false, size);
            if (!a.is_token())
                return false;
            EntityIndex pe = analysis.constraint_parameter(t, a.token());
            if (pe) {
                enc.write(Terminal::StSizeofType);
                return template_param_of_constraint(t, pe);
            }
            /* [abi:expressions]: a non-dependent sizeof(T) folds to its
               size_t literal (Lm <size> E). */
            EntityIndex named = analysis.constraint_name(
                analysis.entity_table[t].enclosing, a.token());
            if (named &&
                (analysis.entity_table[named].kind ==
                     Entity::Kind::TypedefName ||
                 analysis.entity_table[named].kind == Entity::Kind::ClassType ||
                 analysis.entity_table[named].kind ==
                     Entity::Kind::Enumeration)) {
                uint64_t sz =
                    analysis.size_of_type(analysis.entity_table[named].type);
                if (sz)
                    return expr_primary_value(FundamentalType::UnsignedLongInt,
                                              false, sz);
            }
            return false;
        }
        /* sizeof ... ( P ), P a template parameter pack: sZ
           <template-param> */
        if (UnaryOperationSizeofPack of = u.sizeof_pack()) {
            EntityIndex pe =
                analysis.constraint_parameter(t, of.pack().token());
            /* (an expression's <template-param>: no candidate) */
            if (!pe || !analysis.constraint_parameter_is_own(t, pe))
                return false;
            sizeof_pack(analysis.entity_table[pe].value);
            return true;
        }
        UnaryOperationPrefix prefix = u.prefix();
        if (!prefix ||
            !punctuator(prefix.op(), PreprocessingOpOrPunc::Exclamation))
            return false;
        enc.write(ItaniumOperator::NtLogicalNot);
        return expression_of_constraint(t, prefix.operand());
    }
    case SyntaxKind::MultiplicativeExpression:
    case SyntaxKind::AdditiveExpression:
    case SyntaxKind::RelationalExpression:
    case SyntaxKind::EqualityExpression: {
        BinaryParts b = binary_of(c);
        if (!b)
            return false;
        ItaniumOperator o = operator_written(b.op, 2);
        if (o == ItaniumOperator::None)
            return false;
        enc.write(o);
        return expression_of_constraint(t, b.left) &&
               expression_of_constraint(t, b.right);
    }
    case SyntaxKind::PostfixExpression: {
        /* [abi:expressions] e.name, e->name: dt <expression>
           <unresolved-name>, pt <expression> <unresolved-name>
           (V8's requires(kTagRange.Size() == 1)) */
        if (PostfixOperationMemberAccess access = member_access_written(c)) {
            if (access.op().is(PreprocessingOpOrPunc::Dot))
                enc.write(Terminal::DtMemberAccess);
            else
                enc.write(ItaniumOperator::PtArrow);
            return expression_of_constraint(t, access.object()) &&
                   source_name(
                       analysis.token_identifier(access.member().token()));
        }
        PostfixOperationCall call =
            c.postfix_expression().postfix_operation().call();
        if (!call)
            return false;
        if (call.arguments())
            return call_of_constraint(t, c);
        /* Q<args>::name() and f<args>(), f a function of the template's
           scope: cl <unresolved-name> E ([abi:expressions]) */
        SyntaxElement callee = call.callee();
        enc.write(ItaniumOperator::ClCall);
        if (callee.is(SyntaxKind::QualifiedId) ||
            member_access_written(callee)) {
            if (!expression_of_constraint(t, callee))
                return false;
        } else if (!function_id_of_constraint(t, callee)) {
            return false;
        }
        enc.write(Terminal::EEnd);
        return true;
    }
    case SyntaxKind::FoldExpression: {
        /* [abi:expressions]: a unary fold, fl or fr, the operator, the
           pattern: ( pattern op ... ) is a right fold */
        FoldExpression fold(c);
        SyntaxElement pattern, op;
        if (FoldExpressionUnaryRightFold right = fold.unary_right_fold()) {
            enc.write(Terminal::FrRightFold);
            pattern = right.pattern();
            op = right.op();
        } else if (FoldExpressionUnaryLeftFold left = fold.unary_left_fold()) {
            enc.write(Terminal::FlLeftFold);
            pattern = left.pattern();
            op = left.op();
        } else {
            return false;
        }
        ItaniumOperator o = operator_written(op, 2);
        if (o == ItaniumOperator::None)
            return false;
        enc.write(o);
        return expression_of_constraint(t, pattern);
    }
    case SyntaxKind::RequiresExpression: {
        /* [abi:expressions]: requires-expression without parameter list
           ("rq" <requirement>+ "E"), simple-requirement ("X" <expression>),
           compound-requirement ("X" <expression> ["N"]
           ["R" <type-constraint>]) */
        RequiresExpressionWritten written = RequiresExpression(c).written();
        if (!written)
            return false;
        RequirementBodyBraced body = RequirementBody(written.body()).braced();
        if (!body || !body.requirements())
            return false;
        /* (one requirement, or a requirement-seq of them) */
        OwnedArray<SyntaxElement> requirements;
        if (body.requirements().is(SyntaxKind::RequirementSeq)) {
            for (SyntaxElement r : body.requirements().elements())
                requirements.append(r);
        } else {
            requirements.append(body.requirements());
        }
        /* [abi:expressions] <expression> ::= rQ <bare-function-type> _
           <requirement>+ E, with local parameters, which the requirements
           name as <function-param>s */
        OwnedArray<SemanticAnalysis::RequirementParameter> parameters;
        if (written.parameters()) {
            QualifiedType signature;
            if (!analysis.constraint_requirement_parameters(
                    t, written.parameters(), signature, parameters))
                return false;
            enc.write(Terminal::RQRequiresParameters);
            ScopedValue<EntityIndex> in_template(encoding_template, t);
            EntityIndex level_of = 0;
            if (constraint_level(t))
                level_of = t;
            ScopedValue<EntityIndex> in_level(leveled_template, level_of);
            if (!bare_function_type(signature))
                return false;
            enc.write(Terminal::Underscore);
        } else {
            enc.write(Terminal::RqRequiresExpression);
        }
        ScopedValue<Optional<
            const OwnedArray<SemanticAnalysis::RequirementParameter> &>>
            in_parameters(requirement_parameters, parameters);
        /* (names looked up in t's declaration; a member template's own
           parameters in the requirements: TL) */
        ScopedValue<EntityIndex> requirement_template(encoding_template, t);
        EntityIndex own_level = leveled_template;
        if (constraint_level(t))
            own_level = t;
        ScopedValue<EntityIndex> requirement_level(leveled_template, own_level);
        for (SyntaxElement req : requirements) {
            if (req.is(SyntaxKind::SimpleRequirement)) {
                SimpleRequirementWritten simple =
                    SimpleRequirement(req).written();
                enc.write(Terminal::XRequirement);
                if (!simple || !expression_of_written(simple.expression()))
                    return false;
            } else if (req.is(SyntaxKind::CompoundRequirement)) {
                if (!compound_requirement(t, req))
                    return false;
            } else if (req.is(SyntaxKind::TypeRequirement)) {
                /* [abi:expressions] <requirement> ::= T <type>: typename
                   N<args>; (an alias template's specialization mangles as
                   the type it names) */
                SyntaxElement named;
                uint32_t at = 0;
                for (SyntaxElement part : req.elements()) {
                    if (at++ == 1)
                        named = part;
                }
                if (req.size() == 4 && named &&
                    named.is(SyntaxKind::NestedNameSpecifier)) {
                    /* (typename N::A<args>;) */
                    enc.write(Terminal::TTypeRequirement);
                    if (!constraint_written_type(t, req))
                        return false;
                    continue;
                }
                if (req.size() != 3 || !named ||
                    !named.is(SyntaxKind::SimpleTemplateId))
                    return false;
                enc.write(Terminal::TTypeRequirement);
                if (!constraint_written_type(t, named))
                    return false;
            } else {
                return false;
            }
        }
        enc.write(Terminal::EEnd);
        return true;
    }
    case SyntaxKind::ClangTypeTraitExpression: {
        /* [abi:expressions] a clang type trait of types, as clang mangles
           it: u <source-name> <template-arg>* E.  The trait's token, then
           its arguments between the parentheses, separated by commas */
        SyntaxElement trait;
        OwnedArray<SyntaxElement> arguments;
        if (!type_trait_parts(c, trait, arguments) || arguments.empty())
            return false;
        OwnedBuffer spelling;
        analysis.token_spelling(trait.token(), spelling.get());
        enc.write(Terminal::UVendorType);
        enc.source_name(spelling.data(), spelling.size());
        for (SyntaxElement a : arguments)
            if (!type_argument_of_constraint(t, a))
                return false;
        enc.write(Terminal::EEnd);
        return true;
    }
    case SyntaxKind::SimpleTemplateId: {
        SimpleTemplateIdTemplateId id = SimpleTemplateId(c).template_id();
        if (!id || !id.name().is_token())
            return false;
        if (!analysis.constraint_template(t, id.name().token()) &&
            !analysis.constraint_member_template(constraint_members,
                                                 id.name().token()))
            return false;
        if (!source_name(analysis.token_identifier(id.name().token())))
            return false;
        return template_args_of_constraint(t, c);
    }
    case SyntaxKind::QualifiedId: {
        /* Q<args>::name, Q a class template of the template's scope:
           [abi:expressions]' <unresolved-name>, [impl.clang] in its
           qualifier-level form,

               sr <unresolved-qualifier-level> E <base-unresolved-name>

           the level Q's name and template-args */
        QualifiedIdWritten id = QualifiedId(c).written();
        if (!id || id.template_keyword() ||
            !id.qualifier().is(SyntaxKind::NestedNameSpecifier))
            return false;
        SyntaxElement qualifier = id.qualifier();
        SyntaxElement name = id.name();
        /* (X:: alone, X its one name) */
        SyntaxElement sole = sole_qualifier(qualifier);
        /* T::name, T a template parameter:

               sr <template-param> <base-unresolved-name> */
        if (sole.is_identifier() && name.is_identifier()) {
            EntityIndex parameter =
                analysis.constraint_parameter(t, sole.token());
            if (parameter && !analysis.template_template_parameter(parameter)) {
                enc.write(Terminal::SrUnresolvedScope);
                return template_param_of_constraint(t, parameter) &&
                       source_name(analysis.token_identifier(name.token()));
            }
        }
        /* [abi:mangling.literal] E::e, E an enumeration of t's scope: the
           enumerator's <expr-primary> */
        if (sole.is_identifier() && name.is_identifier()) {
            EntityIndex named = analysis.constraint_name(
                analysis.entity_table[t].enclosing, sole.token());
            EntityIndex e = 0;
            if (named && analysis.type_table[analysis.entity_table[named]
                                                 .type.unqualified()]
                                 .kind == Type::Kind::Enumeration)
                e = analysis.constraint_member(named, name.token());
            if (e && analysis.entity_table[e].kind == Entity::Kind::Enumerator)
                return expr_primary_of_enumerator(e);
        }
        /* A::name, A a member typedef of the class template t is a member
           of: the qualifier as written, sr <source-name> E <source-name> */
        if (sole.is_identifier() && name.is_identifier()) {
            EntityIndex alias = analysis.constraint_name(
                analysis.entity_table[t].enclosing, sole.token());
            EntityIndex of = 0;
            if (alias &&
                analysis.entity_table[alias].kind == Entity::Kind::TypedefName)
                of = analysis.entity_table[alias].enclosing;
            if (of &&
                analysis.entity_table[of].kind == Entity::Kind::ClassType &&
                analysis.entity_table[of].instantiation) {
                enc.write(Terminal::SrUnresolvedScope);
                if (!source_name(analysis.token_identifier(sole.token())))
                    return false;
                enc.write(Terminal::EEnd);
                return source_name(analysis.token_identifier(name.token()));
            }
        }
        /* Q<args>::template X<args>::name, Q a class template of the
           template's scope: each level <source-name> <template-args>,

               sr <unresolved-qualifier-level>+ E <base-unresolved-name>

           (v_traits<Class>::template implicitly_constructible_from<Obj>::value) */
        if (!sole && name.is_identifier()) {
            NestedNameSpecifier parts_of = qualifier.nested_name_specifier();
            OwnedArray<SyntaxElement> levels;
            bool all_levels = !parts_of.global();
            for (NestedNameSpecifier::Part part : parts_of.parts()) {
                levels.append(part.name);
                all_levels =
                    all_levels && part.name.is(SyntaxKind::SimpleTemplateId);
            }
            if (all_levels && levels.size() >= 2) {
                SimpleTemplateIdTemplateId first =
                    SimpleTemplateId(levels[0]).template_id();
                if (first && first.name().is_token() &&
                    analysis.constraint_class_template(
                        analysis.entity_table[t].enclosing,
                        first.name().token())) {
                    enc.write(Terminal::SrUnresolvedScope);
                    for (SyntaxElement level : levels) {
                        SimpleTemplateIdTemplateId id2 =
                            SimpleTemplateId(level).template_id();
                        if (!id2 || !id2.name().is_token() ||
                            !source_name(analysis.token_identifier(
                                id2.name().token())) ||
                            !template_args_of_constraint(t, level))
                            return false;
                    }
                    enc.write(Terminal::EEnd);
                    return source_name(analysis.token_identifier(name.token()));
                }
            }
        }
        if (name.is(SyntaxKind::SimpleTemplateId))
            return unresolved_name_of_constraint_member(t, qualifier, name);
        if (!sole && qualifier_names(qualifier) && name.is_identifier())
            return unresolved_name_of_namespace_template_member(t, qualifier,
                                                                name);
        SimpleTemplateIdTemplateId q;
        if (sole.is(SyntaxKind::SimpleTemplateId))
            q = SimpleTemplateId(sole).template_id();
        if (!q || !name.is_identifier() || !q.name().is_token())
            return false;
        /* TT<args>::name, TT a template template parameter: an
           <unresolved-type>, so no <unresolved-qualifier-level> and no E,

               sr <template-param> <template-args> <base-unresolved-name>

           the qualifier mangled as the type it is */
        if (analysis.constraint_parameter(t, q.name().token())) {
            QualifiedType qualifier_type;
            if (!analysis.constraint_type(t, sole, qualifier_type))
                return false;
            ScopedValue<EntityIndex> in_template(encoding_template, t);
            enc.write(Terminal::SrUnresolvedScope);
            return type(qualifier_type) &&
                   source_name(analysis.token_identifier(name.token()));
        }
        if (!analysis.constraint_class_template(
                analysis.entity_table[t].enclosing, q.name().token()))
            return false;
        enc.write(Terminal::SrUnresolvedScope);
        if (!source_name(analysis.token_identifier(q.name().token())) ||
            !template_args_of_constraint(t, sole))
            return false;
        enc.write(Terminal::EEnd);
        return source_name(analysis.token_identifier(name.token()));
    }
    default:
        return false;
    }
}

/* f ( a, b ) in t's requires-clause, f the one function of its name, a
   namespace's and no template: [abi:expressions]' call of the function
   named by its external name,

       cl L _Z <encoding> E <expression>* E

   each argument one of t's parameters or an enumerator ([impl.clang]) */
bool ItaniumMangler::call_of_constraint(EntityIndex t, SyntaxElement c)
{
    PostfixOperationCall call =
        c.postfix_expression().postfix_operation().call();
    if (!call)
        return false;
    if (call.callee().is(SyntaxKind::SimpleTemplateId)) {
        /* f<args>(...), f a function template of the template's scope: cl
           <source-name> <template-args> <expression>* E, as clang mangles it
           ([abi:expressions] <unresolved-name>) */
        enc.write(ItaniumOperator::ClCall);
        if (!function_id_of_constraint(t, call.callee()))
            return false;
    } else {
        if (!call.callee().is_identifier())
            return false;
        EntityIndex called = analysis.constraint_name(
            analysis.entity_table[t].enclosing, call.callee().token());
        if (!called)
            return false;
        const Entity &x = analysis.entity_table[called];
        /* (a function of a namespace, or a static member of a class) */
        if (x.kind != Entity::Kind::Function || x.details().next_overload ||
            x.instantiation || x.nonstatic_member ||
            (x.enclosing &&
             analysis.entity_table[x.enclosing].kind !=
                 Entity::Kind::NamespaceEntity &&
             analysis.entity_table[x.enclosing].kind !=
                 Entity::Kind::ClassType))
            return false;
        enc.write(ItaniumOperator::ClCall);
        if (!expr_primary_external(called))
            return false;
    }
    /* (more than one argument: an expression-list, commas between) */
    SyntaxElement list = call.arguments();
    if (list.is_node() && list.is(SyntaxKind::InitializerList)) {
        for (SyntaxElement argument : list.elements())
            if (!argument.is(PreprocessingOpOrPunc::Comma) &&
                !expression_of_constraint(t, argument))
                return false;
    } else if (!expression_of_constraint(t, list)) {
        return false;
    }
    enc.write(Terminal::EEnd);
    return true;
}

/* f<args> called in t's requires-clause, f a member function template of
   the class whose member t constrains, or one of the template's scope: <source-name> <template-args> */
bool ItaniumMangler::function_id_of_constraint(EntityIndex t, SyntaxElement id)
{
    SimpleTemplateIdTemplateId written;
    if (id.is(SyntaxKind::SimpleTemplateId))
        written = SimpleTemplateId(id).template_id();
    if (!written || !written.name().is_identifier())
        return false;
    TokenIndex name_token = written.name().token();
    EntityIndex named = 0;
    if (constraint_members)
        named = analysis.constraint_name(constraint_members, name_token);
    if (!named)
        named = analysis.constraint_name(analysis.entity_table[t].enclosing,
                                         name_token);
    if (!named)
        return false;
    return source_name(analysis.token_identifier(name_token)) &&
           template_args_of_constraint(t, id);
}

/* { e } noexcept -> C<args>; in t's requires-clause, C a concept named
   unqualified */
bool ItaniumMangler::compound_requirement(EntityIndex t, SyntaxElement req)
{
    CompoundRequirementWritten written = CompoundRequirement(req).written();
    if (!written)
        return false;
    enc.write(Terminal::XRequirement);
    if (!expression_of_written(written.expression()))
        return false;
    if (written.noexcept_keyword())
        enc.write(Terminal::NNoexceptRequirement);
    if (!written.return_type())
        return true;
    ReturnTypeRequirementWritten return_type =
        ReturnTypeRequirement(written.return_type()).written();
    TypeConstraintNamed q;
    if (return_type && return_type.constraint().is(SyntaxKind::TypeConstraint))
        q = return_type.constraint().type_constraint().named();
    if (!q || !q.concept_name().is_identifier())
        return false;
    enc.write(Terminal::RReturnTypeRequirement);
    return type_constraint(t, return_type.constraint());
}

/* the namespace a nested-name-specifier written in t's requires-clause
   names, one or more namespaces (the first found from t's scope, as
   written: std, not its inline namespace); false for another */
bool ItaniumMangler::constraint_namespace(EntityIndex t,
                                          SyntaxElement qualifier,
                                          EntityIndex &scope) const
{
    scope = 0;
    OwnedArray<SyntaxElement> names;
    if (!qualifier_name_list(qualifier, names))
        return false;
    for (SyntaxElement name : names) {
        if (!name.is_identifier())
            return false;
        EntityIndex next = 0;
        if (!scope)
            next = analysis.constraint_name(analysis.entity_table[t].enclosing,
                                            name.token());
        else
            next = analysis.constraint_member(scope, name.token());
        if (!next ||
            analysis.entity_table[next].kind != Entity::Kind::NamespaceEntity)
            return false;
        scope = next;
    }
    return true;
}

/* ns::v<args> in t's requires-clause, v a concept or variable template of
   namespace ns (one or more levels, as written): [abi:expressions]'
   <unresolved-name>,

       sr <unresolved-qualifier-level>+ E <base-unresolved-name>

   each level the namespace's name as written (std, not its inline
   namespace) */
bool ItaniumMangler::unresolved_name_of_constraint_member(
    EntityIndex t, SyntaxElement qualifier, SyntaxElement id)
{
    SimpleTemplateIdTemplateId written = SimpleTemplateId(id).template_id();
    OwnedArray<SyntaxElement> names;
    if (!written || !written.name().is_token() ||
        !qualifier_name_list(qualifier, names) || names.empty())
        return false;
    EntityIndex scope = 0;
    if (!constraint_namespace(t, qualifier, scope) ||
        !analysis.constraint_namespace_template(scope, written.name().token()))
        return false;
    enc.write(Terminal::SrUnresolvedScope);
    for (SyntaxElement name : names)
        if (!source_name(analysis.token_identifier(name.token())))
            return false;
    enc.write(Terminal::EEnd);
    if (!source_name(analysis.token_identifier(written.name().token())))
        return false;
    return template_args_of_constraint(t, id);
}

/* ns::Q<args>::name in t's requires-clause, Q a class template of
   namespace ns: [abi:expressions]' <unresolved-name>, each namespace and
   Q<args> a qualifier level,

       sr <unresolved-qualifier-level>+ E <base-unresolved-name> */
bool ItaniumMangler::unresolved_name_of_namespace_template_member(
    EntityIndex t, SyntaxElement qualifier, SyntaxElement name)
{
    /* (the namespaces, then Q<args>: two names or more) */
    OwnedArray<SyntaxElement> names;
    if (!qualifier_name_list(qualifier, names) || names.size() < 2)
        return false;
    SyntaxElement q = names.back();
    names.resize(names.size() - 1);
    SimpleTemplateIdTemplateId template_id;
    if (q.is(SyntaxKind::SimpleTemplateId))
        template_id = SimpleTemplateId(q).template_id();
    if (!template_id || !template_id.name().is_token())
        return false;
    EntityIndex scope = 0;
    for (SyntaxElement namespace_name : names) {
        if (!namespace_name.is_identifier())
            return false;
        EntityIndex outer = scope;
        if (!outer)
            scope = analysis.constraint_name(analysis.entity_table[t].enclosing,
                                             namespace_name.token());
        else
            scope = analysis.constraint_member(outer, namespace_name.token());
        if (!scope ||
            analysis.entity_table[scope].kind != Entity::Kind::NamespaceEntity)
            return false;
    }
    if (!analysis.constraint_class_template(scope, template_id.name().token()))
        return false;
    enc.write(Terminal::SrUnresolvedScope);
    for (SyntaxElement namespace_name : names)
        if (!source_name(analysis.token_identifier(namespace_name.token())))
            return false;
    if (!source_name(analysis.token_identifier(template_id.name().token())) ||
        !template_args_of_constraint(t, q))
        return false;
    enc.write(Terminal::EEnd);
    return source_name(analysis.token_identifier(name.token()));
}

/* one type argument written in t's requires-clause */
bool ItaniumMangler::type_argument_of_constraint(EntityIndex t,
                                                 SyntaxElement written)
{
    SyntaxElement a = written;
    /* (a pack expansion: the type-id's '...') */
    SyntaxElement pattern = expansion_pattern(a);
    bool expansion = static_cast<bool>(pattern);
    SyntaxElement whole = a;
    if (expansion)
        a = pattern;
    /* a type-id that is one template parameter's name */
    while (a.is(SyntaxKind::TypeId, SyntaxKind::TypeSpecifierSeq) &&
           only_child(a))
        a = only_child(a);
    /* decltype(p), p a function parameter of t: Dt <function-param> E;
       expanded, a pack's, after Dp ([abi:expressions]) */
    DecltypeSpecifierWritten decltype_;
    if (a.is(SyntaxKind::DecltypeSpecifier))
        decltype_ = a.decltype_specifier().written();
    if (decltype_ && decltype_.operand().is_token()) {
        if (uint32_t parameter = analysis.function_parameter_position(
                t, decltype_.operand().token())) {
            if (expansion)
                enc.write(Terminal::DpPackExpansion);
            enc.write(Terminal::DtDecltypeEntity);
            function_param(parameter);
            enc.write(Terminal::EEnd);
            return true;
        }
    }
    /* (other expansions are not mangled yet) */
    if (expansion)
        a = whole;
    /* a member alias of a partial specialization's class: its type in the
       partial specialization's parameters */
    QualifiedType aliased;
    if (a.is_token() && analysis.constraint_partial_member_alias(
                            partial_class, a.token(), aliased)) {
        /* (the class's level: T_, not a leveled parameter) */
        ScopedValue<EntityIndex> in_level(leveled_template, 0);
        ScopedValue<EntityIndex> in_alias(partial_alias_pattern, t);
        return type(aliased);
    }
    /* [abi:mangle.template-arg] a qualified class template name as a
       template-template argument (e.g. absl::FunctionRef): its <name> */
    if (!a.is_token() &&
        a.is(SyntaxKind::QualifiedId, SyntaxKind::SimpleTypeSpecifier)) {
        SyntaxElement qual, u;
        if (a.is(SyntaxKind::QualifiedId)) {
            QualifiedId q(a);
            qual = q.nested_name_specifier();
            u = q.unqualified_id();
        } else if (a.size() == 2) {
            /* (a nested-name-specifier and a name, read in order) */
            size_t k = 0;
            for (SyntaxElement part : a.elements()) {
                if (k++ == 0)
                    qual = part;
                else
                    u = part;
            }
            if (!qual.is(SyntaxKind::NestedNameSpecifier))
                qual = SyntaxElement();
        }
        EntityIndex scope = 0;
        if (qual && u.is_token() && constraint_namespace(t, qual, scope)) {
            if (EntityIndex ct =
                    analysis.constraint_class_template(scope, u.token()))
                return name(ct);
        }
    }
    /* another type (an alias template's specialization, a typename, ...):
       analysed in the template's parameter scope; otherwise a non-type
       expression template argument ([abi:mangle.template-arg]: X <expression>
       E) */
    /* (a member alias of the class the function is a member of, using
       Base = maybe_const<C, V>;: [impl.clang] the type its type-id names in
       the template's parameters) */
    TokenIndex alone{};
    if (a.is_token())
        alone = a.token();
    else if (a.end_token() == a.first_token() + 1)
        alone = a.first_token();
    if (alone)
        if (SyntaxElement alias_type_id =
                analysis.constraint_member_alias_type_id(constraint_members,
                                                         alone))
            return constraint_written_type(t, alias_type_id);
    if (!a.is_token()) {
        if (constraint_written_type(t, written))
            return true;
        enc.write(Terminal::XTemplateArgExpression);
        if (!expression_of_constraint(t, a))
            return false;
        enc.write(Terminal::EEnd);
        return true;
    }
    EntityIndex pe = analysis.constraint_parameter(t, a.token());
    if (!pe)
        pe = analysis.constraint_alias_parameter(t, a.token(),
                                                 constraint_members);
    /* [abi:mangle.template-arg] a non-type parameter's name is an
       expression: X <template-param> E */
    if (pe && !analysis.template_template_parameter(pe) &&
        record(analysis.entity_table[pe].type).kind !=
            Type::Kind::TemplateParameter) {
        enc.write(Terminal::XTemplateArgExpression);
        if (!template_param_of_constraint(t, pe))
            return false;
        enc.write(Terminal::EEnd);
        return true;
    }
    if (pe)
        return template_param_of_constraint(t, pe);
    /* a fundamental type keyword (int, long, char, ...) */
    FundamentalType ft = simple_type_keyword_alone(a.keyword());
    if (ft != FundamentalType::None)
        return builtin_type(ft);
    /* a decimal literal: its value, [abi:mangling.literal] */
    OwnedBuffer literal;
    analysis.token_spelling(a.token(), literal.get());
    if (literal.size() && literal.data()[0] >= '0' &&
        literal.data()[0] <= '9') {
        return expression_of_constraint(t, a);
    }
    /* an enumerator of the class or of the template's scope: its
       value */
    EntityIndex enumerator = 0;
    if (constraint_members)
        enumerator = analysis.constraint_name(constraint_members, a.token());
    if (!enumerator)
        enumerator = analysis.constraint_name(
            analysis.entity_table[t].enclosing, a.token());
    if (enumerator &&
        analysis.entity_table[enumerator].kind == Entity::Kind::Enumerator) {
        return expr_primary_of_enumerator(enumerator);
    }
    /* a static data member: its external name */
    if (enumerator &&
        analysis.entity_table[enumerator].kind == Entity::Kind::Variable)
        return expr_primary_of_variable(t, a);
    /* [abi:mangle.template-arg] an unqualified class template name as a
       template-template argument (e.g. FunctionRef): its <name> */
    if (EntityIndex ct = analysis.constraint_class_template(
            analysis.entity_table[t].enclosing, a.token()))
        return name(ct);
    /* a class of the template's scope, or a typedef-name there that no
       template parameter's argument gave its type */
    EntityIndex k = analysis.constraint_class(
        analysis.entity_table[t].enclosing, a.token());
    if (!k)
        k = analysis.constraint_plain_typedef(t, a.token());
    if (k)
        return type(analysis.entity_table[k].type);
    /* a member alias of a class template's: the type it names in the
       template's parameters */
    return constraint_written_type(t, written);
}

/* the <template-args> of a template-id c written in t's requires-clause:
   I, each argument (one of t's parameters, a fundamental type keyword or
   a class of t's scope), E */
bool ItaniumMangler::template_args_of_constraint(EntityIndex t, SyntaxElement c)
{
    enc.write(Terminal::ITemplateArgs);
    /* (more than one argument: a template-argument-list) */
    OwnedArray<SyntaxElement> written;
    template_arguments_written(c, written);
    for (SyntaxElement a : written) {
        /* (the ... of a pattern Ts &... stands apart: constraint_type took
           it with the pattern) */
        if (a.is(PreprocessingOpOrPunc::Ellipsis))
            continue;
        if (!type_argument_of_constraint(t, a))
            return false;
    }
    enc.write(Terminal::EEnd);
    return true;
}

/* a type written in t's requires-clause, analysed in the template's
   parameter scope, its template parameters keeping their level */
bool ItaniumMangler::constraint_written_type(EntityIndex t,
                                             SyntaxElement written)
{
    QualifiedType argument;
    if (!analysis.constraint_type(t, written, argument))
        return false;
    EntityIndex level_of = 0;
    if (constraint_level(t))
        level_of = t;
    ScopedValue<EntityIndex> in_template(encoding_template, t);
    ScopedValue<EntityIndex> in_level(leveled_template, level_of);
    return type(argument);
}

/* the number of class template specializations t is a member of; for a
   generic lambda's call operator, of function template specializations
   too */
uint64_t ItaniumMangler::constraint_level(EntityIndex t) const
{
    const Entities &table = analysis.entity_table;
    uint64_t level = 0;
    bool lambda = static_cast<bool>(table[table[t].enclosing].details().lambda);
    for (EntityIndex s = table[t].enclosing; s; s = table[s].enclosing) {
        if (table[s].instantiation && table[s].kind == Entity::Kind::ClassType)
            level++;
        /* (the specialization of the function template holding the lambda) */
        if (lambda && table[s].kind == Entity::Kind::Function &&
            table[s].instantiation)
            level++;
    }
    return level;
}

/* [impl.clang]: a type-constraint of t's: its concept as a <name>, with
   the template-args written, the concept then a substitution candidate
   ([abi:mangling-compression]'s template-prefix) */
bool ItaniumMangler::type_constraint(EntityIndex t, SyntaxElement q)
{
    TypeConstraintNamed named;
    if (q.is(SyntaxKind::TypeConstraint))
        named = q.type_constraint().named();
    if (!named || !named.concept_name().is_token())
        return false;
    EntityIndex found{};
    if (named.nested_name_specifier()) {
        EntityIndex scope = 0;
        if (!constraint_namespace(t, named.nested_name_specifier(), scope))
            return false;
        found = analysis.constraint_member(scope, named.concept_name().token());
    } else {
        found = analysis.constraint_name(analysis.entity_table[t].enclosing,
                                         named.concept_name().token());
    }
    if (!found)
        return false;
    /* C and C<>: the concept's name alone */
    if (!named.arguments())
        return name(found);
    /* (a substituted template-prefix of a namespace's member is still a
       nested-name's) */
    EntityIndex scope = analysis.entity_table[found].enclosing;
    bool wrapped = scope && !is_std(scope);
    /* [abi:mangle.name] <name> ::= <unscoped-template-name> <template-args>
       or <nested-name> ::= N <template-prefix> <template-args> E, the
       template-prefix the concept's prefix and name, or its substitution */
    if (wrapped)
        enc.write(Terminal::NNestedName);
    if (!substitution(found)) {
        if (wrapped) {
            if (!prefix(scope) || !unqualified_name(found))
                return false;
        } else if (!unscoped_name(found)) {
            return false;
        }
        add_candidate(found);
    }
    if (!template_args_of_constraint(t, q))
        return false;
    if (wrapped)
        enc.write(Terminal::EEnd);
    return true;
}

/*
 * One of t's template parameters in t's requires-clause.  [impl.clang]: the
 * clause is mangled unsubstituted, so a parameter keeps its level
 * ([abi:mangle.template-param]):
 *
 *     <template-param> ::= T_
 *                      ::= T <parameter-2 non-negative number> _
 *
 * and, for a parameter of an enclosing level, clang's TL forms of a later
 * revision of the ABI than work/spec/itanium-abi-grammar.tsv has: TL, the level
 * L-1 as a non-negative number, then __ for the first parameter or _, the
 * parameter-2 number and _.
 *
 * L the number of class templates t is a member of (0: T_); a parameter
 * of another level is a candidate of its own, not the type T_ names.
 */
bool ItaniumMangler::template_param_of_constraint(EntityIndex t,
                                                  EntityIndex parameter)
{
    const Entities &table = analysis.entity_table;
    uint64_t level = constraint_level(t);
    if (!level || !analysis.constraint_parameter_is_own(t, parameter)) {
        /* [abi:mangling-compression] a template template-parameter named
           as an argument is a candidate, the one its specializations'
           <template-template-param> adds */
        if (analysis.template_template_parameter(parameter)) {
            if (!substitution(parameter)) {
                template_param(table[parameter].value);
                add_candidate(parameter);
            }
            return true;
        }
        /* a non-type parameter (its type is the value's, not the
           parameter's): T_ or T <n> _ alone */
        if (record(table[parameter].type).kind !=
            Type::Kind::TemplateParameter) {
            template_param(table[parameter].value);
            return true;
        }
        /* [impl.clang] a candidate apart from the own parameter's T_ when
           only one of the two is a pack */
        if (level && analysis.outer_parameter_clashes(t, parameter)) {
            if (!substitution(parameter)) {
                template_param(table[parameter].value);
                add_candidate(parameter);
            }
            return true;
        }
        return type(table[parameter].type);
    }
    /* (a type parameter is a type, a candidate; a non-type one an
       expression operand, never) */
    bool is_type =
        record(table[parameter].type).kind == Type::Kind::TemplateParameter;
    if (is_type && substitution(parameter))
        return true;
    uint64_t position = table[parameter].value;
    enc.write(Terminal::TLLeveledTemplateParam);
    enc.number(level - 1);
    enc.write(Terminal::Underscore);
    if (position)
        enc.number(position - 1);
    enc.write(Terminal::Underscore);
    if (!is_type)
        return true;
    add_candidate(parameter);
    return true;
}

} // namespace cplusplus
