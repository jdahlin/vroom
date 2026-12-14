/*
 * conversion-function.cpp: [class.conv.fct] Conversion functions.
 *
 *     conversion-function-id:
 *         operator conversion-type-id
 *
 *     conversion-type-id:
 *         type-specifier-seq conversion-declarator_opt
 *
 *     conversion-declarator:
 *         ptr-operator conversion-declarator_opt
 *
 * [class.conv.fct]/3: "The conversion-type-id shall not represent a
 * function type nor an array type.  The conversion-type-id in a
 * conversion-function-id is the longest sequence of tokens that could
 * possibly form a conversion-type-id."  So every ptr-operator after the
 * type-specifier-seq is the conversion-declarator's (operator int*() is
 * operator (int*) ()), and a '(' or '[' after it is not.  The
 * conversion-function-id itself is made by operator-function.cpp.
 *
 * Analysed: a conversion function declared or defined in its class (/1;
 * explicit, /2), one name for all of them told apart by type; the choice
 * of one by [over.match.conv] for an initialization of an object of
 * non-class type ([dcl.init]/17.7), a reference to one
 * ([dcl.init.ref]/5), a contextual conversion to bool and an implicit
 * conversion sequence of overload resolution ([over.ics.user]), also by
 * the conversion functions of the bases (/4: inherited, unless hidden).
 * Not analysed: a definition outside the class, a virtual one, conversion
 * function templates, [over.match.copy]'s and
 * [over.match.ref]'s candidate sets where they differ, and built-in
 * operator candidates ([over.built]) for an operand of such a class.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"

namespace cplusplus
{

using Sequence = SemanticAnalysis::ConversionSequence;

/* the spelling operator <conversion>, which no identifier has: the name
   of every conversion function, told apart by its type */
uint32_t SemanticAnalysis::conversion_function_name() const
{
    static constexpr char rest[] = " <conversion>";
    if (!conversion_function_identifier)
        conversion_function_identifier =
            operator_identifier(rest, sizeof rest - 1);
    return conversion_function_identifier;
}

/*
 * The type of the conversion-type-id of the conversion-function-id id: its
 * type-specifier-seq, then each ptr-operator of the conversion-declarator,
 * first to last.
 ([class.conv.fct]/1) */
AnalysisResult SemanticAnalysis::conversion_type(SyntaxRef id,
                                                 QualifiedType &type)
{
    if (id.size() != 2 || first_element(id.elements(1)).is_token())
        return not_supported_because(id, "class.conv.fct",
                                     "a conversion-function-id without a type "
                                     "node of the expected form");
    auto t = first_element(id.elements(1));
    SyntaxRef seq = t;
    if (t.is(SyntaxKind::ConversionTypeId))
        seq = first_element(t.elements());
    Specified s;
    VTRY(r, decl_specifier_seq(seq, s, false));
    if (!s.has_type || s.typedef_ || s.static_ || s.extern_ || s.inline_ ||
        s.constexpr_ || s.virtual_ || s.friend_ ||
        (s.gnu_flags.without(GnuFlag::DefaultVisibility)) || s.aligned)
        return not_supported_because(
            seq, "class.conv.fct",
            "a conversion-type-id with no type or with another specifier than "
            "a type-specifier");
    type = s.type;
    if (t == seq)
        return AnalysisResult::WellFormed;
    /* the ptr-operators, in source order (a conversion-declarator nests
       the rest after its first) */
    OwnedArray<SyntaxRef> work;
    OwnedArray<SyntaxElement> after;
    for (SyntaxElement x : t.elements(1))
        after.append(x);
    while (!after.empty()) {
        if (!after.back().is_token())
            work.append(after.back());
        after.resize(after.size() - 1);
    }
    while (!work.empty()) {
        SyntaxRef k = work.back();
        work.resize(work.size() - 1);
        if (k.is(SyntaxKind::ConversionDeclarator)) {
            after.resize(0);
            listed_elements(k, after);
            while (!after.empty()) {
                if (!after.back().is_token())
                    work.append(after.back());
                after.resize(after.size() - 1);
            }
            continue;
        }
        if (!k.is(SyntaxKind::PtrOperator))
            return not_supported_because(
                k, "class.conv.fct",
                "a conversion-declarator part that is no ptr-operator");
        DeclaratorMeaning m;
        VTRY_SET(r, pointer_operator(k, type, m));
    }
    return AnalysisResult::WellFormed;
}

/*
 * [class.conv.fct]/1: "A member function of a class X having no parameters
 * with a name of the form
 *     conversion-function-id:
 *         operator conversion-type-id
 * specifies a conversion from X to the type specified by the
 * conversion-type-id.  Such functions are called conversion functions.  A
 * decl-specifier in the decl-specifier-seq of a conversion function (if
 * any) shall be neither a defining-type-specifier nor static.  The type of
 * the conversion function ([dcl.fct]) is "function taking no parameter
 * returning conversion-type-id"."  The declarators are the member's
 * (member_declarators), with the conversion-type-id's type as the
 * decl-specifier-seq's.
 */
AnalysisResult
SemanticAnalysis::conversion_function_member(EntityIndex c, SyntaxRef n,
                                             SyntaxRef id, Access access,
                                             OwnedArray<SyntaxRef> &bodies)
{
    Specified s;
    uint32_t first = 0;
    /* [ext:gnu_attributes] attributes before the declaration */
    uint32_t lead = leading_gnu_attributes(n);
    while (first < lead) {
        VTRY(r, gnu_attribute_specifier(first_element(n.elements(first)), s));
        first++;
    }
    if (first < n.size() &&
        first_element(n.elements(first)).is(SyntaxKind::DeclSpecifierSeq)) {
        auto seq = first_element(n.elements(first));
        first++;
        bool outer_virtual = virtual_allowed, outer_explicit = explicit_allowed;
        virtual_allowed = explicit_allowed = true;
        declaration_access = access;
        AnalysisResult r = decl_specifier_seq(seq, s, false);
        virtual_allowed = outer_virtual;
        explicit_allowed = outer_explicit;
        declaration_access = Access::Public;
        if (r != AnalysisResult::WellFormed)
            return r;
        if (s.has_type)
            return ill_formed(seq,
                              "no return type can be specified for a "
                              "conversion function",
                              "class.conv.fct");
        if (s.static_)
            return ill_formed(n,
                              "a conversion function shall be a non-static "
                              "member function",
                              "class.conv.fct");
        if (s.typedef_ || s.extern_)
            return not_supported_because(
                n, "class.conv.fct",
                "a conversion function declared typedef or extern");
    }
    /* [class.conv.fct]/1 Example 1: `operator auto() -> short;` "error:
       trailing return type": a trailing-return-type of the declarator
       (not of a lambda in the body) */
    {
        OwnedArray<SyntaxRef> work;
        for (SyntaxElement x : n.elements(first))
            if (!x.is_token())
                work.append(x);
        while (!work.empty()) {
            SyntaxRef k = work.back();
            work.resize(work.size() - 1);
            if (k.is(SyntaxKind::FunctionBody, SyntaxKind::CompoundStatement))
                continue;
            if (k.is(SyntaxKind::TrailingReturnType))
                return ill_formed(k,
                                  "a conversion function shall not have a "
                                  "trailing-return-type",
                                  "class.conv.fct");
            for (SyntaxElement x : k.elements())
                if (!x.is_token())
                    work.append(x);
        }
    }
    QualifiedType type;
    /* [dcl.spec.auto]/3: "The placeholder type can appear with a function
       declarator in the ... conversion-function-id": its type deduced
       from the body's return statements as auto f()'s (/4) */
    placeholder_allowed = true;
    VTRY(r, conversion_type(id, type));
    /* [dcl.type.class.deduct]/2: a placeholder for a deduced class type
       is no conversion-type-id's (clang: "argument deduction not allowed
       in conversion function type") */
    if (placeholder_class_template(type))
        return ill_formed(id,
                          "a placeholder for a deduced class type shall not "
                          "be a conversion-type-id",
                          "dcl.type.class.deduct");
    s.type = type;
    s.has_type = true;
    return member_declarators(c, n, s, access, first, bodies);
}

/* [class.conv.fct]/1: the declarator-id is found in the declarator, not
   in the decl-specifier-seq, the parameters or the body */
/* [basic.lookup.unqual]/8: the names of the conversion-type-id of a
   qualified declaration (X<T>::operator valarray<X::result>) are looked up
   in the scope of X as well, where X is the injected-class-name.  The scope
   here is the template-parameters' of the member (a conversion function
   template's own T is found first, [temp.local]/7), so the class's scope is
   tried only when the names do not resolve without it */
AnalysisResult SemanticAnalysis::qualified_conversion_type(
    SyntaxRef declaration, SyntaxRef conversion, QualifiedType &type)
{
    size_t unsupported_before = unsupported.size();
    AnalysisResult r = conversion_type(conversion, type);
    SyntaxElement q = DeclaratorParts::of_declaration(declaration).qualifier();
    if (r == AnalysisResult::WellFormed || !q)
        return r;
    VTRY_VALUE(ns, nested_name_specifier(q));
    if (!is_class_entity(ns.entity))
        return r;
    unsupported.resize(unsupported_before);
    ScopedValue saved(current_scope, ns.entity);
    r = conversion_type(conversion, type);
    return r;
}

SyntaxRef SemanticAnalysis::conversion_function_id_of(SyntaxRef n) const
{
    SyntaxElement id = DeclaratorParts::of_declaration(n).unqualified();
    if (!id.is(SyntaxKind::ConversionFunctionId))
        return nullptr;
    return id;
}

EntityIndex SemanticAnalysis::own_conversion_functions(EntityIndex c) const
{
    return entity_table.find(c, conversion_function_name());
}

EntityIndex
SemanticAnalysis::conversion_function_declared_by(EntityIndex c,
                                                  SyntaxRef definition)
{
    for (EntityIndex overload : overloads_of(own_conversion_functions(c)))
        if (declared_by(overload, definition))
            return overload;
    return nullptr;
}

/*
 * [class.copy.elision]/3: the object a return statement names is first an
 * rvalue; a conversion to a type that is no class does not see that unless
 * a conversion function is ref-qualified ([class.conv.fct]/1,
 * [over.match.funcs]/5), and then the function chosen is the lvalue's.
 * True when none of the class's, nor a base's (std::atomic<bool>'s is
 * __atomic_base's), is.
 */
bool SemanticAnalysis::conversion_ignores_value_category(EntityIndex c) const
{
    if (entity_table[c].kind != Entity::Kind::ClassType)
        return false;
    const Entity &x = entity_table[c];
    for (uint32_t i = 0; i < x.details().base_count; i++)
        if (!conversion_ignores_value_category(
                type_table[entity_table[class_bases[x.details().first_base + i]]
                               .type.unqualified()]
                    .entity))
            return false;
    return std::ranges::none_of(
        overloads_of(own_conversion_functions(c)), [&](EntityIndex f) {
            return entity_table[f].member_ref != RefQualifier::None;
        });
}

bool SemanticAnalysis::base_has_conversion_functions(EntityIndex c) const
{
    const Entity &x = entity_table[c];
    return std::ranges::any_of(bases_of(x), [&](EntityIndex base_index) {
        return has_conversion_functions(
            type_table[entity_table[base_index].type.unqualified()].entity);
    });
}

bool SemanticAnalysis::has_conversion_functions(EntityIndex c) const
{
    return entity_table[c].kind != Entity::Kind::ClassType ||
           own_conversion_functions(c) || base_has_conversion_functions(c);
}

bool SemanticAnalysis::conversion_may_yield_lvalue(EntityIndex c,
                                                   QualifiedType to)
{
    OwnedArray<EntityIndex> functions, templates, specializations;
    if (entity_table[c].kind != Entity::Kind::ClassType ||
        !entity_table[c].details().size ||
        !visible_conversion_functions(c, functions, templates) ||
        !deduce_conversion_templates(
            templates,
            QualifiedType::make(type_table.lvalue_reference_to(to), cv_none),
            specializations))
        return true;
    /* [dcl.init.ref]/5.1.2: an lvalue of a type reference-compatible with
       the one referred to (operator const char *&() binds no Builtin&:
       V8's LocalCursor beside operator+=(Builtin&, int)) */
    for (EntityIndex f : functions) {
        ExpressionMeaning result = conversion_function_result(f);
        if (result.category == ValueCategory::Lvalue &&
            (type_table[result.type.unqualified()].kind ==
                 Type::Kind::ClassType ||
             reference_compatible(to, result.type)))
            return true;
    }
    for (EntityIndex f : specializations)
        if (conversion_function_result(f).category == ValueCategory::Lvalue)
            return true;
    return false;
}

/* [dcl.init.ref]/5.3.1: an rvalue reference binds directly to what a
   conversion function yields when that is an xvalue or a class prvalue of a
   reference-compatible type */
bool SemanticAnalysis::conversion_may_yield_rvalue(EntityIndex c,
                                                   QualifiedType to)
{
    OwnedArray<EntityIndex> functions, templates;
    if (entity_table[c].kind != Entity::Kind::ClassType ||
        !entity_table[c].details().size ||
        !visible_conversion_functions(c, functions, templates) ||
        !templates.empty())
        return true;
    for (EntityIndex f : functions) {
        if (entity_table[f].explicit_)
            continue;
        ExpressionMeaning result = conversion_function_result(f);
        if (result.category == ValueCategory::Lvalue)
            continue;
        if (result.type.unqualified() == to.unqualified())
            return true;
        const struct Type &r = type_table[result.type.unqualified()];
        const struct Type &t = type_table[to.unqualified()];
        bool ambiguous = false;
        if (r.kind == Type::Kind::ClassType &&
            t.kind == Type::Kind::ClassType &&
            base_step(r.entity, t.entity, ambiguous))
            return true;
    }
    return false;
}

/*
 * [over.match.conv]/1: "A call to a conversion function returning
 * "reference to X" is a glvalue of type X"; [expr.call]/14: "A function
 * call is an lvalue if the result type is an lvalue reference type or an
 * rvalue reference to function type, an xvalue if the result type is an
 * rvalue reference to object type, and a prvalue otherwise."
 */
ExpressionMeaning
SemanticAnalysis::conversion_function_result(EntityIndex f) const
{
    QualifiedType result =
        type_table[entity_table[f].type.unqualified()].operand;
    ExpressionMeaning value;
    value.type = result;
    value.category = ValueCategory::Prvalue;
    /* a call's result: no null pointer constant ([conv.ptr]/1) */
    value.evaluation = Constness::NotConstant;
    const struct Type &r = type_table[result.unqualified()];
    if (r.kind == Type::Kind::LvalueReference) {
        value.type = r.operand;
        value.category = ValueCategory::Lvalue;
    } else if (r.kind == Type::Kind::RvalueReference) {
        value.type = r.operand;
        value.category = ValueCategory::Xvalue;
        if (type_table[r.operand.unqualified()].kind == Type::Kind::Function)
            value.category = ValueCategory::Lvalue;
    }
    return value;
}

/*
 * [class.conv.fct]/4: "Conversion functions are inherited."  [class.member.lookup]:
 * a conversion function of a class hides those of its bases that convert to
 * the same type, which are no candidates of [over.match.conv]/1 ("not
 * hidden within S").  A function reached by two paths (a virtual base's) is
 * one candidate; a non-virtual base twice makes its derived-to-base
 * conversion ambiguous, which the conversion refuses.
 */
bool SemanticAnalysis::visible_conversion_functions(
    EntityIndex c, OwnedArray<EntityIndex> &out,
    Optional<OwnedArray<EntityIndex> &> templates)
{
    size_t first = out.size();
    size_t templates_first = 0;
    if (templates)
        templates_first = templates.value().size();
    for (EntityIndex overload : overloads_of(own_conversion_functions(c))) {
        /* [temp.mem]/1: a conversion function template, held under the
           name, needs [temp.deduct.conv] */
        if (!entity_table[overload].conversion_function) {
            if (!templates || !member_function_template_of(overload))
                return false;
            templates.value().append(overload);
            continue;
        }
        if (templates && entity_table[overload].details().member_templates)
            templates.value().append(
                entity_table[overload].details().member_templates);
        out.append(overload);
    }
    /* [namespace.udecl]/1, [class.member.lookup]/2: a using-declaration's
       conversion functions are declarations of the class's own */
    for (const UsingConversion &u : using_conversions)
        if (u.c == c) {
            bool listed = false;
            for (size_t k = first; k < out.size(); k++)
                if (out[k] == u.member)
                    listed = true;
            if (!listed)
                out.append(u.member);
        }
    size_t own_end = out.size();
    size_t templates_own_end = templates_first;
    if (templates)
        templates_own_end = templates.value().size();
    /* the class's own conversion function templates */
    OwnedArray<TemplateRef> own_templates;
    if (templates)
        for (size_t k = templates_first; k < templates_own_end; k++)
            function_template_overloads(templates.value()[k], own_templates);
    for (EntityIndex base_index : bases_of(c)) {
        EntityIndex b =
            type_table[entity_table[base_index].type.unqualified()].entity;
        if (entity_table[b].kind != Entity::Kind::ClassType)
            return false;
        OwnedArray<EntityIndex> inherited;
        size_t templates_before = 0;
        if (templates)
            templates_before = templates.value().size();
        if (!visible_conversion_functions(b, inherited, templates))
            return false;
        /* [class.member.lookup]: a conversion function template of the
           class hides a base's that converts to the same type: the same
           signature once the template parameters are matched
           ([temp.over.link]) */
        if (templates && !own_templates.empty()) {
            OwnedArray<EntityIndex> &all = templates.value();
            size_t kept = templates_before;
            for (size_t k = templates_before; k < all.size(); k++) {
                OwnedArray<TemplateRef> group;
                function_template_overloads(all[k], group);
                bool hidden = false;
                for (TemplateRef g : group)
                    for (TemplateRef own : own_templates) {
                        const FunctionTemplate &o = function_templates[own];
                        if (equivalent_template(
                                function_templates[g], SyntaxRef(),
                                o.first_parameter, o.parameter_count,
                                entity_table[o.entity].type, true))
                            hidden = true;
                    }
                if (!hidden)
                    all[kept++] = all[k];
            }
            all.resize(kept);
        }
        for (EntityIndex f : inherited) {
            /* the declared type: operator int and operator int& convert to
               different types, though both give an int */
            TypeIndex to = type_table[entity_table[f].type.unqualified()]
                               .operand.unqualified();
            bool hidden = false;
            for (size_t k = first; k < own_end && !hidden; k++)
                hidden = type_table[entity_table[out[k]].type.unqualified()]
                             .operand.unqualified() == to;
            for (size_t k = own_end; k < out.size() && !hidden; k++)
                hidden = out[k] == f;
            if (!hidden)
                out.append(f);
        }
    }
    return true;
}

/*
 * [over.match.conv]/1: "The conversion functions of S and its base classes
 * are considered.  Those non-explicit conversion functions that are not
 * hidden within S and yield type T or a type that can be converted to type
 * T via a standard conversion sequence ([over.ics.scs]) are candidate
 * functions.  For direct-initialization, those explicit conversion
 * functions that are not hidden within S and yield type T or a type that
 * can be converted to type T with a qualification conversion ([conv.qual])
 * are also candidate functions."  /2: "The argument list has one argument,
 * which is the initializer expression."  [over.match.best]/2.2: then "the
 * context is an initialization by user-defined conversion ... and the
 * standard conversion sequence from the return type of F1 to the
 * destination type ... is a better conversion sequence than the standard
 * conversion sequence from the return type of F2".  A base's function takes
 * the object by a derived-to-base conversion (object_sequence, [over.ics.rank]/4.4).
 */
/*
 * [temp.deduct.conv]/6: "In general, the deduction process attempts to
 * find template argument values that will make the deduced A identical to
 * A.  However, certain attributes of A may be retained in the deduced A
 * ... If the original A is a pointer ... type, A can be any type that can
 * be converted to the deduced A via a qualification conversion": the A
 * whose pointer levels, where P's are pointers too, carry P's
 * cv-qualifiers where A's include them (operator T***() to const int *const *const *
 * deduces T = const int); whether the qualification conversion is valid,
 * the conversion of the specialization's result checks.
 */
QualifiedType SemanticAnalysis::qualification_deduced_argument(QualifiedType p,
                                                               QualifiedType a)
{
    const struct Type &pt = type_table[p.unqualified()];
    const struct Type &at = type_table[a.unqualified()];
    if (pt.kind != Type::Kind::Pointer || at.kind != Type::Kind::Pointer)
        return a;
    QualifiedType pointee =
        qualification_deduced_argument(pt.operand, at.operand);
    /* (the innermost level's are deduced: T in T*** is const int) */
    Qualifiers cv = at.operand.cv();
    if (type_table[pt.operand.unqualified()].kind == Type::Kind::Pointer &&
        (pt.operand.cv().raw() & ~cv.raw()) == 0)
        cv = pt.operand.cv();
    return QualifiedType::make(
        type_table.pointer_to(QualifiedType::make(pointee.unqualified(), cv)),
        a.cv());
}

bool SemanticAnalysis::deduce_conversion_templates(
    const OwnedArray<EntityIndex> &conv_templates, QualifiedType to,
    OwnedArray<EntityIndex> &candidates, bool implicit_only)
{
    /* [temp.deduct.conv]/1: "Template argument deduction is done by
       comparing the return type of the conversion function template (call
       it P) with the type that is required as the result of the conversion
       (call it A)"; /4: "If A is a cv-qualified type, the top-level
       cv-qualifiers of A's type are ignored for type deduction.  If A is a
       reference type, the type referred to by A is used for type
       deduction." */
    bool a_reference =
        type_table[to.unqualified()].kind == Type::Kind::LvalueReference ||
        type_table[to.unqualified()].kind == Type::Kind::RvalueReference;
    QualifiedType dest = QualifiedType::make(to.unqualified(), cv_none);
    if (a_reference)
        dest = type_table[to.unqualified()].operand;
    for (EntityIndex held : conv_templates) {
        OwnedArray<TemplateRef> group;
        function_template_overloads(held, group);
        for (TemplateRef g : group) {
            /* (an explicit one's default template arguments, substituted
               here, may need what the type converted to has not: llvm-libc's
               DyadicFloat::operator T() needs FPBits<T>) */
            if (implicit_only && conversion_template_explicit(g))
                continue;
            const FunctionTemplate ft = function_templates[g];
            QualifiedType ret =
                type_table[entity_table[ft.entity].type.unqualified()].operand;
            /* /2: "If P is a reference type, the type referred to by P is
               used in place of P"; /3: "If A is not a reference type: ...
               If P is a cv-qualified type, the top-level cv-qualifiers of
               P's type are ignored for type deduction" (an array or a
               function, its other bullets, is no return type) */
            const struct Type &rk = type_table[ret.unqualified()];
            if (rk.kind == Type::Kind::LvalueReference ||
                rk.kind == Type::Kind::RvalueReference)
                ret = rk.operand;
            if (!a_reference)
                ret = QualifiedType::make(ret.unqualified(), cv_none);
            OwnedArray<TemplateArgument> values;
            OwnedArray<bool> set;
            for (uint32_t i = 0; i < ft.parameter_count; i++) {
                values.append(TemplateArgument());
                set.append(false);
            }
            if (!deduce_type(ret, dest, values, set, true)) {
                /* /6: or, for a pointer, a less cv-qualified A */
                QualifiedType deduced =
                    qualification_deduced_argument(ret, dest);
                if (deduced == dest)
                    continue;
                for (uint32_t i = 0; i < ft.parameter_count; i++) {
                    values[i] = TemplateArgument();
                    set[i] = false;
                }
                if (!deduce_type(ret, deduced, values, set, true))
                    continue;
            }
            /* [temp.deduct]/5: a parameter not deduced takes its
               default template-argument ([temp.deduct.conv] deduces the
               rest as a call does); with none, deduction fails */
            bool all_set = true;
            for (uint32_t i = 0; i < ft.parameter_count && all_set; i++) {
                if (set[i])
                    continue;
                TemplateParameterParts form;
                if (!template_parameter_form(
                        template_parameter_nodes[ft.first_parameter + i],
                        form) ||
                    !(form.has_default || form.pack))
                    all_set = false;
            }
            if (!all_set)
                continue;
            /* the conversion function's class is being defined (an
               implicit member of its instantiation is analysed): its
               default template-arguments may name the class itself, which
               is incomplete; they wait.  Another instantiation being
               analysed (a function template's body) substitutes them */
            {
                bool defaulted = false;
                for (bool s : set)
                    defaulted |= !s;
                EntityIndex owner = entity_table[ft.entity].enclosing;
                if (defaulted && instantiation_depth &&
                    entity_table[owner].kind == Entity::Kind::ClassType &&
                    !entity_table[owner].details().size)
                    continue;
            }
            EntityIndex spec = nullptr;
            SubstitutionMark mark = mark_substitution();
            substituting++;
            unevaluated++;
            /* a default template-argument that needs this same conversion
               (json's `get<T>()` detection converts to T again) is
               being substituted: no candidate, as the recursion cannot
               end otherwise */
            const uint64_t key = (static_cast<uint64_t>(g.number()) << 32) |
                                 dest.unqualified().index();
            bool busy = false;
            for (uint64_t a : defaulting_conversions)
                if (a == key)
                    busy = true;
            if (busy) {
                unevaluated--;
                substituting--;
                continue;
            }
            defaulting_conversions.append(key);
            AnalysisResult dr =
                default_template_arguments(current_declaration, g, values, set);
            defaulting_conversions.resize(defaulting_conversions.size() - 1);
            if (dr != AnalysisResult::WellFormed) {
                unevaluated--;
                substituting--;
                if (dr == AnalysisResult::IllFormed && undo_substitution(mark))
                    continue;
                return false;
            }
            /* [temp.deduct]/5: "If the function template has associated
               constraints ([temp.constr.decl]), those constraints are
               checked for satisfaction ([temp.constr.constr]).  If the
               constraints are not satisfied, type deduction fails" (V8's
               turboshaft Var<T>::operator V<U>() requires
               v_traits<U>::implicitly_constructible_from<T>) */
            bool satisfied = true;
            AnalysisResult cr =
                template_constraints_satisfied(g, values, satisfied);
            if (cr != AnalysisResult::WellFormed) {
                unevaluated--;
                substituting--;
                if (cr == AnalysisResult::IllFormed && undo_substitution(mark))
                    continue;
                return false;
            }
            if (!satisfied) {
                unevaluated--;
                substituting--;
                continue;
            }
            AnalysisResult r =
                instantiate(current_declaration, ft.entity, values.data(),
                            ft.parameter_count, spec);
            unevaluated--;
            substituting--;
            if (r == AnalysisResult::IllFormed && undo_substitution(mark))
                continue;
            if (r != AnalysisResult::WellFormed || !spec)
                return false;
            candidates.append(spec);
        }
    }
    return true;
}

bool SemanticAnalysis::has_conversion_function_templates(EntityIndex c)
{
    OwnedArray<EntityIndex> functions, templates;
    return !visible_conversion_functions(c, functions, templates) ||
           !templates.empty();
}

/* [temp.deduct.conv]/1: whether every conversion function template of
   c returns a class (a specialization of a class template whose arguments
   depend on its parameters, gmock's operator Matcher<Container>()): no
   deduction makes its result a pointer or a fundamental type, which a
   further standard conversion cannot reach either ([over.best.ics]/4) */
/* every conversion function of class c and its bases, templates
   included, yields a class (or a reference to one) */
bool SemanticAnalysis::conversion_functions_yield_classes(EntityIndex c)
{
    OwnedArray<EntityIndex> functions, templates;
    if (entity_table[c].kind != Entity::Kind::ClassType ||
        !entity_table[c].details().size)
        return false;
    (void)visible_conversion_functions(c, functions, templates);
    for (EntityIndex f : functions) {
        QualifiedType t = conversion_function_result(f).type;
        if (type_table[t.unqualified()].kind != Type::Kind::ClassType)
            return false;
    }
    return conversion_templates_yield_classes(c);
}

bool SemanticAnalysis::conversion_templates_yield_classes(EntityIndex c)
{
    OwnedArray<EntityIndex> functions, held;
    if (!visible_conversion_functions(c, functions, held))
        return false;
    for (EntityIndex h : held) {
        OwnedArray<TemplateRef> group;
        function_template_overloads(h, group);
        if (group.empty())
            return false;
        for (TemplateRef g : group) {
            QualifiedType ret =
                type_table[entity_table[function_templates[g].entity]
                               .type.unqualified()]
                    .operand;
            const struct Type &rk = type_table[ret.unqualified()];
            if (rk.kind == Type::Kind::LvalueReference ||
                rk.kind == Type::Kind::RvalueReference)
                ret = rk.operand;
            const struct Type &r = type_table[ret.unqualified()];
            if (r.kind == Type::Kind::ClassType)
                continue;
            if (r.kind != Type::Kind::Dependent || !r.entity ||
                entity_table[r.entity].kind !=
                    Entity::Kind::TemplateSpecialization ||
                !entity_table[r.entity].instantiation)
                return false;
            EntityIndex t = instantiations[entity_table[r.entity].instantiation]
                                .template_entity;
            TemplateRef tr = entity_table[t].template_record;
            if (!tr || !function_templates[tr].is_class)
                return false;
        }
    }
    return true;
}

/* whether a conversion function template held under the name is not
   declared explicit (an explicit(bool) may be either) */
bool SemanticAnalysis::conversion_template_explicit(TemplateRef g)
{
    SyntaxRef d = function_templates[g].declaration;
    for (TokenIndex t = d.first_token(); t + 1 < d.end_token(); t++) {
        StandardKeyword k = StandardKeyword::None;
        if (tokens[t].kind == TokenKind::Keyword)
            k = syntax_parser.keyword_of(tokens[t]);
        if (k == StandardKeyword::Operator)
            break;
        if (k == StandardKeyword::Explicit &&
            !is_operator(tokens[t + 1], PreprocessingOpOrPunc::LeftParenthesis))
            return true;
    }
    return false;
}

bool SemanticAnalysis::implicit_conversion_template(EntityIndex held)
{
    OwnedArray<TemplateRef> group;
    function_template_overloads(held, group);
    for (TemplateRef g : group)
        if (!conversion_template_explicit(g))
            return true;
    return false;
}

/* whether one of them may be a candidate of a copy-initialization
   ([over.match.copy]/1.2) */
bool SemanticAnalysis::has_implicit_conversion_function_templates(EntityIndex c)
{
    OwnedArray<EntityIndex> functions, templates;
    if (!visible_conversion_functions(c, functions, templates))
        return true;
    for (EntityIndex held : templates)
        if (implicit_conversion_template(held))
            return true;
    return false;
}

EntityIndex
SemanticAnalysis::conversion_function_for(const ExpressionMeaning &m,
                                          QualifiedType to, bool direct,
                                          bool &ambiguous, bool &unknown)
{
    ambiguous = unknown = false;
    EntityIndex c = type_table[m.type.unqualified()].entity;
    if (entity_table[c].kind != Entity::Kind::ClassType) {
        unknown = true;
        return nullptr;
    }
    OwnedArray<EntityIndex> candidates;
    OwnedArray<EntityIndex> conv_templates;
    conversion_receiver = c;
    if (!visible_conversion_functions(c, candidates, conv_templates) ||
        !deduce_conversion_templates(conv_templates, to, candidates)) {
        unknown = true;
        return nullptr;
    }
    EntityIndex best = nullptr;
    Sequence best_object, best_second;
    for (EntityIndex f : candidates) {
        const Entity &x = entity_table[f];
        ExpressionMeaning value = conversion_function_result(f);
        /* [dcl.spec.auto]/11: operator auto whose return type is not
           deduced yet (defined later, outside the class): its use is
           ill-formed, which is not claimed here */
        if (contains_placeholder(value.type)) {
            unknown = true;
            return {};
        }
        /* explicit: the type itself or a qualification conversion to it */
        if (x.explicit_ &&
            (!direct ||
             (value.type.unqualified() != to.unqualified() &&
              !qualification_convertible(
                  QualifiedType::make(value.type.unqualified(), cv_none),
                  QualifiedType::make(to.unqualified(), cv_none)))))
            continue;
        Sequence object = object_sequence(m, f);
        if (object.kind != Sequence::Form::Standard)
            continue;
        Sequence second;
        if (type_table[to.unqualified()].kind == Type::Kind::Function) {
            /* [dcl.init.ref]/5.1.2: a function reference binds to the
               function lvalue a conversion function yields, of its type
               (no function prvalue converts to one) */
            if (value.category != ValueCategory::Lvalue ||
                value.type.unqualified() != to.unqualified())
                continue;
            second.kind = Sequence::Form::Standard;
        } else {
            second = implicit_conversion_sequence(value, to, false);
        }
        if (second.kind == Sequence::Form::Unknown) {
            unknown = true;
            return nullptr;
        }
        if (second.kind != Sequence::Form::Standard)
            continue;
        if (!best) {
            best = f;
            best_object = object;
            best_second = second;
            ambiguous = false;
            continue;
        }
        int o = compare_conversions(object, best_object);
        int s = compare_conversions(second, best_second);
        int cmp = 0;
        if (o != 0)
            cmp = o;
        else if (s != 0)
            cmp = s;
        else if (!x.instantiation && entity_table[best].instantiation)
            /* [over.match.best]/2.4: non-template beats template */
            cmp = -1;
        else if (x.instantiation && !entity_table[best].instantiation)
            cmp = 1;
        else if (x.instantiation && entity_table[best].instantiation) {
            /* [over.match.best]/2.5: the more specialized template */
            EntityIndex t1 = instantiations[x.instantiation].template_entity;
            EntityIndex t2 = instantiations[entity_table[best].instantiation]
                                 .template_entity;
            if (t1 != t2)
                cmp = -conversion_template_order(t1, t2);
        }
        if (cmp < 0) {
            best = f;
            best_object = object;
            best_second = second;
            ambiguous = false;
        } else if (cmp == 0) {
            ambiguous = true;
        }
    }
    if (ambiguous)
        return nullptr;
    return best;
}

bool SemanticAnalysis::result_destructible(QualifiedType t) const
{
    const struct Type &x = type_table[t.unqualified()];
    if (x.kind != Type::Kind::ClassType)
        return true;
    EntityIndex d = entity_table[x.entity].details().destructor;
    return !d || (accessible(d, x.entity) && !entity_table[d].deleted);
}

/* whether a class is among c's bases more than once (by two paths,
   virtual or not): the subobjects' conversion functions are then not
   followed */
bool SemanticAnalysis::repeated_base_class(EntityIndex c) const
{
    OwnedArray<EntityIndex> seen, work;
    work.append(c);
    while (!work.empty()) {
        EntityIndex k = work.back();
        work.resize(work.size() - 1);
        if (entity_table[k].kind != Entity::Kind::ClassType)
            return true;
        for (EntityIndex base_index : bases_of(entity_table[k])) {
            EntityIndex b =
                type_table[entity_table[base_index].type.unqualified()].entity;
            for (EntityIndex x : seen)
                if (x == b)
                    return true;
            seen.append(b);
            work.append(b);
        }
    }
    return false;
}

/*
 * [dcl.init]/17.7: "Otherwise, if the source type is a (possibly
 * cv-qualified) class type, conversion functions are considered.  The
 * applicable conversion functions are enumerated ([over.match.conv]), and
 * the best one is chosen through overload resolution.  The user-defined
 * conversion so selected is called to convert the initializer expression
 * into the object being initialized."  False when the class
 * has none that does; m is then unchanged.
 */
Analysed<bool> SemanticAnalysis::conversion_function_call(SyntaxRef at,
                                                          ExpressionMeaning &m,
                                                          QualifiedType to,
                                                          bool direct)
{
    bool ambiguous = false, unknown = false;
    EntityIndex f = conversion_function_for(m, to, direct, ambiguous, unknown);
    if (unknown)
        return not_supported_because(at, "over.match.conv",
                                     "a conversion for which the choice of "
                                     "conversion function is not known");
    /* [over.match.best]: arithmetic results that neither the object
       argument nor the second standard conversion sequence tells apart */
    /* (and no second base, where lookup of the conversion functions
       through using-declarations is not known to be right) */
    /* ([over.ics.rank]/3-/4 compared both standard conversion sequences
       of each pair of candidates, compare_conversions) */
    if (ambiguous &&
        !repeated_base_class(type_table[m.type.unqualified()].entity) &&
        !templated_class(type_table[m.type.unqualified()].entity))
        return ill_formed(at, "an ambiguous conversion function",
                          "over.match.conv");
    if (ambiguous)
        return not_supported_because(
            at, "over.ics.rank",
            "a conversion with ambiguous conversion functions (their second "
            "standard conversion sequences are not compared)");
    if (!f)
        return false;
    EntityIndex c = type_table[m.type.unqualified()].entity;
    if (!accessible(f, c))
    /* [class.access]/4 */
    {
        VTRY(denied,
             access_error(at,
                          "a private or protected member's name can be used "
                          "only by members and friends of the class in which "
                          "it is declared",
                          "class.access"));
    }
    TokenIndex t = at.first_token();
    VTRY(r, deleted_use(t, f));
    VTRY_SET(r, need_specialization_definition(at, f));
    /* [expr.prim.lambda.closure]/9: the conversion function of a lambda
       whose call operator is consteval is consteval; calling it outside an
       immediate function context makes an immediate invocation whose value,
       the address of a consteval function, is no constant expression
       ([expr.const]/13) */
    if (entity_table[f].immediate && entity_table[c].details().lambda &&
        !unevaluated && !immediate_function_context()) {
        /* ([impl.clang] reports it at the lambda-expression, whose declaration is
           the ill-formed one) */
        SyntaxRef lambda = entity_table[c].details().lambda;
        /* the diagnostic is issued; the error is the enclosing declaration's (below) */
        (void)ill_formed(
            lambda,
            "cannot take the address of the consteval call operator "
            "of a lambda",
            "expr.const");
        lambda_error_in_enclosing(lambda);
    }
    /* (a captureless lambda's closure object has no members: its
       temporary is the call's object argument, as for its call operator) */
    if (aggregate_prvalue(m) && !unevaluated &&
        temporary_destructor_unusable(c))
        return ill_formed(at,
                          "the destructor of a temporary object is "
                          "potentially invoked and it is deleted or "
                          "inaccessible",
                          "class.temporary");
    /* [class.dtor]/14, [class.temporary]/4: the result object of a
       conversion function returning a class by value is destroyed at the
       end of the full-expression; its destructor is potentially invoked
       and shall be usable there */
    if (aggregate_prvalue(m) && !entity_table[c].details().lambda &&
        !unevaluated &&
        conversion_function_result(f).category == ValueCategory::Prvalue &&
        !result_destructible(to))
        return ill_formed(at,
                          "the destructor of a temporary object is "
                          "potentially invoked and it is deleted or "
                          "inaccessible",
                          "class.dtor");
    if (aggregate_prvalue(m) && !entity_table[c].details().lambda) {
        const char *why = "";
        /* (at namespace scope too: the temporary is the initializer's own,
           as in a block, [class.temporary]/4; one with a destructor, or a
           conversion function template there, is not analysed) */
        /* [impl.vcc] a direct-initialization there takes the conversion
           function itself where the class's constructor is the function
           another compiler picks: a different function for the same value */
        if (!at_block_scope() && direct && entity_table[f].instantiation)
            why = "an aggregate prvalue at namespace scope, a conversion "
                  "function of a template";
        /* (a function returning a reference makes no result object:
           llvm's Value, whose destructor is protected, through gtest's
           ConvertibleTo<const T &>) */
        else if (conversion_function_result(f).category ==
                     ValueCategory::Prvalue &&
                 !result_destructible(to))
            why = "an aggregate prvalue, a result whose destructor is "
                  "inaccessible or deleted";
        else if (entity_table[f].instantiation) {
            /* (their partial ordering, [temp.func.order], is not trusted
               to find an ambiguity here) */
            OwnedArray<EntityIndex> functions, templates;
            OwnedArray<TemplateRef> group;
            bool all = visible_conversion_functions(c, functions, templates);
            for (EntityIndex held : templates)
                function_template_overloads(held, group);
            if (!all || group.size() > 1)
                why = "an aggregate prvalue, one of several conversion "
                      "function templates";
        }
        if (*why)
            return not_supported_because(at, "class.temporary", why);
    }
    /* [basic.lval]/7, [class.temporary]/4: a prvalue the function is called
       on is materialized, and one with a destructor is destroyed at the end
       of the full-expression: lowering holds it in a temporary of the
       full-expression, as for a member function's call (member_access) */
    const Entity &x = entity_table[f];
    ExpressionMeaning address;
    address.type = QualifiedType::make(type_table.pointer_to(m.type), cv_none);
    address.category = ValueCategory::Prvalue;
    address.evaluation = Constness::NotConstant;
    address.node =
        expression_node(SemanticNode::Kind::Address, address, t, m.node);
    /* [over.match.funcs]/4-5, [class.conv.fct]/4: a function of a base class
       takes the object's base class subobject (the implied object argument's
       derived-to-base conversion) */
    EntityIndex owner = x.enclosing;
    if (owner != c) {
        QualifiedType base_type = QualifiedType::make(
            entity_table[owner].type.unqualified(), m.type.cv());
        QualifiedType to_pointer =
            QualifiedType::make(type_table.pointer_to(base_type), cv_none);
        /* [over.match.funcs]/4: one a using-declaration made a member of a
           derived class ([namespace.udecl]/19) takes the object whatever
           the base's access */
        bool introduced = false;
        for (const UsingAccess &u : using_accesses) {
            bool twice = false;
            if (u.member == f &&
                (u.c == c || base_step(c, u.c, twice) != nullptr))
                introduced = true;
        }
        bool repeated = false;
        base_step(c, owner, repeated);
        if (introduced && !repeated && nonvirtual_subobjects(c, owner)) {
            VTRY_SET(r, pointer_along_path(t, c, owner, to_pointer, false,
                                           false, address));
        } else {
            VTRY_SET(r, pointer_to_base(t, c, owner, to_pointer, address));
        }
    }
    ExpressionMeaning callee;
    callee.type = x.type;
    callee.category = ValueCategory::Lvalue;
    callee.evaluation = Constness::Constant;
    callee.entity = f;
    used(t, f);
    if (!unevaluated)
        mark_needed(f);
    OwnedArray<SyntaxElement> syntax;
    OwnedArray<ExpressionMeaning> arguments;
    ExpressionMeaning result;
    /* [class.virtual]/16: no name is written, so the call is not one that
       explicit qualification keeps from dispatching */
    VTRY_SET(r, call_with(at, callee, x.type, address.node, f, syntax,
                          arguments, result, true));
    m = result;
    return true;
}

} // namespace cplusplus
