/*
 * new-expression.cpp: [expr.new] New.
 *
 *     new-expression:
 *         ::_opt new new-placement_opt new-type-id new-initializer_opt
 *         ::_opt new new-placement_opt ( type-id ) new-initializer_opt
 *
 *     new-placement:
 *         ( expression-list )
 *
 *     new-initializer:
 *         ( expression-list_opt )
 *         braced-init-list
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"

namespace cplusplus
{

/*
 *     new-type-id:
 *         type-specifier-seq new-declarator_opt
 *
 * The ptr-operators apply as a declarator's do ([dcl.ptr]); a
 * noptr-new-declarator of one bound makes the allocated object an array
 * ([expr.new]/6), its bound the expression returned.  More bounds, an
 * omitted one and attributes are not analysed.
 */
AnalysisResult SemanticAnalysis::new_type_id(NewTypeId n, QualifiedType &type,
                                             SyntaxElement &bound)
{
    if (!n.type_specifier_seq() || n.size() > 2)
        return not_supported_because(
            n, "expr.new",
            "a new type-id with no type-specifier-seq or with extra parts");
    Specified s;
    VTRY(r, decl_specifier_seq(n.type_specifier_seq(), s, false));
    if (!s.has_type)
        return not_supported_because(
            n, "expr.new", "a new type-id whose specifiers name no type");
    type = s.type;
    if (n.size() == 1)
        return AnalysisResult::WellFormed;
    SyntaxElement d = n.new_declarator();
    for (;;) {
        if (d.is(SyntaxKind::NoptrNewDeclarator)) {
            /* [expr.new]/6: the bounds after the first are constant
               expressions; the allocated type is the array of them, the
               last the innermost (new T[n][2][3] allocates n of T[2][3]) */
            /* ([dcl.array]/1: an attribute-specifier-seq after a bound
               appertains to the array type; one without effect is left
               out) */
            OwnedArray<SyntaxElement> written;
            listed_elements(d, written);
            OwnedArray<SyntaxElement> bound_expressions;
            for (SyntaxElement piece : written) {
                if (piece.is(PreprocessingOpOrPunc::LeftBracket) ||
                    piece.is(PreprocessingOpOrPunc::RightBracket))
                    continue;
                if (piece.is(SyntaxKind::AttributeSpecifierSeq,
                             SyntaxKind::AttributeSpecifier)) {
                    if (!attributes_without_effect(piece))
                        return not_supported_because(
                            d, "expr.new",
                            "an array new-declarator with attributes after a "
                            "bound");
                    continue;
                }
                bound_expressions.append(piece);
            }
            if (bound_expressions.empty()) {
                /* the new-expression decides, with its initializer */
                new_bound_omitted = true;
                return AnalysisResult::WellFormed;
            }
            for (size_t k = bound_expressions.size() - 1; k >= 1; k--) {
                VTRY_SET(r, array(d, bound_expressions[k], type));
            }
            bound = bound_expressions[0];
            return AnalysisResult::WellFormed;
        }
        if (!d.is(SyntaxKind::NewDeclarator))
            return not_supported_because(
                n, "expr.new",
                "a new type-id followed by something not a new-declarator");
        auto declarator = d;
        if (!declarator.size() || declarator.size() > 2 ||
            !first_element(declarator.elements()).is(SyntaxKind::PtrOperator))
            return not_supported_because(
                d, "expr.new",
                "a new-declarator that does not start with a ptr-operator");
        DeclaratorMeaning ignored;
        r = pointer_operator(first_element(declarator.elements()), type,
                             ignored);
        if (r != AnalysisResult::WellFormed || declarator.size() == 1)
            return r;
        d = first_element(declarator.elements(1));
    }
}

/*
 * [expr.new]/1, /5: new (T[e]...), a type-id in parentheses that is an
 * array type: its first bound counted at run time as new T[e]'s, the same
 * allocation ([impl.clang] a bound that is not constant is allowed with
 * "when type is in parentheses, array cannot have dynamic size").  Whether
 * the type-id n is of that form (its specifiers and the bounds after the
 * first then in type, the first in bound, the outcome in r).
 */
bool SemanticAnalysis::parenthesized_array_type_id(SyntaxElement n,
                                                   QualifiedType &type,
                                                   SyntaxElement &bound,
                                                   AnalysisResult &r)
{
    OwnedArray<SyntaxElement> parts;
    listed_elements(n, parts);
    if (parts.size() != 2 || !parts[0].is(SyntaxKind::TypeSpecifierSeq) ||
        !parts[1].is(SyntaxKind::NoptrAbstractDeclarator))
        return false;
    OwnedArray<SyntaxElement> written;
    listed_elements(parts[1], written);
    if (written.size() < 3 || written.size() % 3 != 0)
        return false;
    for (size_t k = 0; k < written.size(); k += 3)
        if (!written[k].is(PreprocessingOpOrPunc::LeftBracket) ||
            !written[k + 2].is(PreprocessingOpOrPunc::RightBracket))
            return false;
    Specified s;
    r = decl_specifier_seq(parts[0], s, false);
    if (r != AnalysisResult::WellFormed)
        return true;
    if (!s.has_type) {
        r = not_supported_because(
            n, "expr.new", "a new type-id whose specifiers name no type");
        return true;
    }
    type = s.type;
    for (size_t k = written.size() - 2; k >= 4; k -= 3) {
        r = array(parts[1], written[k], type);
        if (r != AnalysisResult::WellFormed)
            return true;
    }
    bound = written[1];
    return true;
}

AnalysisResult SemanticAnalysis::allocation_functions(
    SyntaxRef n, AllocationFunction kind, EntityIndex c,
    OwnedArray<EntityIndex> &set, bool &in_class, bool class_complete,
    Optional<EntityIndex &> templates)
{
    implicit_allocation_functions();
    uint32_t name = allocation_function_name(kind);
    in_class = false;
    require_complete(c);
    if (c && !class_complete && !entity_table[c].details().size &&
        allocation_names_spelled() != allocation_declarations_analysed)
        /* Before its layout, the class may declare one analysis has not
           followed. A class with a size has had its members and bases
           analysed, including in a complete-class context. */
        return not_supported_because(
            n, "class.free",
            "an allocation function lookup in a class not yet fully analysed");
    if (c) {
        LookupResult found = lookup_qualified(c, name, LookupFilter::Any);
        if (templates && found.unknown && !found.ambiguous && !found.entity &&
            member_function_template_of(found.unknown_entity)) {
            /* only member function templates of the name: [class.free]/1,
               candidates by deduction ([expr.new]/21) */
            templates.value() = found.unknown_entity;
            in_class = true;
            return AnalysisResult::WellFormed;
        }
        /* [class.member.lookup]/6: the name found in base subobjects of
           different types is ambiguous, the program ill-formed */
        if (found.ambiguous && !found.unknown)
            return ill_formed(n,
                              "the allocation or deallocation function's "
                              "name is ambiguous in the class",
                              "class.member.lookup");
        if (found.ambiguous || found.unknown)
            return not_supported_because(
                n, "class.free",
                "an ambiguous or unknown member allocation function name");
        if (found.entity) {
            if (entity_table[found.entity].kind != Entity::Kind::Function)
                return not_supported_because(
                    n, "class.free",
                    "a member allocation function name that is not a function");
            if (entity_table[found.entity].details().member_templates) {
                /* [class.free]/1: its member function templates are
                   candidates too ([expr.new]/21), by deduction from the
                   arguments of the new-expression; not for a delete, where
                   a template is never a usual deallocation function
                   ([basic.stc.dynamic.deallocation]/3) */
                if (templates)
                    templates.value() = member_templates_of(found.entity);
            }
            overload_set(found.entity, set);
            /* [impl.clang] one whose declaration was in error takes no
               part: when none is left, the global ones are looked up */
            size_t kept = 0;
            for (size_t i = 0; i < set.size(); i++)
                if (!entity_table[set[i]].invalid_allocation)
                    set[kept++] = set[i];
            bool dropped = kept != set.size();
            set.resize(kept);
            if (kept || !dropped || (templates && templates.value())) {
                in_class = true;
                return AnalysisResult::WellFormed;
            }
        }
    }
    LookupResult found = lookup_in_namespace(nullptr, name, LookupFilter::Any);
    /* [basic.stc.dynamic.allocation]/1, [temp.over]/1: global allocation
       function templates (LLVM's operator new(size_t,
       BumpPtrAllocatorImpl<...> &)) beside the functions of the name: the
       functions are the set, the templates' specializations deduced from
       the arguments candidates too; a lookup that takes no templates (a
       deallocation's) has the functions alone */
    if (found.unknown && !found.ambiguous &&
        function_template_of(found.unknown_entity)) {
        inline_set_functions(found.unknown_entity, set);
        if (templates)
            templates.value() = found.unknown_entity;
        if (set.empty() && !templates)
            return not_supported_because(
                n, "basic.stc.dynamic",
                "only global allocation function templates of the name");
        return AnalysisResult::WellFormed;
    }
    if (found.ambiguous || found.unknown || !found.entity ||
        entity_table[found.entity].kind != Entity::Kind::Function)
        return not_supported_because(
            n, "basic.stc.dynamic",
            "no usable global allocation or deallocation function found");
    overload_set(found.entity, set);
    return AnalysisResult::WellFormed;
}

/*
 * [expr.new]/28: "A declaration of a placement deallocation function
 * matches the declaration of a placement allocation function if it has the
 * same number of parameters and, after parameter transformations
 * ([dcl.fct]), all parameter types except the first are identical.  If the
 * lookup finds a single matching deallocation function, that function will
 * be called; otherwise, no deallocation function will be called."  The
 * function found is odr-used ([basic.def.odr]/8), so a deleted one makes
 * the new-expression ill-formed ([dcl.fct.def.delete]/2).  A function
 * template's specialization matches when deduced from the placement
 * arguments with the allocation's parameter types.
 */
AnalysisResult SemanticAnalysis::placement_deallocation(
    SyntaxRef n, EntityIndex allocation,
    CheckedSpan<const ExpressionMeaning> placement, EntityIndex scope,
    bool array, EntityIndex &matched)
{
    matched = EntityIndex();
    AllocationFunction kind = AllocationFunction::Delete;
    if (array)
        kind = AllocationFunction::DeleteArray;
    OwnedArray<EntityIndex> set;
    bool in_class = false;
    EntityIndex templates;
    VTRY(r,
         allocation_functions(n, kind, scope, set, in_class, true, templates));
    TypeIndex wanted = entity_table[allocation].type.unqualified();
    auto matches = [&](QualifiedType t) {
        const struct Type &f = type_table[t.unqualified()];
        const struct Type &a = type_table[wanted];
        if (f.kind != Type::Kind::Function || f.variadic != a.variadic ||
            f.parameter_count != a.parameter_count)
            return false;
        CheckedSpan<const QualifiedType> fp =
            type_table.parameters(t.unqualified());
        CheckedSpan<const QualifiedType> ap = type_table.parameters(wanted);
        for (uint32_t i = 1; i < f.parameter_count; i++)
            if (!(fp[i] == ap[i]))
                return false;
        return true;
    };
    OwnedArray<EntityIndex> found;
    for (EntityIndex f : set)
        if (matches(entity_table[f].type))
            found.append(f);
    bool deleted_template = false;
    TemplateRef chosen_template;
    uint32_t chosen_arguments = 0;
    if (templates) {
        OwnedArray<ExpressionMeaning> arguments;
        ExpressionMeaning pointer;
        pointer.type = QualifiedType::make(
            type_table.pointer_to(QualifiedType::make(
                type_table.fundamental(FundamentalType::Void), cv_none)),
            cv_none);
        pointer.category = ValueCategory::Prvalue;
        pointer.evaluation = Constness::NotConstant;
        pointer.node =
            expression_node(SemanticNode::Kind::Zero, pointer, n.first_token());
        arguments.append(pointer);
        /* deduced against the allocation function's parameter types
           (clang: operator delete(void *, T, T) for operator new(size_t,
           double, double) called with new (0, 0)), not the placement
           arguments' */
        CheckedSpan<const QualifiedType> allocation_parameters =
            type_table.parameters(wanted);
        for (uint32_t i = 1; i < allocation_parameters.size(); i++) {
            ExpressionMeaning e;
            e.type = allocation_parameters[i];
            e.category = ValueCategory::Lvalue;
            /* ([expr.type]/1: an expression of reference type is of the
               type referred to) */
            const struct Type &t = type_table[e.type.unqualified()];
            if (t.kind == Type::Kind::LvalueReference ||
                t.kind == Type::Kind::RvalueReference)
                e.type = t.operand;
            if (t.kind == Type::Kind::RvalueReference)
                e.category = ValueCategory::Xvalue;
            e.evaluation = Constness::NotConstant;
            e.node =
                expression_node(SemanticNode::Kind::Zero, e, n.first_token());
            arguments.append(e);
        }
        OwnedArray<OverloadCandidate> candidates;
        OwnedArray<uint32_t> first_arguments;
        OwnedArray<TemplateArgument> all;
        if (in_class)
            VTRY_SET(r, member_template_candidates(
                            n, templates, false,
                            {arguments.data(), arguments.size()}, candidates,
                            first_arguments, all));
        else {
            OwnedArray<TemplateRef> group;
            function_template_overloads(templates, group);
            VTRY_SET(r, template_candidates(
                            n, group, {arguments.data(), arguments.size()},
                            candidates, first_arguments, all));
        }
        for (size_t i = 0; i < candidates.size(); i++) {
            const OverloadCandidate &k = candidates[i];
            if (!k.template_index || !matches(k.type))
                continue;
            found.append(k.function);
            chosen_template = k.template_index;
            chosen_arguments = first_arguments[i];
            const FunctionTemplate &ft = function_templates[k.template_index];
            if (ft.definition && deleted_body(ft.definition.back()))
                deleted_template = true;
        }
        if (found.size() == 1 && chosen_template && !deleted_template) {
            /* [temp.inst]/4: the specialization odr-used is instantiated,
               and an error in its definition is the program's */
            const FunctionTemplate ft = function_templates[chosen_template];
            EntityIndex specialization;
            VTRY_SET(r, instantiate(n, ft.entity, &all[chosen_arguments],
                                    ft.parameter_count, specialization));
            matched = specialization;
            return r;
        }
    }
    if (found.size() != 1)
        return AnalysisResult::WellFormed;
    if (entity_table[found[0]].deleted || deleted_template)
        return ill_formed(n,
                          "the placement deallocation function that matches "
                          "the allocation function is a deleted function",
                          "expr.new");
    matched = found[0];
    return AnalysisResult::WellFormed;
}

SemanticIndex
SemanticAnalysis::placement_argument_saved(SemanticIndex node) const
{
    if (semantics[node].kind == SemanticNode::Kind::BindReference &&
        semantics[node].as<SemanticNode::Kind::BindReference>().operand())
        return semantics[node]
            .as<SemanticNode::Kind::BindReference>()
            .operand();
    return node;
}

AnalysisResult SemanticAnalysis::deleted_default_construction(SyntaxRef n,
                                                              EntityIndex c)
{
    /* C++03 has no deleted functions: the implicit default constructor's
       definition is ill-formed there, reported at the class */
    /* ([impl.clang] C++03: no constructor matches, an error here) */
    if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
        !cxx03_ill_formed_default(c))
        return not_supported_because(
            n, "class.default.ctor",
            "a deleted default constructor before C++11");
    return ill_formed(n,
                      "new calls the default constructor, which is defined as "
                      "deleted",
                      "dcl.fct.def.delete");
}

/*
 * [expr.new]/1: "The new-expression attempts to create an object of the
 * type-id ([dcl.name]) or new-type-id to which it is applied.  The type of
 * that object is the allocated type.  This type shall be a complete object
 * type, but not an abstract class type or array thereof".  /22: "If the
 * new-initializer is omitted, the object is default-initialized ...
 * Otherwise, the new-initializer is interpreted according to the
 * initialization rules of [dcl.init] for direct-initialization."
 *
 * Not analysed: a placeholder type (/2), an array with a new-initializer,
 * new-extended alignment (/18).
 */
AnalysisResult SemanticAnalysis::new_expression(NewExpression n,
                                                ExpressionMeaning &m)
{
    TokenIndex at = n.first_token();
    uint32_t count = n.size();
    uint32_t i = 0;
    /* the parts, read by a cursor: which are there varies */
    OwnedArray<SyntaxElement> part;
    listed_elements(n, part);
    /* [expr.new]/11: "If the new-expression begins with a unary ::
       operator, the allocation function's name is looked up in the global
       scope." */
    bool global = false;
    if (i < count && part[i].is(PreprocessingOpOrPunc::ColonColon)) {
        global = true;
        i++;
    }
    i++; /* new */
    SyntaxElement placement{};
    if (i < count && part[i].is(SyntaxKind::NewPlacement))
        placement = part[i++];
    QualifiedType type;
    SyntaxElement bound{};
    AnalysisResult r = AnalysisResult::WellFormed;
    /* [dcl.spec.auto]/2: a placeholder type "in the type-specifier-seq of
       the new-type-id or type-id of a new-expression": deduced from the
       new-initializer below */
    placeholder_allowed = true;
    new_bound_omitted = false;
    if (i < count && part[i].is(SyntaxKind::NewTypeId)) {
        r = new_type_id(part[i++], type, bound);
    } else if (i + 2 < count && part[i + 1].is(SyntaxKind::TypeId) &&
               parenthesized_array_type_id(part[i + 1], type, bound, r)) {
        i += 3;
    } else if (i + 2 < count && part[i + 1].is(SyntaxKind::TypeId)) {
        placeholder_allowed = true;
        r = type_id(part[i + 1]).into(type);
        i += 3;
    } else {
        return not_supported_because(
            n, "expr.new", "a new-expression with no recognised form of type");
    }
    if (r != AnalysisResult::WellFormed)
        return r;
    const bool omitted_bound = new_bound_omitted;
    new_bound_omitted = false;
    SyntaxElement init{};
    if (i < count)
        init = part[i++];
    /* [expr.new]/6: an omitted bound needs a braced new-initializer, which
       gives it (C++14; [impl.clang] a warning before) */
    uint64_t omitted_count = 0;
    if (omitted_bound) {
        if (!init)
            return ill_formed(n,
                              "array size must be specified in new "
                              "expression with no initializer",
                              "expr.new");
        if (!init.is(SyntaxKind::BracedInitList) || init.size() != 3 ||
            !first_element(init.elements(1)).is(SyntaxKind::InitializerList))
            return not_supported_because(
                n, "expr.new", "an array new-declarator with no bound");
        OwnedArray<SyntaxElement> clauses;
        listed_elements(first_element(init.elements(1)), clauses);
        for (SyntaxElement clause : clauses) {
            if (clause.is(SyntaxKind::BracedInitList) ||
                clause.is(SyntaxKind::InitializerList))
                return not_supported_because(
                    n, "expr.new",
                    "an array new-declarator with no bound, and braces "
                    "among its elements");
            omitted_count++;
        }
        for (TokenIndex t = init.first_token(); t < init.end_token(); t++)
            if (is_operator(tokens[t], PreprocessingOpOrPunc::Ellipsis))
                return not_supported_because(
                    n, "expr.new",
                    "an array new-declarator with no bound, and a pack "
                    "expansion among its elements");
        const Type::Kind element_kind = type_table[type.unqualified()].kind;
        if (!omitted_count || (element_kind != Type::Kind::Fundamental &&
                               element_kind != Type::Kind::Pointer &&
                               element_kind != Type::Kind::Enumeration))
            return not_supported_because(
                n, "expr.new",
                "an array new-declarator with no bound, of other than "
                "scalar elements");
    }
    if (i < count)
        return not_supported_because(
            n, "expr.new", "a new-expression with parts after its initializer");
    if (EntityIndex named = placeholder_class_template(type)) {
        /* [dcl.type.class.deduct]/2: "A placeholder for a deduced class type
           can also be used in the type-specifier-seq in the new-type-id or
           type-id of a new-expression": the guides decide, from the
           new-initializer ([over.match.class.deduct]) */
        TemplateRef ct = class_template_for_deduction(named);
        if (ct && !function_templates[ct].is_alias && !bound && init &&
            !init.is_token()) {
            EntityIndex deduced_c{};
            VTRY(dr, deduced_class(init, ct, deduced_c));
            if (deduced_c)
                type = add_cv(entity_table[deduced_c].type, type.cv());
        }
    }
    if (contains_placeholder(type)) {
        /* [dcl.type.auto.deduct]/2: "for a new-expression with a type that
           contains a placeholder type, T is the declared type of the
           new-expression and E is the new-initializer's single
           assignment-expression" ([dcl.spec.auto]/4: the initializer shall
           be one); no initializer, or an array: not analysed */
        SyntaxElement clause;
        InitForm form = InitForm::Copy;
        if (bound || !init || init.is_token() ||
            !initializer_form(init, clause, form) || !is_direct(form))
            return not_supported_because(n, "dcl.type.auto.deduct",
                                         "a new with a placeholder type not "
                                         "direct-initialized, or of an array");
        ExpressionMeaning deduced_from;
        VTRY(dr, expression(clause, deduced_from));
        QualifiedType deduced, replacement;
        VTRY_SET(dr,
                 deduce_placeholder(n, type, deduced_from, names_entity(clause),
                                    deduced, replacement));
        type = deduced;
    }
    /* [expr.new]/6: an array: "the new-expression yields a pointer to the
       initial element (if any) of the array"; a type-id of array type is
       one too */
    bool array = static_cast<bool>(bound);
    uint64_t known_count = 0;
    if (omitted_count) {
        array = true;
        known_count = omitted_count;
    }
    if (!array && type_table[type.unqualified()].kind == Type::Kind::Array) {
        const struct Type &a = type_table[type.unqualified()];
        if (!a.bound_known)
            /* /8: the bound from the new-initializer */
            return not_supported_because(
                n, "expr.new", "a new of an array type of unknown bound");
        array = true;
        known_count = a.bound;
        type = a.operand;
    }
    /* [temp.inst]/2: a specialization named only is defined here (before
       the reference into type_table: completing may grow it) */
    require_complete(type);
    const struct Type &allocated = type_table[type.unqualified()];
    bool object_type = allocated.kind != Type::Kind::LvalueReference &&
                       allocated.kind != Type::Kind::RvalueReference &&
                       allocated.kind != Type::Kind::Function &&
                       !(allocated.kind == Type::Kind::Fundamental &&
                         allocated.fundamental == FundamentalType::Void);
    if (!object_type)
        return ill_formed(n,
                          "the allocated type shall be a complete object type",
                          "expr.new");
    if (allocated.kind == Type::Kind::Array) {
        /* [expr.new]/6: a multidimensional array new (e.g. new Uint32By256[4])
           with a known inner bound, scalar element type, and no initializer
           needs only the byte allocation. */
        QualifiedType inner = type;
        bool bounded_scalar = i >= count;
        while (bounded_scalar &&
               type_table[inner.unqualified()].kind == Type::Kind::Array) {
            const struct Type &a = type_table[inner.unqualified()];
            if (!a.bound_known)
                bounded_scalar = false;
            inner = a.operand;
        }
        if (bounded_scalar) {
            Type::Kind ik = type_table[inner.unqualified()].kind;
            bounded_scalar = ik == Type::Kind::Fundamental ||
                             ik == Type::Kind::Pointer ||
                             ik == Type::Kind::Enumeration;
            /* (a class whose default constructor is trivial: default-
               initialized, its elements are left as they are, [dcl.init]/7) */
            if (ik == Type::Kind::ClassType) {
                bool known = true;
                bounded_scalar =
                    trivial_default_constructor(
                        type_table[inner.unqualified()].entity, known) &&
                    known;
            }
        }
        if (!bounded_scalar)
            return not_supported_because(
                n, "expr.new", "a new whose allocated type is still an array");
    }
    EntityIndex c = nullptr;
    if (allocated.kind == Type::Kind::ClassType) {
        c = allocated.entity;
        if (entity_table[c].kind != Entity::Kind::ClassType)
            return not_supported_because(
                n, "class.pre",
                "a new of a class type whose entity is not a class");
    }
    uint64_t size = size_of_type(type);
    if (!size && !no_bytes_type(type))
        return ill_formed(n,
                          "the allocated type shall be a complete object type",
                          "expr.new");
    /* [basic.align]/3: "A type having an extended alignment requirement
       is an over-aligned type", new-extended above
       __STDCPP_DEFAULT_NEW_ALIGNMENT__ (16) */
    uint64_t alignment = alignment_of_type(type);
    bool over_aligned = alignment > 16;
    QualifiedType align_type;
    bool with_alignment = false;
    if (over_aligned &&
        tokens.files.behavior.has(LanguageFeature::AlignedAllocation)) {
        /* /19: "If the allocated type has new-extended alignment, the
           alignment is passed as std::align_val_t" */
        if (!align_val_type(align_type))
            return not_supported_because(
                n, "expr.new",
                "an over-aligned new without std::align_val_t declared");
        with_alignment = true;
    }
    QualifiedType size_type = QualifiedType::make(
        type_table.fundamental(size_fundamental_type()), cv_none);
    ExpressionMeaning requested;
    /* an array of a class with a constructor or destructor: each element
       initialized ([expr.new]/22), and, with a cookie (array_cookie), the
       element count stored before the elements for delete[]
       ([abi:array-cookies]: it "is stored immediately before the first
       element", the allocation /15's "array allocation overhead") */
    uint64_t cookie = 0;
    ExpressionMeaning element_count;
    /* new T[n]() and new T[n]{}: each element value-initialized
       ([dcl.init]/11; [dcl.init.aggr] for an empty list's elements) */
    bool value_initialized = false;
    /* new T[n]{a, b}: the array list-initialized ([dcl.init.aggr]), n a
       constant */
    bool listed_array = false;
    uint64_t listed_bound = 0;
    if (array) {
        if (init) {
            if (init.is(SyntaxKind::BracedInitList))
                value_initialized = init.size() == 2;
            else if (init.is(SyntaxKind::NewInitializer))
                value_initialized = init.size() == 2;
            /* (a type-id of array type: not yet) */
            listed_array =
                !value_initialized && init.is(SyntaxKind::BracedInitList);
            /* [expr.new]/(C++17 18): before C++20's parenthesized
               aggregate initialization, an array new's new-initializer is
               () or a braced-init-list ([impl.clang] "array 'new' cannot
               have initialization arguments") */
            if (!value_initialized && !listed_array &&
                init.is(SyntaxKind::NewInitializer) &&
                !tokens.files.behavior.has(
                    LanguageFeature::ParenthesizedAggregateInitialization))
                return ill_formed(init,
                                  "an array new's new-initializer shall be "
                                  "() or a braced-init-list",
                                  "expr.new");
            /* (new A() of an array type-id A: its known count) */
            if ((!value_initialized && !listed_array) ||
                (listed_array && !bound && !omitted_count))
                return not_supported_because(
                    n, "expr.new",
                    "an array new with an initializer other than () or {}");
        }
        /* the class's operator delete[], [impl.clang] as clang looks it up,
           ::new or not */
        VTRY_SET(r, array_cookie(n, c, type, false, cookie));
        if (value_initialized && c) {
            /* [class.free]: an ambiguous operator delete[] of the class is
               found here too (the lookup refuses it) */
            OwnedArray<EntityIndex> deallocations;
            bool in_class_delete = false;
            VTRY_SET(r,
                     allocation_functions(n, AllocationFunction::DeleteArray, c,
                                          deallocations, in_class_delete));
        }
    }
    /* [expr.new]/(array of class type): the destructor is potentially
       invoked for the elements ([class.dtor]/16, [dcl.fct.def.delete]/2): a
       deleted one is ill-formed (as clang; C++98 has no deleted
       destructors) [impl.clang] */
    if (array && c &&
        tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
        destructor_deleted(c))
        return ill_formed(n,
                          "a program that refers to a deleted function "
                          "implicitly or explicitly is ill-formed: the "
                          "destructor of the elements is deleted",
                          "class.dtor");
    bool elements = value_initialized || listed_array ||
                    (array && c &&
                     (entity_table[c].details().first_constructor ||
                      destroys(c) || cookie));
    if (array && bound) {
        /* [expr.new]/9: "If the expression in a noptr-new-declarator is
           present, it is implicitly converted to std::size_t." */
        ExpressionMeaning b;
        VTRY_SET(r, expression(bound, b));
        /* C++11 [expr.new]/6: a bound of class type with a single
           non-explicit conversion function to an integral or enumeration
           type is converted by it (from C++14 it is converted to
           std::size_t by overload resolution: not here); before C++11
           [impl.clang] an extension ("implicit conversion from array size
           expression ... is a C++11 extension") */
        if (type_table[b.type.unqualified()].kind == Type::Kind::ClassType &&
            tokens.files.behavior.edition < StandardEdition::Cplusplus14) {
            if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences))
                VTRY_SET(r, recoverable_extension_used(
                                DiagnosticId::SemaArraySizeConversion,
                                first_token(bound)));
            /* (the bound as written: a const object calls a const
               conversion function) */
            VTRY_SET(r, switch_class_condition(bound, b, true));
        }
        VTRY_SET(r, operand_value(n, b));
        const struct Type &bt = type_table[b.type.unqualified()];
        bool integral = (bt.kind == Type::Kind::Fundamental &&
                         fundamental_type_is_integral(bt.fundamental)) ||
                        bt.kind == Type::Kind::Enumeration;
        if (!integral)
            /* a class's conversion function; a floating value, which clang
               refuses */
            return not_supported_because(n, "expr.new",
                                         "an array new bound that is not of "
                                         "integral or enumeration type");
        if (listed_array) {
            if (b.evaluation != Constness::Constant || !b.value)
                return not_supported_because(
                    n, "expr.new",
                    "an array new with a braced list and a bound that is not "
                    "a positive constant");
            listed_bound = b.value;
        }
        bool negative = false;
        if (b.evaluation == Constness::Constant &&
            bt.kind == Type::Kind::Fundamental &&
            fundamental_type_is_signed(tokens.files.behavior, bt.fundamental) &&
            static_cast<int64_t>(b.value) < 0)
            negative = true;
        VTRY_SET(r, implicit_conversion(n, b, size_type, false));
        if (b.evaluation == Constness::Constant) {
            /* "The expression is erroneous if: the expression is of
               non-class type and its value before converting to std::size_t
               is less than zero; ... its value is such that the size of the
               allocated object would exceed the implementation-defined
               limit ... if the expression is a core constant expression,
               the program is ill-formed" */
            if (negative || (b.value && size > UINT64_MAX / 2 / b.value))
                return ill_formed(n,
                                  "the expression in a noptr-new-declarator "
                                  "is erroneous: negative, or the allocated "
                                  "object too large",
                                  "expr.new");
            requested = integer_constant(size_fundamental_type(),
                                         b.value * size + cookie, at);
            element_count =
                integer_constant(size_fundamental_type(), b.value, at);
        } else {
            requested.type = size_type;
            requested.category = ValueCategory::Prvalue;
            requested.evaluation = Constness::NotConstant;
            SemanticIndex counted = b.node;
            if (elements) {
                /* the count, held: the size's and the elements' */
                element_count = b;
                ExpressionMeaning held = b;
                counted =
                    expression_node(SemanticNode::Kind::ArrayCount, held, at);
            }
            const NodeOperands counts = {.d = static_cast<uint32_t>(cookie),
                                         .value = size};
            requested.node =
                expression_node(SemanticNode::Kind::ArraySize, requested, at,
                                counted, 0, 0, &counts);
        }
    } else {
        if (array && known_count && size > UINT64_MAX / 2 / known_count)
            return ill_formed(n,
                              "the expression in a noptr-new-declarator is "
                              "erroneous: the allocated object too large",
                              "expr.new");
        if (listed_array)
            listed_bound = known_count;
        if (array) {
            size *= known_count;
            element_count =
                integer_constant(size_fundamental_type(), known_count, at);
        }
        /* [expr.new]/15: "the new-expression passes the amount of space
           requested to the allocation function as the first argument of
           type std::size_t" */
        requested =
            integer_constant(size_fundamental_type(), size + cookie, at);
    }
    /* /18: "Overload resolution is performed on a function call created by
       assembling an argument list.  The first argument is the amount of
       space requested, and has type std::size_t. ... If the new-placement
       syntax is used, the initializer-clauses in its expression-list are
       the succeeding arguments." */
    OwnedArray<ExpressionMeaning> arguments;
    OwnedArray<ExpressionMeaning> placement_arguments;
    if (placement) {
        if (placement.size() != 3)
            return not_supported_because(
                placement, "expr.new",
                "a new-placement without a parenthesized expression list");
        VTRY_SET(r,
                 expression_list_meanings(first_element(placement.elements(1)),
                                          placement_arguments));
    }
    AllocationFunction kind = AllocationFunction::New;
    if (array)
        kind = AllocationFunction::NewArray;
    OwnedArray<EntityIndex> set;
    bool in_class = false;
    EntityIndex scope = c;
    if (global)
        scope = nullptr;
    EntityIndex templates = nullptr;
    VTRY_SET(r, allocation_functions(n, kind, scope, set, in_class, false,
                                     templates));
    OwnedArray<OverloadCandidate> candidates;
    OwnedArray<uint32_t> first_arguments;
    OwnedArray<TemplateArgument> all;
    size_t chosen = 0;
    bool none_viable = false;
    /* /19: with a new-extended alignment the first lookup passes
       std::align_val_t after the size; "If no matching function is found
       ... overload resolution is performed again without it" */
    for (;;) {
        arguments.clear();
        candidates.clear();
        first_arguments.clear();
        all.clear();
        arguments.append(requested);
        if (with_alignment) {
            ExpressionMeaning a;
            a.type = align_type;
            a.category = ValueCategory::Prvalue;
            a.evaluation = Constness::Constant;
            a.value = alignment;
            a.node = expression_node(SemanticNode::Kind::Constant, a, at);
            arguments.append(a);
        }
        for (const ExpressionMeaning &e : placement_arguments)
            arguments.append(e);
        for (EntityIndex f : set) {
            OverloadCandidate k;
            k.function = f;
            k.type = entity_table[f].type;
            candidates.append(k);
            first_arguments.append(0);
        }
        /* [expr.new]/21, [temp.over]/1: the specializations of the class's
           allocation function templates deduced from the arguments,
           [static] candidates without an object */
        if (templates && in_class)
            VTRY_SET(r, member_template_candidates(
                            n, templates, false,
                            {arguments.data(), arguments.size()}, candidates,
                            first_arguments, all));
        else if (templates) {
            OwnedArray<TemplateRef> group;
            function_template_overloads(templates, group);
            VTRY_SET(r, template_candidates(
                            n, group, {arguments.data(), arguments.size()},
                            candidates, first_arguments, all));
        }
        none_viable = false;
        VTRY_SET(r, best_viable_function(n, candidates, none_value, arguments,
                                         chosen, none_viable));
        if (!none_viable || !with_alignment)
            break;
        with_alignment = false;
    }
    if (none_viable) {
        if ((allocation_names_spelled(n.first_token()) !=
                 allocation_declarations_analysed &&
             allocation_names_spelled() != allocation_declarations_analysed) ||
            tokens.files.behavior.microsoft_extensions)
            /* a declaration not analysed may be the one chosen; Microsoft's
               mode falls back from operator new[] to operator new (clang) */
            return not_supported_because(n, "expr.new",
                                         "a new with no viable allocation "
                                         "function, in a case not diagnosed");
        return ill_formed(n,
                          "overload resolution fails when there is no "
                          "viable function, and the invocation is "
                          "ill-formed",
                          "over.match");
    }
    EntityIndex function = candidates[chosen].function;
    /* [ext:gnu_attributes] an unavailable allocation function (clang:
       "'operator new[]' is unavailable") */
    VTRY_SET(r, unavailable_use(n.first_token(), function));
    if (candidates[chosen].template_index) {
        /* [temp.inst]/4: the specialization chosen is referenced: its
           definition is instantiated */
        const struct FunctionTemplate ft =
            function_templates[candidates[chosen].template_index];
        VTRY_SET(r, instantiate(n, ft.entity, &all[first_arguments[chosen]],
                                ft.parameter_count, function));
    }
    /* [expr.new]/27: "If the lookup finds a usual deallocation function and
       that function, considered as a placement deallocation function, would
       have been selected as a match for the allocation function, the program
       is ill-formed."  A usual deallocation function with a parameter after
       the first is (void*, std::size_t), matching a placement allocation
       function (std::size_t, std::size_t). */
    if (in_class && placement && !entity_table[function].implicit &&
        tokens.files.behavior.edition >= StandardEdition::Cplusplus11) {
        const struct Type &at_type =
            type_table[entity_table[function].type.unqualified()];
        auto allocation_parameters =
            type_table.parameters(entity_table[function].type.unqualified());
        if (!at_type.variadic && at_type.parameter_count == 2 &&
            allocation_parameters[1] == size_type) {
            AllocationFunction free_kind = AllocationFunction::Delete;
            if (array)
                free_kind = AllocationFunction::DeleteArray;
            OwnedArray<EntityIndex> deallocations;
            bool in_class_delete = false;
            VTRY_SET(r, allocation_functions(n, free_kind, c, deallocations,
                                             in_class_delete, true));
            /* with an unsized usual deallocation function in the class, the
               (void*, std::size_t) one is the placement form (clang) */
            bool unsized_usual = false;
            for (EntityIndex f : deallocations)
                if (type_table[entity_table[f].type.unqualified()]
                        .parameter_count == 1)
                    unsized_usual = true;
            if (in_class_delete && !unsized_usual)
                for (EntityIndex f : deallocations) {
                    const struct Type &ft =
                        type_table[entity_table[f].type.unqualified()];
                    auto parameters = type_table.parameters(
                        entity_table[f].type.unqualified());
                    if (!ft.variadic && ft.parameter_count == 2 &&
                        parameters[1] == size_type)
                        return ill_formed(
                            n,
                            "a usual deallocation function that, considered "
                            "as a placement deallocation function, matches "
                            "the placement allocation function makes the "
                            "program ill-formed",
                            "expr.new");
                }
        }
    }
    bool reserved = reserved_placement(function) && !array;
    /* [abi:array-cookies]: "No cookie is required if the new operator being
       used is ::operator new[](size_t, void*)": the size requested is the
       elements' alone (clang's DeclaratorChunk::getFunction places its
       parameters in the Declarator's InlineParams) */
    if (array && cookie && reserved_placement(function)) {
        if (semantics[requested.node].kind == SemanticNode::Kind::ArraySize)
            requested.node =
                semantics.with(requested.node, [&](SemanticNode &changed) {
                    changed.edit<SemanticNode::Kind::ArraySize>().set_cookie(0);
                });
        else
            requested.node =
                semantics.with(requested.node, [&](SemanticNode &changed) {
                    changed.value -= cookie;
                });
        arguments[0].node = requested.node;
        arguments[0].value -= cookie;
        cookie = 0;
    }
    /* [expr.new]/28: the deallocation function is matched against the
       allocation function selected, not the arguments written: one whose
       later parameters all have default arguments is a placement form too
       (clang) */
    bool placement_form =
        placement ||
        (!over_aligned &&
         type_table[entity_table[function].type.unqualified()].parameter_count >
             1);
    EntityIndex placement_free;
    if (placement_form && !reserved)
        VTRY_SET(r, placement_deallocation(n, function,
                                           {placement_arguments.data(),
                                            placement_arguments.size()},
                                           scope, array, placement_free));
    ExpressionMeaning call;
    VTRY_SET(r, call_function(n, at, function, arguments, call));
    if (reserved) {
        /* [new.delete.placement]/1-/3: the reserved non-allocating form
           "Returns: ptr" and "Intentionally performs no other action",
           and "The provisions of [basic.stc.dynamic] do not apply" (no
           null result): clang makes no call, the pointer is the
           allocation */
        call.node = semantics.nodes(semantics[call.node]
                                        .as<SemanticNode::Kind::Call>()
                                        .arguments_first())[1];
    }
    /* the pointer to the object, which its initialization is of */
    m = ExpressionMeaning();
    m.type = QualifiedType::make(type_table.pointer_to(type), cv_none);
    m.category = ValueCategory::Prvalue;
    if (!array && !placement_form &&
        tokens.files.behavior.edition >= StandardEdition::Cplusplus20)
        m.evaluation = Constness::Unknown;
    else
        m.evaluation = Constness::NotConstant;
    ExpressionMeaning pointer = m;
    pointer.node = expression_node(SemanticNode::Kind::Allocated, pointer, at);
    ExpressionMeaning object;
    object.type = type;
    object.category = ValueCategory::Lvalue;
    object.evaluation = Constness::NotConstant;
    object.node = expression_node(SemanticNode::Kind::Indirection, object, at,
                                  pointer.node);
    if (!array)
        new_object_made = object.node;
    InitializedValue value;
    OwnedArray<ExpressionMeaning> none;
    if (listed_array) {
        QualifiedType whole = QualifiedType::make(
            type_table.array_of(type, listed_bound), cv_none);
        r = list_initialization(init, whole, true, value);
        if (r == AnalysisResult::WellFormed &&
            semantics[value.node].kind != SemanticNode::Kind::InitializerList)
            return not_supported_because(n, "expr.new",
                                         "an array new initialized by a "
                                         "string literal");
    } else if (!init) {
        /* [dcl.init]/7: "To default-initialize an object of type T means:
           (7.1) If T is a (possibly cv-qualified) class type, constructors
           are considered. ... (7.3) Otherwise, no initialization is
           performed."  /7: "If a program calls for the
           default-initialization of an object of a const-qualified type
           T, T shall be a const-default-constructible class type" */
        if (c && entity_table[c].kind == Entity::Kind::ClassType &&
            default_constructor_deleted(c))
            return deleted_default_construction(n, c);
        if (c && entity_table[c].details().first_constructor) {
            r = construct(n, type, none, object.node, value);
        } else {
            /* (an array is const as its elements are, new const T[n][2]) */
            QualifiedType element = type;
            while (type_table[element.unqualified()].kind == Type::Kind::Array)
                element = type_table[element.unqualified()].operand;
            if (element.cv().has(cv_const) &&
                !(c && const_default_constructible(c)))
                return ill_formed(n,
                                  "the default-initialization of an object "
                                  "of a const-qualified type needs a "
                                  "const-default-constructible class type",
                                  "dcl.init");
        }
    } else if (init.is(SyntaxKind::BracedInitList) && !value_initialized) {
        r = list_initialization(init, type, true, value);
    } else if (init.is(SyntaxKind::NewInitializer) || value_initialized) {
        /* (a lone braced-init-list is no initializer-list node) */
        bool has_list = init.size() == 3 && first_element(init.elements(1))
                                                .is(SyntaxKind::InitializerList,
                                                    SyntaxKind::BracedInitList);
        OwnedArray<ExpressionMeaning> list;
        /* [over.best.ics]/1: a braced-init-list argument of a constructor,
           converted by [over.ics.list], kept as written; as in a
           declaration's parentheses, not a lone {} (CWG1902) */
        OwnedArray<SyntaxElement> written;
        if (has_list)
            VTRY_SET(r, expression_list_meanings(
                            first_element(init.elements(1)), list, written));
        bool braced = false;
        for (const SyntaxElement &w : written)
            if (w.is(SyntaxKind::BracedInitList))
                braced = true;
        /* [dcl.init]: an aggregate's parenthesized braced-init-list, the
           copy of the prvalue it makes elided (clang's): the list
           initializes the object */
        bool listed = braced && c && list.size() == 1 && written.size() == 1 &&
                      written[0].is(SyntaxKind::BracedInitList) &&
                      written[0].end_token() > written[0].first_token() + 2 &&
                      is_aggregate(c) && !value_initialized;
        if (listed) {
            VTRY_SET(r, list_initialization(written[0], type, false, value));
        } else if (braced &&
                   (!c ||
                    (!entity_table[c].details().first_constructor &&
                     !entity_table[c].details().constructor_templates) ||
                    is_aggregate(c) ||
                    (list.size() == 1 &&
                     written[0].end_token() <= written[0].first_token() + 2 &&
                     may_be_default_constructible(c))))
            return not_supported_because(
                n, "over.match.list",
                "a braced-init-list argument of a new-initializer that is "
                "not a constructor's");
        if (listed) {
            /* initialized above */
        } else if (init.size() == 2 || (has_list && list.empty())) {
            /* [dcl.init]/11: "An object whose initializer is an empty set
               of parentheses, i.e., (), shall be value-initialized."; /8:
               (8.3) "Otherwise, the object is zero-initialized." */
            if (c && entity_table[c].details().first_constructor) {
                VTRY_SET(r, construct(n, type, none, object.node, value));
                const SemanticNode &initialization = semantics[value.node];
                if (initialization.kind != SemanticNode::Kind::Construct &&
                    initialization.kind != SemanticNode::Kind::Zero)
                    return not_supported_because(
                        n, "dcl.init",
                        "a value-initialized new whose initialization is not a "
                        "constructor call");
                /* [dcl.init]/8.2: value-initialization zeroes the object
                   before calling a non-user-provided default constructor. */
                if (initialization.kind == SemanticNode::Kind::Construct &&
                    (entity_table[initialization.entity_b()].implicit ||
                     entity_table[c].defaulted_default_constructor))
                    value.node =
                        semantics.with(value.node, [](SemanticNode &changed) {
                            changed.op = 1;
                        });
            } else if (c && (entity_table[c].details().constructor_templates ||
                             abstract_class(type))) {
                return not_supported_because(
                    n, "dcl.init",
                    "a value-initialized new of a class without a constructor");
            } else if (c && entity_table[c].kind == Entity::Kind::ClassType &&
                       default_constructor_deleted(c)) {
                /* /8.2: "the object is default-initialized" */
                return deleted_default_construction(n, c);
            } else {
                ExpressionMeaning zero;
                zero.type = QualifiedType::make(type.unqualified(), cv_none);
                zero.category = ValueCategory::Prvalue;
                zero.evaluation = Constness::Constant;
                value.node =
                    expression_node(SemanticNode::Kind::Zero, zero, at);
            }
        } else if (has_list) {
            /* [dcl.init]/17.6.2: the constructor called with the expanded
               expression-list as its arguments. */
            /* (a class whose constructors are templates only, as one
               whose implicit copy constructor is not declared:
               libc++'s __shared_ptr_emplace) */
            if (c && (entity_table[c].details().first_constructor ||
                      entity_table[c].details().constructor_templates))
                r = construct(n, type, list, object.node, value, false,
                              written);
            else if (list.size() == 1)
                r = initialize_with(n, list[0], type, InitForm::Direct)
                        .into(value);
            else if (c &&
                     tokens.files.behavior.edition >=
                         StandardEdition::Cplusplus20 &&
                     is_aggregate(c))
                r = parenthesized_aggregate_initialization(n, type, list,
                                                           value);
            else if (c)
                return not_supported_because(
                    n, "dcl.init",
                    "a braced new initializer of several clauses for a class "
                    "with no ctor");
            else
                return ill_formed(n,
                                  "if the entity being initialized does not "
                                  "have class type, the expression-list in a "
                                  "parenthesized initializer shall be a single "
                                  "expression",
                                  "dcl.init");
        } else if (init.size() == 3) {
            r = initialize_from(n, first_element(init.elements(1)), type,
                                InitForm::Direct, value);
        } else {
            return not_supported_because(
                n, "expr.new",
                "a parenthesized new initializer of an unhandled form");
        }
    } else {
        return not_supported_because(n, "expr.new",
                                     "a new initializer of an unhandled form");
    }
    if (r != AnalysisResult::WellFormed)
        return r;
    if (value.node) {
        const SemanticNode &v = semantics[value.node];
        if (v.kind == SemanticNode::Kind::Construct)
            value.node = semantics.with(value.node, [&](SemanticNode &changed) {
                changed.edit<SemanticNode::Kind::Construct>().set_object(
                    object.node);
            });
        else if (c && v.kind != SemanticNode::Kind::InitializerList &&
                 v.kind != SemanticNode::Kind::Zero &&
                 /* a call, or a conditional's operand, whose prvalue the
                    lowering builds in the allocated object */
                 v.kind != SemanticNode::Kind::Call &&
                 v.kind != SemanticNode::Kind::Conditional &&
                 !(v.kind == SemanticNode::Kind::Conversion &&
                   v.conversion() == ConversionKind::LvalueToRvalue))
            /* a prvalue of the class (a call), stored in the object it
               initializes ([dcl.init]/17.6.1); an lvalue-to-rvalue copy of
               a trivially copyable object ([dcl.init]/17.6.2, [conv.lval])
               is lowered as an assignment into the allocated object */
            return not_supported_because(n, "expr.new",
                                         "a new initializer that is neither a "
                                         "constructor call nor a plain copy");
    }
    /* /20: "If the allocation function is a non-allocating form
       ([new.delete.placement]) that returns null, the behavior is
       undefined.  Otherwise, if the allocation function returns null,
       initialization shall not be done, the deallocation function shall
       not be called, and the value of the new-expression shall be null."
       Only the implicitly declared global functions are known never to
       return null ([basic.stc.dynamic.allocation]/4) */
    /* (value: NewObject's cookie, with may_return_null in bit 63) */
    constexpr uint64_t may_return_null = uint64_t{1} << 63;
    NodeOperands operands;
    if (value.node && !entity_table[function].implicit && !reserved)
        operands.value = may_return_null;
    uint8_t form = 0;
    if (array)
        form = 1;
    if (elements) {
        if (!entity_table[function].implicit && !reserved)
            operands.value |= may_return_null;
        operands.d = element_count.node;
        operands.value |= cookie;
    }
    m.node = expression_node(SemanticNode::Kind::NewObject, m, at, call.node,
                             value.node, form, &operands);
    /* /25: "If any part of the object initialization described above
       terminates by throwing an exception, storage has been obtained for the
       object, and a suitable deallocation function can be found, the
       deallocation function is called to free the storage": the usual one a
       delete-expression of the object calls ([expr.delete]/10), for the
       non-placement form of an object; the call, whose argument is the
       allocated pointer, is the node's `first` (the lowering runs it while
       unwinding) */
    /* an array's: only where its elements' initialization may throw; its
       size is not known to the unwinding code, so only an unsized one */
    if (value.node && !placement_form && !over_aligned && (!array || c)) {
        EntityIndex deallocation = nullptr;
        bool sized = false;
        /* (an array's cookie, if any, selects between the two forms as for
           delete[]) */
        DeallocationLookup how =
            DeallocationLookup()
                .with(Deallocation::Global, global)
                .with(Deallocation::Array, array)
                .with(Deallocation::Cookie, array && cookie != 0)
                .with(Deallocation::NoneIsFine,
                      tokens.files.behavior.has(
                          LanguageFeature::RvalueReferences));
        /* [expr.new]/25: "and a suitable deallocation function can be
           found": none (only a placement operator delete in the class) is no
           error of the new-expression, clang's too */
        /* (before C++11 clang requires the destructor's operator delete
           here: reported) */
        r = usual_deallocation(n, c, how, deallocation, sized);
        if (r != AnalysisResult::WellFormed)
            return r;
        if (!deallocation &&
            tokens.files.behavior.has(LanguageFeature::RvalueReferences))
            return AnalysisResult::WellFormed;
        /* (a class's operator delete[] defined as deleted is referred to
           by delete[], not here: clang) [impl.clang] */
        if (array && deallocation && entity_table[deallocation].deleted)
            return AnalysisResult::WellFormed;
        /* without a cookie a runtime count is not recoverable while
           unwinding */
        if (array && sized && !cookie &&
            semantics[element_count.node].kind != SemanticNode::Kind::Constant)
            return AnalysisResult::WellFormed;
        ExpressionMeaning freed;
        freed.type =
            QualifiedType::make(type_table.pointer_to(QualifiedType::make(
                                    type.unqualified(), cv_none)),
                                cv_none);
        freed.category = ValueCategory::Prvalue;
        freed.evaluation = Constness::NotConstant;
        freed.node = expression_node(SemanticNode::Kind::Allocated, freed, at);
        OwnedArray<ExpressionMeaning> release;
        release.append(freed);
        if (sized && array && cookie) {
            /* [expr.delete]/11: the array's size and cookie, from the count
               the cookie holds */
            ExpressionMeaning held;
            held.type = QualifiedType::make(
                type_table.fundamental(size_fundamental_type()), cv_none);
            held.category = ValueCategory::Prvalue;
            held.evaluation = Constness::NotConstant;
            ExpressionMeaning bytes = held;
            const SemanticIndex counted =
                expression_node(SemanticNode::Kind::ArrayCount, held, at);
            const NodeOperands counts = {.d = static_cast<uint32_t>(cookie),
                                         .value = size};
            bytes.node = expression_node(SemanticNode::Kind::ArraySize, bytes,
                                         at, counted, 0, 0, &counts);
            release.append(bytes);
        } else if (sized) {
            release.append(integer_constant(size_fundamental_type(), size, at));
        }
        ExpressionMeaning release_call;
        VTRY_SET(r, call_function(n, at, deallocation, release, release_call));
        m.node = semantics.with(m.node, [&](SemanticNode &changed) {
            changed.edit<SemanticNode::Kind::NewObject>().set_deallocation(
                release_call.node);
        });
    }
    /* [expr.new]/27: "If the lookup finds a single matching deallocation function, that function will be
       called": with the pointer and the placement arguments ([expr.new]/28: "it passes the value
       returned from the allocation function call as the first argument ... If a placement deallocation
       function is called, it is passed the same additional arguments as were passed to the placement
       allocation function"): the allocation call's own arguments after the size, default arguments
       included, whose values the lowering keeps before the call (a glvalue's address, a class prvalue's
       temporary's address, another's value) */
    const SemanticNode &allocation_call = semantics[call.node];
    bool releasable = value.node && placement_free && !over_aligned &&
                      allocation_call.kind == SemanticNode::Kind::Call;
    /* (a copy: the analysis of the call below adds lists) */
    OwnedArray<SemanticIndex> passed;
    if (releasable) {
        for (SemanticIndex k :
             semantics.nodes(allocation_call.as<SemanticNode::Kind::Call>()
                                 .arguments_first()))
            passed.append(k);
        releasable =
            passed.size() == allocation_call.as<SemanticNode::Kind::Call>()
                                 .arguments_count() &&
            !passed.empty() &&
            type_table[entity_table[placement_free].type.unqualified()]
                    .parameter_count == passed.size();
    }
    if (releasable) {
        ExpressionMeaning freed;
        freed.type =
            QualifiedType::make(type_table.pointer_to(QualifiedType::make(
                                    type.unqualified(), cv_none)),
                                cv_none);
        freed.category = ValueCategory::Prvalue;
        freed.evaluation = Constness::NotConstant;
        freed.node = expression_node(SemanticNode::Kind::Allocated, freed, at);
        OwnedArray<ExpressionMeaning> release;
        release.append(freed);
        for (size_t k = 1; k < passed.size(); k++) {
            SemanticIndex kept = placement_argument_saved(passed[k]);
            ExpressionMeaning e;
            e.type = semantics[kept].type;
            e.category = semantics[kept].category;
            e.evaluation = Constness::NotConstant;
            e.node = kept;
            release.append(e);
        }
        ExpressionMeaning release_call;
        VTRY_SET(r,
                 call_function(n, at, placement_free, release, release_call));
        m.node = semantics.with(m.node, [&](SemanticNode &changed) {
            changed.edit<SemanticNode::Kind::NewObject>().set_deallocation(
                release_call.node);
        });
    }
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
