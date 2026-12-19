/*
 * postfix-expression.cpp: [expr.post] Postfix expressions, with the subclauses
 * that give its alternatives their meaning: [expr.sub], [expr.call],
 * [expr.type.conv], [expr.ref], [expr.post.incr], [expr.dynamic.cast],
 * [expr.typeid], [expr.static.cast], [expr.reinterpret.cast],
 * [expr.const.cast].
 *
 *     postfix-expression:
 *         primary-expression
 *         postfix-expression [ expr-or-braced-init-list ]
 *         postfix-expression ( expression-list_opt )
 *         simple-type-specifier ( expression-list_opt )
 *         typename-specifier ( expression-list_opt )
 *         simple-type-specifier braced-init-list
 *         typename-specifier braced-init-list
 *         postfix-expression . template_opt id-expression
 *         postfix-expression -> template_opt id-expression
 *         postfix-expression ++
 *         postfix-expression --
 *         dynamic_cast < type-id > ( expression )
 *         static_cast < type-id > ( expression )
 *         reinterpret_cast < type-id > ( expression )
 *         const_cast < type-id > ( expression )
 *         typeid ( expression )
 *         typeid ( type-id )
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/builtin-registry.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"
#include "frontend/cplusplus/syntax-parts.h"

namespace cplusplus
{

/*
 * The postfix expressions analysis has rules for: [expr.sub] subscripting,
 * [expr.post.incr] postfix ++ and --, and [expr.type.conv] the functional
 * notation T(e), T() and T{e} of a fundamental type.  A function call
 * ([expr.call]) needs overload resolution and is not analysed yet.
 */
/*
 * The named casts: [expr.static.cast]/1: "The result of the expression
 * static_cast<T>(v) is the result of converting the expression v to type
 * T."; [expr.const.cast]/1: "The result of the expression const_cast<T>(v)
 * is of type T."; [expr.reinterpret.cast]/1: "The result of the expression
 * reinterpret_cast<T>(v) is the result of converting the expression v to
 * type T."  Each the conversions of its own subclause, explicit_conversion
 * (cast-expression.cpp) with that cast alone.  A dynamic_cast that is not a
 * static one calls the run-time library (conversion_kind::dynamic_cast_).
 */
/* [expr.call]/6: whether the destructor of a by-value parameter of this type,
   named through its own class, is deleted or inaccessible */
bool SemanticAnalysis::parameter_destructor_unusable(
    QualifiedType parameter) const
{
    if (type_table[parameter.unqualified()].kind != Type::Kind::ClassType)
        return false;
    const sema::Class sub = class_of(parameter);
    if (entity_table[sub].kind != Entity::Kind::ClassType)
        return false;
    return temporary_destructor_unusable(sub);
}

AnalysisResult SemanticAnalysis::named_cast(PostfixOperationNamedCast cast,
                                            ExpressionMeaning &m)
{
    SyntaxRef n = cast.node;
    StandardKeyword keyword = cast.keyword().keyword();
    CastKinds kinds = CastKind::Static;
    if (keyword == StandardKeyword::DynamicCast) {
        placeholder_forbidden = "in a cast";
        VTRY_VALUE(to, type_id(cast.type_id()));
        VTRY(er, target_expression(cast.operand(), to, m));
        Type::Kind written = type_table[to.unqualified()].kind;
        if (written == Type::Kind::LvalueReference ||
            written == Type::Kind::RvalueReference)
            return dynamic_cast_to_reference(n, to, m);
        if (!is_pointer(to))
            return not_supported_because(
                n, "expr.dynamic.cast", "a dynamic_cast to a non-pointer type");
        if (m.category != ValueCategory::Prvalue && is_pointer(m.type)) {
            m.type = QualifiedType::make(m.type.unqualified(), cv_none);
            m.category = ValueCategory::Prvalue;
            converted(m, ConversionKind::LvalueToRvalue);
        }
        if (!is_pointer(m.type))
            return not_supported_because(
                n, "expr.dynamic.cast",
                "a dynamic_cast from a non-pointer type");
        QualifiedType to_pt = type_table[to.unqualified()].operand;
        QualifiedType from_pt = type_table[m.type.unqualified()].operand;
        /* [expr.dynamic.cast]/1, /7: "pointer to cv void" names the most
           derived object of a polymorphic class */
        bool to_void =
            type_table[to_pt.unqualified()].kind == Type::Kind::Fundamental &&
            type_table[to_pt.unqualified()].fundamental ==
                FundamentalType::Void;
        if ((!to_void &&
             type_table[to_pt.unqualified()].kind != Type::Kind::ClassType) ||
            type_table[from_pt.unqualified()].kind != Type::Kind::ClassType)
            return not_supported_because(
                n, "expr.dynamic.cast",
                "a dynamic_cast with a non-class pointee");
        if (from_pt.cv().without(to_pt.cv()))
            return ill_formed(n, "dynamic_cast cannot cast away qualifiers",
                              "expr.dynamic.cast");
        const sema::Class src = class_of(from_pt);
        require_complete(src);
        /* [expr.dynamic.cast]/1: a pointer to a complete class (one never
           defined and of no template) */
        if (!src.defined() && src.declared() && !templated_class(src) &&
            !depends_on_template_parameter(src.type()))
            return ill_formed(n, "a dynamic_cast of an incomplete class",
                              "expr.dynamic.cast");
        if (!src.defined())
            return not_supported_because(
                n, "expr.dynamic.cast",
                "a dynamic_cast involving an incomplete class");
        if (!to_void) {
            const sema::Class dst = class_of(to_pt);
            require_complete(dst);
            if (!dst.defined())
                return not_supported_because(
                    n, "expr.dynamic.cast",
                    "a dynamic_cast involving an incomplete class");
            bool ambiguous = false;
            if (src == dst || base_step(src, dst, ambiguous))
                return explicit_conversion(n, to, m, CastKind::Static);
        }
        if (!src.declared() || !src.polymorphic())
            return ill_formed(
                n, "the operand of a runtime dynamic_cast shall be polymorphic",
                "expr.dynamic.cast");
        m.type = to;
        m.category = ValueCategory::Prvalue;
        if (tokens.files.behavior.edition >= StandardEdition::Cplusplus20)
            m.evaluation = Constness::Unknown;
        else
            m.evaluation = Constness::NotConstant;
        converted(m, ConversionKind::DynamicCast);
        return AnalysisResult::WellFormed;
    }
    if (keyword == StandardKeyword::ConstCast)
        kinds = CastKind::Const;
    else if (keyword == StandardKeyword::ReinterpretCast)
        kinds = CastKind::Reinterpret;
    else if (keyword != StandardKeyword::StaticCast)
        return not_supported_because(n, "expr.dynamic.cast",
                                     "a named cast keyword that has no rules");
    placeholder_forbidden = "in a cast";
    variable_type_id = true;
    VTRY_VALUE(to, type_id(cast.type_id()));
    /* [over.over]/1: "an explicit type conversion" */
    VTRY(r, target_expression(cast.operand(), to, m));
    return explicit_conversion(n, to, m, kinds);
}

/*
 * [expr.dynamic.cast]/2, /8, /9 for a reference target: "If T is an lvalue
 * reference type, v shall be an lvalue"; the result refers to the object a
 * pointer cast of the operand's address finds, and where it finds none
 * "an exception of a type that would match a handler of type
 * std::bad_cast" is thrown (conversion_kind::dynamic_cast_reference).
 */
AnalysisResult SemanticAnalysis::dynamic_cast_to_reference(SyntaxRef n,
                                                           QualifiedType to,
                                                           ExpressionMeaning &m)
{
    const struct Type target = type_table[to.unqualified()];
    QualifiedType referenced = target.operand;
    ValueCategory result = ValueCategory::Xvalue;
    if (target.kind == Type::Kind::LvalueReference) {
        result = ValueCategory::Lvalue;
        if (m.category != ValueCategory::Lvalue)
            return ill_formed(
                n,
                "the operand of a dynamic_cast to an lvalue reference "
                "shall be an lvalue",
                "expr.dynamic.cast");
    } else if (m.category == ValueCategory::Prvalue) {
        return not_supported_because(
            n, "expr.dynamic.cast",
            "a dynamic_cast of a prvalue to an rvalue reference");
    }
    if (type_table[referenced.unqualified()].kind != Type::Kind::ClassType ||
        type_table[m.type.unqualified()].kind != Type::Kind::ClassType)
        return not_supported_because(
            n, "expr.dynamic.cast",
            "a dynamic_cast of or to a reference to no class");
    if (m.type.cv().without(referenced.cv()))
        return ill_formed(n, "dynamic_cast cannot cast away qualifiers",
                          "expr.dynamic.cast");
    const sema::Class src = class_of(m.type), dst = class_of(referenced);
    require_complete(src);
    require_complete(dst);
    if (!src.defined() || !dst.defined())
        return ill_formed(n, "a dynamic_cast to or from an incomplete class",
                          "expr.dynamic.cast");
    bool ambiguous = false;
    if (src == dst || base_step(src, dst, ambiguous))
        return explicit_conversion(n, to, m, CastKind::Static);
    if (!src.declared() || !src.polymorphic())
        return ill_formed(
            n, "the operand of a runtime dynamic_cast shall be polymorphic",
            "expr.dynamic.cast");
    TokenIndex at = n.first_token();
    ExpressionMeaning pointer = m;
    pointer.type = QualifiedType::make(type_table.pointer_to(m.type), cv_none);
    pointer.category = ValueCategory::Prvalue;
    if (tokens.files.behavior.edition >= StandardEdition::Cplusplus20)
        pointer.evaluation = Constness::Unknown;
    else
        pointer.evaluation = Constness::NotConstant;
    pointer.node =
        expression_node(SemanticNode::Kind::Address, pointer, at, m.node);
    pointer.type =
        QualifiedType::make(type_table.pointer_to(referenced), cv_none);
    converted(pointer, ConversionKind::DynamicCastReference);
    m.type = referenced;
    m.category = result;
    if (tokens.files.behavior.edition >= StandardEdition::Cplusplus20)
        m.evaluation = Constness::Unknown;
    else
        m.evaluation = Constness::NotConstant;
    m.node =
        expression_node(SemanticNode::Kind::Indirection, m, at, pointer.node);
    return AnalysisResult::WellFormed;
}

/*
 * [expr.typeid]/1: "The result of a typeid expression is an lvalue of
 * static type const std::type_info".  /6: "If the header <typeinfo> is not
 * imported or included prior to a use of typeid, the program is
 * ill-formed."  A type-id operand (/4) and an unevaluated expression
 * operand that is not a glvalue of polymorphic class type (/3) name the
 * static type, which std::type_info object (a variable of the ABI's name,
 * typeid_object) is the glvalue; /2's dynamic type has no rules.  The
 * object's address is a constant; the run-time library defines the objects
 * of the fundamental types, and a class's has no lowering yet.
 */
AnalysisResult
SemanticAnalysis::type_identification(PostfixOperationTypeidOperation syntax,
                                      ExpressionMeaning &m)
{
    SyntaxRef n = syntax.node;
    SyntaxElement written = syntax.operand();
    QualifiedType operand;
    /* /3's evaluated polymorphic glvalue */
    SemanticIndex dynamic_operand = {};
    if (written.is(SyntaxKind::TypeId)) {
        placeholder_forbidden = "as the operand of typeid";
        variable_type_id = true;
        VTRY(r, type_id(written).into(operand));
        /* [ext:clang_vla] */
        if (has_variable_bound(operand))
            return ill_formed(n, "typeid of a variably modified type",
                              "ext.clang");
    } else {
        ExpressionMeaning e;
        SubstitutionMark before = mark_substitution();
        const EntityMark entities_before = entity_mark();
        unevaluated++;
        unevaluated_operator++;
        AnalysisResult r = AnalysisResult::WellFormed;
        bool outermost = !typeid_probing;
        {
            ScopedValue<bool> probing(typeid_probing, true);
            r = expression(written, e);
        }
        unevaluated_operator--;
        unevaluated--;
        if (r != AnalysisResult::WellFormed)
            return r;
        operand = e.type;
        if (e.category != ValueCategory::Prvalue &&
            type_table[operand.unqualified()].kind == Type::Kind::ClassType &&
            entity_table[type_table[operand.unqualified()].entity]
                .details()
                .dynamic) {
            /* /3: "When typeid is applied to a glvalue whose type is a
               polymorphic class type, the result refers to a
               std::type_info object representing the type of the most
               derived object": the operand is evaluated, so analysed
               again as such (one that declared entities, a lambda's
               closure, is not analysed twice) */
            /* (inside another typeid's analysis the operand is not
               analysed again, which would double per level: its node
               says what noexcept asks) */
            if (outermost) {
                if (entities_created_after(entities_before) ||
                    !undo_substitution(before))
                    return not_supported_because(
                        n, "expr.typeid",
                        "typeid of a glvalue of polymorphic class type");
                VTRY(evaluated, expression(written, e));
            }
            dynamic_operand = e.node;
            /* [impl.clang] the operand's virtual table is used, so its
               virtual functions are defined: an implicit destructor's
               error is this use's ([basic.def.odr]/8) */
            require_destructor_definition(operand);
            if (!dynamic_operand)
                return not_supported_because(
                    n, "expr.typeid",
                    "typeid of a glvalue of polymorphic class type");
        }
    }
    if (depends_on_template_parameter(operand))
        return not_supported_because(n, "expr.typeid",
                                     "typeid of a dependent type");
    const struct Type record = type_table[operand.unqualified()];
    if (record.kind == Type::Kind::LvalueReference ||
        record.kind == Type::Kind::RvalueReference)
        operand = record.operand;
    const struct Type shape = type_table[operand.unqualified()];
    require_complete(declared_or_none(shape.entity));
    if (shape.kind == Type::Kind::ClassType &&
        !entity_table[shape.entity].details().size)
        return ill_formed(n, "typeid of an incomplete class", "expr.typeid");
    const Optional<sema::Scope> std_ = std_scope();
    Optional<sema::Class> info = typeid_class;
    if (!info && std_) {
        LookupResult found = lookup_in_namespace(
            std_.value(), tokens.files.identifiers.intern("type_info", 9) + 1,
            LookupFilter::Any);
        if (found.ambiguous)
            return not_supported_because(
                n, "namespace.qual", "an ambiguous lookup of std::type_info");
        if (found.entity)
            info = as_class(found.entity.value());
    }
    /* [ext.ms] MSVC's <typeinfo> declares class type_info globally too,
       which clang takes under -fms-compatibility */
    if (!info && tokens.files.behavior.microsoft_compatibility) {
        const Optional<sema::Declared> global_info = global_scope().bound(
            tokens.files.identifiers.intern("type_info", 9) + 1);
        if (global_info)
            info = as_class(global_info.value());
    }
    /* (one class for the translation unit, the first one found: clang) */
    typeid_class = info;
    /* [expr.typeid]/1: an lvalue of type const std::type_info, which may be
       incomplete here (clang asks only for its declaration; a use of a
       member needs the class complete, [expr.ref]) */
    if (!info)
        return ill_formed(n,
                          "the header <typeinfo> shall be included before a "
                          "use of typeid",
                          "expr.typeid");
    /* /5: "the top-level cv-qualifiers of the glvalue ... are ignored" */
    const sema::Variable object = typeid_object(operand, *info).value();
    m = ExpressionMeaning();
    m.type = entity_table[object].type;
    m.category = ValueCategory::Lvalue;
    m.entity = sema::Declared(object);
    m.evaluation = Constness::Constant;
    m.node = expression_node(SemanticNode::Kind::Entity, m, n.first_token(),
                             object.index());
    if (dynamic_operand) {
        /* the most derived object's type_info, found at run time: no
           constant, and not the static type's object */
        m.entity = {};
        m.evaluation = Constness::NotConstant;
        m.node = expression_node(
            SemanticNode::Kind::Conversion, m, n.first_token(), dynamic_operand,
            0, static_cast<uint8_t>(ConversionKind::TypeIdentification));
    }
    return AnalysisResult::WellFormed;
}

Optional<sema::Variable> SemanticAnalysis::typeid_object(QualifiedType type,
                                                         sema::Class info)
{
    TypeIndex named = type.unqualified();
    for (sema::Variable e : typeid_objects)
        if (entity_table[e].details().typeinfo_of == named)
            return variable_or_none(e);
    const sema::VariableDeclaration e = new_variable(0, {});
    e.declare_type(
        QualifiedType::make(entity_table[info].type.unqualified(), cv_const));
    entity_table.set(entity_table[e], &EntityDetails::typeinfo_of, named);
    e.declare_linkage(Entity::Linkage::External);
    typeid_objects.append(e);
    return variable_or_none(e);
}

AnalysisResult SemanticAnalysis::postfix(SyntaxRef n, ExpressionMeaning &m)
{
    PostfixOperation post = n.postfix_operation();
    if (PostfixOperationTypeidOperation id = post.typeid_operation())
        return type_identification(id, m);
    if (PostfixOperationIncrement inc = post.increment())
        return increment(n, inc.operand(),
                         inc.op().is(PreprocessingOpOrPunc::MinusMinus), true,
                         m);
    if (n.size() < 2)
        return not_supported_because(n, "expr.post",
                                     "a postfix expression with too few parts");
    if (PostfixOperationNamedCast cast = post.named_cast())
        return named_cast(cast, m);
    if (post.member_access())
        return member_reference(n, m);
    /* [expr.type.conv]/1: "A simple-type-specifier or typename-specifier
       followed by a parenthesized optional expression-list or by a
       braced-init-list (the initializer) constructs a value of the
       specified type given the initializer." */
    InitializerParts written = InitializerParts::after(n, 1);
    bool parenthesized =
        written.form == InitializerParts::SyntaxForm::Parenthesized;
    bool braced = written.form == InitializerParts::SyntaxForm::Braced;
    TypeIndex named = {};
    /* [dcl.type.simple]/1: nested-name-specifier(opt) type-name */
    Optional<sema::Class> class_named = {};
    SyntaxElement head = first_element(n.elements());
    DeclarationTail head_parts(SyntaxRef(head), 0);
    Qualifiers named_cv = cv_none;
    TemplateRef deduced_ct = {};
    if ((parenthesized || braced) && head.is(SyntaxKind::SimpleTypeSpecifier) &&
        head.size() == 2 &&
        head_parts.first.is(SyntaxKind::NestedNameSpecifier) &&
        head_parts.second.is_token() &&
        tokens[head_parts.second.token()].kind == TokenKind::Identifier) {
        NominatedScope qscope;
        if (nested_name_specifier(head_parts.first, false).into(qscope) ==
                AnalysisResult::WellFormed &&
            !qscope.dependent) {
            sema::Scope scope = qscope.entity;
            if (qscope.global)
                scope = {};
            LookupResult qf = lookup_qualified(
                scope, tokens.identifier(head_parts.second.token()),
                LookupFilter::Any);
            if (!qf.entity && !qf.ambiguous)
                deduced_ct = class_template_for_deduction(qf.unknown_entity);
        }
    }
    if ((parenthesized || braced) && !deduced_ct &&
        head.is(SyntaxKind::SimpleTypeSpecifier)) {
        VTRY(r, qualified_type_name(head, named, named_cv));
        if (type_table[named].kind == Type::Kind::ClassType)
            class_named = as_class(type_table[named].entity);
    }
    if ((parenthesized || braced) && head.is(SyntaxKind::TypenameSpecifier)) {
        /* [temp.res]/3 with [expr.type.conv]/1: typename Q::name(args), the
           type the typename-specifier denotes */
        VTRY(r, typename_type(head, named, named_cv));
        if (type_table[named].kind == Type::Kind::ClassType)
            class_named = as_class(type_table[named].entity);
    }
    if ((parenthesized || braced) && head.is(SyntaxKind::DecltypeSpecifier)) {
        /* [dcl.type.simple]/1 with [expr.type.conv]/1: a decltype-specifier
           is a simple-type-specifier, decltype(e)(args) of the type it
           denotes ([dcl.type.decltype]/1) */
        QualifiedType denoted;
        VTRY(r, decltype_type(head, denoted));
        named = denoted.unqualified();
        named_cv = denoted.cv();
        if (type_table[named].kind == Type::Kind::ClassType)
            class_named = as_class(type_table[named].entity);
    }
    /* [expr.prim.id.qual] with [expr.type.conv]/1: Q::name(args) the parser
       kept as a qualified-id (a member of a specialization it does not
       instantiate) whose name lookup finds a type.  In an instantiation
       such a name may have been dependent, and needs typename
       ([temp.res]/10): class_member_value reports it */
    if ((parenthesized || braced) && !instantiation_depth &&
        head.is(SyntaxKind::QualifiedId) && head.size() == 2 &&
        head_parts.first.is(SyntaxKind::NestedNameSpecifier) &&
        head_parts.second.is_token() &&
        tokens[head_parts.second.token()].kind == TokenKind::Identifier) {
        NominatedScope qscope;
        if (nested_name_specifier(head_parts.first, false).into(qscope) ==
                AnalysisResult::WellFormed &&
            !qscope.dependent) {
            sema::Scope scope = qscope.entity;
            if (qscope.global)
                scope = {};
            TokenIndex at = head_parts.second.token();
            LookupResult found = lookup_qualified(scope, tokens.identifier(at),
                                                  LookupFilter::Any);
            Optional<sema::Declared> e = found.entity;
            if (found.ambiguous || found.unknown)
                e = {};
            bool type = false;
            if (e) {
                Entity::Kind kind = entity_table[e.value()].kind;
                type = kind == Entity::Kind::ClassType ||
                       kind == Entity::Kind::TypedefName ||
                       kind == Entity::Kind::Enumeration;
            }
            if (type) {
                VTRY(allowed, member_access_allowed(at, e.value()));
                used(at, e);
                if (entity_table[e.value()].kind == Entity::Kind::ClassType) {
                    class_named = as_class(e.value());
                } else {
                    named = entity_table[e.value()].type.unqualified();
                    named_cv = entity_table[e.value()].type.cv();
                    if (type_table[named].kind == Type::Kind::ClassType)
                        class_named = as_class(type_table[named].entity);
                }
            }
        }
    }
    if ((parenthesized || braced) && head.is_token()) {
        const Token &t = tokens[head.token()];
        if (t.kind == TokenKind::Identifier) {
            const Optional<sema::Declared> e =
                lookup_unqualified(tokens.identifier(head.token()),
                                   LookupFilter::Any)
                    .entity;
            if (e && entity_table[e.value()].kind == Entity::Kind::ClassType) {
                class_named = as_class(e.value());
                used(head.token(), e);
            } else if (e && (entity_table[e.value()].kind ==
                                 Entity::Kind::TypedefName ||
                             entity_table[e.value()].kind ==
                                 Entity::Kind::Enumeration)) {
                named = entity_table[e.value()].type.unqualified();
                named_cv = entity_table[e.value()].type.cv();
                used(head.token(), e);
            }
        } else if (t.kind == TokenKind::Keyword) {
            SimpleTypeKeywords k;
            switch (syntax_parser.keyword_of(t)) {
            case StandardKeyword::Signed:
                k.signed_ = 1;
                break;
            case StandardKeyword::Unsigned:
                k.unsigned_ = 1;
                break;
            case StandardKeyword::Short:
                k.short_ = 1;
                break;
            case StandardKeyword::Long:
                k.long_ = 1;
                break;
            case StandardKeyword::Char:
                k.char_ = 1;
                break;
            case StandardKeyword::Int:
                k.int_ = 1;
                break;
            case StandardKeyword::Double:
                k.double_ = 1;
                break;
            case StandardKeyword::Bool:
                k.alone = 1;
                k.alone_type = FundamentalType::Bool;
                break;
            case StandardKeyword::Float:
                k.alone = 1;
                k.alone_type = FundamentalType::Float;
                break;
            case StandardKeyword::Void:
                k.alone = 1;
                k.alone_type = FundamentalType::Void;
                break;
            case StandardKeyword::WcharT:
                k.alone = 1;
                k.alone_type = FundamentalType::WcharT;
                break;
            case StandardKeyword::Char8T:
                k.alone = 1;
                k.alone_type = FundamentalType::Char8T;
                break;
            case StandardKeyword::Char16T:
                k.alone = 1;
                k.alone_type = FundamentalType::Char16T;
                break;
            case StandardKeyword::Char32T:
                k.alone = 1;
                k.alone_type = FundamentalType::Char32T;
                break;
            case StandardKeyword::Auto: {
                /* [expr.type.conv]/1 (C++23): auto(x) and auto{x} name the
                   type deduced for "auto t(x)" ([dcl.type.auto.deduct]/2),
                   that is, x's type decayed ([temp.deduct.call]/2): a
                   prvalue copy of x ([expr.type.conv]/2) */
                if (tokens.files.behavior.edition <
                    StandardEdition::Cplusplus23)
                    return ill_formed(n,
                                      "'auto' as a functional-style cast is a "
                                      "C++23 extension",
                                      "expr.type.conv");
                SyntaxElement only = written.list;
                if (braced && written.clause.size() == 3 &&
                    !first_element(written.clause.elements(1))
                         .is(SyntaxKind::InitializerList,
                             SyntaxKind::BracedInitList))
                    only = first_element(written.clause.elements(1));
                if (!only || (parenthesized && written.list_of_several()) ||
                    has_pack_expansion(only))
                    return ill_formed(
                        n, "auto(...) with other than one expression",
                        "expr.type.conv");
                ExpressionMeaning argument;
                VTRY(r, expression(only, argument));
                VTRY_SET(r, operand_value(n, argument));
                QualifiedType deduced = decayed(argument.type);
                named = deduced.unqualified();
                named_cv = deduced.cv();
                if (type_table[named].kind == Type::Kind::ClassType)
                    class_named = as_class(type_table[named].entity);
                break;
            }
            default:
                /* [ext:gnu_float128], [ext:gnu_int128], [ext:clang_float16]:
                   the extensions' simple-type-specifiers */
                switch (syntax_parser.extension_keyword_of(t)) {
                case ExtensionKeyword::Float128:
                    k.float128 = 1;
                    break;
                case ExtensionKeyword::Int128:
                    k.int128 = 1;
                    break;
                case ExtensionKeyword::Float16:
                    k.float16 = 1;
                    break;
                case ExtensionKeyword::Bfloat16:
                    k.bfloat16 = 1;
                    break;
                default:
                    return not_supported_because(
                        n, "expr.type.conv",
                        "a type conversion with an unhandled type keyword");
                }
                break;
            }
            if (syntax_parser.keyword_of(t) != StandardKeyword::Auto) {
                VTRY(r, simple_type(n, k, named));
            }
        }
    }
    if ((parenthesized || braced) &&
        (deduced_ct || (head.is_token() &&
                        tokens[head.token()].kind == TokenKind::Identifier &&
                        !class_named && !named))) {
        /* [dcl.type.class.deduct]/1: a template-name of a class template
           alone is a placeholder for a deduced class type, which
           [expr.type.conv]/1 allows as the simple-type-specifier */
        TemplateRef ct = deduced_ct;
        if (!ct) {
            LookupResult x = lookup_unqualified(tokens.identifier(head.token()),
                                                LookupFilter::Any);
            ct = class_template_for_deduction(x.unknown_entity);
        }
        if (ct && n.size() <= 4) {
            Optional<sema::Declared> deduced;
            /* a lambda-expression among the arguments is one closure for
               the deduction and the initialization */
            DeductionClosures closures(*this);
            closures.keep(n.index());
            AnalysisResult r = deduced_class(n, ct, deduced);
            if (r == AnalysisResult::WellFormed)
                r = class_conversion(n, deduced->to_class(), m);
            return r;
        }
    }
    if (named_cv.without(cv_const))
        return not_supported_because(
            n, "expr.type.conv",
            "a volatile type specifier in an explicit type conversion");
    if (named_cv) {
        /* [expr.type]/2: a prvalue that is no class or array loses the
           cv-qualifiers (below); a const class's prvalue keeps them */
        Optional<sema::Class> const_class = class_named;
        if (!const_class && named &&
            type_table[named].kind == Type::Kind::ClassType)
            const_class = as_class(type_table[named].entity);
        if (const_class) {
            VTRY(r, class_conversion(n, *const_class, m));
            if (m.category == ValueCategory::Prvalue)
                m.type = QualifiedType::make(m.type.unqualified(), named_cv);
            return r;
        }
    }
    if (class_named)
        return class_conversion(n, *class_named, m);
    if ((parenthesized || braced) && head.is(SyntaxKind::SimpleTemplateId)) {
        /* [temp.names]/1 with [expr.type.conv]/1: a simple-template-id
           naming a class template is a simple-type-specifier
           ([dcl.type.simple]/1), the specialization's class */
        auto id = head;
        SyntaxElement template_name = first_element(id.elements());
        if (head.size() >= 3 && template_name.is_token() &&
            template_name.is_identifier()) {
            LookupResult x = lookup_unqualified(
                tokens.identifier(template_name.token()), LookupFilter::Any);
            Optional<sema::Declared> found = x.entity;
            if (!found)
                found = declared_or_none(index_of(x.unknown_entity));
            if (class_template_of(found)) {
                TypeIndex t = {};
                VTRY(r, template_type(head, {}, false, t));
                if (type_table[t].kind != Type::Kind::ClassType)
                    return not_supported_because(
                        n, "temp.res",
                        "an explicit conversion to a template-id that names no "
                        "class");
                return class_conversion(n, class_of(type_table[t].entity), m);
            }
            /* [ext:clang_builtin_templates] clang's predeclared templates
               name types too, with no declaration lookup finds */
            uint32_t spelled = tokens.identifier(template_name.token());
            bool builtin = !found && !x.ambiguous &&
                           (is_builtin_make_integer_seq(spelled) ||
                            is_builtin_type_pack_element(spelled) ||
                            is_builtin_common_type(spelled));
            if (builtin || alias_template_of(found)) {
                /* [temp.alias]/2: the alias template-id "is equivalent to
                   the substitution of its template-arguments" in its
                   type: the simple-type-specifier names that type */
                TypeIndex t = {};
                Qualifiers cv = cv_none;
                VTRY(r, template_type(head, {}, false, t, cv));
                if (cv)
                    return not_supported_because(n, "expr.type.conv",
                                                 "an explicit conversion to a "
                                                 "cv-qualified specialization");
                if (type_table[t].kind == Type::Kind::ClassType &&
                    entity_table[type_table[t].entity].kind ==
                        Entity::Kind::ClassType)
                    return class_conversion(n, class_of(type_table[t].entity),
                                            m);
                named = t;
            }
        }
    }
    if (named) {
        QualifiedType to = QualifiedType::make(named, cv_none);
        const struct Type record = type_table[named];
        if (record.kind == Type::Kind::ClassType &&
            entity_table[record.entity].kind == Entity::Kind::ClassType)
            /* a typedef-name of a class */
            return class_conversion(n, class_of(record.entity), m);
        /* [expr.type.conv]/2: with a parenthesized single expression, the
           cast expression, whatever the type: a reference or a pointer to
           member too */
        bool single = parenthesized && written.list &&
                      !written.list_of_several() &&
                      !has_pack_expansion(written.list);
        bool as_cast = single && (record.kind == Type::Kind::LvalueReference ||
                                  record.kind == Type::Kind::RvalueReference ||
                                  record.kind == Type::Kind::PointerToMember);
        /* [ext:gnu_vector_size] a vector type too, with a braced list or a
           single expression */
        bool vector_value = is_vector_kind(record.kind) && (braced || single);
        /* [ext:clang_ext_vector_type] [ext:gnu_vector_size] V() of a
           vector: zero in every element */
        bool zero_vector =
            is_vector_kind(record.kind) && parenthesized && !written.list;
        /* an array typedef-name with a braced list: a prvalue array
           ([dcl.init.list]/3.9 gives it its bound) */
        bool array_value = braced && record.kind == Type::Kind::Array;
        /* [expr.type.conv]/2: T() value-initializes a T, and a reference
           is no object to value-initialize ([dcl.init]/8; clang's
           "reference to type ... requires an initializer") */
        if (parenthesized && !written.list &&
            (record.kind == Type::Kind::LvalueReference ||
             record.kind == Type::Kind::RvalueReference))
            return ill_formed(n, "a reference cannot be value-initialized",
                              "expr.type.conv");
        if (!as_cast && !vector_value && !zero_vector && !array_value &&
            record.kind != Type::Kind::Fundamental &&
            record.kind != Type::Kind::Pointer &&
            record.kind != Type::Kind::PointerToMember &&
            record.kind != Type::Kind::Enumeration)
            return not_supported_because(
                n, "expr.type.conv",
                "an explicit type conversion to a type that has no rules");
        bool is_void = record.kind == Type::Kind::Fundamental &&
                       record.fundamental == FundamentalType::Void;
        if (zero_vector) {
            m = ExpressionMeaning();
            m.type = QualifiedType::make(record.operand.unqualified(), cv_none);
            m.evaluation = Constness::Constant;
            m.value = 0;
            m.node = expression_node(SemanticNode::Kind::Constant, m,
                                     n.first_token());
            return vector_splat(n, m, to);
        }
        if (parenthesized && !written.list) {
            /* [expr.type.conv]/2: "Otherwise, if the type is cv void and the
               initializer is () or {}, the expression is a prvalue of the
               specified type that performs no initialization.  Otherwise,
               the expression is a prvalue of the specified type whose result
               object is direct-initialized with the initializer."  T() of a
               scalar: value-initialized ([dcl.init]/11), zero; void(): a
               constant of type void, which has no value */
            m = ExpressionMeaning();
            m.type = to;
            m.evaluation = Constness::Constant;
            m.value = 0;
            m.node = expression_node(SemanticNode::Kind::Constant, m,
                                     n.first_token());
            return AnalysisResult::WellFormed;
        }
        if (parenthesized) {
            if (written.list_of_several()) {
                if (has_pack_expansion(written.list)) {
                    OwnedArray<ExpressionMeaning> expanded;
                    VTRY(r, expression_list_meanings(written.list, expanded));
                    if (expanded.empty()) {
                        m = ExpressionMeaning();
                        m.type = to;
                        m.evaluation = Constness::Constant;
                        m.value = 0;
                        m.node = expression_node(SemanticNode::Kind::Constant,
                                                 m, n.first_token());
                        return AnalysisResult::WellFormed;
                    }
                    if (expanded.size() == 1) {
                        m = expanded[0];
                        return explicit_conversion(n, to, m);
                    }
                }
                /* [dcl.init]/14: "If the entity being initialized does not
                   have class type, the expression-list in a parenthesized
                   initializer shall be a single expression." */
                return ill_formed(n,
                                  "if the entity being initialized does not "
                                  "have class type, the expression-list in a "
                                  "parenthesized initializer shall be a "
                                  "single expression",
                                  "dcl.init");
            }
            /* "If the initializer is a parenthesized single expression, the
               type conversion expression is equivalent to the corresponding
               cast expression." ([over.over]/1: "an explicit type
               conversion" is a target: LLVM's DerefFnTy(handler_helper)) */
            VTRY(r, target_expression(written.list, to, m));
            return explicit_conversion(n, to, m);
        }
        if (braced) {
            if (is_void && SyntaxRef(written.clause).size() == 2) {
                /* [expr.type.conv]/2 (CWG2351): cv void and {} is a prvalue
                   of the type that performs no initialization */
                m = ExpressionMeaning();
                m.type = to;
                m.evaluation = Constness::Constant;
                m.value = 0;
                m.node = expression_node(SemanticNode::Kind::Constant, m,
                                         n.first_token());
                return AnalysisResult::WellFormed;
            }
            if (is_void)
                return not_supported_because(n, "expr.type.conv",
                                             "a braced conversion to void");
            InitializedValue result;
            VTRY(r, list_initialization(written.clause, to, true, result));
            m = ExpressionMeaning();
            m.type = to;
            if (array_value)
                m.category = ValueCategory::Prvalue;
            m.evaluation = result.evaluation;
            m.value = result.value;
            m.node = result.node;
            /* [dcl.init.list]/3.11: T{} of a scalar is value-initialized,
               a constant like T()'s (a zero node initializes an object, and
               is no operand) */
            if (m.node && semantics[m.node].kind == SemanticNode::Kind::Zero &&
                m.evaluation == Constness::Constant &&
                (record.kind == Type::Kind::Fundamental ||
                 record.kind == Type::Kind::Enumeration ||
                 record.kind == Type::Kind::Pointer))
                m.node = expression_node(SemanticNode::Kind::Constant, m,
                                         n.first_token());
            return AnalysisResult::WellFormed;
        }
        return not_supported_because(
            n, "expr.type.conv",
            "an explicit type conversion with an unhandled form of arguments");
    }
    if (parenthesized)
        return call(n, m);
    if (PostfixOperationSubscript sub = post.subscript()) {
        /* [expr.sub]/1: "One of the expressions shall be a glvalue of type
           "array of T" or a prvalue of type "pointer to T" and the other
           shall be a prvalue of unscoped enumeration or integral type.  The
           result is of type "T". ... The expression E1[E2] is identical (by
           definition) to *((E1)+(E2)), except that in the case of an array
           operand, the result is an lvalue if that operand is an lvalue and
           an xvalue otherwise." */
        if (!sub.index() || sub.index().is(SyntaxKind::InitializerList))
            return not_supported_because(
                n, "expr.sub", "a subscript without a single expression");
        ExpressionMeaning a, i;
        bool row_allowed = matrix_row_allowed;
        matrix_row_allowed = false;
        /* [ext:clang_matrix_type] m[i][j]: the first subscript may be of a
           matrix */
        if (sub.operand().is(SyntaxKind::PostfixExpression) &&
            sub.operand().postfix_operation().subscript())
            matrix_row_allowed = true;
        AnalysisResult r = expression(sub.operand(), a);
        matrix_row_allowed = false;
        bool listed = sub.index().is(SyntaxKind::BracedInitList);
        if (r != AnalysisResult::WellFormed)
            return r;
        if (!listed)
            VTRY_SET(r, expression(sub.index(), i));
        /* [over.sub]/1: "the operator function is selected by overload
           resolution ([over.match.oper])" */
        bool handled = false;
        if (r == AnalysisResult::WellFormed)
            r = binary_operator_function(
                n, sub.bracket().token(), PreprocessingOpOrPunc::LeftBracket,
                sub.operand(), a, sub.index(), i, handled, m);
        if (r != AnalysisResult::WellFormed || handled)
            return r;
        /* [over.match.oper]/2, [expr.sub]/1: a braced-init-list is the
           argument of an operator function only */
        if (listed)
            return not_supported_because(
                n, "expr.sub",
                "a braced-init-list subscript with no handled operator "
                "function");
        ExpressionMeaning *base = &a, *index = &i;
        if (type_table[a.type.unqualified()].kind == Type::Kind::Matrix)
            return matrix_subscript(n, row_allowed, a, i, m);
        auto is_vector = [&](const ExpressionMeaning &x) {
            return is_vector_kind(type_table[x.type.unqualified()].kind);
        };
        if (is_vector(a) || is_vector(i)) {
            /* [ext:gnu_vector_size] v[i]: lane i of the vector, an lvalue
               where the vector is one (clang: of the vector's cv) */
            if (!is_vector(a)) {
                base = &i;
                index = &a;
            }
            bool object = base->category == ValueCategory::Lvalue;
            /* clang: a lane of a vector rvalue is an xvalue
               (expression_meaning::xvalue_lane) */
            Qualifiers rvalue_cv = cv_none;
            if (base->category == ValueCategory::Xvalue)
                rvalue_cv = base->type.cv();
            if (!object)
                VTRY_SET(r, operand_value(n, *base));
            VTRY_SET(r, operand_value(n, *index));
            promote_enumeration(*index);
            if (!is_integral(index->type))
                return not_supported_because(
                    n, "ext.gnu",
                    "a vector or array subscript that is not of integral type");
            QualifiedType lane = type_table[base->type.unqualified()].operand;
            lane = QualifiedType::make(lane.unqualified(), base->type.cv());
            Constness evaluation = Constness::Unknown;
            m = ExpressionMeaning();
            m.type = lane;
            m.category = ValueCategory::Prvalue;
            if (object)
                m.category = ValueCategory::Lvalue;
            m.xvalue_lane = !object;
            m.xvalue_lane_cv = rvalue_cv;
            m.evaluation = evaluation;
            m.beyond_integral_constant = true;
            m.node = expression_node(SemanticNode::Kind::Subscript, m,
                                     n.first_token(), base->node, index->node);
            return AnalysisResult::WellFormed;
        }
        auto is_array = [&](const ExpressionMeaning &x) {
            return type_table[x.type.unqualified()].kind == Type::Kind::Array;
        };
        if (!is_array(a) && !is_pointer(a.type) &&
            (is_array(i) || is_pointer(i.type))) {
            base = &i;
            index = &a;
        }
        /* "the result is an lvalue if that operand is an lvalue and an
           xvalue otherwise" */
        bool array_xvalue =
            is_array(*base) && (base->category == ValueCategory::Xvalue ||
                                base->category == ValueCategory::Prvalue);
        r = operand_value(n, *base);
        if (r != AnalysisResult::WellFormed)
            return r;
        VTRY_SET(r, operand_value(n, *index));
        /* [expr.sub]/1: "The other shall be a prvalue of unscoped
           enumeration or integral type" */
        promote_enumeration(*index);
        /* (a complete class the built-in candidates took no conversion of:
           no built-in subscript takes it, [over.built]/14) */
        auto inconvertible = [&](QualifiedType t) {
            const struct Type &ct = type_table[t.unqualified()];
            return ct.kind == Type::Kind::ClassType &&
                   entity_table[ct.entity].kind == Entity::Kind::ClassType &&
                   entity_table[ct.entity].defined &&
                   entity_table[ct.entity].details().size;
        };
        bool no_builtin =
            inconvertible(base->type) || inconvertible(index->type);
        if (!is_pointer(base->type) || !is_integral(index->type)) {
            bool unhandled =
                (fundamental_of(base->type) == FundamentalType::None &&
                 !is_pointer(base->type)) ||
                (fundamental_of(index->type) == FundamentalType::None &&
                 !is_pointer(index->type));
            if (unhandled && !no_builtin)
                return not_supported_because(
                    n, "expr.sub",
                    "a subscript with operands of unhandled types");
            return ill_formed(n,
                              "one of the expressions shall be a glvalue of "
                              "type array of T or a prvalue of type pointer "
                              "to T and the other shall be a prvalue of "
                              "unscoped enumeration or integral type",
                              "expr.sub");
        }
        QualifiedType element = type_table[base->type.unqualified()].operand;
        /* [expr.sub]/1: a pointer to object type (a function's is none:
           harfbuzz's hb_get tries f[v]) */
        if (type_table[element.unqualified()].kind == Type::Kind::Function)
            return ill_formed(n, "the subscripted pointer points to a function",
                              "expr.sub");
        /* ([ext:clang_vla] a variable length array's size is read at run
           time) */
        if (!is_object_pointer(base->type) ||
            (!size_of_type(element) && !variable_length_array(element)))
            return not_supported_because(
                n, "expr.sub",
                "a subscript of a pointer without a sized object type");
        Constness evaluation =
            combined_constness(base->evaluation, index->evaluation);
        m = ExpressionMeaning();
        m.type = element;
        m.category = ValueCategory::Lvalue;
        if (array_xvalue)
            m.category = ValueCategory::Xvalue;
        m.evaluation = evaluation;
        if (m.evaluation == Constness::Constant)
            m.evaluation = Constness::Unknown;
        m.node = expression_node(SemanticNode::Kind::Subscript, m,
                                 n.first_token(), base->node, index->node);
        /* (op 1: written index first, `0[arr]`; [expr.sub]/1 sequences the
           written order) */
        if (base == &i)
            m.node = semantics.with(
                m.node, [&](SemanticNode &changed) { changed.op = 1; });
        return AnalysisResult::WellFormed;
    }
    return not_supported_because(n, "expr.post",
                                 "a postfix expression of an unhandled form");
}

/*
 * Whether no guide of the class template with one parameter is as
 * specialized as the copy deduction candidate ([temp.func.order]) for a
 * specialization of the template: a guide of one is a forwarding
 * reference, a template parameter or a const reference to one, a pointer or
 * a reference to an array.  A constructor's guide that names the template
 * itself is not told, but for a constructor template whose own parameter
 * stands for the class's first, which has no default.
 */
bool SemanticAnalysis::copy_candidate_wins(TemplateRef ct,
                                           sema::Class argument_class)
{
    const Optional<sema::Declared> primary =
        declared_or_none(function_templates[ct].entity);
    TemplateParameterParts form;
    if (!function_templates[ct].parameter_count ||
        !template_parameter_form(
            template_parameter_nodes[function_templates[ct].first_parameter],
            form) ||
        form.has_default)
        return false;
    for (const FunctionTemplate &g : function_templates) {
        if (g.guide_of != ct)
            continue;
        const struct Type &f =
            type_table[entity_table[g.entity].type.unqualified()];
        if (f.kind != Type::Kind::Function || f.parameter_count != 1)
            continue;
        QualifiedType p = signature(g.entity).parameters()[0];
        const struct Type *k = &type_table[p.unqualified()];
        /* a pack of one (tuple(T...) given one argument) is its element */
        if (k->kind == Type::Kind::PackExpansion) {
            p = k->operand;
            k = &type_table[p.unqualified()];
        }
        bool lvalue = k->kind == Type::Kind::LvalueReference;
        bool reference = lvalue || k->kind == Type::Kind::RvalueReference;
        if (reference) {
            p = k->operand;
            k = &type_table[p.unqualified()];
        }
        if (g.implicit_guide) {
            if (k->kind == Type::Kind::Dependent) {
                uint32_t i = entity_table[k->entity].instantiation.number();
                if (!i || instantiations[InstantiationRef::from_number(i)]
                                  .template_entity != primary)
                    continue;
                /* a constructor template naming the template with another
                   parameter than the class's first leaves that one
                   undeduced ([temp.deduct.type]): not viable */
                const InstantiationRecord &spec =
                    instantiations[InstantiationRef::from_number(i)];
                uint32_t own = function_templates[ct].parameter_count;
                bool undeduced = false;
                for (uint32_t j = own;
                     spec.argument_count && j < g.parameter_count; j++)
                    if (entity_table
                            [template_parameter_entities[g.first_parameter + j]]
                                .type ==
                        template_arguments[spec.first_argument].type)
                        undeduced = true;
                if (!undeduced)
                    return false;
            }
            continue;
        }
        if (k->kind == Type::Kind::Pointer || k->kind == Type::Kind::Array)
            continue;
        /* a guide whose parameter is a specialization of another class
           template cannot take an object that is not one (or derived from
           one): no candidate beside the copy candidate */
        if (k->kind == Type::Kind::Dependent && k->entity) {
            uint32_t i = entity_table[k->entity].instantiation.number();
            if (i) {
                const Optional<sema::Declared> other =
                    instantiations[InstantiationRef::from_number(i)]
                        .template_entity;
                /* (the argument's class and its bases, by a worklist) */
                bool among = false;
                OwnedArray<sema::Class> work;
                work.append(argument_class);
                /* (each class once: a virtual base is reached by every
                   path to it) */
                for (size_t next = 0; next < work.size() && !among; next++) {
                    const sema::Class w = work[next];
                    const Entity &wc = entity_table[w];
                    if (wc.instantiation &&
                        instantiations[wc.instantiation].template_entity ==
                            other)
                        among = true;
                    for (sema::Base base : w.bases()) {
                        const sema::Class above = base.cls();
                        bool queued = false;
                        for (sema::Class one : work)
                            if (one == above)
                                queued = true;
                        if (!queued)
                            work.append(above);
                    }
                }
                if (other != primary && !among)
                    continue;
            }
        }
        /* (T & as T, const T &: the copy candidate's by-value parameter
           is the more specialized, [temp.func.order], whatever the
           argument's constness) */
        if (k->kind != Type::Kind::TemplateParameter)
            return false;
    }
    return true;
}

/* whether the class template's one parameter is a pack, its only base
   clause that pack expanded, `: Ts...`, and it declares no data member: an
   overload set of closures */
bool SemanticAnalysis::pack_base_aggregate(const FunctionTemplate &record,
                                           ClassSpecifier specifier) const
{
    if (record.parameter_count != 1)
        return false;
    uint32_t name =
        entity_table[template_parameter_entities[record.first_parameter]].name;
    SyntaxElement bases = specifier.class_head().base_clause();
    /* the tokens: an access-specifier or none, between : and Ts ... */
    TokenIndex first = bases.first_token(), end = bases.end_token();
    if (end - first < 3 || tokens[end - 2].kind != TokenKind::Identifier ||
        tokens.identifier(end - 2) != name ||
        tokens[end - 1].op_or_punc != PreprocessingOpOrPunc::Ellipsis)
        return false;
    for (TokenIndex t = first + 1; t < end - 2; t++)
        if (tokens[t].kind != TokenKind::Keyword)
            return false;
    for (SyntaxElement member : specifier.member_specification().elements())
        if (member.is(SyntaxKind::MemberDeclaration,
                      SyntaxKind::SimpleDeclaration)) {
            uint32_t at = leading_gnu_attributes(member);
            if (at + 1 < member.size() &&
                first_element(member.elements(at))
                    .is(SyntaxKind::DeclSpecifierSeq) &&
                !DeclaratorParts(first_element(member.elements(at + 1)))
                     .parameters())
                return false;
        }
    return true;
}

/*
 * [over.match.class.deduct]/1 (P1816, C++20): the aggregate deduction
 * candidate of a class template with no constructors, for a braced list of
 * elements: its bases, then its members.  Here the simple form only: an
 * unconstrained template, a braced element for each base and each element
 * after them for a member whose type is a type parameter itself
 * (Filler{{dataset}, &S::member}), so that no brace elision takes part.
 * false when the aggregate is of another form.
 */
bool SemanticAnalysis::aggregate_deduction(
    TemplateRef ct, const OwnedArray<ExpressionMeaning> &arguments,
    const OwnedArray<bool> &braced, OwnedArray<TemplateArgument> &values,
    OwnedArray<bool> &set)
{
    const FunctionTemplate record = function_templates[ct];
    if (!record.definition ||
        !record.definition.is(SyntaxKind::ClassSpecifier) ||
        !tokens.files.behavior.has(LanguageFeature::DesignatedInitializers) ||
        template_head_constrained(record.declaration))
        return false;
    for (uint32_t i = 0; i < record.parameter_count; i++) {
        values.append(TemplateArgument());
        set.append(false);
    }
    auto parameter_named = [&](TokenIndex t) {
        uint32_t found = UINT32_MAX;
        if (tokens[t].kind != TokenKind::Identifier)
            return found;
        for (uint32_t i = 0; i < record.parameter_count; i++)
            if (entity_table[template_parameters_of(record)[i]].name ==
                tokens.identifier(t))
                found = i;
        return found;
    };
    size_t element = 0;
    auto specifier = record.definition.class_specifier();
    SyntaxElement bases = specifier.class_head().base_clause();
    if (bases && pack_base_aggregate(record, specifier)) {
        /* [over.match.class.deduct]/1: the elements of a pack of base
           classes that ends the aggregate's elements take the remaining
           initializers' types */
        OwnedArray<TemplateArgument> types;
        for (size_t i = 0; i < arguments.size(); i++) {
            if (braced[i])
                return false;
            TemplateArgument a;
            a.kind = TemplateArgument::KindT::Type;
            a.type =
                QualifiedType::make(arguments[i].type.unqualified(), cv_none);
            types.append(a);
        }
        values[0] = make_pack({types.data(), types.size()});
        set[0] = true;
        return true;
    }
    if (bases) {
        for (TokenIndex t = bases.first_token(); t < bases.end_token(); t++)
            if (parameter_named(t) != UINT32_MAX)
                return false;
        for (SyntaxElement x : bases.elements()) {
            if (x.is(SyntaxKind::BaseSpecifierList))
                for (SyntaxElement b : x.elements())
                    element +=
                        !b.is_token() || !b.is(PreprocessingOpOrPunc::Comma);
            else if (!x.is(PreprocessingOpOrPunc::Colon))
                element++;
        }
    }
    for (size_t i = 0; i < element && i < braced.size(); i++)
        if (!braced[i])
            return false;
    for (SyntaxElement member : specifier.member_specification().elements()) {
        if (element >= arguments.size())
            break;
        if (!member.is(SyntaxKind::MemberDeclaration,
                       SyntaxKind::SimpleDeclaration))
            continue;
        uint32_t at = leading_gnu_attributes(member);
        DeclarationTail tail(member, at);
        if (at + 1 >= member.size() ||
            !tail.first.is(SyntaxKind::DeclSpecifierSeq))
            continue;
        DeclaratorParts d(tail.second);
        if (!d.direct || !d.id.is_identifier() || d.parameters())
            continue;
        SyntaxElement type = tail.first;
        uint32_t parameter = UINT32_MAX;
        bool dependent = false;
        for (TokenIndex t = type.first_token(); t < type.end_token(); t++)
            if (parameter_named(t) != UINT32_MAX) {
                parameter = parameter_named(t);
                dependent = true;
            }
        if (!dependent || type.end_token() != type.first_token() + 1 ||
            !tail.second.is_identifier() || braced[element])
            return false;
        {
            TemplateArgument a;
            a.kind = TemplateArgument::KindT::Type;
            a.type = QualifiedType::make(arguments[element].type.unqualified(),
                                         cv_none);
            if (set[parameter] && !(values[parameter] == a))
                return false;
            values[parameter] = a;
            set[parameter] = true;
        }
        element++;
    }
    return element >= arguments.size();
}

/* whether the argument converts to the element type t ([dcl.init.aggr]/4.2:
   copy-initialized from it): Fails when it does not */
SemanticAnalysis::AggregateDeduction
SemanticAnalysis::converts_to_element(QualifiedType t,
                                      const ExpressionMeaning &argument)
{
    ExpressionMeaning copy = argument;
    size_t issued = diagnostics.messages.size();
    size_t refusals = unsupported.size();
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        DiagnosticsSuppressed hush(diagnostics);
        r = implicit_conversion(SyntaxRef(current_declaration), copy, t, false);
    }
    diagnostics.discard_since(issued);
    unsupported.resize(refusals);
    if (r == AnalysisResult::IllFormed)
        return AggregateDeduction::Fails;
    if (r != AnalysisResult::WellFormed)
        return AggregateDeduction::Unknown;
    return AggregateDeduction::Deduced;
}

/*
 * [over.match.class.deduct]/1.5: the element of declared type t takes the
 * next initializer x_i: "brace elision is not considered for any aggregate
 * element that has a dependent non-array type or an array type with a
 * value-dependent bound", and none in a parenthesized expression-list
 * ([dcl.init]/17.6.2.2); a non-dependent subaggregate takes the
 * initializers of its own elements when x_i is an expression that does not
 * convert to it ([dcl.init.aggr]/16).  A braced-init-list against a
 * dependent element is a non-deduced context ([temp.deduct.call]/1).
 */
SemanticAnalysis::AggregateDeduction
SemanticAnalysis::aggregate_element(QualifiedType t,
                                    AggregateDeductionState &state)
{
    if (state.next >= state.arguments.size())
        return AggregateDeduction::Deduced;
    const struct Type &record = type_table[t.unqualified()];
    const ExpressionMeaning &argument = state.arguments[state.next];
    if (depends_on_template_parameter(t)) {
        if (record.kind == Type::Kind::Array ||
            record.kind == Type::Kind::LvalueReference ||
            record.kind == Type::Kind::RvalueReference)
            return AggregateDeduction::Unknown;
        state.next++;
        if (state.braced[state.next - 1])
            return AggregateDeduction::Deduced;
        Type::Kind a = type_table[argument.type.unqualified()].kind;
        if (a == Type::Kind::Array || a == Type::Kind::Function)
            return AggregateDeduction::Unknown;
        QualifiedType unqualified =
            QualifiedType::make(argument.type.unqualified(), cv_none);
        if (deduce_type(t, unqualified, state.values, state.set, false))
            return AggregateDeduction::Deduced;
        /* (a class argument may deduce from a base: not told here) */
        if (a == Type::Kind::ClassType)
            return AggregateDeduction::Unknown;
        return AggregateDeduction::Fails;
    }
    if (state.braced[state.next]) {
        state.next++;
        return AggregateDeduction::Deduced;
    }
    Optional<sema::Class> aggregate;
    if (record.kind == Type::Kind::ClassType) {
        require_complete(declared_or_none(record.entity));
        Optional<sema::Class> c = as_class(record.entity);
        if (c && entity_table[record.entity].defined && is_aggregate(c.value()))
            aggregate = c;
    }
    if (record.kind == Type::Kind::Array)
        return AggregateDeduction::Unknown;
    /* (an aggregate has no user-declared constructor: an argument of no
       class type does not convert to it) */
    AggregateDeduction converts = AggregateDeduction::Fails;
    if (!aggregate ||
        type_table[argument.type.unqualified()].kind == Type::Kind::ClassType)
        converts = converts_to_element(t, argument);
    if (!aggregate || state.parenthesized ||
        converts != AggregateDeduction::Fails) {
        state.next++;
        return converts;
    }
    /* brace elision: the subaggregate's elements, its bases then its
       non-static data members */
    if (aggregate->is_union())
        return AggregateDeduction::Unknown;
    const sema::Class held_class = aggregate.value();
    for (sema::Base b : held_class.bases()) {
        AggregateDeduction r = aggregate_element(entity_table[b].type, state);
        if (r != AggregateDeduction::Deduced)
            return r;
    }
    for (sema::Field member : held_class.members()) {
        if (!entity_table[member].name)
            return AggregateDeduction::Unknown;
        AggregateDeduction r = aggregate_element(member.type(), state);
        if (r != AggregateDeduction::Deduced)
            return r;
    }
    return AggregateDeduction::Deduced;
}

/*
 * [over.match.class.deduct]/1.5: "if C is defined and its definition
 * satisfies the conditions for an aggregate class ([dcl.init.aggr]) ...
 * and if the initializer is a non-empty braced-init-list or parenthesized
 * expression-list, and there are no deduction-guides for C, the set
 * contains an additional function template, called the aggregate
 * deduction candidate", whose parameters are the explicitly initialized
 * elements' declared types.  The elements' types are their declarations'
 * in parameter_scope, where the template parameters are bound: Deduced
 * with values and set filled, Fails when the candidate is no candidate or
 * not viable, Unknown for what is not followed (base classes, packs,
 * bit-fields, unions, anything not analysed in that scope).
 */
SemanticAnalysis::AggregateDeduction
SemanticAnalysis::aggregate_candidate(SyntaxRef n, TemplateRef ct,
                                      sema::Scope parameter_scope,
                                      AggregateDeductionState &state)
{
    const FunctionTemplate record = function_templates[ct];
    /* (P1816: from C++20) */
    if (!tokens.files.behavior.has(LanguageFeature::DesignatedInitializers))
        return AggregateDeduction::Unknown;
    if (!record.definition ||
        !record.definition.is(SyntaxKind::ClassSpecifier) ||
        template_head_constrained(record.declaration))
        return AggregateDeduction::Unknown;
    for (uint32_t i = 0; i < record.parameter_count; i++) {
        if (template_parameter_entity_is_pack(
                template_parameters_of(record)[i].value()))
            return AggregateDeduction::Unknown;
        state.values.append(TemplateArgument());
        state.set.append(false);
    }
    auto specifier = record.definition.class_specifier();
    if (specifier.class_head().base_clause())
        return AggregateDeduction::Unknown;
    StandardKeyword key = leading_keyword(specifier.class_head());
    if (key == StandardKeyword::Union)
        return AggregateDeduction::Unknown;
    bool public_access = key != StandardKeyword::Class;
    /* the elements' types, analysed where the parameters are bound */
    OwnedArray<QualifiedType> elements;
    sema::Scope saved_scope = current_scope;
    current_scope = parameter_scope;
    AggregateDeduction result = AggregateDeduction::Deduced;
    for (SyntaxElement member : specifier.member_specification().elements()) {
        if (result != AggregateDeduction::Deduced)
            break;
        if (member.is_token()) {
            if (member.keyword() == StandardKeyword::Public)
                public_access = true;
            else if (member.keyword() == StandardKeyword::Private ||
                     member.keyword() == StandardKeyword::Protected)
                public_access = false;
            continue;
        }
        /* (member templates, static assertions, alias declarations and
           using-declarations are no elements; a constructor template made
           has_constructor) */
        /* (a member template other than an alias template may be a
           constructor, whose implicit guide is a candidate) */
        if (member.is(SyntaxKind::TemplateDeclaration) &&
            !member.template_declaration().declaration().is(
                SyntaxKind::AliasDeclaration)) {
            result = AggregateDeduction::Unknown;
            continue;
        }
        if (!member.is(SyntaxKind::MemberDeclaration,
                       SyntaxKind::SimpleDeclaration,
                       SyntaxKind::FunctionDefinition)) {
            /* (a member alias or using-declaration may name the type of an
               element: not followed) */
            if (!member.is(SyntaxKind::TemplateDeclaration,
                           SyntaxKind::StaticAssertDeclaration,
                           SyntaxKind::EmptyDeclaration))
                result = AggregateDeduction::Unknown;
            continue;
        }
        uint32_t at = leading_gnu_attributes(member);
        if (at >= member.size() || !first_element(member.elements(at))
                                        .is(SyntaxKind::DeclSpecifierSeq)) {
            /* (a destructor, which an aggregate may declare) */
            if (!member.is(SyntaxKind::FunctionDefinition))
                result = AggregateDeduction::Unknown;
            continue;
        }
        Specified s;
        size_t issued = diagnostics.messages.size();
        size_t refusals = unsupported.size();
        AnalysisResult r = AnalysisResult::WellFormed;
        {
            DiagnosticsSuppressed hush(diagnostics);
            r = decl_specifier_seq(first_element(member.elements(at)), s,
                                   false);
        }
        diagnostics.discard_since(issued);
        unsupported.resize(refusals);
        if (r != AnalysisResult::WellFormed) {
            result = AggregateDeduction::Unknown;
            continue;
        }
        if (s.typedef_ || s.friend_)
            continue;
        if (member.is(SyntaxKind::FunctionDefinition)) {
            /* [dcl.init.aggr]/1.3: no virtual function */
            if (s.virtual_)
                result = AggregateDeduction::Fails;
            continue;
        }
        OwnedArray<SyntaxElement> declarators;
        for (SyntaxElement d : member.elements(at + 1))
            for (SyntaxElement item : d.items(SyntaxKind::MemberDeclaratorList))
                declarators.append(item);
        if (declarators.empty()) {
            result = AggregateDeduction::Unknown;
            continue;
        }
        for (SyntaxElement d : declarators) {
            if (d.is(PreprocessingOpOrPunc::Comma) ||
                d.is(PreprocessingOpOrPunc::Semicolon) ||
                d.is(SyntaxKind::RequiresClause))
                continue;
            SyntaxElement inner = d;
            if (d.is(SyntaxKind::MemberDeclarator)) {
                inner = first_element(d.elements());
                for (SyntaxElement x : d.elements())
                    if (x.is(PreprocessingOpOrPunc::Colon))
                        result = AggregateDeduction::Unknown;
            }
            for (TokenIndex t = inner.first_token(); t < inner.end_token(); t++)
                if (tokens[t].op_or_punc == PreprocessingOpOrPunc::Ellipsis)
                    result = AggregateDeduction::Unknown;
            if (result != AggregateDeduction::Deduced)
                break;
            QualifiedType type = s.type;
            DeclaratorMeaning meaning;
            issued = diagnostics.messages.size();
            refusals = unsupported.size();
            {
                DiagnosticsSuppressed hush(diagnostics);
                r = declarator(member, inner, type, meaning);
            }
            diagnostics.discard_since(issued);
            unsupported.resize(refusals);
            if (r != AnalysisResult::WellFormed) {
                result = AggregateDeduction::Unknown;
                break;
            }
            if (type_table[type.unqualified()].kind == Type::Kind::Function) {
                if (s.virtual_)
                    result = AggregateDeduction::Fails;
                continue;
            }
            if (s.static_)
                continue;
            /* [dcl.init.aggr]/1.2: no private or protected direct
               non-static data member */
            if (!public_access) {
                result = AggregateDeduction::Fails;
                break;
            }
            elements.append(type);
        }
    }
    if (result == AggregateDeduction::Deduced)
        for (QualifiedType t : elements) {
            result = aggregate_element(t, state);
            if (result != AggregateDeduction::Deduced)
                break;
        }
    current_scope = saved_scope;
    if (result != AggregateDeduction::Deduced)
        return result;
    /* (more initializers than the elements take) */
    if (state.next < state.arguments.size())
        return AggregateDeduction::Fails;
    size_t issued = diagnostics.messages.size();
    size_t refusals = unsupported.size();
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        DiagnosticsSuppressed hush(diagnostics);
        r = default_template_arguments(n, ct, state.values, state.set);
    }
    diagnostics.discard_since(issued);
    unsupported.resize(refusals);
    if (r == AnalysisResult::IllFormed)
        return AggregateDeduction::Fails;
    if (r != AnalysisResult::WellFormed)
        return AggregateDeduction::Unknown;
    return AggregateDeduction::Deduced;
}

/*
 * [over.match.class.deduct]/1: "When resolving a placeholder for a deduced
 * class type ([dcl.type.simple]) where the template-name names a primary
 * class template C, a set of functions and function templates, called the
 * guides of C, is formed", /3: "Initialization and overload resolution are
 * performed as described in [dcl.init] and [over.match.ctor],
 * [over.match.copy], or [over.match.list] ... If overload resolution
 * fails, the program is ill-formed.  Otherwise, the return type of the
 * selected function template specialization becomes the deduced class
 * template specialization."  Of the guides, only the deduction-guides
 * ([over.match.class.deduct]/1.3) are candidates, as function templates
 * ([temp.deduct.guide]); the implicit guides of C's constructors (/1.1) and
 * the copy deduction candidate (/1.2) are not, and a class template whose
 * deduction-guides none is viable for the arguments is not analysed.  The
 * arguments are the initializer's expression-list or braced elements
 * (no braced-init-list element, no pack expansion).
 */
AnalysisResult SemanticAnalysis::deduced_class(SyntaxRef n, TemplateRef ct,
                                               Optional<sema::Declared> &c,
                                               SyntaxElement lone_argument)
{
    c = {};
    bool through_alias = deduction_through_alias;
    deduction_through_alias = false;
    TemplateRef alias = deduction_alias;
    deduction_alias = 0;
    OwnedArray<SyntaxElement> clauses;
    /* (a braced list's pack expansions) */
    OwnedArray<uint32_t> packs;
    /* a declarator's initializer, or a functional cast's T ( ... ) or
       T { ... } */
    InitializerParts parts(n);
    if (!parts && !lone_argument)
        parts = InitializerParts::after(n, 1);
    if (lone_argument) {
        /* [temp.arg.nontype]/1: a template argument for a parameter of a
           deduced class type, deduced as C x = e; is ([dcl.type.class.deduct]/1) */
        clauses.append(lone_argument);
    } else if (SyntaxElement list = parts.braced_list()) {
        VTRY(gathered, list_clauses(list, clauses, packs));
    } else if (parts.form == InitializerParts::SyntaxForm::Equals) {
        /* [dcl.type.class.deduct]/1: C x = e; the guides are resolved
           for the argument e ([over.match.class.deduct]/3) */
        clauses.append(parts.clause);
    } else if (parts.form == InitializerParts::SyntaxForm::Parenthesized &&
               parts.list) {
        for (SyntaxElement a : parts.list.items(SyntaxKind::InitializerList))
            clauses.append(a);
    }
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    OwnedArray<ExpressionMeaning> arguments;
    OwnedArray<bool> braced;
    bool any_braced = false;
    for (size_t i = 0; i < clauses.size(); i++) {
        SyntaxElement a = clauses[i];
        if (a.is(PreprocessingOpOrPunc::Ellipsis))
            return not_supported_because(n, "over.match.class.deduct",
                                         "class template argument deduction "
                                         "from a pack");
        ExpressionMeaning e;
        if (i < packs.size() && packs[i] != no_expansion) {
            /* [temp.variadic]/5: a pack expansion's element, one of
               list_clauses' */
            if (a.is(SyntaxKind::BracedInitList))
                return not_supported_because(
                    n, "over.match.class.deduct",
                    "class template argument deduction from a pack of "
                    "braced-init-lists");
            VTRY(one, expansion_expression(a, packs[i], e));
            braced.append(false);
            arguments.append(e);
            continue;
        }
        braced.append(a.is(SyntaxKind::BracedInitList));
        if (a.is(SyntaxKind::BracedInitList)) {
            /* [temp.deduct.type]/5.6: a braced-init-list deduces nothing
               for a parameter that is no initializer_list or array; one
               that is leaves its template parameter undeduced here */
            any_braced = true;
            /* ([temp.deduct.call]/1: for P'[N] or std::initializer_list<P'>
               the elements give P' and N: the list's elements, when they
               are known) */
            ExpressionMeaning list_argument;
            if (braced_deduction_elements(a, list_argument) ==
                    AnalysisResult::WellFormed &&
                list_argument.braced_known)
                e = list_argument;
            arguments.append(e);
            continue;
        }
        VTRY(r, passed_expression(a, e));
        arguments.append(e);
    }
    implicit_deduction_guides(ct);
    Optional<sema::Class> own_specialization = {};
    /* [over.match.class.deduct]/1.2, [over.match.best]: a lone argument of
       the template's own specialization selects the copy deduction
       candidate, which deduces its class, unless a guide could be as
       specialized */
    if (arguments.size() == 1) {
        const struct Type &argument =
            type_table[arguments[0].type.unqualified()];
        if (argument.kind == Type::Kind::ClassType &&
            class_template_of(declared_or_none(argument.entity)) == ct) {
            /* only a function parameter: another argument may be a
               template's, whose explicit instantiation is analysed after
               its point of instantiation ([temp.point]) */
            Optional<sema::Declared> named = arguments[0].entity;
            /* (or a prvalue, whose class is made where it is) */
            /* (not in a function template or a specialization, whose
               arguments may be dependent) */
            bool made = !named && function_state.active &&
                        !entity_table[function_state.function].instantiation &&
                        arguments[0].category == ValueCategory::Prvalue;
            /* (in a specialization's own body, an expression of a type
               that depends on nothing is what it is) */
            /* (a glvalue: a prvalue there may be a deduction of a
               template's own definition, analysed with it) */
            if (!named && function_state.active && instantiation_depth &&
                arguments[0].category != ValueCategory::Prvalue &&
                entity_table[function_state.function].instantiation &&
                !depends_on_template_parameter(arguments[0].type))
                made = true;
            /* (a template argument of the template's own specialization,
               a template parameter object among them: Name in
               template <StringLiteral Name> ... W<Name>, deduced as
               StringLiteral x = Name;) */
            if (lone_argument)
                made = true;
            /* (a prvalue of a complete specialization in a specialization's
               body, a call's result: ArrayRef x = f(); in a member of a
               class template's specialization) */
            if (!made && function_state.active && instantiation_depth &&
                arguments[0].category == ValueCategory::Prvalue &&
                entity_table[argument.entity].defined &&
                !depends_on_template_parameter(arguments[0].type))
                made = true;
            /* (an object of a specialization, in a function that is no
               template's: the class is the argument's whatever names it, a
               variable, a member, a call's result) */
            if (!made && function_state.active &&
                !entity_table[function_state.function].instantiation &&
                !instantiation_depth &&
                !depends_on_template_parameter(arguments[0].type))
                made = true;
            if (!made &&
                (!named ||
                 !entity_table[entity_table[named].enclosing].parameter_scope))
                return not_supported_because(
                    n, "over.match.class.deduct",
                    "class template argument deduction from a specialization "
                    "of itself that is not a parameter");
            if (copy_candidate_wins(ct, class_of(argument.entity))) {
                expressions.resize(expressions_before);
                name_uses.resize(uses_before);
                c = declared_or_none(argument.entity);
                return AnalysisResult::WellFormed;
            }
            /* a guide that could be as specialized as the copy deduction
               candidate: the guides decide below, and the copy candidate
               gives the argument's own class */
            own_specialization = as_class(argument.entity);
        }
    }
    OwnedArray<TemplateRef> group;
    for (size_t i = 0; i < function_templates.size(); i++)
        if (function_templates.at_index(i).guide_of == ct)
            group.append(TemplateRef::at(i));
    const uint32_t rejections_before = guide_lvalue_rejections;
    const size_t refusals_before = unsupported.size();
    if (!group.empty()) {
        OwnedArray<OverloadCandidate> candidates;
        OwnedArray<uint32_t> first_arguments;
        OwnedArray<TemplateArgument> all;
        OwnedArray<ExpressionMeaning> call_args;
        bool used_braced = false;
        /* [over.match.class.deduct]/1, [over.match.list] (P0702): no
           initializer-list phase for a lone element whose class is a
           specialization of the template, or derived from one */
        bool copy_list = false;
        if (parts.braced_list() && arguments.size() == 1 &&
            type_table[arguments[0].type.unqualified()].kind ==
                Type::Kind::ClassType) {
            OwnedArray<sema::Class> classes;
            classes.append(
                class_of(type_table[arguments[0].type.unqualified()].entity));
            for (size_t i = 0; i < classes.size() && !copy_list; i++) {
                copy_list = class_template_of(sema::Declared(classes[i])) == ct;
                require_complete(classes[i]);
                /* (a virtual diamond names a base many times: once each) */
                for (sema::Base b : classes[i].bases()) {
                    const sema::Class base = class_of(
                        type_table[entity_table[b].type.unqualified()].entity);
                    bool seen = false;
                    for (size_t j = 0; j < classes.size() && !seen; j++)
                        seen = classes[j] == base;
                    if (!seen)
                        classes.append(base);
                }
            }
        }
        SyntaxElement list;
        if (!copy_list)
            list = parts.braced_list();
        if (list) {
            ExpressionMeaning braced_arg;
            if (braced_deduction_elements(list, braced_arg) ==
                    AnalysisResult::WellFormed &&
                braced_arg.braced_known) {
                VTRY(b_added,
                     template_candidates(n, group, {&braced_arg, 1}, candidates,
                                         first_arguments, all, none_value, {}));
                if (!candidates.empty()) {
                    call_args.append(braced_arg);
                    used_braced = true;
                }
            }
        }
        size_t chosen = 0;
        bool chosen_ok = false;
        if (used_braced) {
            OwnedArray<SyntaxElement> lists;
            lists.append(parts.braced_list());
            bool none_viable = false;
            VTRY(best,
                 best_viable_function(n, candidates, none_value, call_args,
                                      chosen, none_viable, false, lists));
            if (none_viable) {
                candidates.clear();
                first_arguments.clear();
                all.clear();
                used_braced = false;
            } else {
                chosen_ok = true;
            }
        }
        if (!used_braced) {
            VTRY(added, template_candidates(
                            n, group, {arguments.data(), arguments.size()},
                            candidates, first_arguments, all, none_value, {}));
            /* [over.match.class.deduct]/1, [over.match.best]: an lvalue
               argument made the implicit guides no candidates and nothing
               else is one: "no viable constructor or deduction guide" */
            if (candidates.empty() &&
                guide_lvalue_rejections != rejections_before &&
                unsupported.size() == refusals_before)
                return ill_formed(n,
                                  "no constructor or deduction guide is "
                                  "viable for the class template argument "
                                  "deduction",
                                  "over.match.class.deduct");
            if (!candidates.empty()) {
                Optional<const OwnedArray<SyntaxElement> &> lists;
                if (any_braced)
                    lists = clauses;
                /* ([over.best.ics]/4 limits the constructors of a copy-
                   initialization, not the guides: an argument converts by a
                   user-defined conversion to a parameter of the guide's
                   non-deduced type, ArrayRef(p, packed_size)) */
                VTRY(best,
                     best_viable_function(n, candidates, none_value, arguments,
                                          chosen, none_value, true, lists));
                chosen_ok = true;
            }
        }
        if (chosen_ok) {
            /* (the arguments are analysed again by the initialization) */
            expressions.resize(expressions_before);
            name_uses.resize(uses_before);
            /* [over.match.copy]/1, [over.match.list]/1: "In copy-list-
               initialization, if an explicit constructor is chosen, the
               initialization is ill-formed", and an explicit guide is no
               candidate of copy-initialization: not analysed here */
            if (parts.form == InitializerParts::SyntaxForm::Equals &&
                candidates[chosen].template_index) {
                const FunctionTemplate &guide =
                    function_templates[candidates[chosen].template_index];
                bool explicit_chosen = guide.explicit_guide;
                bool conditional = guide.explicit_conditional;
                SyntaxElement first =
                    first_element(guide.declarator.elements());
                if (first.is_token() &&
                    first.keyword() == StandardKeyword::Explicit) {
                    explicit_chosen = true;
                    SyntaxElement next =
                        first_element(guide.declarator.elements(1));
                    if (next.is_token() &&
                        next.is(PreprocessingOpOrPunc::LeftParenthesis))
                        conditional = true;
                }
                if (conditional)
                    return not_supported_because(
                        n, "over.match.class.deduct",
                        "copy-initialization deducing through a deduction "
                        "guide with a conditional explicit-specifier");
                /* [over.match.class.deduct]/4: the notional constructor has
                   the guide's explicit-specifier; [over.match.list]/1: in
                   copy-list-initialization choosing it is ill-formed */
                if (explicit_chosen && parts.braced_list())
                    return ill_formed(n,
                                      "an explicit deduction guide or "
                                      "constructor is selected in "
                                      "copy-list-initialization",
                                      "over.match.list");
                if (explicit_chosen)
                    return not_supported_because(
                        n, "over.match.class.deduct",
                        "copy-initialization deducing through an explicit "
                        "deduction guide");
            }
            QualifiedType function =
                entity_table[candidates[chosen].function].type;
            const struct Type &returned =
                type_table[type_table[function.unqualified()]
                               .operand.unqualified()];
            if (returned.kind != Type::Kind::ClassType)
                return not_supported_because(
                    n, "over.match.class.deduct",
                    "a deduction guide whose return type is not a class");
            /* [over.match.best]/2: the copy deduction candidate deduces the
               argument's class; a guide that deduces another one may lose to
               it or to an implicit guide: not told */
            if (own_specialization &&
                as_class(returned.entity) != own_specialization)
                return not_supported_because(
                    n, "over.match.class.deduct",
                    "class template argument deduction from a "
                    "specialization of itself, beside such a guide");
            if (alias) {
                /* [over.match.class.deduct]/3: the guide's return type is
                   matched against the alias's, which gives its parameters */
                if (!entity_table[returned.entity].instantiation)
                    return not_supported_because(
                        n, "over.match.class.deduct",
                        "an alias template deduced through a guide that "
                        "returns no specialization");
                const InstantiationRecord &made =
                    instantiations[entity_table[returned.entity].instantiation];
                OwnedArray<TemplateArgument> values;
                OwnedArray<bool> set;
                for (uint32_t i = 0; i < made.argument_count; i++) {
                    values.append(template_arguments[made.first_argument + i]);
                    set.append(true);
                }
                return alias_deduced_class(n, ct, alias, values, set, c);
            }
            c = declared_or_none(returned.entity);
            return AnalysisResult::WellFormed;
        }
    }
    if (own_specialization)
        return not_supported_because(
            n, "over.match.class.deduct",
            "class template argument deduction from a "
            "specialization of itself, beside such a guide");
    /* [over.match.class.deduct]/1.1: implicit deduction guides synthesized
       from the primary class template's non-template constructors */
    const FunctionTemplate ct_rec = function_templates[ct];
    if (ct_rec.definition && ct_rec.definition.is(SyntaxKind::ClassSpecifier)) {
        sema::Scope outer_scope = declaring_scope(ct_rec.entity);
        uint32_t class_name = entity_table[ct_rec.entity].name;
        sema::Scope saved_scope = current_scope;
        Optional<sema::Class> saved_class = defining_class;
        Qualifiers saved_cv = function_cv;
        RefQualifier saved_ref = function_ref;
        OwnedArray<ParameterMeaning> saved_params =
            static_cast<OwnedArray<ParameterMeaning> &&>(function_parameters);
        const sema::ScopeDeclaration param_scope = new_block_scope(outer_scope);
        for (Optional<sema::Declared> parameter :
             template_parameters_of(ct_rec)) {
            Optional<sema::Declared> pe = parameter;
            if (entity_table[pe].name)
                entity_table.bind(param_scope, entity_table[pe].name,
                                  index_of(pe));
        }
        /* [class.pre]/2: the injected-class-name, the class's own
           specialization, in a constructor's parameters (libc++'s
           basic_format_context(O, args<basic_format_context>)); for a
           template of type parameters only */
        if (class_name) {
            OwnedArray<TemplateArgument> own;
            bool types_only = true;
            for (Optional<sema::Declared> parameter :
                 template_parameters_of(ct_rec)) {
                const struct Type &pt =
                    type_table[entity_table[parameter].type.unqualified()];
                if (pt.kind != Type::Kind::TemplateParameter ||
                    template_parameter_entity_is_pack(parameter.value()))
                    types_only = false;
                TemplateArgument a;
                a.type = entity_table[parameter].type;
                own.append(a);
            }
            if (types_only && !own.empty())
                make_typedef_name(param_scope, class_name,
                                  QualifiedType::make(
                                      dependent_specialization(
                                          template_name_of(ct_rec.entity), own),
                                      cv_none));
        }
        auto members =
            ct_rec.definition.class_specifier().member_specification();
        bool has_constructor = false;
        for (SyntaxElement mem : members.elements()) {
            if (mem.is(SyntaxKind::TemplateDeclaration)) {
                SyntaxElement inner = mem.template_declaration().declaration();
                if (inner.is(SyntaxKind::FunctionDefinition,
                             SyntaxKind::MemberDeclaration)) {
                    uint32_t at = leading_gnu_attributes(inner);
                    if (at < inner.size() &&
                        first_element(inner.elements(at))
                            .is(SyntaxKind::DeclSpecifierSeq))
                        at++;
                    if (at < inner.size()) {
                        DeclaratorParts ctor(first_element(inner.elements(at)));
                        if (ctor.direct && ctor.id.is_identifier() &&
                            tokens.identifier(ctor.id.token()) == class_name &&
                            ctor.parameters())
                            has_constructor = true;
                    }
                }
                continue;
            }
            if (!mem.is(SyntaxKind::FunctionDefinition,
                        SyntaxKind::MemberDeclaration))
                continue;
            uint32_t at = leading_gnu_attributes(mem);
            if (at < mem.size() && first_element(mem.elements(at))
                                       .is(SyntaxKind::DeclSpecifierSeq))
                at++;
            if (at >= mem.size())
                continue;
            DeclaratorParts ctor(first_element(mem.elements(at)));
            if (!ctor.direct || !ctor.id.is_identifier() ||
                tokens.identifier(ctor.id.token()) != class_name ||
                !ctor.parameters())
                continue;
            has_constructor = true;
            current_scope = param_scope;
            defining_class = {};
            function_cv = cv_none;
            function_ref = RefQualifier::None;
            function_parameters.clear();
            QualifiedType ctor_type = QualifiedType::make(
                type_table.fundamental(FundamentalType::Void), cv_none);
            size_t unsup_before = unsupported.size();
            AnalysisResult fr = AnalysisResult::WellFormed;
            {
                DiagnosticsSuppressedIf hush(diagnostics, true);
                fr = function(ctor.parameters(), ctor_type);
            }
            unsupported.resize(unsup_before);
            current_scope = saved_scope;
            defining_class = saved_class;
            function_cv = saved_cv;
            function_ref = saved_ref;
            function_parameters =
                static_cast<OwnedArray<ParameterMeaning> &&>(saved_params);
            if (fr != AnalysisResult::WellFormed)
                continue;
            const struct Type ftype = type_table[ctor_type.unqualified()];
            if (ftype.kind != Type::Kind::Function || ftype.variadic ||
                ftype.parameter_count != arguments.size())
                continue;
            CheckedSpan<const QualifiedType> params =
                type_table.parameters(ctor_type.unqualified());
            OwnedArray<TemplateArgument> values;
            OwnedArray<bool> set;
            for (uint32_t i = 0; i < ct_rec.parameter_count; i++) {
                values.append(TemplateArgument());
                set.append(false);
            }
            bool ok = true;
            for (uint32_t i = 0; i < ftype.parameter_count && ok; i++) {
                if (braced[i])
                    continue;
                QualifiedType atype = arguments[i].type;
                if (type_table[params[i].unqualified()].kind !=
                        Type::Kind::LvalueReference &&
                    type_table[params[i].unqualified()].kind !=
                        Type::Kind::RvalueReference)
                    atype = QualifiedType::make(atype.unqualified(), cv_none);
                /* (a reference to a type that depends on none of the
                   class's parameters, optional<locale>&&: the type it
                   refers to is compared, whatever the argument's category) */
                QualifiedType wanted = params[i];
                const struct Type &wt = type_table[wanted.unqualified()];
                if ((wt.kind == Type::Kind::LvalueReference ||
                     wt.kind == Type::Kind::RvalueReference) &&
                    !depends_on_template_parameter(wt.operand)) {
                    wanted = wt.operand;
                    atype =
                        QualifiedType::make(atype.unqualified(), atype.cv());
                }
                ok = deduce_type(wanted, atype, values, set, false);
            }
            if (!ok)
                continue;
            if (alias) {
                /* (the class template's parameters the arguments leave
                   out are the alias's written arguments' to give) */
                OwnedArray<TemplateArgument> checked;
                if (!alias_deduced_arguments(alias, values, set, checked) ||
                    dependent_arguments(checked))
                    continue;
                expressions.resize(expressions_before);
                name_uses.resize(uses_before);
                return alias_deduced_class(n, ct, alias, values, set, c);
            }
            if (default_template_arguments(n, ct, values, set) !=
                AnalysisResult::WellFormed)
                continue;
            expressions.resize(expressions_before);
            name_uses.resize(uses_before);
            return instantiate_class(n, ct, values.data(), values.size(), c);
        }
        current_scope = saved_scope;
        defining_class = saved_class;
        function_cv = saved_cv;
        function_ref = saved_ref;
        function_parameters =
            static_cast<OwnedArray<ParameterMeaning> &&>(saved_params);
        /* [over.match.class.deduct]/1.5: the aggregate deduction
           candidate, for a braced list and, from C++20, a parenthesized
           expression-list ([dcl.init]/17.6.2.2) */
        const bool aggregate_form =
            parts.braced_list() ||
            (parts.form == InitializerParts::SyntaxForm::Parenthesized &&
             tokens.files.behavior.has(
                 LanguageFeature::ParenthesizedAggregateInitialization));
        if (!has_constructor && aggregate_form && !arguments.empty() &&
            !through_alias) {
            OwnedArray<TemplateArgument> values;
            OwnedArray<bool> set;
            if (aggregate_deduction(ct, arguments, braced, values, set) &&
                default_template_arguments(n, ct, values, set) ==
                    AnalysisResult::WellFormed) {
                expressions.resize(expressions_before);
                name_uses.resize(uses_before);
                return instantiate_class(n, ct, values.data(), values.size(),
                                         c);
            }
            OwnedArray<TemplateArgument> deduced;
            OwnedArray<bool> deduced_set;
            AggregateDeductionState state{.arguments = arguments,
                                          .braced = braced,
                                          .parenthesized = !parts.braced_list(),
                                          .values = deduced,
                                          .set = deduced_set};
            AggregateDeduction d =
                aggregate_candidate(n, ct, param_scope, state);
            if (d == AggregateDeduction::Deduced) {
                expressions.resize(expressions_before);
                name_uses.resize(uses_before);
                return instantiate_class(n, ct, deduced.data(), deduced.size(),
                                         c);
            }
            /* [over.match.class.deduct]/3: "If overload resolution fails,
               the program is ill-formed": no guide, no constructor, and an
               aggregate candidate that is none or is not viable */
            if (d == AggregateDeduction::Fails && group.empty() &&
                !own_specialization && !alias &&
                unsupported.size() == refusals_before)
                return ill_formed(n,
                                  "no constructor or deduction guide is "
                                  "viable for the class template argument "
                                  "deduction",
                                  "over.match.class.deduct");
        }
        /* [over.match.class.deduct]/1.2: if the primary class template has no
           user-declared constructors, an additional fictional function
           template corresponding to a hypothetical default constructor */
        if (!has_constructor && arguments.empty()) {
            OwnedArray<TemplateArgument> values;
            OwnedArray<bool> set;
            for (uint32_t i = 0; i < ct_rec.parameter_count; i++) {
                values.append(TemplateArgument());
                set.append(false);
            }
            if (default_template_arguments(n, ct, values, set) ==
                AnalysisResult::WellFormed) {
                expressions.resize(expressions_before);
                name_uses.resize(uses_before);
                return instantiate_class(n, ct, values.data(), values.size(),
                                         c);
            }
        }
    }
    return not_supported_because(
        n, "over.match.class.deduct",
        "class template argument deduction in a form that has no rules");
}

/* [over.match.call]/1: the name of a set of more than one function (no
   function template) whose address e, & name or & C::name in
   parentheses, is a call's postfix-expression; {} for anything else */
SyntaxElement SemanticAnalysis::address_of_overload_set(SyntaxElement e)
{
    if (!e.is(SyntaxKind::UnaryExpression) || e.size() != 2 ||
        !first_element(e.elements()).is(PreprocessingOpOrPunc::Ampersand))
        return {};
    SyntaxElement named = last_element(e.elements());
    while (named.is(SyntaxKind::PrimaryExpression) && named.size() == 3 &&
           first_element(named.elements())
               .is(PreprocessingOpOrPunc::LeftParenthesis))
        named = first_element(named.elements(1));
    size_t uses_before = name_uses.size();
    LookupResult x;
    if (named.is_identifier()) {
        x = lookup_unqualified(tokens.identifier(named.token()),
                               LookupFilter::Any);
    } else if (named.is(SyntaxKind::QualifiedId) && named.size() == 2 &&
               first_element(named.elements())
                   .is(SyntaxKind::NestedNameSpecifier) &&
               last_element(named.elements()).is_identifier()) {
        NominatedScope scope;
        size_t errors = diagnostics.error_count;
        if (nested_name_specifier(first_element(named.elements()))
                    .into(scope) == AnalysisResult::WellFormed &&
            !scope.entity.is_global() && diagnostics.error_count == errors)
            x = lookup_qualified(
                scope.entity,
                tokens.identifier(last_element(named.elements()).token()),
                LookupFilter::Any);
    }
    name_uses.resize(uses_before);
    if (!x.entity || x.ambiguous || x.unknown || x.unknown_entity ||
        entity_table[x.entity].kind != Entity::Kind::Function ||
        !entity_table[x.entity].details().next_overload)
        return {};
    /* [ext:gnu_attributes] (a function with a pass_object_size parameter
       has no address, so it is no candidate: not followed yet) */
    auto object_size_parameter = [&](sema::Declared f) {
        if (!entity_table[f].first_declaration)
            return true;
        SyntaxRef d =
            entity_table.declaration(entity_table[f].first_declaration).node;
        for (TokenIndex t = d.first_token(); t < d.end_token(); t++) {
            if (tokens[t].kind != TokenKind::Identifier)
                continue;
            /* (pass_object_size, pass_dynamic_object_size and their
               __...__ spellings: any name with object_size in it) */
            size_t length = 0;
            const char *text = identifier_text(tokens.identifier(t), &length);
            for (size_t i = 0; i + 11 <= length; i++)
                if (!memcmp(text + i, "object_size", 11))
                    return true;
        }
        return false;
    };
    for (sema::Declared o : overloads_of(x.entity))
        if (entity_table[o].held_by_template || function_template_of(o) ||
            object_size_parameter(o))
            return {};
    return named;
}

/*
 * [expr.call]/1: "A function call is a postfix expression followed by
 * parentheses containing a possibly empty, comma-separated list of
 * initializer-clauses which constitute the arguments to the function.  ...
 * For a call to a non-member function or to a static member function, the
 * postfix expression shall be either an lvalue that refers to a function
 * (in which case the function-to-pointer standard conversion is suppressed
 * on the postfix expression), or a prvalue of function pointer type."
 *
 * The function a name finds is one, not an overload set (analysis holds
 * the name of a function declared twice with different parameters), so
 * overload resolution ([over.match]) has one candidate: viable or not.
 */
AnalysisResult SemanticAnalysis::call(SyntaxRef n, ExpressionMeaning &m)
{
    /* postfix-expression ( expression-list_opt ); a functional cast's
       simple-type-specifier ( expression-list_opt ) is none */
    PostfixOperationCall syntax = n.postfix_operation().call();
    SyntaxElement callee = syntax.callee();
    SyntaxElement arguments_written = syntax.arguments();
    SyntaxElement parenthesis = syntax.parenthesis();
    /* (this call's own: a call among its arguments has its own) */
    ScopedValue<bool> through_using(callee_through_using, false);
    ScopedValue<Optional<sema::Declared>> using_scope(
        callee_using_scope, Optional<sema::Declared>{});
    ScopedValue<Optional<sema::Declared>> found_callee(
        callee_found, Optional<sema::Declared>{});
    Optional<sema::Declared> callee_found_out = callee_found;
    Optional<sema::Declared> callee_using_scope_out = callee_using_scope;
    if (!using_default_views.empty())
        callee_through_using = callee_using_scope_of(
            callee, callee_using_scope_out, callee_found_out);
    callee_using_scope = callee_using_scope_out;
    callee_found = callee_found_out;
    if (!syntax) {
        PostfixOperationTypeConversion conversion =
            n.postfix_operation().type_conversion();
        callee = conversion.type();
        arguments_written = conversion.arguments();
        parenthesis = conversion.parenthesis();
        if (!parenthesis)
            return not_supported_because(
                n, "expr.call", "a call without a parenthesized argument list");
    }
    /* [expr.prim.paren]/1: (std::max)(a, b) calls what std::max names; the
       parentheses only keep argument-dependent lookup away
       ([basic.lookup.argdep]/1), which a qualified name has none of */
    SyntaxElement within = callee;
    while (within.is(SyntaxKind::PrimaryExpression) && within.size() == 3 &&
           first_element(within.elements())
               .is(PreprocessingOpOrPunc::LeftParenthesis))
        within = first_element(within.elements(1));
    /* ((f<T>)(a): the template-id's function templates are the
       candidates, their remaining arguments deduced from the call's,
       googletest's (PrintSmartPointer<T>)(ptr, os, 0); the parentheses
       keep argument-dependent lookup away, [basic.lookup.argdep]/1) */
    bool parenthesized_template_id =
        within != callee && within.is(SyntaxKind::SimpleTemplateId);
    /* (and (f)(17), f's function templates: PR10273) */
    if (within != callee && within.is_token() && within.is_identifier() &&
        function_template_of(
            lookup_unqualified(tokens.identifier(within.token()),
                               LookupFilter::Any)
                .unknown_entity))
        parenthesized_template_id = true;
    if (within.is(SyntaxKind::QualifiedId) || parenthesized_template_id)
        callee = within;
    /* [over.match.call]/1: "If the postfix-expression denotes the address
       of a set of overloaded functions and/or function templates,
       overload resolution is applied using that set": (&f)(a), (&C::f)(a)
       of a set of more than one function, its non-static member
       functions not among the candidates (clang's cwg162) */
    if (SyntaxElement named = address_of_overload_set(within)) {
        callee = named;
        address_of_set_call = n;
    }
    if (builtin_addressof_call(n))
        return builtin_addressof(n, m);
    if (builtin_shufflevector_call(n))
        return builtin_shufflevector(n, m);
    if (builtin_complex_call(n))
        return builtin_complex(n, m);
    /* [expr.prim.id.dtor]/2: a destructor's name is a call's callee alone */
    PostfixOperationMemberAccess access =
        callee.postfix_operation().member_access();
    if (access && destructor_id(access.member())) {
        /* [impl.clang] "'template' keyword not permitted in destructor name":
           recovered, the call is the destructor's */
        if (access.template_keyword())
            (void)recovered_error_at(access.template_keyword().token(),
                                     "the template keyword is not permitted "
                                     "in a destructor name",
                                     "expr.prim.id.dtor");
        return destructor_call(n, m);
    }
    OwnedArray<SyntaxElement> arguments;
    /* [temp.variadic]/5: the arguments, pack expansions instantiated: each
       analysed now, one per element of the packs its pattern names */
    OwnedArray<ExpressionMeaning> expanded;
    if (SyntaxElement c = arguments_written) {
        if (c.is(SyntaxKind::InitializerList)) {
            OwnedArray<SyntaxElement> written;
            OwnedArray<bool> expansion;
            if (!expansion_list(c, written, expansion))
                return not_supported_because(
                    n, "temp.variadic",
                    "a call argument list with an unhandled pack expansion");
            bool any = false;
            for (bool x : expansion)
                any = any || x;
            for (size_t i = 0; i < written.size(); i++) {
                SyntaxElement a = written[i];
                if (!any) {
                    arguments.append(a);
                    continue;
                }
                if (a.is(SyntaxKind::BracedInitList))
                    return not_supported_because(
                        n, "temp.variadic",
                        "a pack expansion of a braced-init-list argument");
                if (!expansion[i]) {
                    ExpressionMeaning e;
                    VTRY(r, expression(a, e));
                    arguments.append(a);
                    expanded.append(e);
                    continue;
                }
                uint32_t count = 0;
                TokenIndex end = first_token(a) + 1;
                if (!a.is_token())
                    end = a.end_token();
                if (!expansion_count(first_token(a), end, count))
                    return not_supported_because(
                        n, "temp.variadic",
                        "an argument pack expansion whose length cannot be "
                        "determined");
                for (uint32_t k = 0; k < count; k++) {
                    ExpressionMeaning e;
                    VTRY(r, expansion_element_expression(a, k, e));
                    arguments.append(a);
                    expanded.append(e);
                }
            }
        } else {
            arguments.append(c);
        }
    }
    ExpressionMeaning f;
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        /* [over.match.funcs]/8: "In each case where a candidate is a
           function template, candidate function template specializations
           are generated using template argument deduction"; the name is a
           function template's alone */
        TokenIndex name = {};
        TemplateRef ft = {};
        bool qualified = false;
        OwnedArray<TemplateArgument> specified;
        /* [class.mfct.non-static]/2: a member function template's name
           in a member function of its class (or a class derived from
           it), called on (*this); [expr.prim.id.qual]/2: through a class's
           name, [class.mfct.non-static]/3 */
        Optional<sema::Declared> held;
        Optional<sema::Declared> named_in;
        OwnedArray<SyntaxElement> written;
        SyntaxRef written_at = {};
        VTRY_SET(r, member_callee(callee, held, named_in, written, written_at));
        if (held) {
            bool ambiguous = false;
            const Optional<sema::Class> from = current_class();
            /* [class.access.base]/5: only a qualified name has a naming
               class of its own; an unqualified one is named where the
               lookup found it, as before */
            sema::Scope qualified_in = scope_at(index_of(named_in));
            if (!named_in)
                named_in = declared_or_none(entity_table[held].enclosing);
            /* (*this) is the object where this class is, or is derived
               from, the class the name is of; elsewhere (a static member
               function, a nested class's member, a default argument) there
               is no object, and only a static member function can be
               called ([class.static.mfct]/2) */
            bool related =
                from && (index_of(named_in) == from->index() ||
                         base_step(from, named_in->to_class(), ambiguous));
            if (ambiguous)
                return not_supported_because(
                    n, "temp.mem",
                    "a call naming a member through an ambiguous base class");
            ExpressionMeaning object;
            bool has_object = related && has_this_object();
            if (has_object)
                VTRY_SET(r, this_object(n.first_token(), object));
            OwnedArray<ExpressionMeaning> early;
            for (const ExpressionMeaning &e : expanded)
                early.append(e);
            Optional<const ExpressionMeaning &> implied;
            if (has_object)
                implied = object;
            Optional<const OwnedArray<SyntaxElement> &> as_written;
            if (written_at)
                as_written = written;
            /* [class.access.base]/5: named in the class the callee's
               nested-name-specifier names (a using-declaration there
               gave the member its access) */
            return member_template_call(n, held.value(), implied, arguments,
                                        early, as_written, written_at, m,
                                        qualified_in.as_class());
        }
        adl_template_found = false;
        {
            ScopedValue<bool> adl_allowed(adl_template_calls,
                                          !parenthesized_template_id);
            VTRY_SET(r,
                     template_callee(callee, name, ft, specified, qualified));
        }
        if (parenthesized_template_id)
            qualified = true;
        if (ft || adl_template_found) {
            adl_template_found = false;
            OwnedArray<ExpressionMeaning> early;
            for (const ExpressionMeaning &e : expanded)
                early.append(e);
            {
                ResolvingCall scope(resolving_calls);
                VTRY_SET(r, template_call(n, name, ft, specified, qualified,
                                          arguments, early, f));
            }
            return call_with(n, f, f.type, {}, {}, arguments, early, m);
        }
    }
    /* the arguments analysed before the function is known, for
       argument-dependent lookup or overload resolution: each one's
       meaning, or none for a braced-init-list (which has no type) */
    OwnedArray<ExpressionMeaning> early;
    /* the functions argument-dependent lookup found, with unqualified
       lookup's */
    OwnedArray<sema::Function> found_by_adl;
    bool looked_up = false;
    /* the namespace whose functions declared after the template are no
       candidates ([temp.dep.candidate]/1) */
    sema::Scope hides_late;
    /* (0 is the global namespace: hiding is its own flag) */
    bool hiding_late = false;
    Optional<sema::Scope> late_associated = {};
    TokenIndex adl_token = {};
    uint32_t adl_name = 0;
    if (callee.is_token() && callee.is_identifier()) {
        adl_token = callee.token();
        adl_name = tokens.identifier(adl_token);
    } else if (auto op = callee.operator_function_id()) {
        DeclaratorMeaning dm;
        VTRY_SET(r, operator_function_id(op, dm));
        adl_token = dm.id;
        adl_name = tokens.identifier(adl_token);
    }
    if (adl_token) {
        /* [basic.lookup.argdep]/3: "Let X be the lookup set produced by
           unqualified lookup and let Y be the lookup set produced by argument
           dependent lookup (defined as follows).  If X contains (3.1) a
           declaration of a class member, or (3.2) a block-scope function
           declaration that is not a using-declaration, or (3.3) a declaration
           that is neither a function nor a function template then Y is empty.
           Otherwise Y is the set of declarations found in the namespaces
           associated with the argument types as described below.  The set of
           declarations found by the lookup of the name is the union of X and
           Y." */
        TokenIndex t = adl_token;
        uint32_t name = adl_name;
        OwnedArray<sema::Declared> declared;
        collected_names = declared;
        LookupResult x = lookup_unqualified(name, LookupFilter::Any);
        collected_names = none_value;
        /* [namespace.udir]/6: functions of several namespaces (nominated by
           using-directives) are one overload set */
        bool several = functions_of_several_namespaces(x, declared);
        /* [temp.res]/10: an instantiation does not see the functions
           declared after its template; a namespace with both earlier and
           later ones is not told apart */
        if (several && lookup_horizon) {
            OwnedArray<sema::Declared> earlier;
            for (sema::Declared d : declared) {
                bool late = false, before = false;
                for (sema::Declared o : overloads_of(d)) {
                    DeclarationIndex at = entity_table[o].first_declaration;
                    if (at && entity_table.declaration(at).node.first_token() >
                                  lookup_horizon)
                        late = true;
                    else
                        before = true;
                }
                if (late && before)
                    several = false;
                if (!late)
                    earlier.append(d);
            }
            several = several && !earlier.empty();
            if (several) {
                declared.resize(0);
                for (sema::Declared d : earlier)
                    declared.append(d);
            }
        }
        /* ([lex.name]/3 reserves __builtin_x to the implementation: a
           builtin function, found by the call's analysis of the name) */
        bool dependent =
            several || (!x.ambiguous && !x.unknown && !builtin_spelled(name));
        if (x.entity) {
            const Entity &fx = entity_table[x.entity];
            dependent = fx.kind == Entity::Kind::Function &&
                        is_namespace(declared_or_none(fx.enclosing)) &&
                        (is_namespace(declared_or_none(x.found_in)) ||
                         entity_table.bound_by_using(x.found_in, name));
            /* (3.2) the block also declares a function of the name that is
               no using-declaration */
            for (const UsingHiddenType &b : block_function_scopes)
                if (b.scope == x.found_in && b.name == name)
                    dependent = false;
        }
        if (dependent && !expanded.empty()) {
            OwnedArray<QualifiedType> types;
            for (const ExpressionMeaning &e : expanded) {
                types.append(e.type);
                early.append(e);
            }
            OwnedArray<sema::Function> set;
            if (x.entity)
                set.append(function_of(index_of(x.entity)));
            if (several)
                for (sema::Declared d : declared)
                    if (Optional<sema::Function> member = as_function(d))
                        set.append(member.value());
            if (!argument_dependent_lookup(name, types, set) || set.empty() ||
                (!x.entity && !several))
                return not_supported_because(
                    n, "basic.lookup.argdep",
                    "argument-dependent lookup that failed or found nothing "
                    "for a name");
            for (sema::Function e : set)
                overload_set(e, found_by_adl);
            if (several) {
                r = with_value(overloaded_callee, t, [&] {
                    return named_entity(t, declared_of(set[0]), f);
                });
                if (r != AnalysisResult::WellFormed)
                    return r;
                looked_up = true;
            }
        } else if (dependent) {
            OwnedArray<QualifiedType> types;
            /* [temp.dep]/2: an argument naming a template argument (a
               parameter of type T) makes the call dependent */
            uint32_t names_before = argument_names_found;
            for (SyntaxElement a : arguments) {
                ExpressionMeaning e;
                FunctionSet named_set;
                size_t types_before = types.size();
                bool one_specialization = false;
                if (named_function_set(a, named_set)) {
                    /* [basic.lookup.argdep]/2: "If an argument is the name
                       or address of an overload set, its associated
                       entities and namespaces are the union of those
                       associated with each of the members of the set";
                       the argument is analysed for its parameter
                       ([over.over], call_with) */
                    e.overload_name = named_set.at;
                    for (sema::Function f2 : named_set.functions)
                        types.append(entity_table[f2].type);
                } else if (TokenIndex at{};
                           template_id_argument_types(a, types, at,
                                                      one_specialization) &&
                           !one_specialization) {
                    /* (a template-id naming function templates: the same,
                       its specialization chosen for the parameter; one
                       that names a single specialization is a typed
                       argument, below) */
                    e.overload_name = at;
                } else if (!a.is(SyntaxKind::BracedInitList)) {
                    /* (the types a single specialization's template-id
                       added: its own type is added instead) */
                    types.resize(types_before);
                    VTRY_SET(r, passed_expression(a, e));
                    types.append(e.type);
                }
                early.append(e);
            }
            OwnedArray<sema::Function> set;
            if (x.entity)
                set.append(function_of(index_of(x.entity)));
            if (several)
                for (sema::Declared d : declared)
                    if (Optional<sema::Function> member = as_function(d))
                        set.append(member.value());
            OwnedArray<sema::Declared> held;
            if (!argument_dependent_lookup(name, types, set, {}, held))
                return not_supported_because(
                    n, "basic.lookup.argdep",
                    "argument-dependent lookup that could not be completed");
            /* [temp.dep.candidate]/1: of the functions declared after the
               template, only argument-dependent lookup's are candidates,
               and only for a dependent call.  Whether this one is is not
               known here: those of an associated namespace are candidates
               marked late (as an operator's) */
            Optional<sema::Function> first_early = {};
            if (x.past_horizon) {
                OwnedArray<sema::Class> associated_classes;
                OwnedArray<sema::Scope> associated_spaces;
                if (!associated_namespaces(types, associated_classes,
                                           associated_spaces))
                    return not_supported_because(
                        n, "basic.lookup.argdep",
                        "a call whose associated namespaces could not be "
                        "determined");
                bool associated = false;
                for (sema::Scope space : associated_spaces)
                    if (space == x.found_in)
                        associated = true;
                /* (function templates found by argument-dependent lookup
                   beside them: only when the namespace is an associated
                   one, whose later functions are late candidates; for
                   another namespace they would be hidden, which the
                   held-results path does not do) */
                if (several || (!held.empty() && !associated))
                    return not_supported_because(
                        n, "temp.dep.candidate",
                        "functions declared after the template beside "
                        "function templates or other namespaces' functions");
                /* [temp.dep.candidate]/1: a dependent call's
                   argument-dependent lookup at the point of instantiation
                   finds them: they are candidates like the others
                   (cwg164) */
                bool dependent_call =
                    argument_names_found != names_before && held.empty();
                if (associated && !dependent_call && !x.found_in.is_global())
                    late_associated = x.found_in;
                else if (!associated) {
                    hides_late = x.found_in;
                    hiding_late = true;
                }
                for (sema::Declared o : overloads_of(x.entity))
                    if (!first_early &&
                        !declared_past_horizon(function_of(o), x.found_in))
                        first_early = function_of(o);
            }
            if (!held.empty()) {
                /* (the other templates and non-template functions ADL found
                   join the first's, the candidates of template_call) */
                TemplateRef found_template = function_template_of(held[0]);
                if (!found_template)
                    return not_supported_because(
                        n, "basic.lookup.argdep",
                        "a held argument-dependent lookup result that is not a "
                        "function template");
                OwnedArray<TemplateArgument> specified;
                {
                    ResolvingCall scope(resolving_calls);
                    /* [basic.lookup.argdep]/3: what unqualified lookup
                       found stays a candidate beside them */
                    if (x.entity &&
                        entity_table[x.entity].kind == Entity::Kind::Function)
                        using_directive_functions.append(
                            function_of(index_of(x.entity)));
                    if (several)
                        for (sema::Declared d : declared)
                            using_directive_functions.append(function_of(d));
                    ScopedValue<Optional<sema::Scope>> late(late_candidates_in,
                                                            late_associated);
                    VTRY_SET(r, template_call(n, t, found_template, specified,
                                              false, arguments, early, f));
                }
                return call_with(n, f, f.type, {}, {}, arguments, early, m);
            }
            /* the functions of the sets found: [over.call.func]/3's
               candidate functions */
            for (sema::Function e : set)
                overload_set(e, found_by_adl);
            if (first_early) {
                /* the callee named here: its own lookup would not tell
                   the later declarations apart */
                r = with_value(overloaded_callee, t, [&] {
                    return named_entity(t, first_early.value(), f);
                });
                if (r != AnalysisResult::WellFormed)
                    return r;
                looked_up = true;
            } else if (!x.entity && !set.empty()) {
                /* found by argument-dependent lookup alone: no claim is
                   made about the name, which names nothing elsewhere */
                r = with_value(overloaded_callee, t, [&] {
                    return named_entity(t, declared_of(set[0]), f);
                });
                if (r != AnalysisResult::WellFormed)
                    return r;
                looked_up = true;
            } else if (!substituting && !x.entity && set.empty() &&
                       !x.unknown && !x.ambiguous) {
                /* [basic.lookup.argdep]/2: arguments of no class,
                   enumeration or pointer to function type have no
                   associated namespace: nothing else is looked in */
                OwnedArray<sema::Class> classes;
                OwnedArray<sema::Scope> spaces;
                size_t spelled_length = 0;
                const char *spelled = tokens.files.identifiers.spelling(
                    name - 1, &spelled_length);
                bool associated = associated_namespaces(types, classes, spaces);
                /* [lex.name]/3: an identifier with a double underscore is
                   reserved to the implementation, which may declare it as
                   a builtin at its use (__sync_fetch_and_add_4) */
                bool implementation =
                    builtin_spelled(name) ||
                    (spelled_length >= 2 && spelled[0] == '_' &&
                     spelled[1] == '_') ||
                    clang_has_builtin(tokens.files.behavior, spelled,
                                      spelled_length);
                /* (ADL found none of the associated classes' and
                   namespaces' declarations; a declaration not parsed may
                   be the name's only where this lookup sees it.  In an
                   instantiation the associated namespaces may declare it
                   later, below) */
                const bool none_later =
                    (classes.empty() && spaces.empty()) || !instantiation_depth;
                if (associated && !implementation && none_later &&
                    !unparsed_may_declare_visible(name, spaces))
                    return ill_formed_at_token(
                        t, "use of an undeclared identifier",
                        "basic.lookup.unqual");
                /* [temp.dep.candidate]/1: the associated namespaces may
                   still get a declaration of the name before the point of
                   instantiation, the end of the translation unit */
                bool sync_builtin =
                    spelled_length > 7 && !memcmp(spelled, "__sync_", 7);
                if (associated && instantiation_depth && !sync_builtin &&
                    !builtin_spelled(name) &&
                    !clang_has_builtin(tokens.files.behavior, spelled,
                                       spelled_length))
                    note_late_undeclared_call(t, name, spaces);
            } else if (substituting && !x.entity && set.empty() && !x.unknown &&
                       !x.ambiguous) {
                /* [basic.lookup.argdep]: neither unqualified lookup nor
                   argument-dependent lookup found any declaration during
                   template substitution (SFINAE, e.g. fmt's format_as) */
                size_t spelled_length = 0;
                const char *spelled = tokens.files.identifiers.spelling(
                    name - 1, &spelled_length);
                if (!builtin_spelled(name) &&
                    !clang_has_builtin(tokens.files.behavior, spelled,
                                       spelled_length))
                    return ill_formed_at_token(
                        t, "use of an undeclared identifier",
                        "basic.lookup.unqual");
            }
        }
    }
    if (!expanded.empty() && early.empty())
        for (const ExpressionMeaning &e : expanded)
            early.append(e);
    if (!looked_up) {
        /* (restored, not cleared: this call may be in the callee's name of
           another, a default template argument of its qualifier,
           [temp.arg]/4, which must stay that call's callee) */
        ScopedValue named_callee(overloaded_callee, callee_name(callee));
        /* [over.call.func]/3: (f)(a) calls the functions f names, which
           are its candidates; the parentheses only keep argument-dependent
           lookup away (googletest's (VoidifyPointer)(ptr.get())) */
        if (!overloaded_callee && within != callee && within.is_identifier()) {
            LookupResult named = lookup_unqualified(
                tokens.identifier(within.token()), LookupFilter::Any);
            if (named.entity &&
                entity_table[named.entity].kind == Entity::Kind::Function)
                overloaded_callee = within.token();
        }
        ScopedValue has_arguments(callee_has_arguments, !arguments.empty());
        member_template_name = {};
        qualified_callee_functions.clear();
        r = expression(callee, f);
        for (sema::Function e : qualified_callee_functions)
            overload_set(function_or_none(e), found_by_adl);
        qualified_callee_functions.clear();
    }
    if (const Optional<sema::Declared> held = member_template_name) {
        member_template_name = {};
        if (r != AnalysisResult::WellFormed)
            return r;
        ExpressionMeaning object = member_template_object;
        sema::Scope through = scope_at(member_template_through);
        member_template_through = {};
        OwnedArray<SyntaxElement> written;
        for (SyntaxElement w : member_template_written)
            written.append(w);
        SyntaxRef written_at = member_template_written_at;
        member_template_written.clear();
        member_template_written_at = {};
        Optional<const OwnedArray<SyntaxElement> &> as_written;
        if (written_at)
            as_written = written;
        return member_template_call(n, held.value(), object, arguments, early,
                                    as_written, written_at, m,
                                    through.as_class());
    }
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [ext:clang_builtin_functions] __builtin_invoke is the call of its
       first argument with the others (builtin-invoke.cpp) */
    if (f.entity && entity_table[f.entity].details().gnu_builtin_row &&
        gnu_builtin_at(entity_table[f.entity].details().gnu_builtin_row).form ==
            BuiltinForm::Invoke) {
        OwnedArray<ExpressionMeaning> ops;
        if (early.size() == arguments.size()) {
            for (const ExpressionMeaning &e : early)
                ops.append(e);
        } else {
            for (SyntaxElement a : arguments) {
                if (a.is(SyntaxKind::BracedInitList))
                    return not_supported_because(
                        n, "expr.call",
                        "a braced argument in a call of a class object");
                ExpressionMeaning e;
                VTRY_SET(r, expression(a, e));
                ops.append(e);
            }
        }
        return builtin_invoke(n, function_of(index_of(f.entity)), arguments,
                              ops, m);
    }
    if (type_table[f.type.unqualified()].kind == Type::Kind::ClassType) {
        /* [over.call]/1: "where the postfix-expression is of class type,
           the operator function is selected by overload resolution
           ([over.call.object])" and the expression "interpreted as
           postfix-expression . operator () (expression-list_opt)" */
        OwnedArray<SyntaxElement> operand_syntax;
        OwnedArray<ExpressionMeaning> operands;
        operand_syntax.append(callee);
        operands.append(f);
        for (size_t i = 0; i < arguments.size(); i++) {
            SyntaxElement a = arguments[i];
            ExpressionMeaning e;
            if (a.is(SyntaxKind::BracedInitList)) {
                /* [over.ics.list]: left to overload resolution and call_with
                   via operand_syntax */
            } else if (i < expanded.size() &&
                       expanded.size() == arguments.size()) {
                /* [temp.variadic]/5: an element of a pack expansion,
                   analysed above */
                e = expanded[i];
            } else {
                VTRY_SET(r, expression(a, e));
            }
            operand_syntax.append(a);
            operands.append(e);
        }
        bool handled = false;
        r = overloaded_operator(n, parenthesis.token(),
                                PreprocessingOpOrPunc::LeftParenthesis, false,
                                operand_syntax, operands, handled, m);
        if (r != AnalysisResult::WellFormed || handled)
            return r;
        /* [over.call.object]/3: a surrogate call function chosen: the call is
           of the converted object */
        f = operands[0];
        if (class_operand(f))
            return ill_formed(n,
                              "no operator() or surrogate call function takes "
                              "these arguments",
                              "over.call.object");
    }
    QualifiedType function_type = f.type;
    /* [expr.call]/2: "For a call to a non-static member function, the
       postfix expression shall be an implicit ([class.mfct.non-static],
       [class.static]) or explicit class member access whose id-expression
       is a function member name" */
    SemanticIndex object = {};
    Optional<sema::Function> member = {};
    if (f.node &&
        semantics[f.node].kind == SemanticNode::Kind::BoundMemberFunction) {
        object = semantics[f.node]
                     .as<SemanticNode::Kind::BoundMemberFunction>()
                     .object();
        member = semantics[f.node].function_or_none_b();
    } else if (f.node &&
               semantics[f.node].kind ==
                   SemanticNode::Kind::MemberPointerAccess &&
               type_table[f.type.unqualified()].kind == Type::Kind::Function) {
        /* [expr.mptr.oper]/6: "If the result of .* or ->* is a function,
           then that result can be used only as the operand for the
           function call operator ()": the call's object is the access's
           (lowering adjusts it and finds the function) */
    } else if (type_table[f.type.unqualified()].kind != Type::Kind::Function ||
               f.category != ValueCategory::Lvalue) {
        VTRY_SET(r, operand_value(n, f));
        const struct Type pointer = type_table[f.type.unqualified()];
        /* ([ext:clang_blocks] a block pointer is called as a pointer to
           its function type is) */
        if ((pointer.kind == Type::Kind::Pointer ||
             pointer.kind == Type::Kind::BlockPointer) &&
            type_table[pointer.operand.unqualified()].kind ==
                Type::Kind::Function) {
            function_type = pointer.operand;
        } else {
            if (fundamental_of(f.type) == FundamentalType::None &&
                !is_pointer(f.type) &&
                type_table[f.type.unqualified()].kind !=
                    Type::Kind::Enumeration &&
                type_table[f.type.unqualified()].kind !=
                    Type::Kind::PointerToMember)
                return not_supported_because(
                    n, "expr.call",
                    "a call of an operand of an unhandled type");
            return ill_formed(n,
                              "the postfix expression shall be either an "
                              "lvalue that refers to a function or a prvalue "
                              "of function pointer type",
                              "expr.call");
        }
    }
    /* [over.call.func]/3: the candidate functions of the name's overload
       set, one or more */
    Optional<sema::Function> named = member;
    if (!named && f.node &&
        semantics[f.node].kind == SemanticNode::Kind::Entity && f.entity &&
        entity_table[f.entity].kind == Entity::Kind::Function)
        named = as_function(f.entity.value());
    OwnedArray<sema::Function> set;
    /* [class.conv.fct]/1: a conversion-function-id names the one
       conversion function to its type (member_access) */
    if (named && entity_table[named.value()].conversion_function)
        set.append(named.value());
    else if (named)
        overload_set(named, set);
    for (sema::Function e : found_by_adl)
        overload_set(e, set);
    if (hiding_late) {
        size_t kept = 0;
        for (sema::Function e : set)
            if (!declared_past_horizon(e, hides_late))
                set[kept++] = e;
        set.resize(kept);
    }
    if (!object && !member && !set.empty() && f.node &&
        entity_table[set[0]].explicit_object && has_this_object()) {
        /* [over.call.func]/3: an unqualified call in a member function:
           the implied object argument is (*this) */
        const Optional<sema::Class> from = current_class();
        const sema::Class in = entity_table[set[0]].enclosing.to_class();
        bool ambiguous = false;
        if (from && (in == from->index() || base_step(from, in, ambiguous)) &&
            !ambiguous) {
            ExpressionMeaning self;
            VTRY_SET(r, this_pointer(semantics[f.node].at, self));
            object = self.node;
            member = set[0];
        }
    }
    if (object && member && entity_table[member.value()].explicit_object)
        return explicit_object_call(n, f, object, set, arguments, early, m);
    /* [ext:gnu_attributes] a lone function with an enable_if condition is
       a candidate only where its condition holds: resolution evaluates it */
    bool conditioned = set.size() == 1 &&
                       entity_table[set[0]].gnu_flags.has(GnuFlag::EnableIf);
    if (set.size() > 1 || (hiding_late && set.size() == 1) || conditioned) {
        {
            ResolvingCall scope(resolving_calls);
            ScopedValue<Optional<sema::Scope>> late(late_candidates_in,
                                                    late_associated);
            VTRY_SET(r, resolve_call(n, arguments, early, set, object, f));
        }
        function_type = f.type;
        if (!member && f.node &&
            semantics[f.node].kind == SemanticNode::Kind::BoundMemberFunction) {
            /* (resolve_call's implied (*this)) */
            object = semantics[f.node]
                         .as<SemanticNode::Kind::BoundMemberFunction>()
                         .object();
            member = semantics[f.node].function_or_none_b();
        }
        if (member) {
            if (semantics[f.node].kind ==
                SemanticNode::Kind::BoundMemberFunction) {
                member = semantics[f.node].function_or_none_b();
                /* the object of a set from several bases is the derived
                   class's (member_access): the base subobject of the
                   function chosen, [class.derived]/1 */
                VTRY_SET(r, object_to_member_class(semantics[f.node].at,
                                                   member.value(), object));
            } else {
                /* [expr.ref]/1: the object of a static member function
                   chosen is evaluated, as a comma's left operand */
                if (object)
                    f.node =
                        expression_node(SemanticNode::Kind::Comma, f,
                                        semantics[f.node].at, object, f.node);
                object = {};
                member = {};
            }
        }
    } else if (set.size() == 1 && f.node) {
        /* the one function the name names is the function called (its use
           is not the name's, a callee's), and [dcl.fct.def.delete]/2's
           reference to it if deleted, followed in a substitution, where it
           is a failure (a requires-expression's): elsewhere the call of a
           template's definition may not be resolved yet */
        if (substituting) {
            VTRY(du, deleted_use(semantics[f.node].at, function_of(set[0])));
        } else {
            VTRY(du,
                 unavailable_use(semantics[f.node].at, declared_of(set[0])));
        }
    }
    return call_with(n, f, function_type, object, member, arguments, early, m);
}

/*
 * [over.match.funcs]/4 (C++23): the member functions of set, which have an
 * explicit object parameter, take the object expression (the address node
 * object's operand) as their first argument ([expr.call]/7 initializes the
 * parameter from it): the call x.f(a) is f(x, a) of static-like functions.
 * Kept out of the call's own function: that one recurses with every
 * nested instantiation.
 */
AnalysisResult SemanticAnalysis::explicit_object_call(
    SyntaxRef n, ExpressionMeaning &f, SemanticIndex object,
    const OwnedArray<sema::Function> &set,
    const OwnedArray<SyntaxElement> &arguments,
    OwnedArray<ExpressionMeaning> &early, ExpressionMeaning &m)
{
    for (sema::Function e : set)
        if (!entity_table[e].explicit_object)
            return not_supported_because(n, "over.match.funcs",
                                         "member functions with and without "
                                         "an explicit object parameter in "
                                         "one set");
    ExpressionMeaning self;
    if (semantics[object].kind == SemanticNode::Kind::Address) {
        SemanticIndex operand =
            semantics[object].as<SemanticNode::Kind::Address>().operand();
        self.node = operand;
        self.type = semantics[operand].type;
        self.category = semantics[operand].category;
        self.evaluation = semantics[operand].evaluation;
        self.value = semantics[operand].value;
    } else {
        /* the implied (*this): the pointer's object */
        self.type = type_table[semantics[object].type.unqualified()].operand;
        self.category = ValueCategory::Lvalue;
        self.evaluation = Constness::NotConstant;
        self.node = expression_node(SemanticNode::Kind::Indirection, self,
                                    semantics[f.node].at, object);
    }
    OwnedArray<ExpressionMeaning> all;
    all.append(self);
    for (const ExpressionMeaning &e : early)
        all.append(e);
    OwnedArray<SyntaxElement> syntax;
    syntax.append(SyntaxElement{});
    for (SyntaxElement a : arguments)
        syntax.append(a);
    /* the callee: the function, as a named entity */
    ExpressionMeaning named_callee;
    named_callee.type = entity_table[set[0]].type;
    named_callee.category = ValueCategory::Lvalue;
    named_callee.evaluation = Constness::Constant;
    named_callee.entity = declared_or_none(set[0]);
    named_callee.node =
        expression_node(SemanticNode::Kind::Entity, named_callee,
                        semantics[f.node].at, set[0].index());
    f = named_callee;
    if (set.size() > 1) {
        ResolvingCall scope(resolving_calls);
        VTRY(r, resolve_call(n, syntax, all, set, {}, f));
    }
    ScopedValue<Optional<sema::Function>> callee_scope(
        explicit_object_callee, as_function(index_of(f.entity)));
    return call_with(n, f, f.type, {}, {}, syntax, all, m);
}

/*
 * A call whose name is a function template's ([temp.fct]): the arguments
 * analysed, the template arguments deduced from them
 * ([temp.deduct.call]), the specialization instantiated ([temp.inst]) and
 * named.  [basic.lookup.argdep]/3's lookup set Y may add functions of the
 * arguments' associated namespaces, which overload resolution would weigh
 * against the specialization: not analysed.
 */
AnalysisResult SemanticAnalysis::template_callee(
    SyntaxElement callee, TokenIndex &name, TemplateRef &function_template,
    OwnedArray<TemplateArgument> &specified, bool &qualified)
{
    name = {};
    function_template = {};
    qualified = false;
    /* the explicit template arguments an earlier callee kept for
       template_call, which an error kept it from reaching */
    overloaded_written.clear();
    overloaded_written_expansion.clear();
    overloaded_written_at = SyntaxRef();
    if (auto op = callee.operator_function_id()) {
        /* [over.call.func]/3: operator<(a, b) names the function templates
           of that operator found by unqualified lookup too */
        DeclaratorMeaning function_name;
        VTRY(r, operator_function_id(op, function_name));
        name = function_name.id;
        LookupResult x =
            lookup_unqualified(tokens.identifier(name), LookupFilter::Any);
        if (!x.entity)
            function_template = function_template_of(x.unknown_entity);
        return AnalysisResult::WellFormed;
    }
    if (callee.is_token()) {
        if (tokens[callee.token()].kind != TokenKind::Identifier)
            return AnalysisResult::WellFormed;
        name = callee.token();
        LookupResult x =
            lookup_unqualified(tokens.identifier(name), LookupFilter::Any);
        function_template = function_template_of(x.unknown_entity);
        return AnalysisResult::WellFormed;
    }
    /* (the uses a callee that is no template's records are recorded
       again by its analysis as an expression) */
    size_t uses_before = name_uses.size();
    AnalysisResult r = template_callee_parts(callee, name, function_template,
                                             specified, qualified);
    if (!function_template)
        name_uses.resize(uses_before);
    return r;
}

/*
 * [over.call.func]/3: the callee of a call, named by a member function
 * template of a class: an unqualified name or template-id
 * (f, f<T>), or a class-qualified one (X::f, X::template f<T>); held is
 * the held name of the member function templates (and the functions of
 * their chain) it found, named_in the class of a qualified name, written
 * the explicit template arguments of a template-id (written_at its
 * syntax).  held is 0 for anything else.
 */
AnalysisResult SemanticAnalysis::member_callee(
    SyntaxElement callee, Optional<sema::Declared> &held,
    Optional<sema::Declared> &named_in, OwnedArray<SyntaxElement> &written,
    SyntaxRef &written_at)
{
    held = {};
    named_in = {};
    written_at = {};
    SyntaxElement id = callee;
    NominatedScope scope;
    bool qualified = false;
    if (callee.is(SyntaxKind::QualifiedId)) {
        DeclarationTail parts(callee, 0);
        bool keyword =
            callee.size() == 3 && parts.second.is(StandardKeyword::Template);
        if ((callee.size() != 2 && !keyword) ||
            !parts.first.is(SyntaxKind::NestedNameSpecifier))
            return AnalysisResult::WellFormed;
        id = last_element(callee.elements());
        qualified = true;
    }
    TokenIndex name = {};
    if (id.is_token()) {
        if (!id.is_identifier())
            return AnalysisResult::WellFormed;
        name = id.token();
    } else if (SyntaxElement t = id.simple_template_id().template_name()) {
        name = t.token();
    } else if (auto function = id.operator_function_id()) {
        /* [over.call]: operator@(args), an operator function's name
           called as a function (json's operator[](T* key) calling
           operator[](key_type(key))) */
        DeclaratorMeaning function_name;
        VTRY(r, operator_function_id(function, function_name));
        name = function_name.id;
    } else if (id.is(SyntaxKind::TemplateId) && id.size() >= 3 &&
               first_element(id.elements()).operator_function_id()) {
        /* [temp.names]/1: operator-function-id <
           template-argument-list > (abseil's operator<< <char>(v)) */
        name_operator_function(
            first_element(id.elements()).operator_function_id());
        name = first_element(id.elements())
                   .operator_function_id()
                   .operator_keyword()
                   .token();
    } else {
        return AnalysisResult::WellFormed;
    }
    LookupResult x;
    /* (the uses a callee that is no member template's records are recorded
       again by its analysis) */
    size_t uses_before = name_uses.size();
    if (qualified) {
        VTRY(r, nested_name_specifier(first_element(callee.elements()))
                    .into(scope));
        if (is_namespace(declared_or_none(scope.entity)) ||
            entity_table[scope.entity].kind != Entity::Kind::ClassType) {
            name_uses.resize(uses_before);
            return AnalysisResult::WellFormed;
        }
        /* [class.copy.assign]/2: C::operator=(x) names the implicit copy
           and move assignment operators too, which are candidates beside
           the class's operator= templates */
        if (tokens.identifier(name) ==
            operator_name(PreprocessingOpOrPunc::Equal)) {
            VTRY(declared,
                 named_assignment_operators(scope.entity.to_class(), callee));
        }
        x = lookup_qualified(scope.entity, tokens.identifier(name),
                             LookupFilter::Any);
        named_in = declared_or_none(scope.entity);
    } else {
        x = lookup_unqualified(tokens.identifier(name), LookupFilter::Any);
    }
    if (x.unknown && !x.entity && !x.ambiguous &&
        member_function_template_of(
            declared_or_none(index_of(x.unknown_entity))))
        held = x.unknown_entity;
    else if (x.entity && !x.ambiguous &&
             entity_table[x.entity].details().member_templates)
        held = x.entity;
    if (!held) {
        named_in = {};
        name_uses.resize(uses_before);
        return AnalysisResult::WellFormed;
    }
    if (id.is(SyntaxKind::SimpleTemplateId) || id.is(SyntaxKind::TemplateId)) {
        OwnedArray<bool> expansion;
        VTRY(r, written_arguments_of(id, written, expansion));
        written_at = id;
    }
    return AnalysisResult::WellFormed;
}

/*
 * [temp.names]/1: the template-arguments of the simple-template-id id,
 * one element each; [temp.variadic]/5: an item may be followed by an
 * ellipsis (a lone argument is the template-id's own child), marked in
 * expansion.
 */
AnalysisResult
SemanticAnalysis::written_arguments_of(SyntaxElement id,
                                       OwnedArray<SyntaxElement> &written,
                                       OwnedArray<bool> &expansion)
{
    OwnedArray<SyntaxElement> angled;
    between_angles(id, angled);
    for (SyntaxElement part : angled) {
        /* [temp.variadic]/5: an item may be followed by an ellipsis
           (a lone argument is the template-id's own child) */
        if (part.is(PreprocessingOpOrPunc::Ellipsis)) {
            if (written.empty() || expansion.back())
                return not_supported_because(
                    id, "temp.variadic",
                    "a misplaced ellipsis in explicit template arguments");
            expansion.back() = true;
        } else if (part.is(SyntaxKind::TemplateArgumentList)) {
            if (!expansion_list(part, written, expansion))
                return not_supported_because(id, "temp.variadic",
                                             "an unhandled pack expansion in "
                                             "explicit template arguments");
        } else {
            written.append(part);
            expansion.append(false);
        }
    }
    /* a type-id that ends in the ellipsis: its pattern the type-id
       before it */
    for (size_t w = 0; w < written.size(); w++)
        if (written[w].is(SyntaxKind::TypeId) && written[w].size() == 2 &&
            last_element(written[w].elements())
                .is(PreprocessingOpOrPunc::Ellipsis)) {
            if (expansion[w])
                return not_supported_because(
                    id, "temp.variadic",
                    "a doubly expanded explicit template argument");
            expansion[w] = true;
        }
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::template_callee_parts(
    SyntaxElement callee, TokenIndex &name, TemplateRef &function_template,
    OwnedArray<TemplateArgument> &specified, bool &qualified)
{
    SyntaxElement id = callee;
    NominatedScope scope;
    if (callee.is(SyntaxKind::QualifiedId)) {
        /* [namespace.qual]: a function template of a namespace;
           [expr.prim.id.qual]/2: a member function template of a class,
           with the keyword template ([temp.names]/4) or without */
        DeclarationTail parts(callee, 0);
        bool keyword =
            callee.size() == 3 && parts.second.is(StandardKeyword::Template);
        if ((callee.size() != 2 && !keyword) ||
            !parts.first.is(SyntaxKind::NestedNameSpecifier))
            return AnalysisResult::WellFormed;
        id = last_element(callee.elements());
        VTRY(r, nested_name_specifier(first_element(callee.elements()))
                    .into(scope));
        qualified = true;
    }
    OwnedArray<SyntaxElement> written;
    OwnedArray<bool> expansion;
    if (id.is_token()) {
        if (!qualified || tokens[id.token()].kind != TokenKind::Identifier)
            return AnalysisResult::WellFormed;
        name = id.token();
    } else if (id.is(SyntaxKind::SimpleTemplateId)) {
        if (!id.simple_template_id().template_name())
            return AnalysisResult::WellFormed;
        name = first_element(id.elements()).token();
        VTRY(r, written_arguments_of(id, written, expansion));
    } else if (qualified && id.operator_function_id()) {
        /* [namespace.qual]: N::operator@(args), operator functions and
           templates of a namespace (abseil's
           detect_specialization::operator<<) */
        name_operator_function(id.operator_function_id());
        name = id.operator_function_id().operator_keyword().token();
    } else if (id.is(SyntaxKind::TemplateId) && id.size() >= 3 &&
               first_element(id.elements()).operator_function_id() &&
               !qualified) {
        /* [temp.names]/1: operator-function-id < template-argument-list >,
           looked up by the operator's name */
        name_operator_function(
            first_element(id.elements()).operator_function_id());
        name = first_element(id.elements())
                   .operator_function_id()
                   .operator_keyword()
                   .token();
        VTRY(r, written_arguments_of(id, written, expansion));
    } else {
        return AnalysisResult::WellFormed;
    }
    LookupResult x;
    bool member = qualified && !is_namespace(declared_or_none(scope.entity));
    if (qualified)
        x = lookup_qualified(scope.entity, tokens.identifier(name),
                             LookupFilter::Any);
    else
        x = lookup_unqualified(tokens.identifier(name), LookupFilter::Any);
    function_template = function_template_of(x.unknown_entity, member);
    /* a static member template of the enclosing class named without its
       class (Highway's &CallClosure<Closure>) */
    if (!qualified && !function_template && x.unknown_entity) {
        sema::Scope of = scope_at(entity_table[x.unknown_entity].enclosing);
        if (!of.is_global() &&
            entity_table[of].kind == Entity::Kind::ClassType) {
            TemplateRef found = function_template_of(x.unknown_entity, true);
            if (found && !entity_table[function_templates[found].entity]
                              .nonstatic_member)
                function_template = found;
        }
    }
    if (member && function_template &&
        entity_table[function_templates[function_template].entity]
            .nonstatic_member)
        /* [class.mfct.non-static]/3: C::f(args) names a non-static member
           function, called on (*this) (or an error outside one) */
        return not_supported_because(
            id, "class.mfct.non-static",
            "a qualified call of a non-static member function template");
    if (!function_template) {
        /* [temp.names]/2 (P0846R0, C++20): an unqualified name that lookup
           found nothing for, followed by <, names the function templates
           that argument-dependent lookup finds: the call does that
           (template_call, function_template 0) */
        if (adl_template_calls && !qualified && !written.empty() && !x.entity &&
            !x.unknown_entity && !x.unknown && !x.ambiguous) {
            /* [impl.clang] before C++20 an extension (a name that names
               functions is still no template-name there) */
            if (!tokens.files.behavior.has(
                    LanguageFeature::FunctionNamesBeforeLess)) {
                AnalysisResult extended = extension_used(
                    DiagnosticId::SemaAdlOnlyTemplateId, id.first_token());
                if (extended != AnalysisResult::WellFormed)
                    return extended;
            }
            overloaded_written.clear();
            overloaded_written_expansion.clear();
            for (SyntaxElement a : written)
                overloaded_written.append(a);
            for (bool x3 : expansion)
                overloaded_written_expansion.append(x3);
            overloaded_written_at = id;
            adl_template_found = true;
            return AnalysisResult::WellFormed;
        }
        /* [temp.variable]: a variable template's specialization called
           (LLVM's CastTo<T>(x), a function object): an ordinary postfix
           call of the template-id's value */
        if (x.unknown_entity && !x.entity && !x.ambiguous &&
            variable_template_of(x.unknown_entity))
            return AnalysisResult::WellFormed;
        /* a template-id of no function template analysis knows: what it
           was before */
        if (!written.empty() || !qualified) {
            AnalysisResult refused = not_supported(id, "temp.names");
            template_name_detail(name, x, x.entity);
            return refused;
        }
        return AnalysisResult::WellFormed;
    }
    if (!written.empty()) {
        /* explicit template arguments for each of several templates
           ([temp.over]/1's "checking of any explicit template
           arguments"): not analysed */
        OwnedArray<TemplateRef> group;
        function_template_overloads(
            declared_or_none(function_templates[function_template].name),
            group);
        /* [namespace.udir]/6: and those of the namespaces a using-directive
           nominates (LLVM's static encodeCrel<Is64>(ArrayRef) beside
           ELF::encodeCrel<Is64, RelocsTy, F> under using namespace
           llvm::ELF): each takes the explicit arguments */
        if (!qualified && group.size() == 1) {
            OwnedArray<sema::Declared> declared;
            size_t uses_before = name_uses.size();
            {
                ScopedValue collecting(collected_names, declared);
                lookup_unqualified(tokens.identifier(name), LookupFilter::Any);
            }
            name_uses.resize(uses_before);
            for (sema::Declared held : declared) {
                OwnedArray<TemplateRef> extra;
                function_template_overloads(declared_or_none(held), extra);
                for (TemplateRef g : extra)
                    if (g != group[0])
                        group.append(g);
            }
        }
        if (group.size() > 1) {
            overloaded_written.clear();
            overloaded_written_expansion.clear();
            for (SyntaxElement a : written)
                overloaded_written.append(a);
            for (bool x3 : expansion)
                overloaded_written_expansion.append(x3);
            overloaded_written_at = id;
            return AnalysisResult::WellFormed;
        }
        /* [basic.lookup.argdep]/4: argument-dependent lookup may add
           templates of the name (std::holds_alternative<T>(v) beside
           gmock's own holds_alternative<T>()), which take the explicit
           arguments too (template_call, where there is more than one);
           a call's callee only, not parenthesized ([basic.lookup.argdep]/1) */
        if (adl_template_calls && !qualified) {
            overloaded_written.clear();
            overloaded_written_expansion.clear();
            for (SyntaxElement a : written)
                overloaded_written.append(a);
            for (bool x3 : expansion)
                overloaded_written_expansion.append(x3);
            overloaded_written_at = id;
        }
    }
    return explicit_function_arguments(id, function_template, written,
                                       expansion, specified);
}

/* [temp.arg.explicit]: the template arguments written for function template
   ft, one by one, those not written left to deduction */
AnalysisResult SemanticAnalysis::explicit_function_arguments(
    SyntaxElement id, TemplateRef ft, const OwnedArray<SyntaxElement> &written,
    const OwnedArray<bool> &expansion, OwnedArray<TemplateArgument> &specified)
{
    /* [temp.arg.explicit]/6: "The template argument list shall not
       specify more template-arguments than there are corresponding
       template-parameters" (clang: no candidate) */
    for (size_t w = 0; w < written.size(); w++) {
        SyntaxElement a = written[w];
        /* [temp.variadic]/5: a pack expansion's pattern, once per element
           of the packs it names ([temp.arg.explicit]/9: the elements
           specify the trailing pack's first ones); a template's own pack
           expansion is not analysed */
        uint32_t times = 1;
        if (expansion[w]) {
            TokenIndex first = first_token(a);
            TokenIndex end = first + 1;
            if (!a.is_token())
                end = a.end_token();
            if (end > first + 1 && SyntaxElement::from_token(end - 1).is(
                                       PreprocessingOpOrPunc::Ellipsis))
                end--;
            if (!expansion_count(first, end, times))
                return not_supported_because(
                    id, "temp.variadic",
                    "an explicit argument pack expansion of undetermined "
                    "length");
        }
        for (uint32_t k = 0; k < times; k++) {
            uint32_t position =
                explicit_argument_position(ft, specified.size());
            if (position == UINT32_MAX)
                return not_supported_because(
                    id, "temp.arg.explicit",
                    "an explicit template argument with no matching parameter");
            TemplateArgument x2;
            AnalysisResult r = AnalysisResult::WellFormed;
            {
                /* by parameter, as the argument's type sees them */
                OwnedArray<TemplateArgument> before;
                for (const TemplateArgument &one : specified)
                    before.append(one);
                group_expanded_packs(ft, before);
                ExpansionScope scope2(*this, expansion[w], k, true);
                r = template_argument_for(id, ft, position, a, before.data(),
                                          x2);
            }
            if (r != AnalysisResult::WellFormed)
                return r;
            specified.append(x2);
        }
    }
    if (!specified.empty())
        group_expanded_packs(ft, specified);
    return AnalysisResult::WellFormed;
}

SemanticAnalysis::SubstitutionMark SemanticAnalysis::mark_substitution() const
{
    SubstitutionMark m;
    m.messages = diagnostics.messages.size();
    m.errors = diagnostics.error_count;
    m.warnings = diagnostics.warning_count;
    m.fatals = diagnostics.fatal_count;
    m.expressions = expressions.size();
    m.uses = name_uses.size();
    m.failures = definition_failures;
    return m;
}

bool SemanticAnalysis::undo_substitution(const SubstitutionMark &m)
{
    /* (a definition instantiated on the way failed, or a fatal error:
       not the substitution's own failure) */
    if (m.failures != definition_failures ||
        diagnostics.fatal_count != m.fatals)
        return false;
    diagnostics.messages.resize(m.messages);
    diagnostics.error_count = m.errors;
    diagnostics.warning_count = m.warnings;
    expressions.resize(m.expressions);
    name_uses.resize(m.uses);
    return true;
}

bool SemanticAnalysis::expanded_pack_size(TemplateRef ft, uint32_t k,
                                          uint32_t &size)
{
    const FunctionTemplate &f = function_templates[ft];
    if (!template_parameter_is_pack(f.first_parameter + k))
        return false;
    TemplateParameterParts form;
    if (!template_parameter_form(
            template_parameter_nodes[f.first_parameter + k], form) ||
        form.type || form.template_template)
        return false;
    SyntaxElement specifiers = first_element(
        template_parameter_nodes[f.first_parameter + k].elements());
    /* the enclosing specialization's packs, as the parameter sees them */
    ScopedValue<sema::Scope> in_scope(
        current_scope,
        scope_at(
            entity_table[template_parameter_entities[f.first_parameter + k]]
                .enclosing));
    return expansion_count(specifiers.first_token(), specifiers.end_token(),
                           size);
}

/* [temp.arg.explicit]/9: the template parameter explicit template
   argument i of function template ft is for, those from a trailing
   pack's position on that pack's, but a pack expanded from an enclosing
   one takes its size only; UINT32_MAX for one too many (/6) */
uint32_t SemanticAnalysis::explicit_argument_position(TemplateRef ft,
                                                      uint32_t i)
{
    const FunctionTemplate &f = function_templates[ft];
    for (uint32_t k = 0; k < f.parameter_count; k++) {
        uint32_t size = 1;
        /* the first pack of unknown size: explicit arguments from its
           position on are its elements */
        if (template_parameter_is_pack(f.first_parameter + k) &&
            !expanded_pack_size(ft, k, size))
            return k;
        if (i < size)
            return k;
        i -= size;
    }
    return UINT32_MAX;
}

void SemanticAnalysis::group_expanded_packs(
    TemplateRef ft, OwnedArray<TemplateArgument> &arguments)
{
    const uint32_t parameters = function_templates[ft].parameter_count;
    OwnedArray<TemplateArgument> grouped;
    uint32_t next = 0;
    bool changed = false;
    for (uint32_t k = 0; k < parameters; k++) {
        uint32_t size = 0;
        const bool expanded = expanded_pack_size(ft, k, size);
        if (expanded && next + size <= arguments.size()) {
            grouped.append(make_pack({arguments.data() + next, size}));
            next += size;
            changed = true;
        } else if (!expanded &&
                   !template_parameter_is_pack(
                       function_templates[ft].first_parameter + k) &&
                   next < arguments.size()) {
            grouped.append(arguments[next++]);
        } else {
            break;
        }
    }
    if (!changed)
        return;
    while (next < arguments.size())
        grouped.append(arguments[next++]);
    arguments.resize(0);
    for (const TemplateArgument &a : grouped)
        arguments.append(a);
}

bool SemanticAnalysis::deduction_failure_undecided(
    TemplateRef g, CheckedSpan<const ExpressionMeaning> arguments)
{
    /* ([temp.deduct.call]/4.2: a function type argument may deduce a
       noexcept-specifier of the parameter's, which is not analysed) */
    bool undecided = false;
    for (const ExpressionMeaning &e : arguments) {
        TypeIndex t = referenced_type(e.type).unqualified();
        while (type_table[t].kind == Type::Kind::Pointer)
            t = type_table[t].operand.unqualified();
        undecided |= type_table[t].kind == Type::Kind::Function;
        /* ([ext:clang_bit_int]: the bound of a parameter's _BitInt(N)
           is not deduced) */
        undecided |= type_table[t].kind == Type::Kind::BitInt;
    }
    /* (template template parameters matching variadic templates,
       [temp.arg.template]/4, deduce more than the analysis does) */
    const struct FunctionTemplate &single = function_templates[g];
    for (const auto &parameter_node : template_parameter_nodes.run(
             single.first_parameter, single.parameter_count)) {
        TemplateParameterParts form;
        if (template_parameter_form(parameter_node, form) &&
            form.template_template)
            undecided = true;
    }
    return undecided;
}

/*
 * [temp.over]/1: "For each function template, if the argument deduction
 * and checking succeeds, the template-arguments (deduced and/or explicit)
 * are used to synthesize the declaration of a single function template
 * specialization which is added to the candidate functions set to be used
 * in overload resolution."  Each candidate's declaration is instantiated
 * ([temp.inst]/5: not its definition, which only the one chosen needs);
 * with first_arguments, where each one's arguments start in all.  A call
 * of a template's name and an operator expression ([over.match.oper]/3)
 * both form them here.
 */
AnalysisResult SemanticAnalysis::template_candidates(
    SyntaxRef n, const OwnedArray<TemplateRef> &group,
    CheckedSpan<const ExpressionMeaning> meanings,
    OwnedArray<OverloadCandidate> &candidates,
    Optional<OwnedArray<uint32_t> &> first_arguments,
    Optional<OwnedArray<TemplateArgument> &> all,
    Optional<const OwnedArray<SyntaxElement> &> written, SyntaxRef written_at,
    Optional<const OwnedArray<TemplateArgument> &> specified,
    Optional<const OwnedArray<bool> &> written_expansion,
    Optional<const QualifiedType &> target_function)
{
    for (TemplateRef number : group) {
        const TemplateRef g = number;
        /* the explicit template arguments ([temp.arg.explicit]), if given */
        OwnedArray<TemplateArgument> d;
        if (specified)
            for (const TemplateArgument &a : specified.value())
                d.append(a);
        bool failed = false;
        /* [temp.deduct]/8: an invalid type or expression in the
           immediate context of the declaration (or of a default
           template-argument) substituted is no candidate, and no
           diagnostic: what substitution issued is taken back */
        SubstitutionMark mark = mark_substitution();
        substituting++;
        AnalysisResult r = AnalysisResult::WellFormed;
        /* [temp.arg.explicit]/2-6: the explicit template-arguments,
           checked against this template's parameters; more than it has,
           or one of another kind, is no candidate ([temp.deduct]/2) */
        if (written) {
            for (size_t i = 0; !failed && i < written.value().size(); i++) {
                SyntaxElement a = written.value()[i];
                bool is_exp = written_expansion && written_expansion.value()[i];
                uint32_t times = 1;
                if (is_exp) {
                    TokenIndex first = first_token(a);
                    TokenIndex end = first + 1;
                    if (!a.is_token())
                        end = a.end_token();
                    if (end > first + 1 &&
                        SyntaxElement::from_token(end - 1).is(
                            PreprocessingOpOrPunc::Ellipsis))
                        end--;
                    if (!expansion_count(first, end, times)) {
                        r = not_supported_because(
                            written_at, "temp.variadic",
                            "an explicit argument pack expansion of "
                            "undetermined length");
                        break;
                    }
                }
                for (uint32_t k = 0; !failed && k < times; k++) {
                    uint32_t position = explicit_argument_position(g, d.size());
                    if (position == UINT32_MAX) {
                        failed = true;
                        break;
                    }
                    Optional<sema::Declared> p = template_parameter_entities
                        [function_templates[g].first_parameter + position];
                    bool type_parameter =
                        entity_table[p].kind == Entity::Kind::TypedefName;
                    if (entity_table[p].kind != Entity::Kind::TemplateEntity &&
                        type_parameter != a.is(SyntaxKind::TypeId)) {
                        failed = true;
                        break;
                    }
                    TemplateArgument x;
                    {
                        OwnedArray<TemplateArgument> before;
                        for (const TemplateArgument &one : d)
                            before.append(one);
                        group_expanded_packs(g, before);
                        ExpansionScope scope(*this, is_exp, k, true);
                        r = template_argument_for(written_at, g, position, a,
                                                  before.data(), x);
                    }
                    if (r != AnalysisResult::WellFormed)
                        break;
                    d.append(x);
                }
                if (r != AnalysisResult::WellFormed)
                    break;
            }
        }
        if (r == AnalysisResult::WellFormed && !failed && !d.empty())
            group_expanded_packs(g, d);
        bool value_use =
            target_function &&
            type_table[target_function.value().unqualified()].kind ==
                Type::Kind::None;
        if (r == AnalysisResult::WellFormed && !failed) {
            if (value_use) {
                r = arguments_without_deduction(n, g, d, failed,
                                                group.size() > 1);
            } else if (target_function) {
                /* [temp.deduct.funcaddr]/1 */
                OwnedArray<TemplateArgument> given;
                for (const TemplateArgument &a : d)
                    given.append(a);
                r = deduce_from_function_type(n, g, target_function.value(), d,
                                              failed, given);
            } else {
                r = deduce_from_call(n, g, meanings, d, failed);
                if (r == AnalysisResult::WellFormed && failed)
                    deduction_call_failures++;
            }
        }
        Optional<sema::Declared> e;
        const struct FunctionTemplate ft = function_templates[g];
        if (r == AnalysisResult::WellFormed && !failed) {
            ScopedValue<bool> collecting(collecting_candidates,
                                         !target_function);
            unevaluated++;
            r = instantiate(n, template_name_of(ft.entity), d.data(), d.size(),
                            e);
            unevaluated--;
        }
        if (r == AnalysisResult::WellFormed && !failed && target_function &&
            !value_use) {
            /* [over.over]/3: selected when the specialization's type is
               the target's, after the [conv.fctptr] conversion */
            QualifiedType t = entity_table[e].type;
            bool compatible = type_table[t.unqualified()].non_throwing &&
                              differ_in_exceptions(t, target_function.value());
            if (t.unqualified() != target_function.value().unqualified() &&
                !compatible)
                failed = true;
        }
        substituting--;
        if (r == AnalysisResult::IllFormed && undo_substitution(mark))
            continue;
        if (r != AnalysisResult::WellFormed)
            return r;
        if (failed)
            continue;
        OverloadCandidate c;
        c.function = function_or_none(index_of(e));
        c.type = entity_table[e].type;
        c.template_index = g;
        /* (an implicit guide has its constructor's default arguments) */
        if (ft.implicit_guide && c.function)
            entity_table.set(entity_table[c.function],
                             &EntityDetails::default_arguments,
                             ft.default_arguments);
        candidates.append(c);
        if (first_arguments) {
            first_arguments.value().append(all.value().size());
            for (const TemplateArgument &x : d)
                all.value().append(x);
        }
    }
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::braced_deduction_elements(SyntaxElement list,
                                                           ExpressionMeaning &m)
{
    OwnedArray<SyntaxElement> clauses;
    OwnedArray<uint32_t> packs;
    DesignationSet designations;
    VTRY(gathered, list_clauses(list, clauses, packs, designations));
    if (designations.any)
        return AnalysisResult::WellFormed;
    OwnedArray<ExpressionMeaning> found;
    for (size_t i = 0; i < clauses.size(); i++) {
        SyntaxElement c = clauses[i];
        ExpressionMeaning e;
        if (packs[i] != no_expansion) {
            /* [temp.variadic]/5: an element for each of the packs'
               arguments ([temp.deduct.call]/1 deduces from each) */
            uint32_t count = 0;
            TokenIndex end = first_token(c) + 1;
            if (!c.is_token())
                end = c.end_token();
            if (c.is(SyntaxKind::BracedInitList) ||
                !expansion_count(first_token(c), end, count))
                return AnalysisResult::WellFormed;
            for (uint32_t k = 0; k < count; k++) {
                ExpressionMeaning element;
                size_t uses_before = name_uses.size();
                VTRY(r, expansion_element_expression(c, k, element));
                if (!element.node || element.overload_name) {
                    name_uses.resize(uses_before);
                    return AnalysisResult::WellFormed;
                }
                found.append(element);
            }
            continue;
        }
        if (c.is(SyntaxKind::BracedInitList)) {
            /* an element of no node and no type: a nested list, with its
               own elements when they are known */
            VTRY(nested, braced_deduction_elements(c, e));
            found.append(e);
            continue;
        }
        size_t uses_before = name_uses.size();
        VTRY(r, passed_expression(c, e));
        if (!e.node || e.overload_name) {
            name_uses.resize(uses_before);
            return AnalysisResult::WellFormed;
        }
        found.append(e);
    }
    m.braced_known = true;
    m.braced_first = braced_elements.size();
    m.braced_count = found.size();
    for (const ExpressionMeaning &e : found)
        braced_elements.append(e);
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::template_call(
    SyntaxRef n, TokenIndex name, TemplateRef function_template,
    OwnedArray<TemplateArgument> &specified, bool qualified,
    const OwnedArray<SyntaxElement> &arguments,
    OwnedArray<ExpressionMeaning> &early, ExpressionMeaning &f)
{
    /* [temp.names]/2 (P0846R0): a name that lookup found nothing for,
       before <, is a template-name: its function templates are those
       argument-dependent lookup finds (function_template is 0) */
    bool adl_only = !function_template;
    OwnedArray<SyntaxElement> written;
    OwnedArray<bool> written_expansion;
    SyntaxRef written_at = overloaded_written_at;
    for (SyntaxElement a : overloaded_written)
        written.append(a);
    for (bool x : overloaded_written_expansion)
        written_expansion.append(x);
    overloaded_written.clear();
    overloaded_written_expansion.clear();
    overloaded_written_at = {};
    /* the caller's, taken before the arguments are analysed */
    OwnedArray<sema::Function> directed;
    for (sema::Function d : using_directive_functions)
        directed.append(d);
    using_directive_functions.clear();
    OwnedArray<QualifiedType> types;
    /* (arguments analysed already: a pack expansion's, call) */
    bool given = !early.empty();
    /* (a braced-init-list argument-dependent lookup passed over: its
       elements, for a parameter std::initializer_list<T>, as below) */
    if (given && early.size() == arguments.size())
        for (size_t i = 0; i < arguments.size(); i++)
            if (arguments[i].is(SyntaxKind::BracedInitList) &&
                !early[i].braced_known && !early[i].node) {
                VTRY(r, braced_deduction_elements(arguments[i], early[i]));
            }
    for (const ExpressionMeaning &e : early) {
        /* (an overload set argument-dependent lookup looked into, as
           overload_set_operand leaves it: its name only, no type; [temp.
           deduct.call]/6 below) */
        if (e.overload_name && !(e.type == QualifiedType()))
            return not_supported_because(n, "temp.deduct.call",
                                         "an overloaded function as an "
                                         "argument analysed before the call "
                                         "(pack expansion)");
        types.append(e.type);
    }
    for (SyntaxElement a : arguments) {
        if (given)
            break;
        ExpressionMeaning e;
        if (a.is(SyntaxKind::BracedInitList)) {
            /* [temp.deduct.call]/1: a braced-init-list is a non-deduced
               context for a parameter that is not std::initializer_list
               or an array: no type, no node (deduce_from_call skips it);
               the list initializes the parameter after deduction */
            VTRY(r, braced_deduction_elements(a, e));
            types.append(e.type);
            early.append(e);
            continue;
        }
        /* [temp.deduct.call]/6: "When P is a function type, function
           pointer type, or pointer-to-member-function type: If the argument
           is an overload set containing one or more function templates, the
           parameter is treated as a non-deduced context.  If the argument
           is an overload set (not containing function templates), trial
           argument deduction is attempted using each of the members of the
           set": not analysed */
        if (overload_set_operand(a, e)) {
            types.append(e.type);
            early.append(e);
            continue;
        }
        /* (a template-id naming specializations of several function
           templates that substitution leaves more than one of: an
           overload set containing function templates, a non-deduced
           context, CWG115; its analysis, refused, is dropped) */
        TokenIndex probe{};
        {
            OwnedArray<QualifiedType> associated;
            bool one_specialization = false;
            FunctionSet members;
            if (template_id_argument_types(a, associated, probe,
                                           one_specialization) &&
                (one_specialization || !function_set_at(probe, members) ||
                 members.templates.size() < 2))
                probe = {};
        }
        size_t uses_before = name_uses.size();
        size_t unsupported_before = unsupported.size();
        several_specializations_at = probe;
        several_specializations_seen = false;
        AnalysisResult passed = passed_expression(a, e);
        several_specializations_at = {};
        if (probe && several_specializations_seen) {
            unsupported.resize(unsupported_before);
            name_uses.resize(uses_before);
            e = ExpressionMeaning();
            e.overload_name = probe;
            types.append(e.type);
            early.append(e);
            continue;
        }
        if (passed != AnalysisResult::WellFormed)
            return passed;
        /* (a function's name whose other declarations analysis did not
           follow may be such a set too; a cast has chosen one already:
           static_cast<F &>(f), clang's SPECIFIC_MATCHER_OVERLOAD) */
        bool names = a.is_token() ||
                     a.is(SyntaxKind::QualifiedId, SyntaxKind::UnqualifiedId,
                          SyntaxKind::UnaryExpression);
        if (names && e.entity &&
            entity_table[e.entity].kind == Entity::Kind::Function &&
            entity_table[e.entity].details().next_overload) {
            name_uses.resize(uses_before);
            return not_supported_because(
                n, "temp.deduct.call", "an overloaded function as an argument");
        }
        types.append(e.type);
        early.append(e);
    }
    /* [basic.lookup.argdep]/1: for an unqualified name only */
    OwnedArray<sema::Function> others;
    OwnedArray<sema::Declared> adl_templates;
    Optional<sema::Declared> known_name = {};
    if (!adl_only)
        known_name =
            declared_or_none(function_templates[function_template].name);
    if (!qualified &&
        (!argument_dependent_lookup(tokens.identifier(name), types, others,
                                    known_name, adl_templates)))
        return not_supported_because(
            n, "basic.lookup.argdep",
            "argument-dependent lookup for a template call that failed");
    OwnedArray<TemplateArgument> &deduced = specified;
    CheckedSpan<const ExpressionMeaning> meanings(early.data(), early.size());
    OwnedArray<TemplateRef> group;
    if (!adl_only)
        function_template_overloads(
            declared_or_none(function_templates[function_template].name),
            group);
    for (sema::Declared held : adl_templates) {
        OwnedArray<TemplateRef> extra;
        function_template_overloads(held, extra);
        for (TemplateRef g : extra) {
            bool present = false;
            for (TemplateRef existing : group)
                if (function_templates[existing].entity ==
                    function_templates[g].entity)
                    present = true;
            if (!present)
                group.append(g);
        }
    }
    /* [namespace.udir]/6: the templates of the name that a using-directive's
       namespace (an unnamed one's, beside the one lookup found first) has
       are overloads with it */
    if (!qualified) {
        OwnedArray<sema::Declared> declared;
        size_t uses_before = name_uses.size();
        {
            ScopedValue collecting(collected_names, declared);
            lookup_unqualified(tokens.identifier(name), LookupFilter::Any);
        }
        name_uses.resize(uses_before);
        for (sema::Declared held : declared) {
            OwnedArray<TemplateRef> extra;
            function_template_overloads(declared_or_none(held), extra);
            for (TemplateRef g : extra) {
                bool present = false;
                for (TemplateRef existing : group)
                    if (function_templates[existing].entity ==
                        function_templates[g].entity)
                        present = true;
                if (!present)
                    group.append(g);
            }
        }
    }
    OwnedArray<sema::Class> associated_classes;
    OwnedArray<sema::Scope> associated_spaces;
    if (!qualified &&
        !associated_namespaces(types, associated_classes, associated_spaces))
        return not_supported_because(n, "basic.lookup.argdep",
                                     "associated namespaces of the arguments "
                                     "that could not be determined");
    OwnedArray<TemplateRef> visible;
    for (TemplateRef candidate : group) {
        const struct FunctionTemplate &entry = function_templates[candidate];
        bool found = !entry.hidden_friend;
        if (!qualified && entry.hidden_friend)
            for (sema::Class cls : associated_classes)
                if (cls == entry.friend_class)
                    found = true;
        /* [basic.scope.pdecl], [temp.dep.candidate]/1: where the body is
           analysed after the declarations that follow it (an inline
           function of a header, analysed when used), a template declared
           past it is no candidate of ordinary lookup, only of
           argument-dependent lookup in an associated namespace */
        TokenIndex declared_at = entry.declaration.first_token();
        if (DeclarationIndex first =
                entity_table[entry.entity].first_declaration)
            declared_at = entity_table.declaration(first).node.first_token();
        if (found && lookup_horizon && !adl_only && entry.declaration &&
            declared_at > lookup_horizon) {
            bool associated = false;
            for (sema::Scope space : associated_spaces)
                if (space == entity_table[entry.entity].enclosing)
                    associated = true;
            found = associated;
        }
        if (found)
            visible.append(candidate);
    }
    group = static_cast<OwnedArray<TemplateRef> &&>(visible);
    /* the name's non-template functions, candidates unless the name is a
       template-id's ([temp.arg.explicit]: only templates take template
       arguments) */
    OwnedArray<sema::Function> functions;
    bool template_id =
        tokens[name + 1].kind == TokenKind::OperatorOrPunctuator &&
        preprocessing_op_or_punc_primary(tokens[name + 1].op_or_punc) ==
            PreprocessingOpOrPunc::Less;
    /* (the token after operator is the operator's own, operator<: a
       template-id only where written arguments follow it) */
    {
        size_t length = 0;
        const char *spelled = identifier_text(tokens.identifier(name), &length);
        /* (operator_identifier: "operator" and a space or the operator's
           characters; operator_new_impl is a plain identifier) */
        bool operator_name = length > 8 && memcmp(spelled, "operator", 8) == 0;
        if (operator_name) {
            char next = spelled[8];
            operator_name =
                !(next == '_' || (next >= 'a' && next <= 'z') ||
                  (next >= 'A' && next <= 'Z') || (next >= '0' && next <= '9'));
        }
        /* [over.oper]/1: allocation and deallocation functions are not
           bound by /6 (LLVM's template operator new(size_t,
           BumpPtrAllocatorImpl &) beside libc++'s ::operator new(n)) */
        if (operator_name) {
            uint32_t at = 8;
            while (at < length && spelled[at] == ' ')
                at++;
            if ((length - at >= 3 && memcmp(spelled + at, "new", 3) == 0) ||
                (length - at >= 6 && memcmp(spelled + at, "delete", 6) == 0))
                operator_name = false;
        }
        if (operator_name) {
            template_id = static_cast<bool>(written_at);
            /* [over.oper]/6: an operator function shall have a parameter of
               class or enumeration type; of a specialization that has none
               (clang: substitution failure at the use) not analysed */
            bool user_defined = false;
            for (const ExpressionMeaning &e : early) {
                TypeIndex t = referenced_type(e.type).unqualified();
                user_defined |= type_table[t].kind == Type::Kind::ClassType ||
                                type_table[t].kind == Type::Kind::Enumeration;
            }
            /* (a template of the name is viable for no such arguments:
               its parameters of class type take no scalar, and a
               specialization with none is no operator; libstdc++'s
               std::less<int *> asks whether operator<(int *, int *)
               exists) */
            if (!user_defined)
                group.clear();
        }
    }
    if (!template_id && !adl_only)
        inline_set_functions(
            declared_of(function_templates[function_template].name), functions);
    /* [basic.lookup.argdep]/4: the lookup in an associated namespace takes
       "(possibly overloaded) functions and function templates": the
       functions declared beside a template found there too */
    if (!template_id)
        for (sema::Declared held : adl_templates)
            inline_set_functions(held, functions);
    /* [namespace.udir]/6: those of the other namespaces unqualified lookup
       found */
    if (!template_id)
        for (sema::Function d : directed)
            for (sema::Declared overload : overloads_of(sema::Declared(d)))
                others.append(function_of(overload));
    /* ([namespace.udir]/6: where lookup found the template first, those
       of a using-directive's namespace, an unnamed one's, are overloads
       with it) */
    if (!template_id && !qualified && directed.empty()) {
        OwnedArray<sema::Declared> declared;
        size_t uses_before = name_uses.size();
        {
            ScopedValue collecting(collected_names, declared);
            lookup_unqualified(tokens.identifier(name), LookupFilter::Any);
        }
        name_uses.resize(uses_before);
        for (sema::Declared d : declared) {
            if (entity_table[d].kind == Entity::Kind::Function &&
                is_namespace(declared_or_none(entity_table[d].enclosing)))
                others.append(function_of(d));
            /* a namespace that declares templates of the name has them
               under a held name: the functions beside them too
               (LLVM's llvm::unwrap and llvm::object::unwrap) */
            else if (entity_table[d].held_by_template)
                inline_set_functions(declared_of(d), functions);
        }
    }
    /* [basic.lookup.argdep]/3: the non-template functions argument-dependent
       lookup found are candidates too, every overload of each */
    if (!template_id)
        for (sema::Function head : others) {
            OwnedArray<sema::Function> overloads;
            overload_set(head, overloads);
            for (sema::Function e : overloads) {
                bool present = false;
                for (sema::Function g : functions)
                    if (g == e)
                        present = true;
                if (!present)
                    functions.append(e);
            }
        }
    Optional<sema::Declared> specialization;
    if (group.empty() && functions.empty())
        return ill_formed_at_token(name, "use of an undeclared identifier",
                                   "basic.lookup.unqual");
    if (!group.empty())
        function_template = group[0];
    if (group.size() > 1 || !functions.empty() || adl_only) {
        /* [temp.over]/1: template_candidates */
        OwnedArray<OverloadCandidate> candidates;
        OwnedArray<uint32_t> first_arguments;
        OwnedArray<TemplateArgument> all;
        function_candidates(functions, false, candidates, first_arguments);
        Optional<const OwnedArray<SyntaxElement> &> given_written;
        Optional<const OwnedArray<bool> &> given_expansion;
        if (written_at) {
            given_written = written;
            given_expansion = written_expansion;
        }
        /* [temp.over]/1 [impl.clang] (CWG2369): where a non-template
           function takes every argument exactly, no specialization can be
           better, and none is deduced (its constraints and default
           arguments are not instantiated) */
        if (template_id || !exact_function(candidates, meanings)) {
            VTRY(added,
                 template_candidates(n, group, meanings, candidates,
                                     first_arguments, all, given_written,
                                     written_at, none_value, given_expansion));
        }
        if (candidates.empty()) {
            /* [temp.deduct]/8: no viable candidate in an immediate context
               is a substitution failure */
            if (substituting)
                return AnalysisResult::IllFormed;
            /* (deduction failed for each: no viable function, which
               [impl.clang] clang reports with each template's reason) */
            /* (from C++11 deduction of auto, auto * and packs is not
               complete enough to say no) */
            return ill_formed(n,
                              "no matching function: deduction failed for "
                              "each function template",
                              "temp.over");
        }
        Optional<const OwnedArray<SyntaxElement> &> call_written;
        /* (given by argument-dependent lookup, one for each written
           argument, no pack expansion: as written too) */
        bool one_each = arguments.size() == early.size();
        for (SyntaxElement a : arguments)
            if (a.is(PreprocessingOpOrPunc::Ellipsis))
                one_each = false;
        if (one_each)
            call_written = arguments;
        size_t chosen = 0;
        VTRY(r, best_viable_function(n, candidates, none_value, early, chosen,
                                     none_value, true, call_written));
        if (!candidates[chosen].template_index) {
            /* a non-template function: [dcl.fct.def.delete]/2 "If a
               function is overloaded, it is referenced only if the
               function is selected by overload resolution." */
            sema::Function c = candidates[chosen].function.value();
            VTRY_SET(r, deleted_use(name, c));
            /* [temp.inst]/4, [temp.friend]/1: a friend declaration's
               template-id declared the specialization, a function of the
               set that no deduction instantiates: its use needs the
               definition */
            VTRY_SET(r, need_specialization_definition(n, c));
            r = with_value(overloaded_callee, name,
                           [&] { return named_entity(name, c, f); });
            return r;
        }
        const struct FunctionTemplate ft =
            function_templates[candidates[chosen].template_index];
        VTRY_SET(r, instantiate(n, template_name_of(ft.entity),
                                &all[first_arguments[chosen]],
                                ft.parameter_count, specialization));
    } else {
        /* [temp.deduct]/8: in an immediate context, a deduction that fails
           is a substitution failure */
        bool failed = false;
        uint32_t constraint_failures = deduction_constraint_failures;
        uint32_t mismatches = deduction_value_type_mismatches;
        uint32_t argument_failures = deduction_argument_failures;
        uint32_t default_failures = deduction_default_failures;
        size_t explicit_count = deduced.size();
        VTRY(r,
             deduce_from_call(n, function_template, meanings, deduced, failed));
        /* [temp.deduct]/5, /8: the only candidate's default template
           argument is ill-formed for its arguments */
        if (failed && !substituting &&
            deduction_default_failures != default_failures)
            return ill_formed(n,
                              "no viable function: a default template "
                              "argument of the only candidate is ill-formed "
                              "for its arguments",
                              "temp.deduct");
        /* [over.match]/3: the only candidate's deduction failed by an
           argument that does not convert to its non-dependent parameter */
        if (failed && !substituting &&
            deduction_argument_failures != argument_failures)
            return ill_formed(n,
                              "overload resolution fails when there is no "
                              "viable function, and the invocation is "
                              "ill-formed",
                              "over.match.viable");
        if (failed && !substituting &&
            deduction_value_type_mismatches != mismatches)
            return ill_formed(n,
                              "the type of a non-type template argument "
                              "differs from its parameter's, so deduction "
                              "fails",
                              "temp.deduct.type");
        if (failed && !substituting &&
            deduction_constraint_failures != constraint_failures)
            /* [temp.constr.decl], [over.match.viable]/3: the only
               candidate is not viable */
            return ill_formed(n,
                              "the deduced template arguments of the only "
                              "candidate do not satisfy its constraints",
                              "over.match.viable");
        /* [temp.over]/1: the only candidate is no function; [over.match]/3's
           no viable function */
        /* ([temp.deduct.call]/4.2: a function type argument may deduce a
           noexcept-specifier of the parameter's, which is not analysed) */
        bool function_argument = deduction_failure_undecided(
            function_template, {early.data(), early.size()});
        const struct FunctionTemplate &single =
            function_templates[function_template];
        /* (every template parameter given explicitly, none a pack: no
           deduction is left, and the substitution decided) */
        bool all_explicit = explicit_count == single.parameter_count;
        for (uint32_t i = 0; i < single.parameter_count; i++)
            if (template_parameter_is_pack(single.first_parameter + i))
                all_explicit = false;
        if (!deduced.empty() && !all_explicit)
            function_argument = true;
        if (failed && !substituting && function_argument)
            return not_supported_because(
                n, "temp.deduct.call",
                "a deduction failure of the only candidate, with a function "
                "argument");
        if (failed && !substituting)
            return ill_formed(n,
                              "no viable function: template argument "
                              "deduction fails for the only candidate",
                              "temp.over");
        if (failed)
            return AnalysisResult::IllFormed;
        /* [temp.deduct]/8: the only candidate, whose signature the
           substitution makes ill-formed, is none */
        bool pack = false;
        for (const auto &parameter_node : template_parameter_nodes.run(
                 single.first_parameter, single.parameter_count)) {
            TemplateParameterParts form;
            if (template_parameter_form(parameter_node, form) && form.pack)
                pack = true;
        }
        /* (a pack's arguments may not all be deduced here, and enable_if
           reads default arguments) */
        if (!substituting && !pack && !single.default_arguments &&
            !enable_ifs_unanalysed && !enable_ifs_deferred) {
            SubstitutionMark only = mark_substitution();
            substituting++;
            failed_stage = 0;
            enable_if_failed = false;
            AnalysisResult signature = instantiate(
                n,
                template_name_of(function_templates[function_template].entity),
                &deduced[0], deduced.size(), specialization);
            substituting--;
            if (signature != AnalysisResult::WellFormed)
                undo_substitution(only);
            /* (the return type or the parameters: stages 3 and 5; an
               enable_if's failure is none of these) */
            if (signature == AnalysisResult::IllFormed &&
                (failed_stage == 3 || failed_stage == 5) && !enable_if_failed)
                return ill_formed(n,
                                  "overload resolution fails when there is "
                                  "no viable function",
                                  "over.match.viable");
        }
        VTRY_SET(r,
                 instantiate(n,
                             template_name_of(
                                 function_templates[function_template].entity),
                             &deduced[0], deduced.size(), specialization));
        /* the only template of the name, its definition deleted
           (std::ranges::swap's poison pill) */
        if (substituting && specialization &&
            entity_table[specialization].deleted) {
            VTRY(referred,
                 deleted_use(name, function_of(index_of(specialization))));
        }
    }
    /* [dcl.fct.def.delete]/2: the specialization chosen, in a substitution
       (partial ordering by constraints is not followed everywhere) */
    /* an explicit specialization declared deleted is that function */
    bool written_specialization = false;
    if (specialization && entity_table[specialization].instantiation)
        written_specialization =
            instantiations
                .at_index(entity_table[specialization].instantiation.index())
                .explicit_specialization;
    if (substituting || written_specialization) {
        VTRY(deleted, deleted_use(name, function_of(index_of(specialization))));
    } else if (specialization) {
        /* [ext:gnu_attributes] a call of an unavailable specialization */
        VTRY(unavailable, unavailable_use(name, specialization.value()));
    }
    AnalysisResult r = AnalysisResult::WellFormed;
    /* no claim is made about the name, whose declaration clang finds is
       the template's */
    r = with_value(overloaded_callee, name, [&] {
        return named_entity(name, specialization.value(), f);
    });
    return r;
}

/*
 * Whether the call n names its member function by a qualified-id, in
 * parentheses or not: [class.virtual]/16, "Explicit qualification with the
 * scope operator ([expr.prim.id.qual]) suppresses the virtual call
 * mechanism".  Any other callee dispatches, and so does a call with no
 * callee written ([stmt.ranged]/1's range.begin()).
 */
static bool callee_is_qualified(SyntaxRef n)
{
    if (!n.size())
        return false;
    SyntaxElement name = first_element(n.elements());
    while (!name.is_token()) {
        if (name.is(SyntaxKind::PrimaryExpression) && name.size() == 3)
            name = first_element(name.elements(1));
        else if (name.is(SyntaxKind::PostfixExpression) && name.size() >= 3 &&
                 (first_element(name.elements(1))
                      .is(PreprocessingOpOrPunc::Dot,
                          PreprocessingOpOrPunc::Arrow)))
            /* (the id-expression after . or ->, past a template keyword) */
            name = last_element(name.elements());
        else
            return name.is(SyntaxKind::QualifiedId);
    }
    return false;
}

/*
 * [expr.call]/7: "When a function is called, each parameter is initialized
 * with its corresponding argument."  The call of f, its function chosen.
 */
AnalysisResult
SemanticAnalysis::call_function(SyntaxRef n, TokenIndex at, sema::Function f,
                                const OwnedArray<ExpressionMeaning> &arguments,
                                ExpressionMeaning &m)
{
    VTRY(r, deleted_use(at, f));
    const Entity &x = entity_table[f];
    ExpressionMeaning callee;
    callee.type = x.type;
    callee.category = ValueCategory::Lvalue;
    callee.evaluation = Constness::Constant;
    callee.entity = f;
    callee.node =
        expression_node(SemanticNode::Kind::Entity, callee, at, f.index());
    OwnedArray<SyntaxElement> syntax;
    for (size_t i = 0; i < arguments.size(); i++)
        syntax.append(SyntaxElement{});
    return call_with(n, callee, x.type, {}, {}, syntax, arguments, m);
}

/* the address node object converted to a pointer to the class of the
   non-static member function member, when that is a base of its class */
/* whether a using-declaration in class c, or in a base of it, made member
   f a member of that class ([namespace.udecl]/19) */
bool SemanticAnalysis::member_introduced_by_using(sema::Function f,
                                                  sema::Class c) const
{
    for (const UsingAccess &u : using_accesses) {
        bool twice = false;
        if (u.member == f &&
            (u.c == c || static_cast<bool>(base_step(c, u.c, twice))))
            return true;
    }
    return false;
}

AnalysisResult SemanticAnalysis::object_to_member_class(TokenIndex at,
                                                        sema::Function member,
                                                        SemanticIndex &object)
{
    if (!object || !entity_table[member].nonstatic_member)
        return AnalysisResult::WellFormed;
    const struct Type pointer =
        type_table[semantics[object].type.unqualified()];
    if (pointer.kind != Type::Kind::Pointer)
        return AnalysisResult::WellFormed;
    const Optional<sema::Class> from =
        as_class(type_table[pointer.operand.unqualified()].entity);
    sema::Scope to = entity_table[member].enclosing;
    const Optional<sema::Class> to_class = to.as_class();
    if (!from || !to_class || *from == *to_class)
        return AnalysisResult::WellFormed;
    ExpressionMeaning m;
    m.type = semantics[object].type;
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::NotConstant;
    m.node = object;
    QualifiedType type = QualifiedType::make(
        type_table.pointer_to(QualifiedType::make(
            entity_table[to].type.unqualified(), pointer.operand.cv())),
        cv_none);
    /* [over.match.funcs]/4: a member a using-declaration made one of a
       derived class takes the object whatever the base's access */
    const sema::Class from_class = *from;
    bool repeated = false;
    base_step(from_class, to.to_class(), repeated);
    /* ([namespace.udecl]/19: the using-declaration's class has the member,
       so the object converts to that class, its access checked as any base
       conversion; only from there to the member's own class is the access
       the using-declaration's) */
    Optional<sema::Class> via;
    for (const UsingAccess &u : using_accesses) {
        bool twice = false;
        if (u.member == member &&
            (u.c == from_class ||
             static_cast<bool>(base_step(from_class, u.c, twice))))
            via = u.c;
    }
    if (via && !repeated && nonvirtual_subobjects(from_class, to.to_class())) {
        QualifiedType via_type = QualifiedType::make(
            type_table.pointer_to(QualifiedType::make(
                entity_table[*via].type.unqualified(), pointer.operand.cv())),
            cv_none);
        if (*via != from_class) {
            VTRY(r, pointer_to_base(at, from_class, *via, via_type, m));
        }
        if (*via != to.to_class()) {
            VTRY(r, pointer_along_path(at, *via, to.to_class(), type, false,
                                       false, m));
        }
    } else {
        VTRY(r, pointer_to_base(at, from_class, to.to_class(), type, m));
    }
    object = m.node;
    return AnalysisResult::WellFormed;
}

AnalysisResult
SemanticAnalysis::call_with(SyntaxRef n, ExpressionMeaning &f,
                            QualifiedType function_type, SemanticIndex object,
                            Optional<sema::Function> member,
                            const OwnedArray<SyntaxElement> &arguments,
                            const OwnedArray<ExpressionMeaning> &early,
                            ExpressionMeaning &m, bool operator_expression)
{
    AnalysisResult r = AnalysisResult::WellFormed;
    const struct Type function = type_table[function_type.unqualified()];
    size_t count = function.parameter_count;
    OwnedArray<SemanticIndex> argument_nodes;
    /* [over.match.viable]/2: "First, to be a viable function, a candidate
       function shall have enough parameters to agree in number with the
       arguments in the list."  [over.match]/3: "If a best viable
       function exists and is unique, overload resolution succeeds ...
       Otherwise overload resolution fails and the invocation is
       ill-formed." */
    Optional<sema::Function> called = member;
    if (!called && f.entity &&
        entity_table[f.entity].kind == Entity::Kind::Function)
        called = as_function(f.entity.value());
    /* a static member function named by an object expression (p->f(x)):
       the comma node of the object and the function's name carries it, with
       its default arguments */
    if (!called && f.node &&
        semantics[f.node].kind == SemanticNode::Kind::Comma &&
        semantics[f.node].as<SemanticNode::Kind::Comma>().right() &&
        semantics[semantics[f.node].as<SemanticNode::Kind::Comma>().right()]
                .kind == SemanticNode::Kind::Entity &&
        semantics[semantics[f.node].as<SemanticNode::Kind::Comma>().right()]
            .as<SemanticNode::Kind::Entity>()
            .entity() &&
        entity_table[semantics[semantics[f.node]
                                   .as<SemanticNode::Kind::Comma>()
                                   .right()]
                         .entity_a()]
                .kind == Entity::Kind::Function)
        called = function_or_none(
            semantics[semantics[f.node].as<SemanticNode::Kind::Comma>().right()]
                .entity_a());
    if (called && entity_table[called.value()].explicit_object &&
        explicit_object_callee != called) {
        /* [over.match.funcs]/4, [ext:clang_later_edition_features] (C++23's class.mfct.non.static/3): an
           explicit object member function is called through an object
           expression: by its name alone it is ill-formed (with a *this
           the implied object argument: not analysed) */
        if (has_this_object())
            return not_supported_because(
                n, "over.call.func",
                "an unqualified call of an explicit object member function");
        return ill_formed(n,
                          "a call to an explicit object member function "
                          "without an object argument",
                          "over.call.func");
    }
    /* [ext:gnu_library_builtins] __builtin_operator_new and
       __builtin_operator_delete call a usual global allocation function
       alone */
    if (called && !operator_expression &&
        tokens[n.first_token()].kind == TokenKind::Identifier) {
        uint32_t written = tokens.identifier(n.first_token());
        if (allocation_builtin(written)) {
            size_t length = 0;
            tokens.files.identifiers.spelling(written - 1, &length);
            /* (__builtin_operator_delete's 25 characters) */
            bool deallocation = length == 25;
            if (!usual_global_allocation(called.value(), deallocation))
                return ill_formed(n,
                                  "__builtin_operator_new and "
                                  "__builtin_operator_delete call a usual "
                                  "global allocation or deallocation "
                                  "function",
                                  "ext.gnu");
            /* (the name is the builtin's, not the function's: a use of
               no declared entity, as another builtin's) */
            size_t k = latest_use(n.first_token());
            if (k < name_uses.size())
                name_uses[k].entity = {};
        }
    }
    /* [over.match.viable]/3: the only function of its name is no more
       viable with its constraints unsatisfied */
    if (called && entity_table[called.value()].trailing_requires &&
        constraint_unsatisfied_now(called.value()))
        return ill_formed(n,
                          "overload resolution fails when there is no viable "
                          "function, and the invocation is ill-formed",
                          "over.match.viable");
    size_t defaults = 0;
    if (called)
        defaults = visible_default_arguments(called.value());
    bool by_argument_dependence =
        called && !operator_expression && !callee_through_using &&
        !entity_table[called.value()].unknown_defaults &&
        defaults_unknown_here(called.value()) &&
        argument_dependent_defaults(n, called.value(), early, defaults);
    if (called && !by_argument_dependence &&
        defaults_unknown_here(called.value()) && arguments.size() < count &&
        !(entity_table[called.value()].details().unknown_defaults_through &&
          arguments.size() >= entity_table[called.value()]
                                  .details()
                                  .unknown_defaults_through)) {
        /* [temp.inst]/5: the call instantiates them, and one that failed
           for these arguments is an error here */
        if (entity_table[called.value()].defaults_ill_formed)
            return ill_formed(n,
                              "a call needs a default argument whose "
                              "instantiation is ill-formed",
                              "temp.inst");
        AnalysisResult refused = not_supported_because(
            n, "dcl.fct.default",
            "a call needing default arguments that were not analysed");
        /* [impl.clang] a default argument in error: the call is a
           follow-on of that error */
        if (entity_table[called.value()].defaults_in_error)
            unsupported[unsupported.size() - 1].follows_error = true;
        return refused;
    }
    if (arguments.size() + defaults < count ||
        (arguments.size() > count && !function.variadic))
        return ill_formed(n,
                          "to be a viable function, a candidate function "
                          "shall have enough parameters to agree in number "
                          "with the arguments in the list",
                          "over.match.viable");
    /* [dcl.fct.def.delete]/2: the only function of its name, deleted (a
       requires-expression's requirement then unsatisfied); one chosen by
       overload resolution is checked there */
    if (called && entity_table[called.value()].kind == Entity::Kind::Function &&
        entity_table[called.value()].deleted &&
        !entity_table[called.value()].instantiation &&
        (substituting || function_state.active)) {
        VTRY(referred, deleted_use(n.first_token(), called.value()));
    }
    /* [expr.call]/7: "When a function is called, the type of any parameter
       shall not be a class type that is either incomplete or abstract." */
    for (size_t i = 0; i < count; i++) {
        /* (an unevaluated operand calls nothing) */
        QualifiedType p = type_table.parameters(function_type.unqualified())[i];
        if (!unevaluated && is_class_type(p) && !require_complete(p))
            return ill_formed(n,
                              "when a function is called, the type of any "
                              "parameter shall not be a class type that is "
                              "incomplete",
                              "expr.call");
    }
    for (size_t i = 0; i < arguments.size(); i++) {
        SyntaxElement a = arguments[i];
        InitializedValue value;
        if (i < count) {
            /* [expr.call]/7: "When a function is called, each parameter is
               initialized with its corresponding argument." ([dcl.init]/15:
               copy-initialization) */
            QualifiedType parameter =
                type_table.parameters(function_type.unqualified())[i];
            if (a.is(SyntaxKind::BracedInitList)) {
                r = list_initialization(a, parameter, false, value);
            } else {
                ExpressionMeaning e;
                if (i < early.size() && early[i].node)
                    e = early[i];
                else
                    /* [over.over]/1: "a parameter of a function" */
                    r = passed_target_expression(a, parameter, e);
                /* an argument that is one token is reported at the call */
                SyntaxRef at = n;
                if (a.is_node())
                    at = a;
                if (r == AnalysisResult::WellFormed)
                    r = initialize_with(at, e, parameter, InitForm::Copy)
                            .into(value);
            }
            if (r != AnalysisResult::WellFormed)
                return r;
            /* [expr.call]/6: "The destructor for the parameter is
               potentially invoked ([class.dtor]) in the context of the
               call": a deleted or inaccessible one is ill-formed
               ([dcl.fct.def.delete]/2), in a decltype operand too
               ([dcl.type.decltype]/2's example) */
            if (parameter_destructor_unusable(parameter))
                return ill_formed(n,
                                  "the destructor of a by-value parameter "
                                  "is potentially invoked by the call and "
                                  "it is deleted or inaccessible",
                                  "expr.call");
            argument_nodes.append(value.node);
            continue;
        }
        /* [expr.call]/12: "The lvalue-to-rvalue, array-to-pointer, and
           function-to-pointer standard conversions are performed on the
           argument expression. ... After these conversions, if the argument
           does not have arithmetic, enumeration, pointer, pointer-to-member,
           or class type, the program is ill-formed." */
        if (a.is(SyntaxKind::BracedInitList))
            return not_supported_because(
                n, "expr.call", "a braced list passed for an ellipsis");
        ExpressionMeaning e;
        if (i < early.size() && early[i].node)
            e = early[i];
        else
            r = passed_expression(a, e);
        if (r != AnalysisResult::WellFormed)
            return r;
        VTRY_SET(r, operand_value(node_of(a), e));
        /* [ext:gnu_library_builtins] a type-generic builtin of the C
           front end (__builtin_isfinite, ...) takes its argument as it
           is, as clang's custom type checking does: no promotion */
        if (called && entity_table[called.value()].gnu_flags.has(
                          GnuFlag::CompilerBuiltin)) {
            argument_nodes.append(e.node);
            continue;
        }
        VTRY(passed, ellipsis_argument(n, e, called));
        argument_nodes.append(e.node);
    }
    /* [expr.call]/7: "If there is no corresponding argument, the default
       argument for the parameter is used." ([dcl.fct.default]/9: evaluated
       at each call) */
    for (size_t i = arguments.size(); i < count; i++) {
        SemanticIndex used = default_argument_nodes
            [entity_table[called.value()].details().first_default + i];
        default_argument_used(used);
        /* (a defaulted parameter is destroyed by the call as well) */
        if (parameter_destructor_unusable(
                type_table.parameters(function_type.unqualified())[i]))
            return ill_formed(n,
                              "the destructor of a by-value parameter "
                              "is potentially invoked by the call and "
                              "it is deleted or inaccessible",
                              "expr.call");
        argument_nodes.append(bind_call_site(used, n.first_token()));
    }
    if (called && bit_count_builtin(called.value())) {
        VTRY_SET(r, bit_count_arguments(n, called.value(), argument_nodes));
    }
    /* [expr.call]/14: "A function call is an lvalue if the result type is
       an lvalue reference type or an rvalue reference to function type, an
       xvalue if the result type is an rvalue reference to object type, and
       a prvalue otherwise." */
    m = ExpressionMeaning();
    QualifiedType result_type = function.operand;
    /* [expr.call]/7 with [basic.def.odr]/12: a call whose result is a
       prvalue of class type needs the class complete (a prvalue of
       incomplete type is ill-formed, [basic.lval]/9); an unevaluated
       operand calls nothing (decltype's is excepted, [dcl.type.decltype]/2) */
    if (!unevaluated && is_class_type(result_type) &&
        !require_complete(result_type))
        return ill_formed(n,
                          "a function call of class type requires the class "
                          "to be complete",
                          "expr.call");
    /* [ext:gnu_library_builtins] the call's type is by its arguments */
    if (called && entity_table[called.value()].details().gnu_builtin_row &&
        gnu_builtin_untyped(
            entity_table[called.value()].details().gnu_builtin_row))
        VTRY_SET(r, atomic_builtin_result(n, called.value(), argument_nodes,
                                          result_type));
    call_result(result_type, m);
    /* [expr.const]/5.2: "an invocation of a non-constexpr function"; a
       constexpr function's invocation is the evaluator's
       (evaluate_constant), and a pointer or reference may be to a function
       analysis has no declaration of */
    m.evaluation = Constness::Unknown;
    /* (a closure's function call operator may be constexpr without the
       specifier: [expr.prim.lambda.closure]/4, evaluate_invocation) */
    if (called && !entity_table[called.value()].constexpr_ &&
        !(entity_table[called.value()].virtual_ &&
          tokens.files.behavior.edition >= StandardEdition::Cplusplus20) &&
        !(!entity_table[called.value()].enclosing.is_global() &&
          entity_table[entity_table[called.value()].enclosing]
              .details()
              .lambda) &&
        !(entity_table[called.value()].details().gnu_builtin_row &&
          gnu_builtin_at(entity_table[called.value()].details().gnu_builtin_row)
                  .fold != BuiltinFold::None) &&
        /* (the evaluator answers __builtin_is_constant_evaluated) */
        !entity_table[called.value()].gnu_flags.has(
            GnuFlag::IsConstantEvaluated) &&
        /* (and __builtin_assume_aligned: its pointer) */
        !named(called.value(), "__builtin_assume_aligned"))
        m.evaluation = Constness::NotConstant;
    /* a constexpr member function's invocation is the evaluator's */
    if (called && entity_table[called.value()].constexpr_) {
        m.evaluation = Constness::Unknown;
        constexpr_calls++;
    }
    SemanticIndex callee = f.node;
    /* [over.match]/3, [basic.def.odr]/8: the function overload resolution
       chose is the one called, and needed; the name's node was made for
       the first of the set and names the chosen one only since (a static
       member function's overload declared after the first) */
    /* [basic.def.odr]/7: a pure virtual function is odr-used by a call only
       through an explicitly qualified name; a virtual call needs no
       definition of it */
    bool pure_dispatched =
        called && member && entity_table[called.value()].pure &&
        entity_table[called.value()].virtual_ &&
        function_or_none(entity_table[entity_table[called.value()].enclosing]
                             .details()
                             .destructor) != called &&
        (operator_expression || !callee_is_qualified(n));
    if (called && !unevaluated && !pure_dispatched &&
        entity_table[called.value()].kind == Entity::Kind::Function) {
        /* ([temp.inst]/1: a postponed body ill-formed for these arguments
           is this declaration's error, instantiate_pending, as for a
           function named by its node, expression_node) */
        if (!instantiation_depth &&
            !entity_table[called.value()].member_needed_by)
            entity_table[called.value()].member_needed_by = current_declaration;
        mark_needed(called.value());
    }
    if (member) {
        /* the member function, as an lvalue of its type; the object's
           address is its implicit object argument ([over.match.funcs]/4) */
        ExpressionMeaning named;
        named.type = function_type;
        named.category = ValueCategory::Lvalue;
        named.evaluation = Constness::Constant;
        named.entity = declared_or_none(index_of(member));
        callee = expression_node(SemanticNode::Kind::Entity, named,
                                 n.first_token(), index_of(member));
    }
    /* [class.virtual]/16: "Explicit qualification with the scope operator
       ([expr.prim.id.qual]) suppresses the virtual call mechanism" */
    bool dispatched = false;
    if (member && entity_table[member].virtual_)
        /* [over.match.oper]/2: an operator expression is the call of
           x.operator@(y), a call of an unqualified name */
        dispatched = operator_expression || !callee_is_qualified(n);
    if (called) {
        VTRY(dq,
             diagnose_if_call(n.first_token(), called.value(),
                              argument_nodes.data(), argument_nodes.size()));
    }
    uint8_t virtual_call = 0;
    if (dispatched)
        virtual_call = 1;
    m.node = expression_node(SemanticNode::Kind::Call, m, n.first_token(),
                             callee, object, virtual_call);
    semantics.set_list(m.node, {argument_nodes.data(), argument_nodes.size()});
    if (called && entity_table[called.value()].immediate)
        return immediate_invocation(n, m);
    return AnalysisResult::WellFormed;
}

/* [expr.call]/12 of the argument m passed for an ellipsis, after the lvalue
   conversions: its type checked and promoted */
AnalysisResult
SemanticAnalysis::ellipsis_argument(SyntaxRef n, ExpressionMeaning &e,
                                    Optional<sema::Function> called)
{
    promote_enumeration(e);
    FundamentalType passed = fundamental_of(e.type);
    if (passed == FundamentalType::Void)
        return ill_formed(n,
                          "an argument passed for an ellipsis shall have "
                          "arithmetic, enumeration, pointer, "
                          "pointer-to-member, or class type",
                          "expr.call");
    if (passed == FundamentalType::None && !is_pointer(e.type)) {
        /* "or class type" ([expr.call]/12): passing a potentially
           evaluated class type through an ellipsis is
           conditionally-supported with an implementation-defined
           semantics; a trivially copyable class is copied as for a
           parameter of that type (clang's behaviour) */
        const struct Type &argument_type = type_table[e.type.unqualified()];
        /* (an enumeration left after the promotion of an unscoped one
           is scoped: [conv.prom]/3 does not apply; a pointer to member is "or
           pointer-to-member" of [expr.call]/12; each is passed as
           its own type) */
        if (argument_type.kind == Type::Kind::Enumeration ||
            argument_type.kind == Type::Kind::PointerToMember) {
            return AnalysisResult::WellFormed;
        }
        /* (a builtin's own argument checks are its own: clang's builtins
           take no class through the ellipsis) */
        bool builtin_call =
            called && (entity_table[called].gnu_flags &
                       (GnuFlag::CompilerBuiltin | GnuFlag::LibraryFunction));
        /* [expr.call]/12 restricts a "potentially-evaluated argument of
           class type": one in an operand of decltype, sizeof or typeid is
           not passed (googlemock's decltype(StrictnessModifierProbe(
           std::declval<const T &>())) with a mock class) */
        if (unevaluated_operator && !builtin_call &&
            argument_type.kind == Type::Kind::ClassType)
            return AnalysisResult::WellFormed;
        /* [impl.defects] the result of a defaulted comparison of a class
           template's specialization: whether that comparison is deleted
           is known when its definition is analysed, after the use */
        bool deferred_comparison = false;
        if (semantics[e.node].kind == SemanticNode::Kind::Call &&
            semantics[semantics[e.node].as<SemanticNode::Kind::Call>().callee()]
                    .kind == SemanticNode::Kind::Entity) {
            const sema::Declared callee = declared_of(
                semantics
                    [semantics[e.node].as<SemanticNode::Kind::Call>().callee()]
                        .as<SemanticNode::Kind::Entity>()
                        .entity());
            PreprocessingOpOrPunc implemented =
                entity_table[callee].details().implemented;
            deferred_comparison =
                (implemented == PreprocessingOpOrPunc::Spaceship ||
                 implemented == PreprocessingOpOrPunc::EqualEqual) &&
                entity_table[entity_table[callee].enclosing].instantiation;
        }
        /* [expr.call] of C++03 (5.2.2/7): a non-POD class argument has
           undefined behaviour, [impl.clang] clang's error ("call will
           abort at runtime"); a POD one is passed as since C++11 */
        if (!builtin_call && !deferred_comparison &&
            argument_type.kind == Type::Kind::ClassType &&
            tokens.files.behavior.edition < StandardEdition::Cplusplus11) {
            bool pod = false;
            if (!class_property_trait(
                    static_cast<int>(UnaryTraitKind::IsPod),
                    QualifiedType::make(
                        entity_table[argument_type.entity].type.unqualified(),
                        cv_none),
                    pod))
                return not_supported_because(
                    n, "expr.call",
                    "an ellipsis argument whose POD-ness is not known");
            if (!pod) {
                VTRY(r, extension_used(DiagnosticId::SemaNonPodVarargs,
                                       n.first_token(), ""));
            }
        }
        /* [expr.call]/12: "Passing a potentially-evaluated argument of a
           scoped enumeration type or of a class type having an eligible
           non-trivial copy constructor, an eligible non-trivial move
           constructor, or a non-trivial destructor ... is
           conditionally-supported": [impl.clang] the call aborts at run
           time (code generation refuses it), clang's -Wnon-pod-varargs
           (C++03's non-POD one above covers it) */
        if (!builtin_call && !deferred_comparison &&
            argument_type.kind == Type::Kind::ClassType &&
            !class_trivially_copyable(class_of(e.type))) {
            if (tokens.files.behavior.edition >= StandardEdition::Cplusplus11) {
                VTRY(r, extension_used(DiagnosticId::SemaNonTrivialVarargs,
                                       n.first_token(), ""));
            }
            return AnalysisResult::WellFormed;
        }
        /* [ext:clang_matrix_type] a matrix is an object like any other */
        if (argument_type.kind == Type::Kind::Matrix)
            return AnalysisResult::WellFormed;
        /* [expr.call]/12 [impl.clang]: an object whose only copy and move
           constructors are deleted cannot be copied into the argument:
           clang's "call to deleted constructor" */
        if (!builtin_call && !deferred_comparison &&
            argument_type.kind == Type::Kind::ClassType &&
            argument_type.entity && !instantiation_depth && !substituting) {
            bool any = false, usable = false;
            OwnedArray<sema::Function> constructors;
            const sema::Class argument_type_class = class_of(e.type);
            every_constructor(argument_type_class, constructors);
            for (sema::Function k : constructors)
                if (copy_or_move_constructor(argument_type_class,
                                             function_of(k))) {
                    any = true;
                    usable = usable || (!entity_table[k].deleted &&
                                        accessible(declared_of(k)));
                }
            if (any && !usable)
                return ill_formed(n,
                                  "an object whose copy and move "
                                  "constructors are deleted or not "
                                  "accessible passed through an ellipsis",
                                  "expr.call");
        }
        if (builtin_call || deferred_comparison ||
            argument_type.kind != Type::Kind::ClassType ||
            !class_trivially_copyable(class_of(e.type)) ||
            !passable_through_ellipsis(class_of(e.type)))
            return not_supported_because(
                n, "expr.call", "an ellipsis argument of an unhandled type");
        return AnalysisResult::WellFormed;
    }
    if (passed == FundamentalType::StdNullptrT) {
        /* "An argument that has type cv std::nullptr_t is converted to
           type void*" */
        QualifiedType v = QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), cv_none);
        e.type = QualifiedType::make(type_table.pointer_to(v), cv_none);
        converted(e, ConversionKind::NullPointer);
    } else if (passed == FundamentalType::Float) {
        /* "If the argument has integral or enumeration type that is
           subject to the integral promotions, or a floating-point type
           that is subject to the floating-point promotion, the value of
           the argument is converted to the promoted type before the
           call." ([conv.fpprom]: float to double) */
        convert_arithmetic(e, FundamentalType::Double);
    } else {
        promote(e);
    }
    return AnalysisResult::WellFormed;
}

/*
 * [expr.const]/13: "An expression or conversion is in an immediate
 * function context if it is potentially evaluated and its innermost
 * non-block scope is a function parameter scope of an immediate function.
 * An expression or conversion is an immediate invocation if it is a
 * potentially-evaluated explicit or implicit invocation of an immediate
 * function and is not in an immediate function context.  An immediate
 * invocation shall be a constant expression."  Its value replaces the
 * call (lowering emits no call, so no definition of the function).
 */
AnalysisResult SemanticAnalysis::immediate_invocation(SyntaxRef n,
                                                      ExpressionMeaning &m)
{
    if (unevaluated || immediate_function_context())
        return AnalysisResult::WellFormed;
    ConstantValue v;
    bool constant = false;
    /* a prvalue of class type: its value as the tree a constant variable's
       initializer is */
    SemanticIndex data = {};
    const struct Type &mt = type_table[m.type.unqualified()];
    if (m.category == ValueCategory::Prvalue &&
        (mt.kind == Type::Kind::ClassType ||
         (mt.kind == Type::Kind::Pointer &&
          type_table[mt.operand.unqualified()].kind != Type::Kind::Function))) {
        Constness c =
            evaluate_variable(m.type, m.node, semantics[m.node].at, data);
        /* (not constant by itself may be so in the full-expression that
           reads it, *f().p of an allocation: not decided here unless proved
           by a rule of [expr.const]/5) */
        if (c == Constness::NotConstant &&
            evaluation_trace.not_constant_certain)
            return immediate_escalation(n,
                                        "an immediate invocation shall be a "
                                        "constant expression",
                                        "expr.const");
        if (c != Constness::Constant)
            return not_supported_because(
                n, "expr.const",
                "an immediate call of class type that is not evaluated");
        /* (a value with no such tree: the call stays, which the evaluator
           runs again; lowering refuses to emit it) */
        if (data)
            m.node = data;
        return AnalysisResult::WellFormed;
    }
    if (m.category == ValueCategory::Prvalue &&
        type_table[m.type.unqualified()].kind == Type::Kind::Fundamental &&
        type_table[m.type.unqualified()].fundamental == FundamentalType::Void) {
        /* (a call of a function returning void: evaluated for its
           effects, it has no value to keep) */
        Constness c = evaluate_effects(m.node);
        if (c == Constness::Unknown) {
            AnalysisResult refused = not_supported(n, expr_const_reason());
            evaluator_stop_detail();
            return refused;
        }
        constant = c == Constness::Constant;
        if (constant) {
            m.node = semantics.with(m.node, [&](SemanticNode &changed) {
                changed.evaluation = Constness::Constant;
            });
            return AnalysisResult::WellFormed;
        }
    } else {
        VTRY(r, evaluate_constant(n, m.node, v, constant));
    }
    if (!constant)
        return immediate_escalation(n,
                                    "an immediate invocation shall be a "
                                    "constant expression",
                                    "expr.const");
    if (m.category == ValueCategory::Prvalue &&
        fundamental_of(m.type) == FundamentalType::StdNullptrT) {
        m.evaluation = Constness::Constant;
        m.value = 0;
        m.node = semantics.with(m.node, [&](SemanticNode &changed) {
            changed.evaluation = m.evaluation;
        });
        m.node = semantics.with(
            m.node, [&](SemanticNode &changed) { changed.value = m.value; });
        return AnalysisResult::WellFormed;
    }
    if (m.category != ValueCategory::Prvalue ||
        evaluated_type(m.type) == FundamentalType::None)
        return not_supported_because(
            n, "expr.const",
            "an immediate call that is not a prvalue of fundamental type");
    evaluated_meaning(m, v);
    m.node = semantics.with(m.node, [&](SemanticNode &changed) {
        changed.evaluation = m.evaluation;
    });
    m.node = semantics.with(
        m.node, [&](SemanticNode &changed) { changed.value = m.value; });
    return AnalysisResult::WellFormed;
}

/* [expr.const]/13, P2564R3 (C++23, consteval propagation): "An
   immediate-escalating function
   is the call operator of a lambda that is not declared with the consteval specifier, a defaulted
   special member function that is not declared with the consteval
   specifier, or a function that results from the instantiation of a
   templated entity defined with the constexpr specifier" (P2564R3, a defect
   report clang applies to every edition).  An immediate-escalating
   expression in one makes it an immediate function, whose own invocations
   must then be constant. */
AnalysisResult SemanticAnalysis::immediate_escalation(SyntaxRef n,
                                                      const char *rule,
                                                      const char *label)
{
    Optional<sema::Function> owner = function_state.function;
    if (!owner && initialized_member)
        owner = dmi_enclosing_function;
    /* an earlier default member initializer made it immediate */
    if (!function_state.function && owner &&
        entity_table[owner.value()].immediate)
        return AnalysisResult::WellFormed;
    if (owner && !entity_table[owner.value()].enclosing.is_global() &&
        entity_table[entity_table[owner.value()].enclosing].details().lambda &&
        !entity_table[owner.value()].immediate) {
        entity_table[owner.value()].immediate = true;
        return AnalysisResult::WellFormed;
    }
    if (owner && entity_table[owner.value()].implicit &&
        !entity_table[owner.value()].immediate) {
        entity_table[owner.value()].immediate = true;
        return AnalysisResult::WellFormed;
    }
    if (owner && entity_table[owner.value()].constexpr_ &&
        entity_table[owner.value()].instantiation &&
        !entity_table[owner.value()].immediate) {
        /* [impl.clang] one whose definition waited: the use that wanted it
           took it for a function that is not immediate, and is ill-formed
           ("immediate function used before it is defined", there) */
        const InstantiationRecord &made =
            instantiations[entity_table[owner.value()].instantiation];
        if (made.deferred && !made.wanted_by)
            return ill_formed(n, rule, label);
        if (made.deferred) {
            SyntaxRef use = made.wanted_by;
            (void)ill_formed(use,
                             "an immediate function used before it is "
                             "defined",
                             label);
            use_ill_formed(use);
        }
        entity_table[owner.value()].immediate = true;
        return AnalysisResult::WellFormed;
    }
    /* [impl.clang] a default member initializer's, analysed for the
       constructor that uses it: reported at the initializer, in its class */
    if (initialized_member && !owner) {
        (void)ill_formed(n, rule, label);
        use_ill_formed(n);
        return AnalysisResult::WellFormed;
    }
    return ill_formed(n, rule, label);
}

/* [expr.prim.id]/3: "A potentially-evaluated id-expression that denotes an
   immediate function shall appear only as a subexpression of an immediate
   invocation, or in an immediate function context" */
AnalysisResult SemanticAnalysis::immediate_function_named(SyntaxRef n,
                                                          SemanticIndex node)
{
    if (!node || unevaluated || immediate_function_context())
        return AnalysisResult::WellFormed;
    const SemanticNode &x = semantics[node];
    if (x.kind != SemanticNode::Kind::Entity ||
        !x.as<SemanticNode::Kind::Entity>().entity())
        return AnalysisResult::WellFormed;
    const sema::Declared f =
        declared_of(x.as<SemanticNode::Kind::Entity>().entity());
    /* (only a specialization that escalated, of a template not declared
       consteval: whether the name is a subexpression of an immediate
       invocation or of a manifestly constant-evaluated expression is not
       known here, and a consteval function's name is more often so) */
    const Entity &named = entity_table[f];
    if (named.kind != Entity::Kind::Function || !named.immediate ||
        !named.instantiation ||
        entity_table[instantiations[named.instantiation].template_entity]
            .immediate)
        return AnalysisResult::WellFormed;
    return immediate_escalation(
        n,
        "an id-expression that denotes an immediate function shall "
        "appear only as a subexpression of an immediate invocation or "
        "in an immediate function context",
        "expr.prim.id");
}

/* [expr.call]/14: the type and value category of a call of a function
   returning result */
void SemanticAnalysis::call_result(QualifiedType result,
                                   ExpressionMeaning &m) const
{
    const struct Type record = type_table[result.unqualified()];
    m.type = result;
    m.category = ValueCategory::Prvalue;
    if (record.kind == Type::Kind::LvalueReference ||
        record.kind == Type::Kind::RvalueReference) {
        m.type = record.operand;
        m.category = ValueCategory::Lvalue;
        if (record.kind == Type::Kind::RvalueReference &&
            type_table[record.operand.unqualified()].kind !=
                Type::Kind::Function)
            m.category = ValueCategory::Xvalue;
    }
}

} // namespace cplusplus
