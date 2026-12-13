/*
 * member-template.cpp: [temp.mem] Member templates.
 *
 * [temp.mem]/1: "A template can be declared within a class or class
 * template; such a template is called a member template.  A member
 * template can be defined within or outside its class definition or class
 * template definition."  Here a member function template defined in a
 * class of namespace scope: a function_templates record whose entity's
 * scope is the class, its name held in the class (hold_template_name);
 * a constructor template's name is held by the class's
 * constructor_templates, not bound, and its specializations are
 * candidates of a construction (construct) and of a conversion to the
 * class (class_sequence).  Its body is analysed per specialization only
 * (instantiate, instantiate_definition), the specialization a member
 * function of the class (declare_specialization).  A call x.f(args),
 * x->f(args) or, through operator(), x(args) deduces its template
 * arguments from the arguments ([temp.deduct.call]); any other use of the
 * name (unqualified in a member function, X::f, &X::f, an explicit
 * template argument list) is not analysed.
 */
#include "common/attributes.h"
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* [basic.stc.dynamic.allocation]/1, [basic.stc.dynamic.deallocation]/3: an
   allocation or deallocation function template's form (a member's or a
   namespace's, subclause the refusal's) */
AnalysisResult SemanticAnalysis::allocation_template_form(
    SyntaxRef n, const DeclaratorMeaning &m, QualifiedType type,
    const char *subclause)
{
    /* [basic.stc.dynamic.allocation]/1: a template allocation function
       has a first parameter std::size_t (a dependent one is ill-formed
       too, as is a dependent return type) and two or more parameters;
       /3 (deallocation) the same with void* first.  What is not
       exactly that is not judged here. */
    bool allocation = m.allocation == AllocationFunction::New ||
                      m.allocation == AllocationFunction::NewArray;
    const struct Type &fn = type_table[type.unqualified()];
    CheckedSpan<const QualifiedType> ps =
        type_table.parameters(type.unqualified());
    if (fn.parameter_count < 2 || fn.variadic)
        return not_supported_because(n, subclause,
                                     "an allocation or deallocation "
                                     "function template with fewer "
                                     "than two parameters");
    const struct Type &result = type_table[fn.operand.unqualified()];
    const struct Type &first2 = type_table[ps[0].unqualified()];
    bool fine = false;
    if (allocation) {
        fine = result.kind == Type::Kind::Pointer && !fn.operand.cv() &&
               !result.operand.cv() &&
               fundamental_of(result.operand) == FundamentalType::Void &&
               ps[0] == QualifiedType::make(
                            type_table.fundamental(size_fundamental_type()),
                            cv_none);
    } else {
        fine = result.kind == Type::Kind::Fundamental &&
               result.fundamental == FundamentalType::Void &&
               !fn.operand.cv() && first2.kind == Type::Kind::Pointer &&
               !ps[0].cv() && !first2.operand.cv() &&
               fundamental_of(first2.operand) == FundamentalType::Void;
    }
    if (!fine)
        return not_supported_because(n, subclause,
                                     "an allocation or deallocation "
                                     "function template of other form");
    return AnalysisResult::WellFormed;
}

/*
 * template-head function-definition in the member-specification of class
 * c: the template declared, its definition kept for instantiation.
 */
AnalysisResult SemanticAnalysis::member_function_template(EntityIndex c,
                                                          SyntaxRef n,
                                                          SyntaxRef definition,
                                                          Access access)
{
    OwnedArray<SyntaxRef> parameters;
    /* (the template-head's rules are a namespace-scope template's) */
    AnalysisResult head;
    {
        ScopedValue no_class(defining_class, {});
        ScopedValue in_scope(current_scope, enclosing_namespace(c));
        head = template_head_parameters(n, parameters, true, true, true, true);
    }
    if (head != AnalysisResult::WellFormed)
        return head;
    uint32_t lead = leading_gnu_attributes(definition);
    SyntaxTail tail(definition, lead);
    /* a constructor template's decl-specifier-seq is optional
       ([class.ctor]/1) */
    uint32_t specifiers =
        tail.size() > 0 && tail[0].is(SyntaxKind::DeclSpecifierSeq);
    bool constructor = declares_special_member(c, tail[specifiers]);
    /* [temp.mem]/1: a conversion function template ([class.conv.fct]) */
    bool conversion = static_cast<bool>(conversion_function_id_of(definition));
    /* [dcl.decl]/4: a trailing requires-clause (trailing_constraint),
       where the template-head has none */
    uint32_t trailing = static_cast<bool>(trailing_constraint(n));
    if (trailing && head_constraint(n))
        return not_supported_because(
            n, "temp.constr",
            "a member template with requires-clauses both in head and after");
    /* [temp.mem]/1: a member template declared in the class, defined
       outside it (member_template_definition_of_template): a
       member-declaration of a decl-specifier-seq and a declarator */
    bool defines = definition.is(SyntaxKind::FunctionDefinition);
    /* [temp.pre]/2: a template declares a function, a class or a
       variable; [class.bit]/1: a bit-field is a non-static data member,
       which no template declares ([impl.clang] "static member cannot be
       a bit-field") */
    if (!defines && tail.size() > specifiers &&
        tail[specifiers].is(SyntaxKind::MemberDeclarator))
        for (auto x : tail[specifiers].elements())
            if (x.is(PreprocessingOpOrPunc::Colon))
                return ill_formed(n, "a bit-field cannot be a template",
                                  "temp.pre");
    if (!defines &&
        ((!specifiers && !constructor && !conversion) ||
         tail.size() != 2 + specifiers + trailing ||
         tail[specifiers].is_token() ||
         !tail[specifiers + 1 + trailing].is(PreprocessingOpOrPunc::Semicolon)))
        return not_supported_because(
            n, "temp.mem",
            "a member template declaration of an unhandled form");
    if (defines &&
        (tail.size() != 2 + specifiers + trailing ||
         (!specifiers && !constructor && !conversion) ||
         tail[specifiers].is_token() ||
         !tail[specifiers + 1 + trailing].is(SyntaxKind::FunctionBody,
                                             SyntaxKind::FunctionTryBlock)))
        return not_supported_because(
            n, "temp.mem", "a member template definition of an unhandled form");
    uint32_t index = 0, first = 0;
    EntityIndex scope = 0;
    VTRY(declared,
         template_parameter_scope(n, parameters, c, 0, index, scope, first));
    /* the declarator, in the template-parameters' scope (whose enclosing
       scope is the class, [basic.scope.class]) */
    Specified s;
    DeclaratorMeaning m;
    QualifiedType type;
    VTRY(r,
         function_template_declarator(definition, lead, c, scope, s, m, type));
    /* [dcl.fct]/6 (C++23): an explicit object parameter: no `this`, the
       object is the first argument (as a static member's list) */
    bool explicit_object = function_explicit_object;
    function_explicit_object = false;
    if (explicit_object) {
        if (m.conversion_function)
            return not_supported_because(
                n, "dcl.fct",
                "an explicit object parameter of a conversion function "
                "template");
        if (m.operator_function &&
            m.implemented == PreprocessingOpOrPunc::Equal)
            return not_supported_because(
                n, "class.copy.assign",
                "an operator= template with an explicit object parameter");
        if (s.static_ || s.virtual_ || function_qualified())
            return ill_formed_at_token(
                m.id,
                "an explicit object member function shall not be static or "
                "virtual and shall not have a cv-qualifier-seq",
                "dcl.fct");
        s.static_ = true;
    }
    /* an explicit-specifier's condition ([dcl.fct.spec]/2) may have
       instantiated templates, whose records came before this one: the
       parameters name the slot it takes */
    if (index != function_templates.size()) {
        index = function_templates.size();
        for (auto &parameter :
             template_parameter_entities.run(first, parameters.size())) {
            EntityIndex e = parameter;
            if (entity_table[e].kind != Entity::Kind::TemplateEntity)
                entity_table[e].template_record = TemplateRef::at(index);
        }
    }
    /* [temp.mem]/3: "A member function template shall not be virtual." */
    if (s.virtual_)
        return ill_formed_at_token(m.id,
                                   "a member function template shall not be "
                                   "virtual",
                                   "temp.mem");
    if (!m.has_id)
        return not_supported_because(n, "temp.mem", "no declarator-id");
    if (m.qualifier || m.qualified_namespace)
        return not_supported_because(n, "temp.mem",
                                     "a qualified declarator-id");
    if (m.destructor)
        return not_supported_because(n, "temp.mem", "a destructor");
    if (m.literal_operator)
        return not_supported_because(n, "temp.mem", "a literal operator");
    if (s.explicit_ && !constructor && !conversion)
        return not_supported_because(
            n, "temp.mem",
            "explicit on a member that is no constructor or "
            "conversion function");
    if (type_table[type.unqualified()].kind != Type::Kind::Function)
        return not_supported_because(n, "temp.mem",
                                     "a declarator that is "
                                     "no function");
    if (m.allocation != AllocationFunction::None) {
        VTRY(form, allocation_template_form(n, m, type, "temp.mem"));
        /* its body is instantiated at a new-expression's use, and an error
           in it rejects neither the class that holds the template nor the
           use (instantiate() marks only a declaration that is the
           template's own: p14.cpp:60), so a definition is not analysed */
        if (defines)
            return not_supported_because(n, "temp.mem",
                                         "the definition of an allocation "
                                         "or deallocation function "
                                         "template");
        for (const ParameterMeaning &p : function_parameters)
            if (p.default_argument)
                return not_supported_because(n, "temp.mem",
                                             "an allocation function "
                                             "template with a default "
                                             "argument");
        /* [class.free]/1, /3: a static member function; the declaration is
           analysed (a new-expression's overload resolution may rely on it) */
        s.static_ = true;
        allocation_declarations_analysed++;
    }
    if (s.static_ && function_qualified())
        return ill_formed_at_token(m.id,
                                   "a static member function shall not be "
                                   "declared const, volatile, or const "
                                   "volatile",
                                   "class.static.mfct");
    /* C++11 [dcl.constexpr]/8: a constexpr non-static member function that
       is not a constructor is const (C++14 dropped it) */
    if (s.constexpr_ && !s.static_ && !constructor &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus14)
        function_cv |= cv_const;
    GnuFlags gnu_flags;
    TokenIndex abi_tag = 0;
    VTRY_SET(r, function_template_attributes(
                    n, s, m,
                    gnu_inline_flags | GnuFlag::EnableIf | GnuFlag::Unavailable,
                    "temp.mem", gnu_flags, abi_tag));
    uint32_t name = tokens.identifier(m.id);
    /* [temp.over]/1: other member function templates of the name are
       overloads; a non-template member of the name too ([temp.mem]/2):
       the first of its chain keeps the templates' held name
       (entity::member_templates), and a call weighs them together */
    EntityIndex prior = 0;
    if (!constructor)
        prior = entity_table.find(c, name);
    if (prior && entity_table[prior].enclosing == c &&
        entity_table[prior].kind == Entity::Kind::Function &&
        entity_table[prior].special == Entity::SpecialMember::None) {
        EntityIndex head2 = prior;
        prior = entity_table[head2].details().member_templates;
        if (!prior) {
            prior = make_held_name(name, c);
            entity_table.set(entity_table[head2],
                             &EntityDetails::member_templates, prior);
        }
    } else if (prior && entity_table[prior].enclosing != c) {
        /* [namespace.udecl]/15, [temp.mem]/2: a name a using-declaration
           brought from a base class into c; shadow it in c so c's own
           member function templates join the overload set without mutating
           the base's bindings */
        if (entity_table[prior].kind == Entity::Kind::Function &&
            entity_table[prior].special == Entity::SpecialMember::None) {
            Entity copy = entity_table[prior];
            entity_table.set(copy, &EntityDetails::next_overload, 0);
            entity_table.set(copy, &EntityDetails::using_shadow_of, prior);
            EntityIndex shadow =
                entity_table.make(Entity::Kind::Function, name, copy.enclosing);
            EntityIndex held = make_held_name(name, c);
            entity_table.set(entity_table[held],
                             &EntityDetails::using_shadow_of,
                             copy.details().member_templates);
            entity_table.set(copy, &EntityDetails::member_templates, held);
            entity_table[shadow] = copy;
            /* each of the base's overloads, not only the first */
            OwnedArray<EntityIndex> rest;
            overload_set(entity_table[prior].details().next_overload, rest);
            EntityIndex last = shadow;
            for (EntityIndex introduced : rest) {
                Entity other = entity_table[introduced];
                entity_table.set(other, &EntityDetails::next_overload, 0);
                entity_table.set(other, &EntityDetails::using_shadow_of,
                                 introduced);
                EntityIndex copied = entity_table.make(Entity::Kind::Function,
                                                       name, other.enclosing);
                entity_table[copied] = other;
                entity_table.set(entity_table[last],
                                 &EntityDetails::next_overload, copied);
                last = copied;
            }
            entity_table.bind(c, name, shadow);
            prior = held;
        } else if (member_function_template_of(prior)) {
            EntityIndex held = make_held_name(name, c);
            entity_table.set(entity_table[held],
                             &EntityDetails::using_shadow_of, prior);
            entity_table.bind(c, name, held);
            prior = held;
        } else {
            return not_supported_because(n, "class.mem",
                                         "a member template whose name was "
                                         "brought in from another class");
        }
    } else if (prior && !member_function_template_of(prior)) {
        /* [temp.mem]/8: a conversion function template beside a
           non-template conversion function (or a member of another kind):
           the best conversion function among them ([over.match.conv]) is
           not weighed */
        return not_supported_because(n, "temp.mem",
                                     "a member function template beside a "
                                     "non-template member of its name");
    }
    if (prior) {
        /* [over.load]/2: "member function template declarations with the
           same name, the same parameter-type-list, the same trailing
           requires-clause (if any), and the same template-head cannot be
           overloaded if any of them is a static member function template
           declaration" (judged when the return types are the same too) */
        OwnedArray<TemplateRef> group;
        function_template_overloads(prior, group);
        for (TemplateRef g : group) {
            const FunctionTemplate f = function_templates[g];
            if (entity_table[f.entity].explicit_object != explicit_object &&
                entity_table[f.entity].enclosing == c &&
                (explicit_object || entity_table[f.entity].nonstatic_member))
                /* [over.load]/2: the parameter-type-lists compared with
                   the implied object parameter's: not analysed */
                return not_supported_because(
                    n, "over.load",
                    "an explicit object member function template beside "
                    "an implicit object one of its name");
            if (entity_table[f.entity].nonstatic_member != s.static_ ||
                entity_table[f.entity].enclosing != c)
                continue;
            if (equivalent_template(f, n, first, parameters.size(), type))
                return ill_formed_at_token(
                    m.id,
                    "member function template declarations with the same "
                    "name, parameter-type-list and template-head cannot be "
                    "overloaded if any of them is static",
                    "over.load");
        }
    }
    FunctionTemplate record =
        new_template(name, c, n, index, first, parameters.size());
    /* [dcl.fct.default]/4: the trailing parameters with a default
       argument, which a call may leave out (deduce_from_call) and its
       specializations take (instantiate) */
    for (const ParameterMeaning &p : function_parameters) {
        if (!p.default_argument)
            record.default_arguments = 0;
        else
            record.default_arguments++;
    }
    record.gnu_flags = gnu_flags;
    record.enable_if = enable_if_joined(s.enable_if, m.enable_if);
    record.abi_tag = abi_tag;
    if (defines)
        record.definition = definition;
    record.declarator = definition;
    EntityIndex t = record.entity;
    entity_table[t].type = type;
    entity_table[t].defined = defines;
    entity_table[t].linkage_of_name = entity_table[c].linkage_of_name;
    entity_table[t].nonstatic_member = !s.static_;
    entity_table[t].explicit_object = explicit_object;
    if (explicit_object && defines) {
        VTRY(body, explicit_object_body(
                       n, c, last_element(definition.elements()), true, name));
    }
    entity_table[t].member_cv = function_cv;
    entity_table[t].member_ref = function_ref;
    entity_table[t].access = access;
    /* [class.mfct]/1: defined in its class, inline; (declared only, it is
       inline for its specializations' vague linkage alone) */
    entity_table[t].inline_ = true;
    entity_table[t].inline_for_linkage =
        !defines && !s.inline_ && !s.constexpr_;
    entity_table[t].constexpr_ = s.constexpr_;
    entity_table[t].immediate = s.consteval_;
    entity_table[t].operator_function = m.operator_function;
    entity_table.set(entity_table[t], &EntityDetails::allocation, m.allocation);
    entity_table[t].conversion_function = conversion;
    entity_table.set(entity_table[t], &EntityDetails::implemented,
                     m.implemented);
    if (conversion) {
        entity_table[t].explicit_ = s.explicit_;
        entity_table[t].explicit_dependent = s.explicit_dependent;
    }
    if (constructor) {
        /* [class.ctor]/2: a constructor has no name to find; the class
           keeps its templates' (construct, class_sequence) */
        entity_table[t].special = Entity::SpecialMember::Constructor;
        entity_table[t].explicit_ = s.explicit_;
        entity_table[t].explicit_dependent = s.explicit_dependent;
        prior = entity_table[c].details().constructor_templates;
        if (!prior) {
            prior = make_held_name(name, c);
            entity_table.set(entity_table[c],
                             &EntityDetails::constructor_templates, prior);
        }
    }
    if (prior) {
        record.name = prior;
        function_templates.append(record);
    } else {
        hold_template_name(record, name, c);
    }
    return AnalysisResult::WellFormed;
}

/*
 * [temp.over]/1: the specializations of the member function templates
 * named held deduced from the arguments (not the object's), appended to
 * candidates; with_object, member candidates with the implied object
 * argument ([over.match.funcs]/2), else candidates of a call with no
 * object (a static member's context).  A static member function template
 * is one too: its implicit object parameter matches any object
 * ([over.match.funcs]/4, object_sequence).  The explicit template
 * arguments as written, if any ([temp.arg.explicit]), and where each
 * candidate's complete arguments start in all, as template_candidates.
 */
AnalysisResult SemanticAnalysis::member_template_candidates(
    SyntaxRef n, EntityIndex held, bool with_object,
    CheckedSpan<const ExpressionMeaning> arguments,
    OwnedArray<OverloadCandidate> &candidates,
    Optional<OwnedArray<uint32_t> &> first_arguments,
    Optional<OwnedArray<TemplateArgument> &> all,
    Optional<const OwnedArray<SyntaxElement> &> written, SyntaxRef written_at)
{
    OwnedArray<TemplateRef> group;
    function_template_overloads(held, group);
    size_t first = candidates.size();
    /* which of the written template arguments are pack expansions */
    OwnedArray<SyntaxElement> items;
    OwnedArray<bool> expansion;
    Optional<const OwnedArray<bool> &> expanded;
    if (written && written_at) {
        VTRY(w,
             written_arguments_of(SyntaxElement(written_at), items, expansion));
        if (items.size() == written.value().size())
            expanded = expansion;
    }
    AnalysisResult r =
        template_candidates(n, group, arguments, candidates, first_arguments,
                            all, written, written_at, none_value, expanded);
    for (size_t i = first; i < candidates.size(); i++)
        candidates[i].member = with_object;
    return r;
}

/*
 * [over.match.ctor]/1, [temp.over]/1: the specializations of class c's
 * constructor templates deduced from the arguments, appended to
 * candidates; for a copy-initialization only the converting ones
 * ([class.conv.ctor]/1: not explicit).
 */
AnalysisResult SemanticAnalysis::constructor_template_candidates(
    SyntaxRef n, EntityIndex c, CheckedSpan<const ExpressionMeaning> arguments,
    bool copy, OwnedArray<OverloadCandidate> &candidates,
    Optional<OwnedArray<uint32_t> &> first_arguments,
    Optional<OwnedArray<TemplateArgument> &> all)
{
    OwnedArray<TemplateRef> group;
    function_template_overloads(entity_table[c].details().constructor_templates,
                                group);
    if (copy) {
        size_t kept = 0;
        for (TemplateRef g : group)
            if (!entity_table[function_templates[g].entity].explicit_ ||
                entity_table[function_templates[g].entity].explicit_dependent)
                group[kept++] = g;
        group.resize(kept);
    }
    OwnedArray<TemplateArgument> deduced;
    if (!all)
        all = deduced;
    OwnedArray<uint32_t> firsts;
    if (!first_arguments)
        first_arguments = firsts;
    size_t before = candidates.size();
    size_t first_before = first_arguments.value().size();
    VTRY(r, template_candidates(n, group, arguments, candidates,
                                first_arguments, all));
    if (arguments.size() == 1) {
        /* [over.match.funcs]/8: "A constructor inherited from class type C
           that has a first parameter of type 'reference to cv1 P'
           (including such a constructor instantiated from a template) is
           excluded from the set of candidate functions when constructing
           an object of type cv2 D if the argument list has exactly one
           argument and C is reference-related to P and P is
           reference-related to D." */
        size_t kept = before;
        for (size_t i = before; i < candidates.size(); i++) {
            bool excluded = false;
            TemplateRef g = candidates[i].template_index;
            if (g) {
                EntityIndex inherited_from =
                    entity_table[function_templates[g].entity].enclosing;
                const struct Type &fn =
                    type_table[candidates[i].type.unqualified()];
                if (inherited_from != c && fn.parameter_count) {
                    const struct Type &p =
                        type_table[type_table
                                       .parameters(
                                           candidates[i].type.unqualified())[0]
                                       .unqualified()];
                    if (p.kind == Type::Kind::LvalueReference ||
                        p.kind == Type::Kind::RvalueReference) {
                        const struct Type &o =
                            type_table[p.operand.unqualified()];
                        bool ambiguous = false;
                        if (o.kind == Type::Kind::ClassType &&
                            (o.entity == inherited_from ||
                             base_step(o.entity, inherited_from, ambiguous)) &&
                            (o.entity == c ||
                             base_step(c, o.entity, ambiguous)))
                            excluded = true;
                    }
                }
            }
            /* [class.copy.ctor]/5: "A member function template is never
               instantiated to produce such a constructor signature", one
               whose first parameter is of type X (cv-unqualified) and that
               can be called with one argument: clang's "instantiation
               would take its own class type by value" */
            if (g &&
                type_table[candidates[i].type.unqualified()].parameter_count) {
                QualifiedType first =
                    type_table.parameters(candidates[i].type.unqualified())[0];
                const struct Type &p = type_table[first.unqualified()];
                if (p.kind == Type::Kind::ClassType && p.entity == c &&
                    !first.cv())
                    excluded = true;
            }
            if (excluded)
                continue;
            if (kept != i) {
                candidates[kept] = candidates[i];
                first_arguments.value()[first_before + (kept - before)] =
                    first_arguments.value()[first_before + (i - before)];
            }
            kept++;
        }
        candidates.resize(kept);
        first_arguments.value().resize(first_before + (kept - before));
    }
    if (copy) {
        /* [dcl.fct.spec]/2: filter out specializations whose dependent
           explicit(bool) condition evaluated to true */
        size_t kept = before;
        for (size_t i = before; i < candidates.size(); i++) {
            if (entity_table[candidates[i].function].explicit_)
                continue;
            if (kept != i) {
                candidates[kept] = candidates[i];
                first_arguments.value()[first_before + (kept - before)] =
                    first_arguments.value()[first_before + (i - before)];
            }
            kept++;
        }
        candidates.resize(kept);
        first_arguments.value().resize(first_before + (kept - before));
    }
    return AnalysisResult::WellFormed;
}

/*
 * [over.call.func]/2, /3: a call of the member functions and function
 * templates named held (the held name of the templates, whose chain also
 * has the name's non-template members): through a class member access
 * x.f(args) or x->f<T>(args), of object (a glvalue of the class or of a
 * class derived from it), or by an unqualified or class-qualified name,
 * with the object of *this or none.  [temp.over]/1: each template's
 * specialization deduced from the arguments ([temp.deduct.call]) is a
 * candidate with the non-template members ([temp.mem]/2), the implied
 * object argument ([over.match.funcs]/2) matching any object of a static
 * one (/4); the best one's definition is instantiated ([temp.inst]/4) and
 * called.
 */
void SemanticAnalysis::introduce_member_templates(EntityIndex c,
                                                  EntityIndex head,
                                                  EntityIndex from)
{
    EntityIndex held = entity_table[head].details().member_templates;
    if (!held) {
        held =
            entity_table.make(Entity::Kind::None, entity_table[head].name, c);
        entity_table[held].held_by_template = true;
        entity_table.set(entity_table[head], &EntityDetails::member_templates,
                         held);
    }
    for (size_t i = 0, k = function_templates.size(); i < k; i++)
        if (function_templates.at_index(i).name == from &&
            !function_templates.at_index(i).unusable) {
            FunctionTemplate copy = function_templates.at_index(i);
            copy.name = held;
            function_templates.append(copy);
        }
}

/*
 * [ext:clang_later_edition_features] (C++23's class.mfct.non.static/3): the body of an explicit object member
 * function template has no `this` and names no member of its class
 * without an object expression: the definition's own check, which a
 * template's body does not get before its instantiation, is not made:
 * one that uses `this` or such a name (an identifier that is not after
 * `.`, `->` or `::`) is not analysed.
 */
VNOINLINE AnalysisResult SemanticAnalysis::explicit_object_body(
    SyntaxRef n, EntityIndex c, SyntaxElement body, bool members,
    uint32_t own_name)
{
    for (TokenIndex t = body.first_token(); t < body.end_token(); t++) {
        const Token &k = tokens[t];
        if (k.kind == TokenKind::Keyword &&
            syntax_parser.keyword_of(k) == StandardKeyword::This)
            return not_supported_because(
                n, "class.mfct.non.static",
                "`this` in the body of an explicit object member function "
                "template");
        if (!members || k.kind != TokenKind::Identifier ||
            t == body.first_token())
            continue;
        const Token &before = tokens[t - 1];
        if (before.kind == TokenKind::OperatorOrPunctuator &&
            (before.op_or_punc == PreprocessingOpOrPunc::Dot ||
             before.op_or_punc == PreprocessingOpOrPunc::Arrow ||
             before.op_or_punc == PreprocessingOpOrPunc::ColonColon))
            continue;
        LookupResult found =
            lookup_qualified(c, tokens.identifier(t), LookupFilter::Any);
        if (found.ambiguous)
            continue;
        if (tokens.identifier(t) == own_name || found.unknown ||
            (found.entity && (entity_table[found.entity].nonstatic_member ||
                              entity_table[found.entity].explicit_object)))
            return not_supported_because(
                n, "class.mfct.non.static",
                "a member of the class named without an object expression in "
                "the body of an explicit object member function template");
    }
    return AnalysisResult::WellFormed;
}

/*
 * Whether the member functions and function templates named held have an
 * explicit object parameter ([dcl.fct]/6, C++23); a mixed set is
 * reported as 2 (not analysed).
 */
uint32_t SemanticAnalysis::explicit_object_members(EntityIndex held)
{
    bool explicit_object = false, implicit_object = false;
    OwnedArray<TemplateRef> group;
    function_template_overloads(member_templates_of(held), group);
    for (TemplateRef g : group) {
        if (entity_table[function_templates[g].entity].explicit_object)
            explicit_object = true;
        else
            implicit_object = true;
    }
    if (entity_table[held].kind == Entity::Kind::Function) {
        OwnedArray<EntityIndex> functions;
        overload_set(held, functions);
        for (EntityIndex fn : functions) {
            if (entity_table[fn].explicit_object)
                explicit_object = true;
            else
                implicit_object = true;
        }
    }
    if (explicit_object && implicit_object)
        return 2;
    if (explicit_object)
        return 1;
    return 0;
}

/*
 * [over.match.funcs]/4 (C++23): the call x.f(a) of member function
 * templates with an explicit object parameter is f(x, a): the object is
 * the first argument, deduced from and converted as any, and the one
 * chosen is called as a static member.
 */
AnalysisResult SemanticAnalysis::explicit_member_template_call(
    SyntaxRef n, EntityIndex held, const ExpressionMeaning &object,
    const OwnedArray<SyntaxElement> &arguments,
    OwnedArray<ExpressionMeaning> &early,
    Optional<const OwnedArray<SyntaxElement> &> written, SyntaxRef written_at,
    ExpressionMeaning &m, EntityIndex through)
{
    OwnedArray<ExpressionMeaning> all;
    all.append(object);
    for (const ExpressionMeaning &e : early)
        all.append(e);
    OwnedArray<SyntaxElement> syntax;
    syntax.append(SyntaxElement{});
    for (SyntaxElement a : arguments)
        syntax.append(a);
    ScopedValue<bool> pending(explicit_object_pending, true);
    return member_template_call(n, held, none_value, syntax, all, written,
                                written_at, m, through);
}

AnalysisResult SemanticAnalysis::member_template_call(
    SyntaxRef n, EntityIndex held, Optional<const ExpressionMeaning &> object,
    const OwnedArray<SyntaxElement> &arguments,
    OwnedArray<ExpressionMeaning> &early,
    Optional<const OwnedArray<SyntaxElement> &> written, SyntaxRef written_at,
    ExpressionMeaning &m, EntityIndex through)
{
    bool braced = false;
    if (early.empty())
        for (SyntaxElement a : arguments) {
            ExpressionMeaning e;
            /* [temp.deduct.call]/6: an overload set stays the set
               (template_call's) */
            if (overload_set_operand(a, e)) {
                early.append(e);
                continue;
            }
            if (a.is(SyntaxKind::BracedInitList)) {
                /* [temp.deduct.call]/1, as template_call's */
                VTRY(r, braced_deduction_elements(a, e));
                braced = true;
            } else {
                VTRY(r, expression(a, e));
            }
            early.append(e);
        }
    for (const ExpressionMeaning &e : early)
        if (e.entity && entity_table[e.entity].kind == Entity::Kind::Function &&
            entity_table[e.entity].details().next_overload)
            return not_supported_because(n, "temp.deduct.call",
                                         "an overloaded function as an "
                                         "argument to a member template call");
    /* [over.match.funcs]/4 (C++23): a member function with an explicit
       object parameter has no implied object parameter: the object
       expression is the first argument */
    if (object) {
        uint32_t kind = explicit_object_members(held);
        if (kind == 2 || (kind && braced))
            return not_supported_because(
                n, "over.match.funcs",
                "an explicit object member function beside implicit ones or "
                "called with a braced argument");
        if (kind)
            return explicit_member_template_call(n, held, object.value(),
                                                 arguments, early, written,
                                                 written_at, m, through);
    }
    OwnedArray<OverloadCandidate> candidates;
    OwnedArray<uint32_t> first_arguments;
    OwnedArray<TemplateArgument> all;
    /* [temp.mem]/2: the non-template member functions of the name (held
       is the first of them, or the templates' name alone) are candidates
       with the templates' specializations; [temp.arg.explicit]: only a
       template takes template arguments */
    EntityIndex templates = member_templates_of(held);
    if (!written && entity_table[held].kind == Entity::Kind::Function) {
        OwnedArray<EntityIndex> functions;
        overload_set(held, functions);
        /* [dcl.spec.auto]/12: the return type of the function chosen is
           deduced from its body, below; a candidate's body is not
           instantiated by the call that does not choose it */
        function_candidates(functions, object.has_value(), candidates,
                            first_arguments);
    }
    uint32_t argument_failures = deduction_argument_failures;
    uint32_t call_failures = deduction_call_failures;
    VTRY(r, member_template_candidates(
                n, templates, object.has_value(), {early.data(), early.size()},
                candidates, first_arguments, all, written, written_at));
    if (candidates.empty()) {
        /* [temp.deduct]/8: no specialization was formed; in an immediate
           context this is a substitution failure. */
        if (substituting)
            return AnalysisResult::IllFormed;
        /* [over.match]/3: a deduction failed by an argument that does not
           convert to its non-dependent parameter, no other candidate */
        if (deduction_argument_failures != argument_failures &&
            first_arguments.empty())
            return ill_formed(n,
                              "overload resolution fails when there is no "
                              "viable function, and the invocation is "
                              "ill-formed",
                              "over.match.viable");
        /* [temp.over]/1: every template's deduction from the call
           failed, no template argument given: no candidate, [over.match]/3 */
        OwnedArray<TemplateRef> group;
        function_template_overloads(templates, group);
        bool decided = !written && !group.empty() &&
                       deduction_call_failures - call_failures == group.size();
        for (TemplateRef g : group)
            if (deduction_failure_undecided(g, {early.data(), early.size()}))
                decided = false;
        if (decided)
            return ill_formed(n,
                              "no viable function: template argument "
                              "deduction fails for every candidate",
                              "temp.over");
        return ill_formed(n,
                          "no viable function: no member function template "
                          "is a candidate of this call",
                          "temp.over");
    }
    OwnedArray<ExpressionMeaning> operands;
    if (object)
        operands.append(object.value());
    for (const ExpressionMeaning &e : early)
        operands.append(e);
    size_t chosen = 0;
    bool none_viable = false;
    /* [over.ics.list]: a braced argument's sequences are the list's, by
       the syntax, the object's operand having none */
    OwnedArray<SyntaxElement> operand_syntax;
    Optional<const OwnedArray<SyntaxElement> &> lists;
    if (braced) {
        if (object)
            operand_syntax.append(SyntaxElement{});
        for (SyntaxElement a : arguments)
            operand_syntax.append(a);
        lists = operand_syntax;
    }
    VTRY_SET(r, best_viable_function(n, candidates, none_value, operands,
                                     chosen, none_viable, true, lists));
    if (none_viable)
        return ill_formed(n,
                          "overload resolution fails when there is no viable "
                          "function, and the invocation is ill-formed",
                          "over.match.viable");
    const OverloadCandidate &k = candidates[chosen];
    EntityIndex f = k.function;
    if (k.template_index) {
        /* [temp.inst]/4: the specialization chosen is referenced: its
           definition is instantiated (a candidate's declaration only was) */
        const struct FunctionTemplate ft = function_templates[k.template_index];
        VTRY_SET(r, instantiate(n, ft.entity, &all[first_arguments[chosen]],
                                ft.parameter_count, f));
    }
    /* [dcl.spec.auto]/12: its return type is needed by the call */
    if (entity_table[f].kind == Entity::Kind::Function &&
        contains_placeholder(
            type_table[entity_table[f].type.unqualified()].operand))
        deduce_member_body_now(f);
    if (!entity_table[f].nonstatic_member) {
        EntityIndex callee;
        if (explicit_object_pending && entity_table[f].explicit_object)
            callee = f;
        ScopedValue<EntityIndex> callee_scope(explicit_object_callee, callee);
        return static_member_call(n, f, object, arguments, early, m, through);
    }
    if (!object && !current_class() && !defining_class)
        /* [expr.prim.id]/2: "An id-expression that denotes a non-static
           data member or non-static member function of a class can only
           be used: as part of a class member access [...], or to form a
           pointer to member [...]" (X::f(a) outside any class) */
        return ill_formed(n,
                          "an id-expression that denotes a non-static member "
                          "function can only be used as part of a class "
                          "member access or to form a pointer to member",
                          "expr.prim.id");
    if (!object)
        /* [class.mfct.non-static]/3: a non-static member function named
           where no object is (a static member's context, a default
           argument): ill-formed, not analysed */
        return ill_formed(
            n, "a non-static member function template called with no object",
            "class.mfct.non-static");
    return bound_member_call(n, f, object.value(), arguments, early, m,
                             through);
}

/*
 * [expr.call]/1 and [expr.ref]/1: a static member function f called,
 * through an object expression "evaluated" and then discarded
 * ([over.match.funcs]/4), or by name alone: a comma's left operand.
 */
AnalysisResult
SemanticAnalysis::static_member_call(SyntaxRef n, EntityIndex f,
                                     Optional<const ExpressionMeaning &> object,
                                     const OwnedArray<SyntaxElement> &arguments,
                                     OwnedArray<ExpressionMeaning> &early,
                                     ExpressionMeaning &m, EntityIndex through)
{
    TokenIndex at = n.first_token();
    EntityIndex object_class = 0;
    if (object)
        object_class = type_table[object.value().type.unqualified()].entity;
    EntityIndex named_in = object_class;
    if (through)
        named_in = through;
    if (!accessible(f, named_in))
    /* [class.access]/4: "access control is applied to the function
           selected by overload resolution" */
    {
        VTRY(denied,
             access_error(n,
                          "a private or protected member's name can be used "
                          "only by members and friends of the class in which "
                          "it is declared",
                          "class.access"));
    }
    if (object && object.value().category == ValueCategory::Prvalue &&
        entity_table[object_class].details().destructor)
        /* the temporary's destruction ([class.temporary]/4) */
        return not_supported_because(
            n, "class.temporary",
            "a static member call on a temporary that has a destructor");
    VTRY(r, deleted_use(at, f));
    const Entity x = entity_table[f];
    ExpressionMeaning callee;
    callee.type = x.type;
    callee.category = ValueCategory::Lvalue;
    callee.evaluation = Constness::Constant;
    callee.entity = f;
    callee.node =
        expression_node(SemanticNode::Kind::Entity, callee, at, f.index());
    if (object)
        callee.node = expression_node(SemanticNode::Kind::Comma, callee, at,
                                      object.value().node, callee.node);
    return call_with(n, callee, entity_table[f].type, {}, 0, arguments, early,
                     m);
}

/* whether an expression may name *this here: the function's own this, a
   lambda's enclosing function's */
bool SemanticAnalysis::has_this_object()
{
    if (Optional<LambdaContext &> l = current_lambda()) {
        if (!l->enclosing_this.unqualified())
            return false;
        if (l->default_capture != CaptureDefault::None)
            return true;
        for (size_t i = l->first_capture; i < lambda_captures.size(); i++)
            if (!lambda_captures[i].variable &&
                !lambda_captures[i].init_capture)
                return true;
        return false;
    }
    return function_state.this_entity != 0 || in_declarator_with_this();
}

/* member function f called on object (of its class or a class derived
   from it) with the arguments: [expr.call]/2's class member access */
AnalysisResult
SemanticAnalysis::bound_member_call(SyntaxRef n, EntityIndex f,
                                    const ExpressionMeaning &object,
                                    const OwnedArray<SyntaxElement> &arguments,
                                    OwnedArray<ExpressionMeaning> &early,
                                    ExpressionMeaning &m, EntityIndex through)
{
    TokenIndex at = n.first_token();
    ExpressionMeaning e = object;
    EntityIndex object_class = type_table[e.type.unqualified()].entity;
    const Entity x = entity_table[f];
    EntityIndex named_in = object_class;
    if (through)
        named_in = through;
    /* [class.protected]: a protected member named through a base class
       (I::f, naming class I) is used on an object of the using class's
       type: the object's class is the one the access is checked for */
    if (!accessible(f, named_in) && !(through && accessible(f, object_class)))
    /* [class.access]/4: "access control is applied to the function
           selected by overload resolution" */
    {
        VTRY(denied,
             access_error(n,
                          "a private or protected member's name can be used "
                          "only by members and friends of the class in which "
                          "it is declared",
                          "class.access"));
    }
    if (x.enclosing != object_class) {
        /* [class.access.base]/6: the object converts to the naming class;
           access to the member through it was checked above (a public
           using-declaration of a private base's member template,
           googletest's FlatTuple::Get) */
        Access using_access = Access::Public;
        bool by_using =
            entity_table.bound_by_using_access(named_in, x.name, using_access);
        /* the using-declaration may be in a class between the object's and
           the member's (a public one of ilist's private simple_ilist, from
           a class derived from ilist): the object converts to that class
           by public bases, [namespace.udecl]/19 */
        OwnedArray<EntityIndex> pending_classes;
        pending_classes.append(named_in);
        for (size_t k = 0; k < pending_classes.size() && !by_using; k++) {
            const Entity &w = entity_table[pending_classes[k]];
            if (pending_classes[k] != named_in)
                by_using = entity_table.bound_by_using_access(
                    pending_classes[k], x.name, using_access);
            for (uint32_t i = 0; i < w.details().base_count && !by_using; i++) {
                EntityIndex b = class_bases[w.details().first_base + i];
                if (entity_table[b].access == Access::Public)
                    pending_classes.append(
                        type_table[entity_table[b].type.unqualified()].entity);
            }
        }
        VTRY(r, to_base(at, x.enclosing, e, !by_using, true));
    }
    if (aggregate_prvalue(e) &&
        (!at_block_scope() || entity_table[x.enclosing].details().destructor ||
         x.enclosing != object_class))
        return not_supported_because(
            n, "class.temporary",
            "a member call on an aggregate temporary in this context");
    VTRY(r, deleted_use(at, f));
    ExpressionMeaning callee;
    callee.type = x.type;
    callee.category = ValueCategory::Lvalue;
    callee.evaluation = Constness::Constant;
    callee.entity = f;
    ExpressionMeaning address;
    address.type = QualifiedType::make(type_table.pointer_to(e.type), cv_none);
    address.category = ValueCategory::Prvalue;
    address.evaluation = Constness::NotConstant;
    address.node =
        expression_node(SemanticNode::Kind::Address, address, at, e.node);
    return call_with(n, callee, x.type, address.node, f, arguments, early, m);
}

} // namespace cplusplus
