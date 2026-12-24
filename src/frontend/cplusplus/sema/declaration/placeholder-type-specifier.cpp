/*
 * placeholder-type-specifier.cpp: [dcl.spec.auto] Placeholder type specifiers
 * and [dcl.type.auto.deduct] Placeholder type deduction.  The grammar is in
 * decl-specifier.cpp.
 *
 * [dcl.spec.auto]/1: "A placeholder-type-specifier designates a
 * placeholder type that will be replaced later by deduction from an
 * initializer."  Analysed: a variable's declaration with an initializer
 * (/4, /7), a function's declared return type deduced from its return
 * statements (/3, /8, /9, /11; a function template's per specialization,
 * /12), auto before a trailing-return-type
 * (declarator-meaning.cpp), and decltype(auto) ([dcl.type.auto.deduct]/5).
 *
 * Not analysed: a generic parameter type placeholder (/2), a placeholder in
 * a new-expression or a template-parameter (/5), a type-constraint
 * ([dcl.type.auto.deduct]/6), copy-list-initialization (std::initializer_list,
 * [dcl.type.auto.deduct]/4), a member function's deduced return type, and a redeclaration of a function whose declared
 * return type has a placeholder (/13).
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* (the type's entity: 1 auto, 2 decltype(auto), with the concept's entity
   above those two bits) */
QualifiedType SemanticAnalysis::placeholder_type(bool decltype_auto,
                                                 uint32_t constraint_position)
{
    Type::PlaceholderForm form = Type::PlaceholderForm::Auto;
    if (decltype_auto)
        form = Type::PlaceholderForm::DecltypeAuto;
    return QualifiedType::make(
        type_table.of_entity(
            Type::Kind::Placeholder,
            Type::placeholder_entity(
                {.form = form, .number = constraint_position})),
        cv_none);
}

/* (the two low bits 3, which no auto has: the template-name above them) */
QualifiedType
SemanticAnalysis::class_placeholder_type(sema::Declared named_template)
{
    return QualifiedType::make(
        type_table.of_entity(Type::Kind::Placeholder,
                             Type::placeholder_entity(
                                 {.form = Type::PlaceholderForm::ClassTemplate,
                                  .number = named_template.index().index()})),
        cv_none);
}

Optional<sema::Declared>
SemanticAnalysis::placeholder_class_template(QualifiedType t) const
{
    const struct Type &r = type_table[t.unqualified()];
    if (r.kind != Type::Kind::Placeholder ||
        r.placeholder().form != Type::PlaceholderForm::ClassTemplate)
        return {};
    return declared_numbered(r.placeholder().number);
}

bool SemanticAnalysis::specializes_placeholder_template(
    sema::Declared named_template, QualifiedType deduced)
{
    const struct Type &r = type_table[deduced.unqualified()];
    if (r.kind != Type::Kind::ClassType ||
        !entity_table[r.entity].instantiation)
        return false;
    TemplateRef named = class_template_for_deduction(named_template);
    return named && class_template_of(declared_or_none(r.entity)) == named;
}

bool SemanticAnalysis::same_constrained_placeholder(QualifiedType x,
                                                    QualifiedType y) const
{
    const struct Type &a = type_table[x.unqualified()];
    const struct Type &b = type_table[y.unqualified()];
    if (a.kind != Type::Kind::Placeholder ||
        b.kind != Type::Kind::Placeholder || x.cv() != y.cv() ||
        a.placeholder().form != b.placeholder().form ||
        a.placeholder().form == Type::PlaceholderForm::ClassTemplate)
        return false;
    uint32_t i = a.placeholder().number, j = b.placeholder().number;
    if (!i || !j)
        return false;
    SyntaxElement c = placeholder_constraints[i - 1].constraint;
    SyntaxElement d = placeholder_constraints[j - 1].constraint;
    return tokens.identifier(c.first_token()) ==
           tokens.identifier(d.first_token());
}

bool SemanticAnalysis::contains_placeholder(
    QualifiedType t, Optional<bool &> decltype_auto,
    Optional<uint32_t &> constraint_position) const
{
    const struct Type &r = type_table[t.unqualified()];
    switch (r.kind) {
    case Type::Kind::Placeholder:
        if (decltype_auto)
            decltype_auto.value() =
                r.placeholder().form == Type::PlaceholderForm::DecltypeAuto;
        if (constraint_position) {
            constraint_position.value() = r.placeholder().number;
            if (r.placeholder().form == Type::PlaceholderForm::ClassTemplate)
                constraint_position.value() = 0;
        }
        return true;
    case Type::Kind::Pointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::Array:
    case Type::Kind::Function:
    case Type::Kind::PointerToMember:
        return contains_placeholder(r.operand, decltype_auto,
                                    constraint_position);
    default:
        return false;
    }
}

/* [dcl.type.auto.deduct]/4: "T' is obtained by substituting the deduced U
   into P"; [dcl.ref]/6: a reference to a reference type U is a reference
   ("lvalue reference to T" if either is one, else "rvalue reference to
   T") */
QualifiedType SemanticAnalysis::replace_placeholder(QualifiedType t,
                                                    QualifiedType by)
{
    const struct Type r = type_table[t.unqualified()];
    switch (r.kind) {
    case Type::Kind::Placeholder:
        return add_cv(by, t.cv());
    case Type::Kind::Pointer:
        return QualifiedType::make(
            type_table.pointer_to(replace_placeholder(r.operand, by)), t.cv());
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
        return reference_to(replace_placeholder(r.operand, by),
                            r.kind == Type::Kind::RvalueReference);
    case Type::Kind::Array:
        return QualifiedType::make(
            array_with_element(r, replace_placeholder(r.operand, by)), t.cv());
    case Type::Kind::Function:
        return function_returning(t, replace_placeholder(r.operand, by));
    case Type::Kind::PointerToMember: {
        /* [dcl.mptr]/1: auto (C::*)(U), its class kept (a dependent
           one's type in bound) */
        QualifiedType member = replace_placeholder(r.operand, by);
        if (r.entity)
            return QualifiedType::make(
                type_table.pointer_to_member(r.entity, member), t.cv());
        return QualifiedType::make(
            type_table.dependent_pointer_to_member(
                TypeIndex{static_cast<uint32_t>(r.bound)}, member),
            t.cv());
    }
    default:
        return t;
    }
}

/* [temp.deduct.funcaddr]/2: "A placeholder type in the return type of a
   function template is a non-deduced context": the rest of P's return
   type (T and U in auto (T::*)(U)) is still deduced from a's, whose
   shape it must have */
QualifiedType SemanticAnalysis::placeholder_part_of(QualifiedType p,
                                                    QualifiedType a)
{
    const struct Type rp = type_table[p.unqualified()];
    if (rp.kind == Type::Kind::Placeholder)
        return p;
    const struct Type ra = type_table[a.unqualified()];
    if (rp.kind != ra.kind || !contains_placeholder(p))
        return a;
    switch (ra.kind) {
    case Type::Kind::Pointer:
        return QualifiedType::make(
            type_table.pointer_to(placeholder_part_of(rp.operand, ra.operand)),
            a.cv());
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
        return reference_to(placeholder_part_of(rp.operand, ra.operand),
                            ra.kind == Type::Kind::RvalueReference);
    case Type::Kind::Array:
        return QualifiedType::make(
            array_with_element(ra, placeholder_part_of(rp.operand, ra.operand)),
            a.cv());
    case Type::Kind::Function:
        return function_returning(a,
                                  placeholder_part_of(rp.operand, ra.operand));
    case Type::Kind::PointerToMember: {
        QualifiedType member = placeholder_part_of(rp.operand, ra.operand);
        if (ra.entity)
            return QualifiedType::make(
                type_table.pointer_to_member(ra.entity, member), a.cv());
        return QualifiedType::make(
            type_table.dependent_pointer_to_member(
                TypeIndex{static_cast<uint32_t>(ra.bound)}, member),
            a.cv());
    }
    default:
        return a;
    }
}

QualifiedType SemanticAnalysis::function_returning(QualifiedType f,
                                                   QualifiedType returns)
{
    return QualifiedType::make(
        type_table.function_returning(f.unqualified(), returns), f.cv());
}

/* a type deduced as an array, a function or void: what the declaration
   then means (an object of that type, a function returning it) is not
   analysed */
AnalysisResult SemanticAnalysis::deduced_type_supported(SyntaxRef at,
                                                        QualifiedType t)
{
    const struct Type record = type_table[t.unqualified()];
    if (record.kind == Type::Kind::Array ||
        record.kind == Type::Kind::Function ||
        (record.kind == Type::Kind::Fundamental &&
         record.fundamental == FundamentalType::Void))
        return ill_formed(
            at, "a placeholder deduced as an array, function or void type",
            "dcl.type.auto.deduct");
    return AnalysisResult::WellFormed;
}

/*
 * [over.load]/3: functions of one name whose parameter-type-lists differ are
 * different functions, so a declaration with a placeholder return type of
 * parameters no function of the name has redeclares none ([dcl.spec.auto]/13
 * is not analysed for redeclarations).  PRIOR is what the name finds: a
 * function and its overloads, or the name a function template holds (the
 * non-template functions of the name are template_name_functions,
 * [temp.over]/1).  Anything else, or a function of the same parameters, is
 * not decided here.
 */
bool SemanticAnalysis::other_function_of_placeholder(sema::Declared prior,
                                                     sema::Scope scope,
                                                     QualifiedType type) const
{
    const Entity &first = entity_table[prior];
    if (first.kind == Entity::Kind::Function) {
        for (sema::Declared overload : overloads_of(prior))
            if (entity_table[overload].kind != Entity::Kind::Function ||
                same_signature(function_of(overload), type))
                return false;
        return true;
    }
    if (first.kind == Entity::Kind::None && first.held_by_template &&
        first.enclosing == scope)
        return !function_beside_template(prior, type);
    return false;
}

/*
 * [dcl.spec.auto]/4: "The placeholder type shall appear as one of the
 * decl-specifiers in the decl-specifier-seq and the decl-specifier-seq
 * shall be followed by one or more declarators, each of which shall be
 * followed by a non-empty initializer."  /3: a function's declared return
 * type.  /13: "Redeclarations or specializations of a function or function
 * template with a declared return type that uses a placeholder type shall
 * also use that placeholder, not a deduced type.  Similarly, redeclarations
 * or specializations of a function or function template with a declared
 * return type that does not use a placeholder type shall not use a
 * placeholder": not analysed.  A declaration with a placeholder of a name
 * already declared in its scope is unsupported, and so is a function
 * declared without a placeholder whose name has a function with a
 * placeholder return type; a later declaration without a placeholder of
 * a variable declared with one is analysed as any redeclaration of a
 * variable ([basic.link]/11: the types are the same, the deduced type
 * being the variable's).
 */
AnalysisResult SemanticAnalysis::placeholder_declaration(
    SyntaxRef declaration, const DeclaratorMeaning &m, QualifiedType type,
    Entity::Kind kind, bool placeholder, bool initialized)
{
    /* [dcl.spec.auto]/7: "If the init-declarator-list contains more than
       one init-declarator, they shall all form declarations of
       variables."  (CWG1265: a declarator with a trailing-return-type, a
       function's, in such a list is so ill-formed) */
    if (placeholder_group && kind == Entity::Kind::Function)
        return ill_formed_at_token(m.id,
                                   "if the init-declarator-list contains more "
                                   "than one init-declarator, they shall all "
                                   "form declarations of variables",
                                   "dcl.spec.auto");
    /* [dcl.type.auto.deduct]/5: "If the placeholder-type-specifier is of
       the form type-constraint_opt decltype(auto), T shall be the
       placeholder alone." */
    bool decltype_auto = false;
    if (placeholder && contains_placeholder(type, decltype_auto) &&
        decltype_auto) {
        QualifiedType t = type;
        if (kind == Entity::Kind::Function)
            t = type_table[type.unqualified()].operand;
        if (type_table[t.unqualified()].kind != Type::Kind::Placeholder ||
            t.cv())
            return ill_formed_at_token(m.id,
                                       "if the placeholder-type-specifier is "
                                       "of the form decltype(auto), T shall "
                                       "be the placeholder alone",
                                       "dcl.type.auto.deduct");
    }
    /* N3638 (C++14): a function's deduced return type */
    if (placeholder && kind == Entity::Kind::Function &&
        !tokens.files.behavior.has(LanguageFeature::ReturnTypeDeduction))
        return not_supported_because(declaration, "dcl.spec.auto",
                                     "a deduced return type before C++14");
    if (placeholder &&
        (kind == Entity::Kind::TypedefName || !m.qualifier.is_global() ||
         m.qualified_namespace ||
         /* (a member function template's: its name is the
                           template's, held by the class,
                           member-template.cpp) */
         /* (an allocation function's return type is checked by
            allocation_function_declaration) */
         (m.operator_function && !in_member_template_declarator &&
          m.allocation != AllocationFunction::None) ||
         /* (an explicit specialization's name, [temp.expl.spec]) */
         (m.template_id && !specialization_declarator) || m.destructor))
        return ill_formed(declaration,
                          "a placeholder type in this kind of declaration",
                          "dcl.spec.auto");
    if (tokens[m.id].kind != TokenKind::Identifier)
        return AnalysisResult::WellFormed;
    /* [temp.expl.spec], [temp.spec.partial]: a variable template's
       specialization declares its template-id, not the name again */
    if (m.template_id && kind == Entity::Kind::Variable)
        return AnalysisResult::WellFormed;
    sema::Scope scope = current_scope;
    if (!m.qualifier.is_global())
        scope = m.qualifier;
    else if (m.qualified_namespace)
        scope = m.namespace_qualifier;
    Optional<sema::Declared> prior = scope.bound(tokens.identifier(m.id));
    if (!placeholder) {
        for (sema::Declared f : overloads_of(prior)) {
            if (entity_table[f].kind != Entity::Kind::Function ||
                !entity_table[f].placeholder_return)
                continue;
            /* /13: "Redeclarations ... of a function ... with a declared
               return type that uses a placeholder type shall also use that
               placeholder, not a deduced type": a function of the same
               parameters ([over.load]/3: the same function) */
            /* (another parameter-type-list: an overload, not a
               redeclaration: LLVM's m_Value(Value *&) beside auto
               m_Value()) */
            if (kind == Entity::Kind::Function &&
                !same_signature(function_of(f), type) &&
                !depends_on_template_parameter(type) &&
                !depends_on_template_parameter(entity_table[f].type))
                continue;
            if (kind == Entity::Kind::Function &&
                same_signature(function_of(f), type))
                return ill_formed_at_token(
                    m.id,
                    "redeclarations of a function with a declared return "
                    "type that uses a placeholder type shall also use that "
                    "placeholder",
                    "dcl.spec.auto");
            return not_supported_because(
                declaration, "dcl.spec.auto",
                "a redeclaration without the placeholder of a deduced "
                "return type");
        }
        return AnalysisResult::WellFormed;
    }
    /* /13: a redeclaration of a function whose declared return type uses
       a placeholder "shall also use that placeholder" */
    if (prior && kind == Entity::Kind::Function &&
        entity_table[prior.value()].kind == Entity::Kind::Function) {
        for (sema::Declared f : overloads_of(prior)) {
            const Entity &x = entity_table[f];
            if (x.kind != Entity::Kind::Function || !x.placeholder_return ||
                !same_parameters(type_table, x.type.unqualified(),
                                 type.unqualified()))
                continue;
            QualifiedType declared = x.details().declared_returns;
            if (!declared.unqualified())
                declared = type_table[x.type.unqualified()].operand;
            if (!(declared == type_table[type.unqualified()].operand))
                return ill_formed_at_token(
                    m.id,
                    "redeclarations of a function with a declared return "
                    "type that uses a placeholder type shall also use that "
                    "placeholder",
                    "dcl.spec.auto");
            return AnalysisResult::WellFormed;
        }
    }
    if (prior && (kind != Entity::Kind::Function ||
                  !other_function_of_placeholder(prior.value(), scope, type)))
        return not_supported_because(
            declaration, "dcl.spec.auto",
            "a placeholder redeclaration of an earlier name");
    /* [dcl.type.class.deduct]/1: a variable of a deduced class type with no
       initializer is deduced from an empty one (clang: D a; for a template
       whose parameters all have defaults): not analysed */
    if (kind == Entity::Kind::Variable && !initialized &&
        placeholder_class_template(type))
        return not_supported_because(
            declaration, "dcl.type.class.deduct",
            "a variable of a deduced class type with no initializer");
    if (kind == Entity::Kind::Variable && !initialized)
        return ill_formed_at_token(m.id,
                                   "the decl-specifier-seq shall be followed "
                                   "by one or more declarators, each of which "
                                   "shall be followed by a non-empty "
                                   "initializer",
                                   "dcl.spec.auto");
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.spec.auto]/13: "auto v = 17;" after "extern int v;" redeclares v,
 * and "auto S::i = 23;" defines the static member S::i: the placeholder's
 * type is deduced from the initializer first and the declaration then
 * matched as one of that type ([basic.link]/11).  (clang: MergeVarDecl
 * waits for the deduced type.)  The initializer is analysed here for its
 * type alone, unevaluated, and nothing of the trial is kept: it is
 * analysed again as it initializes.
 */
AnalysisResult SemanticAnalysis::redeclared_placeholder_variable(
    SyntaxRef declaration, const DeclaratorMeaning &m, SyntaxElement init,
    QualifiedType &type, bool &placeholder)
{
    if (instantiating || variable_instantiating || placeholder_group ||
        m.template_id || tokens[m.id].kind != TokenKind::Identifier ||
        placeholder_class_template(type))
        return AnalysisResult::WellFormed;
    if (m.qualifier.is_global() && !m.qualified_namespace) {
        Optional<sema::Declared> prior =
            current_scope.bound(tokens.identifier(m.id));
        if (!prior ||
            entity_table[prior.value()].kind != Entity::Kind::Variable)
            return AnalysisResult::WellFormed;
    }
    SyntaxElement clause;
    InitForm form{};
    if (!initializer_form(init, clause, form))
        return AnalysisResult::WellFormed;
    ExpressionMeaning e;
    SubstitutionMark mark = mark_substitution();
    unevaluated++;
    AnalysisResult r = expression(clause, e);
    unevaluated--;
    undo_substitution(mark);
    if (r != AnalysisResult::WellFormed)
        return AnalysisResult::WellFormed;
    QualifiedType deduced, replacement;
    VTRY(d, deduce_placeholder(declaration, type, e, names_entity(clause),
                               deduced, replacement));
    VTRY(s, deduced_type_supported(declaration, deduced));
    type = deduced;
    placeholder = false;
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.type.auto.deduct]/4: "If the placeholder-type-specifier is of the
 * form type-constraint_opt auto, the deduced type T' replacing T is
 * determined using the rules for template argument deduction.  Obtain P
 * from T by replacing the occurrences of type-constraint_opt auto either
 * with a new invented type template parameter U ...  Deduce a value for U
 * using the rules of template argument deduction from a function call
 * ([temp.deduct.call]), where P is a function template parameter type and
 * the corresponding argument is E.  If the deduction fails, the
 * declaration is ill-formed."  /5: "If the placeholder-type-specifier is of
 * the form type-constraint_opt decltype(auto), T shall be the placeholder
 * alone.  The type deduced for T is determined as described in
 * [dcl.type.simple], as though E had been the operand of the decltype."
 */
AnalysisResult SemanticAnalysis::deduce_placeholder(
    SyntaxRef at, QualifiedType declared, const ExpressionMeaning &e,
    bool named, QualifiedType &deduced, QualifiedType &replacement)
{
    bool decltype_auto = false;
    uint32_t named_concept = 0;
    contains_placeholder(declared, decltype_auto, named_concept);
    const struct Type argument = type_table[e.type.unqualified()];
    if (argument.kind == Type::Kind::None ||
        argument.kind == Type::Kind::Placeholder ||
        argument.kind == Type::Kind::Dependent)
        return not_supported_because(at, "dcl.type.auto.deduct",
                                     "an initializer with no type to deduce "
                                     "from");
    if (decltype_auto) {
        /* (T is the placeholder alone: placeholder_declaration) */
        if (!decltype_of(e, named, deduced))
            return not_supported_because(
                at, "dcl.type.auto.deduct",
                "an operand whose decltype(auto) type cannot be determined");
        replacement = deduced;
        return placeholder_constraint(at, named_concept, replacement);
    }
    if (!invented_parameter) {
        invented_parameter = new_typedef(0, global_scope());
        entity_table[invented_parameter].type = QualifiedType::make(
            type_table.of_entity(Type::Kind::TemplateParameter,
                                 invented_parameter.value()),
            cv_none);
        entity_table[invented_parameter].value = 0;
    }
    QualifiedType p =
        replace_placeholder(declared, entity_table[invented_parameter].type);
    QualifiedType a = e.type;
    adjust_call_deduction(p, a, e.category);
    OwnedArray<TemplateArgument> values;
    OwnedArray<bool> set;
    values.append(TemplateArgument());
    set.append(false);
    /* (a deduction deduce_type does not make may still succeed by
       [temp.deduct.call]/4's derived class or qualification conversion) */
    bool deduced_type = false;
    {
        ScopedValue<bool> placeholder(placeholder_deduction, true);
        deduced_type = deduce_type(p, a, values, set);
    }
    if (!deduced_type || !set[0])
        return ill_formed(
            at, "an initializer type the placeholder is not deduced from",
            "dcl.type.auto.deduct");
    replacement = values[0].type;
    /* [dcl.type.class.deduct]: deduced as for auto, which is right only
       where the initializer is a specialization of the template already;
       the guides ([over.match.class.deduct]) deduce any other */
    if (Optional<sema::Declared> template_name =
            placeholder_class_template(declared)) {
        if (!specializes_placeholder_template(template_name.value(),
                                              replacement)) {
            TemplateRef guided = class_template_for_deduction(template_name);
            Optional<sema::Declared> made;
            if (guided && !function_templates[guided].is_alias) {
                VTRY(r, deduced_class(at, guided, made, {}, e));
            }
            if (!made)
                return not_supported_because(
                    at, "dcl.type.class.deduct",
                    "class template argument deduction in this context");
            replacement = entity_table[made].type;
        }
    }
    deduced = replace_placeholder(declared, replacement);
    return placeholder_constraint(at, named_concept, replacement);
}

/*
 * [dcl.type.auto.deduct]/6: "For a placeholder-type-specifier with a
 * type-constraint, the immediately-declared constraint ([temp.param]) of
 * the type-constraint for the type deduced for the placeholder shall be
 * satisfied."  ([temp.param]/4: of C, C<U>.)
 */
AnalysisResult SemanticAnalysis::placeholder_constraint(
    SyntaxRef at, uint32_t constraint_position, QualifiedType u)
{
    if (!constraint_position)
        return AnalysisResult::WellFormed;
    bool satisfied = false;
    AnalysisResult r = type_constraint_satisfied(
        placeholder_constraints[constraint_position - 1].constraint, u,
        satisfied);
    if (r != AnalysisResult::WellFormed || satisfied)
        return r;
    return ill_formed(at,
                      "the immediately-declared constraint of the "
                      "type-constraint for the type deduced for the "
                      "placeholder shall be satisfied",
                      "dcl.type.auto.deduct");
}

/* the assignment-expression of an initializer "= E", "( E )" or "{ E }"
   (form: copy, direct, direct_list), false for another form */
bool SemanticAnalysis::initializer_form(SyntaxElement init,
                                        SyntaxElement &clause,
                                        InitForm &form) const
{
    InitializerParts parts(init);
    form = InitForm::Direct;
    SyntaxElement only;
    switch (parts.form) {
    case InitializerParts::SyntaxForm::Equals:
        form = InitForm::Copy;
        only = parts.clause;
        break;
    case InitializerParts::SyntaxForm::Parenthesized:
        only = parts.list;
        break;
    case InitializerParts::SyntaxForm::Braced:
        form = InitForm::DirectList;
        /* { E }: one initializer-clause between the braces */
        if (parts.clause.size() == 3 &&
            !first_element(parts.clause.elements(1))
                 .is(PreprocessingOpOrPunc::RightBrace))
            only = first_element(parts.clause.elements(1));
        break;
    case InitializerParts::SyntaxForm::None:
        break;
    }
    if (!only ||
        only.is(SyntaxKind::InitializerList, SyntaxKind::BracedInitList))
        return false;
    clause = only;
    return true;
}

/*
 * [dcl.type.auto.deduct]/2: "for a variable declared with a type that
 * contains a placeholder type, T is the declared type of the variable and E
 * is the initializer.  If the initialization is direct-list-initialization,
 * the initializer shall be a braced-init-list containing only a single
 * assignment-expression and E is the assignment-expression".
 * [dcl.spec.auto]/4: "In an initializer of the form ( expression-list ) the
 * expression-list shall be a single assignment-expression."
 */
AnalysisResult SemanticAnalysis::deduced_initializer(SyntaxElement init,
                                                     sema::Variable e,
                                                     QualifiedType &type,
                                                     InitializedValue &value)
{
    if (init.is_token())
        return not_supported_because(current_declaration, "dcl.init",
                                     "an initializer that is a single token");
    /* [dcl.type.class.deduct]/1: "the declared type of the variable shall
       be cv T, where T is the placeholder": a pointer, reference or array
       of it has declarator operators */
    if (type_table[type.unqualified()].kind != Type::Kind::Placeholder) {
        QualifiedType inner = type;
        for (;;) {
            const struct Type &r = type_table[inner.unqualified()];
            if (r.kind != Type::Kind::Pointer &&
                r.kind != Type::Kind::LvalueReference &&
                r.kind != Type::Kind::RvalueReference &&
                r.kind != Type::Kind::Array)
                break;
            inner = r.operand;
        }
        if (placeholder_class_template(inner))
            return ill_formed(init,
                              "the declared type of the variable shall be cv "
                              "T, where T is the placeholder for a deduced "
                              "class type (no declarator operators allowed)",
                              "dcl.type.class.deduct");
    }
    /* [temp.spec]/6: an initializer is checked */
    FlagSet checked(explicit_declaration_names, false);
    SyntaxElement clause;
    InitForm form{};
    if (!initializer_form(init, clause, form)) {
        InitializerParts parts(init);
        bool done = false;
        if (parts.form == InitializerParts::SyntaxForm::Equals &&
            parts.braced_list()) {
            VTRY(dr, deduce_initializer_list(parts.braced_list(), e, type,
                                             value, done));
        }
        if (done)
            return AnalysisResult::WellFormed;
        if (type_table[type.unqualified()].kind == Type::Kind::Placeholder &&
            !placeholder_class_template(type)) {
            /* [dcl.type.auto.deduct]/2: "if the initialization is
               direct-list-initialization, the initializer shall be a
               braced-init-list containing only a single
               assignment-expression" */
            if (parts.form == InitializerParts::SyntaxForm::Braced) {
                OwnedArray<SyntaxElement> clauses;
                OwnedArray<uint32_t> packs;
                DesignationSet designations;
                VTRY(gathered,
                     list_clauses(parts.clause, clauses, packs, designations));
                bool expanded = false;
                for (uint32_t x : packs)
                    if (x != no_expansion)
                        expanded = true;
                if (!expanded && !designations.any && clauses.size() != 1)
                    return ill_formed(
                        init,
                        "if the initialization is direct-list-initialization, "
                        "the initializer shall be a braced-init-list "
                        "containing only a single assignment-expression",
                        "dcl.type.auto.deduct");
            }
            /* [dcl.spec.auto]: "the expression-list shall be a single
               assignment-expression" */
            bool several = false;
            if (parts.form == InitializerParts::SyntaxForm::Parenthesized &&
                parts.list_of_several()) {
                OwnedArray<SyntaxElement> clauses;
                OwnedArray<uint32_t> packs;
                DesignationSet designations;
                VTRY(gathered,
                     list_clauses(parts.list, clauses, packs, designations));
                several = clauses.size() > 1;
                for (uint32_t x : packs)
                    if (x != no_expansion)
                        several = false;
            }
            if (several)
                return ill_formed(
                    init,
                    "in an initializer of the form ( expression-list ) the "
                    "expression-list shall be a single assignment-expression",
                    "dcl.spec.auto");
        }
        /* copy-list-initialization (std::initializer_list<U>), an
           expression-list or braced-init-list of other than one
           expression */
        return ill_formed(init, "auto from a list or several expressions",
                          "dcl.type.auto.deduct");
    }
    ExpressionMeaning m;
    VTRY(r, expression(clause, m));
    return deduced_initialization(init, m, names_entity(clause), form, e, type,
                                  value);
}

/*
 * [dcl.type.auto.deduct]/2, [temp.deduct.call]: "auto x = { ... }" deduces
 * std::initializer_list<U>, U deduced from every element alike.  A local
 * variable of plain (cv) auto only; done is false for what is left.
 */
AnalysisResult
SemanticAnalysis::deduce_initializer_list(SyntaxElement braced,
                                          sema::Variable e, QualifiedType &type,
                                          InitializedValue &value, bool &done)
{
    done = false;
    if (placeholder_class_template(type))
        return not_supported_because(
            braced, "dcl.type.class.deduct",
            "class template argument deduction in this context");
    if (type_table[type.unqualified()].kind != Type::Kind::Placeholder)
        return AnalysisResult::WellFormed;
    for (TokenIndex t = current_declaration.first_token();
         t < braced.first_token(); t++)
        if (tokens[t].kind == TokenKind::Keyword &&
            syntax_parser.keyword_of(tokens[t]) == StandardKeyword::Decltype)
            return ill_formed(
                braced,
                "if the placeholder-type-specifier is of the form "
                "decltype(auto), E shall be an expression, which a "
                "braced-init-list is not",
                "dcl.type.auto.deduct");
    OwnedArray<SyntaxElement> clauses;
    OwnedArray<uint32_t> packs;
    DesignationSet designations;
    VTRY(gathered, list_clauses(braced, clauses, packs, designations));
    if (designations.any || clauses.empty())
        return AnalysisResult::WellFormed;
    QualifiedType element;
    for (size_t i = 0; i < clauses.size(); i++) {
        SyntaxElement c = clauses[i];
        /* [temp.deduct.call]/1: a braced-init-list element is a
           non-deduced context for U; the other elements give it
           (auto &[n, v] : {std::pair{"a", 1}, {"b", 2}}) */
        if (c.is(SyntaxKind::BracedInitList))
            continue;
        /* (for its type alone: the list is analysed again as it
           initializes, so nothing of this trial is kept) */
        ExpressionMeaning m;
        SubstitutionMark mark = mark_substitution();
        unevaluated++;
        /* (an element of a pack expansion: its pattern for that element,
           [temp.variadic]/7) */
        AnalysisResult r = expansion_expression(c, packs[i], m);
        unevaluated--;
        undo_substitution(mark);
        if (r != AnalysisResult::WellFormed)
            return AnalysisResult::WellFormed;
        const struct Type of = type_table[m.type.unqualified()];
        QualifiedType decayed =
            QualifiedType::make(m.type.unqualified(), cv_none);
        /* [temp.deduct.call]/2: an array or function argument's pointer */
        if (of.kind == Type::Kind::Array)
            decayed =
                QualifiedType::make(type_table.pointer_to(of.operand), cv_none);
        else if (of.kind == Type::Kind::Function)
            decayed =
                QualifiedType::make(type_table.pointer_to(decayed), cv_none);
        else if (of.kind != Type::Kind::Fundamental &&
                 of.kind != Type::Kind::Enumeration &&
                 of.kind != Type::Kind::Pointer &&
                 of.kind != Type::Kind::ClassType)
            return AnalysisResult::WellFormed;
        if (element.unqualified() && !(element == decayed))
            return ill_formed(
                braced,
                "if the deduction fails, the declaration is ill-formed (the "
                "elements of the list deduce different types)",
                "dcl.type.auto.deduct");
        element = decayed;
    }
    /* (every element a braced-init-list: nothing deduces U, left to
       the general path) */
    if (!element.unqualified())
        return AnalysisResult::WellFormed;
    TemplateRef list_template = 0;
    VTRY(found, std_class_template(current_declaration, "initializer_list",
                                   list_template));
    /* [dcl.init.list]/2: "if the header <initializer_list> is not imported
       or included prior to a use of std::initializer_list -- even an
       implicit use in which the type is not named ([dcl.spec.auto]) -- the
       program is ill-formed" */
    if (!list_template)
        return ill_formed(braced,
                          "the template std::initializer_list is not "
                          "predefined; deducing it without <initializer_list> "
                          "is ill-formed",
                          "dcl.init.list");
    TemplateArgument argument;
    argument.kind = TemplateArgument::KindT::Type;
    argument.type = element;
    Optional<sema::Declared> c;
    VTRY(made, instantiate_class(current_declaration, list_template, &argument,
                                 1, c));
    require_complete(c);
    if (entity_table[c].kind != Entity::Kind::ClassType ||
        !entity_table[c].details().size)
        return AnalysisResult::WellFormed;
    QualifiedType replacement =
        QualifiedType::make(entity_table[c].type.unqualified(), cv_none);
    /* [dcl.spec.auto]/7: the type that replaces the placeholder is the same
       in each deduction */
    if (declaration_deduced.unqualified() &&
        !(declaration_deduced == replacement))
        return ill_formed(braced,
                          "if the type that replaces the placeholder type is "
                          "not the same in each deduction, the program is "
                          "ill-formed",
                          "dcl.spec.auto");
    type = QualifiedType::make(entity_table[c].type.unqualified(), type.cv());
    declaration_deduced = replacement;
    entity_table[e].type = type;
    done = true;
    return list_initialization(braced, type, false, value);
}

/* ... the initializer's expression analysed as m (named: names_entity of
   it) */
AnalysisResult SemanticAnalysis::deduced_initialization(
    SyntaxRef n, ExpressionMeaning &m, bool named, InitForm form,
    sema::Variable e, QualifiedType &type, InitializedValue &value)
{
    QualifiedType replacement;
    VTRY(r, deduce_placeholder(n, type, m, named, type, replacement));
    /* [dcl.spec.auto]/7: "if the type that replaces the placeholder type is
       not the same in each deduction, the program is ill-formed" */
    if (declaration_deduced.unqualified() &&
        !(declaration_deduced == replacement))
        return ill_formed(n,
                          "if the type that replaces the placeholder type is "
                          "not the same in each deduction, the program is "
                          "ill-formed",
                          "dcl.spec.auto");
    declaration_deduced = replacement;
    entity_table[e].type = type;
    /* [basic.link]/8: the linkage a variable's type implies (declare's
       rules) was not known when its name was declared */
    Optional<sema::Class> closure;
    if (type_table[type.unqualified()].kind == Type::Kind::ClassType &&
        entity_table[type_table[type.unqualified()].entity].details().lambda)
        closure = class_or_none(type_table[type.unqualified()].entity);
    if (closure &&
        entity_table[closure.value()].details().closure_variable == e) {
        /* [abi:closure-types]: a closure type of an inline variable's
           initializer is named after the variable in every translation
           unit */
    } else if (entity_table[e].linkage_of_name == Entity::Linkage::External &&
               (type_without_external_linkage(type) ||
                unnamed_class_object(type))) {
        /* [impl.clang] a closure type unique to the translation unit: the
           variable's symbol is local, as declare() makes one of an unnamed
           class's; so is one of a type of an unnamed namespace, as
           declare() makes it when the type is written (its only
           declaration, not in a C block) */
        bool first_only = entity_table[e].first_declaration ==
                          entity_table[e].last_declaration;
        /* (a class or enumeration of an unnamed namespace, or an unnamed
           class: a compound or local type stays unjudged) */
        const struct Type &deduced = type_table[type.unqualified()];
        bool unnamed_namespace_type =
            (deduced.kind == Type::Kind::ClassType ||
             deduced.kind == Type::Kind::Enumeration) &&
            (scope_at(deduced.entity).within_unnamed_namespace() ||
             unnamed_class_object(type)) &&
            namespace_scope_class(entity_table[deduced.entity].enclosing) &&
            !entity_table[deduced.entity].details().lambda;
        if (!closure && (!first_only || c_language || !unnamed_namespace_type))
            return not_supported_because(
                n, "basic.link",
                "auto from a type without linkage in an external variable");
        entity_table[e].linkage_of_name = Entity::Linkage::Internal;
        entity_table[e].unnamed_type_linkage = true;
        /* [ext:gnu_attributes] (as declare's: weak needs external
           linkage) */
        if (entity_table[e].gnu_flags.has(GnuFlag::Weak) &&
            !unnamed_class_object(type))
            return ill_formed(n,
                              "a weak declaration cannot have internal "
                              "linkage",
                              "ext.gnu");
    }
    VTRY_SET(r, deduced_type_supported(n, type));
    return initialize_with(n, m, type, form).into(value);
}

/*
 * [dcl.type.auto.deduct]/2: "for a non-discarded return statement that
 * occurs in a function declared with a return type that contains a
 * placeholder type, T is the declared return type and E is the operand of
 * the return statement.  If the return statement has no operand, then E is
 * void().  In the case of a return statement with no operand or with an
 * operand of type void, T shall be either type-constraint_opt
 * decltype(auto) or cv type-constraint_opt auto."  [dcl.spec.auto]/8: "If
 * the type deduced is not the same in each deduction, the program is
 * ill-formed."  /11: "Once a non-discarded return statement has been seen
 * in a function, however, the return type deduced from that statement can
 * be used in the rest of the function".
 */
AnalysisResult SemanticAnalysis::deduce_return(
    SyntaxRef at, Optional<const ExpressionMeaning &> e, bool named)
{
    QualifiedType declared = function_state.declared_returns;
    QualifiedType deduced;
    bool void_operand =
        !e || (e.value().category == ValueCategory::Prvalue &&
               fundamental_of(e.value().type) == FundamentalType::Void);
    if (void_operand) {
        if (type_table[declared.unqualified()].kind != Type::Kind::Placeholder)
            return ill_formed(at,
                              "in the case of a return statement with no "
                              "operand or with an operand of type void, T "
                              "shall be either decltype(auto) or cv auto",
                              "dcl.type.auto.deduct");
        /* (cv auto deduces cv void) */
        deduced = QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), declared.cv());
        /* [dcl.type.auto.deduct]/6: a type-constraint holds for void too */
        bool decltype_auto = false;
        uint32_t named_concept = 0;
        contains_placeholder(declared, decltype_auto, named_concept);
        VTRY(r,
             placeholder_constraint(
                 at, named_concept,
                 QualifiedType::make(
                     type_table.fundamental(FundamentalType::Void), cv_none)));
    } else {
        QualifiedType replacement;
        VTRY(r, deduce_placeholder(at, declared, e.value(), named, deduced,
                                   replacement));
        VTRY_SET(r, deduced_type_supported(at, deduced));
    }
    if (function_state.deduced) {
        if (!(deduced == function_state.returns))
            return ill_formed(at,
                              "if the type deduced is not the same in each "
                              "deduction, the program is ill-formed",
                              "dcl.spec.auto");
        return AnalysisResult::WellFormed;
    }
    function_state.deduced = true;
    function_state.returns = deduced;
    sema::Function f = function_state.function.value();
    if (!entity_table[f].details().declared_returns.unqualified())
        entity_table.set(entity_table[f], &EntityDetails::declared_returns,
                         declared);
    entity_table[f].type = function_returning(entity_table[f].type, deduced);
    for (DeclaredName &d : this->declared_names)
        if (index_of(d.entity) == f.index())
            d.type = entity_table[f].type;
    return AnalysisResult::WellFormed;
}

/*
 * [temp.inst]/4, [dcl.spec.auto]/12: a member function of a class template's
 * specialization whose return type is deduced is instantiated where its
 * type is needed, in the member declarations of the class (a member
 * alias-declaration naming decltype(f())): its body, which waits for the
 * closing brace, is analysed now.  Whether the type is deduced after it.
 */
bool SemanticAnalysis::deduce_member_body_now(sema::Function e)
{
    const Entity &x = entity_table[e];
    if (x.kind != Entity::Kind::Function)
        return false;
    /* the name that needs the type may be one a call is choosing: the
       body's own calls do not replace that */
    ScopedValue<TokenIndex> callee(overloaded_callee, overloaded_callee);
    ScopedValue<TokenIndex> target(overload_target_token,
                                   overload_target_token);
    if (defining_bodies && defining_bodies_class &&
        x.enclosing == defining_bodies_class.value() &&
        (entity_table[x.enclosing].instantiation ||
         templated_class(x.enclosing.to_class()))) {
        for (size_t i = 0; i < defining_bodies->size(); i++) {
            SyntaxRef body = (*defining_bodies)[i];
            if (!body || !declared_by(e, body))
                continue;
            (*defining_bodies)[i] = {};
            {
                FunctionScope function(*this);
                /* [basic.def.odr]/4: the body is not the unevaluated operand
                   that needs its type: what it names is odr-used */
                ScopedValue<unsigned> evaluated(unevaluated, 0);
                /* the outcome is kept on the member (defined, unsupported_body) */
                (void)instantiated_member_body(x.enclosing.to_class(), body);
            }
            return !contains_placeholder(entity_table[e].type);
        }
    }
    /* by index: the analysis of a body appends to postponed_bodies */
    size_t scanned = 0;
    while (scanned < postponed_bodies.size()) {
        size_t current = scanned++;
        PostponedBody &b = postponed_bodies[current];
        if (!b.c || b.implicit)
            continue;
        if (b.function) {
            if (b.function != e)
                continue;
        } else if (b.member_definition) {
            /* (a definition outside the class not yet declared in the
               specialization: the ones of e's name; [over.oper]/1: an
               operator function's is its operator) */
            const TemplateMemberDefinition &d =
                template_member_definitions[b.member_definition - 1];
            uint32_t id = member_definition_lookup_id(d, d.name);
            if (index_of(b.c) != entity_table[e].enclosing || !id ||
                id != entity_table[e].name)
                continue;
        } else if (!declared_by(e, b.body) ||
                   (index_of(b.c) != entity_table[e].enclosing &&
                    /* ([temp.friend]/1: a friend each specialization
                       defines, a member of the namespace) */
                    friend_defined_by(b.body, class_of(index_of(b.c))) != e)) {
            continue;
        }
        const PostponedBody taken = b;
        b.c = {};
        if (taken.function)
            entity_table[taken.function].member_body_deferred = false;
        {
            FunctionScope function(*this);
            if (taken.member_definition) {
                /* [temp.inst]/4: a definition written outside the class, needed
                   here for the type its return statements deduce */
                entity_table[e].member_definition_needed = true;
                /* the outcome is kept on the member and its refusals */
                (void)define_template_member(taken.member_definition - 1,
                                             taken.instantiation, true);
            } else {
                InstantiationContext context;
                enter_instantiation(context, taken.scope.value(),
                                    taken.declaration);
                /* [temp.inst]/4: a member whose type is needed is used: what
                   its body breaks is an error ([temp.deduct]/8: not in the
                   immediate context of a substitution).  The outcome is kept on
                   the member (defined, unsupported_body) */
                (void)instantiated_member_body(
                    class_of(index_of(taken.c)), taken.body,
                    static_cast<bool>(taken.function));
                leave_instantiation(context);
            }
        }
        const bool deduced = !contains_placeholder(signature(e).result());
        /* (a definition outside the class may have been another overload's
           of the name) */
        if (deduced || !taken.member_definition)
            return deduced;
    }
    return false;
}

/*
 * [dcl.spec.auto]/11: "If the name of an entity with an undeduced
 * placeholder type appears in an expression, the program is ill-formed."
 * A variable in its own initializer, a function declared but not defined,
 * or used in its body before a return statement.  A variable or function
 * whose initializer or body analysis did not finish is unsupported.
 */
AnalysisResult SemanticAnalysis::undeduced_use(TokenIndex t,
                                               sema::FunctionOrVariable e)
{
    const Entity &x = entity_table[e];
    if (x.kind == Entity::Kind::Function &&
        !(function_state.active && index_of(function_state.function) == e)) {
        if (deduce_member_body_now(function_of(e)))
            return AnalysisResult::WellFormed;
        /* [dcl.spec.auto]/12: return type deduction for a function template
           specialization occurs when its definition is instantiated, even
           in an unevaluated operand */
        if (entity_table[e].instantiation) {
            uint32_t idx = entity_table[e].instantiation.index();
            InstantiationRecord &rec = instantiations.at_index(idx);
            const Entity tmpl = entity_table[rec.template_entity];
            const FunctionTemplate ft =
                function_templates[tmpl.template_record];
            if (!rec.defined && !rec.defining && ft.definition) {
                rec.quiet = quiet_member_bodies != 0;
                if (!instantiation_depth && !rec.wanted_by && !unevaluated &&
                    !explicit_declaration_names)
                    rec.wanted_by = current_declaration;
                VTRY(r, instantiate_definition(current_declaration, idx));
                if (!contains_placeholder(entity_table[e].type))
                    return AnalysisResult::WellFormed;
            }
        }
    }
    const Entity &x2 = entity_table[e];
    bool undeduced = false;
    if (x2.kind == Entity::Kind::Variable)
        undeduced = e == index_of(deducing_variable);
    else if (x2.kind == Entity::Kind::Function)
        undeduced = !x2.defined || (function_state.active &&
                                    index_of(function_state.function) == e);
    /* a body whose analysis did not finish may well have deduced it: the
       refusal is its own, not [dcl.spec.auto]/11's */
    if (undeduced && x2.kind == Entity::Kind::Function &&
        x2.details().unsupported_body &&
        !(function_state.active && index_of(function_state.function) == e))
        return not_supported_caused_by(
            current_declaration, "dcl.spec.auto",
            "a function whose placeholder type is not deduced "
            "(its body was not analysed)",
            body_failures[x2.details().unsupported_body - 1]);
    if (!undeduced) {
        const Entity &after = entity_table[e];
        if (after.kind == Entity::Kind::Variable) {
            AnalysisResult refused = not_supported_because(
                current_declaration, "dcl.spec.auto",
                "a variable whose placeholder type is not deduced "
                "(its initializer was not analysed)");
            /* [impl.clang] one its initializer's error left undeduced:
               a follow-on of that error, which clang does not report */
            if (after.initializer_in_error)
                unsupported[unsupported.size() - 1].follows_error = true;
            return refused;
        }
        if (after.kind == Entity::Kind::Function && after.instantiation) {
            if (after.details().unsupported_body)
                return not_supported_caused_by(
                    current_declaration, "dcl.spec.auto",
                    "a function template's specialization whose placeholder "
                    "type is not deduced",
                    body_failures[after.details().unsupported_body - 1]);
            return not_supported_because(
                current_declaration, "dcl.spec.auto",
                "a function template's specialization whose placeholder "
                "type is not deduced");
        }
        if (after.kind == Entity::Kind::Function)
            return not_supported_because(
                current_declaration, "dcl.spec.auto",
                "a defined function whose placeholder type is not deduced "
                "(its body was not analysed)");
        return not_supported_because(
            current_declaration, "dcl.spec.auto",
            "an entity that is no variable or function "
            "with an undeduced placeholder type");
    }
    return ill_formed_at_token(t,
                               "if the name of an entity with an undeduced "
                               "placeholder type appears in an expression, "
                               "the program is ill-formed",
                               "dcl.spec.auto");
}

/* whether declaration's decl-specifier-seq has the keyword */
static bool declares_with(SyntaxRef declaration, StandardKeyword keyword)
{
    for (auto part : declaration.elements())
        if (auto seq = part.decl_specifier_seq())
            for (auto specifier : seq.elements())
                if (specifier.is_token() && specifier.keyword() == keyword)
                    return true;
    return false;
}

Optional<sema::Class>
SemanticAnalysis::declarator_member_class(SyntaxRef declaration,
                                          Optional<sema::Scope> qualifier) const
{
    sema::Scope c = qualifier.value_or(current_scope);
    while (!c.is_global() && !c.class_scope() && !c.namespace_scope())
        c = c.parent();
    if (c.is_global() || !c.class_scope())
        return {};
    /* [expr.prim.this]/2: not of a static member function */
    if (declares_with(declaration, StandardKeyword::Static) ||
        declares_with(declaration, StandardKeyword::Friend))
        return {};
    return c.as_class();
}

/*
 * [dcl.fct]/2: "In a declaration T D where D has the form D1 (
 * parameter-declaration-clause ) cv-qualifier-seq_opt ref-qualifier_opt
 * noexcept-specifier_opt attribute-specifier-seq_opt trailing-return-type
 * and the type of the contained declarator-id in the declaration T D1 is
 * "derived-declarator-type-list T", T shall be the single type-specifier
 * auto.  The type of the declarator-id in D is "derived-declarator-type-list
 * noexcept_opt function of parameter-type-list cv-qualifier-seq_opt
 * ref-qualifier_opt returning U", where ... U is the type specified by the
 * trailing-return-type".  Analysed when the derived-declarator-type-list is
 * empty (D1 is the declarator-id and its parameters), the
 * trailing-return-type in the scope of the parameters
 * ([basic.scope.param]/1).
 */
AnalysisResult SemanticAnalysis::trailing_return(SyntaxRef declaration,
                                                 SyntaxRef n,
                                                 QualifiedType &type,
                                                 DeclaratorMeaning &m)
{
    if (n.size() != 2 ||
        !first_element(n.elements(1)).is(SyntaxKind::TrailingReturnType))
        return not_supported_because(
            n, "dcl.fct",
            "a declarator that is no single trailing-return-type form");
    QualifiedType auto_type = placeholder_type(false);
    /* (T other than auto: clang takes S(s)()->m, which [dcl.ambig.res]/1
       makes such a declaration, for an expression) */
    /* [dcl.fct]/2: "T shall be the single type-specifier auto" (clang:
       "function with trailing return type must specify return type
       'auto'"); one at block scope (S(s)()->M, which clang takes for an
       expression) stays refused */
    if (!(type == auto_type) && !function_state.active)
        return ill_formed(n,
                          "a function with a trailing-return-type shall "
                          "have the single type-specifier auto",
                          "dcl.fct");
    if (!(type == auto_type))
        return not_supported_because(
            n, "dcl.fct",
            "a trailing-return-type after a type other than plain auto");
    /* [dcl.spec.auto]/7 (CWG1347): "The type of each declared
       variable is determined by placeholder type deduction"; clang: a
       declarator with a trailing-return-type is the only one of its
       declaration ("declaration with trailing return type must be the
       only declaration in its group") */
    for (auto c : declaration.elements())
        if (c.is(SyntaxKind::InitDeclaratorList,
                 SyntaxKind::MemberDeclaratorList))
            return ill_formed(n,
                              "a declarator with a trailing-return-type "
                              "shall be the only one of its declaration",
                              "dcl.spec.auto");
    VTRY(r, declarator(declaration, first_element(n.elements()), type, m));
    if (reanalysing_member_declarator)
        return AnalysisResult::WellFormed;
    const struct Type f = type_table[type.unqualified()];
    /* (a type-id's abstract declarator has a derived-declarator-type-list:
       auto(*)() -> void is "pointer to function returning auto") */
    bool abstract = n.is(SyntaxKind::AbstractDeclarator);
    if (abstract && !contains_placeholder(type))
        return not_supported_because(n, "dcl.fct",
                                     "an abstract trailing-return-type "
                                     "declarator without a placeholder");
    /* (a derived-declarator-type-list, auto (*p)() -> int: "pointer to
       function returning auto", its auto replaced by the trailing type) */
    bool returns_auto =
        f.kind == Type::Kind::Function && f.operand == auto_type;
    if (!abstract && !returns_auto && !contains_placeholder(type))
        return not_supported_because(n, "dcl.fct",
                                     "a trailing-return-type on a declarator "
                                     "that is no function returning auto");
    auto trailing = first_element(n.elements(1));
    if (trailing.size() != 2 ||
        !first_element(trailing.elements(1)).is(SyntaxKind::TypeId))
        return not_supported_because(n, "dcl.fct",
                                     "a trailing-return-type with no type-id");
    /* the type-id's own function declarators would replace the
       parameters and cv-qualifier-seq this declarator's has */
    OwnedArray<ParameterMeaning> parameters;
    for (const ParameterMeaning &parameter : function_parameters)
        parameters.append(parameter);
    Qualifiers cv = function_cv;
    RefQualifier ref = function_ref;
    uint32_t empty_pack = function_empty_pack;
    QualifiedType returned;
    {
        ScopedValue in_scope(current_scope);
        /* [basic.lookup.qual]/3: names following the qualified
           declarator-id, the trailing-return-type's among them, are looked
           up in the scope of the member's class or namespace */
        if (!m.qualifier.is_global() &&
            entity_table[current_scope].enclosing != m.qualifier)
            current_scope = m.qualifier;
        else if (m.qualifier.is_global() && !m.namespace_qualifier.is_global())
            current_scope = m.namespace_qualifier;
        open_parameter_scope();
        /* [expr.prim.this]/2: "the expression this is a prvalue of type
           "pointer to cv-qualifier-seq X" between the optional
           cv-qualifier-seq and the end of the function-definition", and
           members named there are members of (*this)
           ([class.mfct.non-static]/2) */
        ScopedValue<QualifiedType> self(declarator_this, declarator_this);
        ScopedValue<Optional<sema::Class>> around(function_state.this_class,
                                                  function_state.this_class);
        ScopedValue<bool> body(function_state.active, function_state.active);
        ScopedValue<Optional<sema::Declared>> own(function_state.this_entity,
                                                  function_state.this_entity);
        Optional<sema::Class> member_of;
        /* (a specialization's declarator is analysed again wherever it is
           named, in another function's body) */
        if (!function_state.active || in_member_template_declarator == 2)
            member_of = declarator_member_class(declaration,
                                                optional_scope(m.qualifier));
        bool is_static = !member_of && defining_class &&
                         declares_with(declaration, StandardKeyword::Static);
        FlagSet static_member(declarator_static_member, is_static);
        if (is_static)
            function_state.this_class = defining_class;
        if (member_of) {
            function_state.active = false;
            function_state.this_entity = {};
            function_state.this_class = member_of;
            declarator_this = QualifiedType::make(
                type_table.pointer_to(QualifiedType::make(
                    entity_table[member_of.value()].type.unqualified(),
                    cv & (cv_const | cv_volatile))),
                cv_none);
        }
        /* [dcl.spec.auto]/3: "The placeholder type can appear with a
           function declarator in the decl-specifier-seq,
           type-specifier-seq, conversion-function-id, or
           trailing-return-type": -> auto, its return type deduced from
           the return statements as auto f()'s; a type-id's (using A =
           auto () -> auto) is no function's declarator ([dcl.spec.auto]/6) */
        placeholder_allowed = !abstract;
        r = type_id(first_element(trailing.elements(1))).into(returned);
    }
    function_parameters.clear();
    for (const ParameterMeaning &parameter : parameters)
        function_parameters.append(parameter);
    function_cv = cv;
    function_ref = ref;
    function_empty_pack = empty_pack;
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [dcl.fct]/11: "Functions shall not have a return type of type array
       or function" */
    Type::Kind k = type_table[returned.unqualified()].kind;
    if (k == Type::Kind::Array || k == Type::Kind::Function)
        return ill_formed(n,
                          "functions shall not have a return type of type "
                          "array or function",
                          "dcl.fct");
    /* [dcl.spec.auto]/3: a placeholder in the trailing-return-type of a
       function declarator that the declarator-id is not (auto (*p)() ->
       auto): before C++14 no function's return type is deduced (clang:
       "'auto' not allowed in function return type"); the declarator-id's function
       returning a pointer to one (auto (*g())() -> auto *) is not
       analysed */
    /* [dcl.spec.auto]/3: a parameter's function declarator is no
       function declaration whose return type is deduced
       (void f(auto g(int) -> auto)); a pointer's, auto (*p)() -> auto, is
       deduced from the argument as a lambda's or template-parameter's */
    if (declaration.is(SyntaxKind::ParameterDeclaration) && returns_auto &&
        contains_placeholder(returned))
        return ill_formed(first_element(trailing.elements(1)),
                          "a placeholder type shall not be used in the "
                          "return type of a parameter's function declarator",
                          "dcl.spec.auto");
    if (!abstract && !returns_auto && contains_placeholder(returned)) {
        /* (a template-parameter's, template<auto (*f)() -> auto>, is
           deduced from its argument, [temp.param]/6) */
        /* (from C++14 a variable's, auto (*p)() -> auto = &f, is deduced
           from its initializer, [dcl.type.auto.deduct]/2) */
        if (f.kind == Type::Kind::Function ||
            !declaration.is(SyntaxKind::SimpleDeclaration,
                            SyntaxKind::MemberDeclaration) ||
            tokens.files.behavior.has(LanguageFeature::ReturnTypeDeduction))
            return not_supported_because(
                n, "dcl.spec.auto",
                "a placeholder in a nested function declarator's "
                "trailing-return-type");
        return ill_formed(first_element(trailing.elements(1)),
                          "a placeholder type shall not be used in the "
                          "return type of a function declarator that "
                          "declares no function",
                          "dcl.spec.auto");
    }
    if (abstract_class(returned))
        return not_supported_because(
            n, "class.abstract",
            "a trailing return type that is an abstract class");
    type = replace_placeholder(type, returned);
    return AnalysisResult::WellFormed;
}

/* [dcl.spec.auto]/3: "If the declared return type of the function
   contains a placeholder type, the return type of the function is deduced
   from non-discarded return statements, if any, in the body of the
   function" */
void SemanticAnalysis::begin_return_deduction(QualifiedType returns)
{
    function_state.declared_returns = returns;
    function_state.deducing = contains_placeholder(returns);
    function_state.deduced = false;
}

/* [dcl.spec.auto]/9: "If a function with a declared return type that uses
   a placeholder type has no non-discarded return statements, the return
   type is deduced as though from a return statement with no operand at the
   closing brace of the function body." */
AnalysisResult SemanticAnalysis::finish_return_deduction(SyntaxRef definition,
                                                         AnalysisResult result,
                                                         QualifiedType &returns)
{
    if (function_state.deducing && !function_state.deduced &&
        result == AnalysisResult::WellFormed)
        result = deduce_return(definition, none_value, false);
    function_state.deducing = false;
    returns = function_state.returns;
    return result;
}

} // namespace cplusplus
