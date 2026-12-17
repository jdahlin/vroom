/*
 * destructor-call.cpp: [expr.prim.id.dtor] Destruction, the explicit call of
 * a destructor and of a pseudo-destructor.
 *
 *     unqualified-id:
 *         ~ type-name
 *         ~ decltype-specifier
 *
 * The call's postfix-expression is a class member access ([expr.ref]) whose
 * id-expression is ~type-name or nested-name-specifier type-name :: ~type-name
 * (the grammar is postfix-expression.cpp's and id-expression.cpp's).
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * The unqualified-id ~type-name of the id-expression id of a class member
 * access, the last part of a qualified-id included; nothing for another
 * name.
 */
SyntaxElement SemanticAnalysis::destructor_id(SyntaxElement id) const
{
    if (id.is(SyntaxKind::QualifiedId) && id.size() == 2)
        id = first_element(id.elements(1));
    if (id.is(SyntaxKind::UnqualifiedId) && id.size() == 2 &&
        first_element(id.elements()).is(PreprocessingOpOrPunc::Tilde))
        return id;
    return SyntaxElement{};
}

/* [basic.types]/9: "Arithmetic types, enumeration types, pointer
   types, pointer-to-member types, std::nullptr_t, and cv-qualified versions
   of these types are collectively called scalar types." */
bool SemanticAnalysis::scalar_type(TypeIndex t) const
{
    const struct Type &x = type_table[t];
    if (x.kind == Type::Kind::Fundamental)
        return x.fundamental != FundamentalType::Void;
    return x.kind == Type::Kind::Pointer || x.kind == Type::Kind::Enumeration ||
           x.kind == Type::Kind::PointerToMember;
}

/*
 * The type the type-name of ~type-name names ([basic.lookup.classref]/3,
 * [basic.lookup.qual]/6): looked up in a scope (in_scope: the class's or
 * namespace's, else the context of the whole expression), a typedef-name's synonym; found is false when
 * the name finds no type.  An ambiguous one is found and names no type
 * (0).
 */
AnalysisResult
SemanticAnalysis::destructor_type_name(SyntaxRef n, SyntaxElement name,
                                       bool in_scope, sema::Scope scope,
                                       TypeIndex &type, bool &found)
{
    found = false;
    type = 0;
    /* (clang's references of a destructor's name are the class's: the
       name's use is not recorded) */
    size_t uses_before = name_uses.size();
    SyntaxElement written = first_element(name.elements(1));
    if (written.is(SyntaxKind::SimpleTemplateId)) {
        /* [basic.lookup.classref]/3: the context's lookup finds a class
           that is no template (struct X {}; x->~X<char>() in a block): it
           names no type of a template-id, the class's lookup is the other */
        SyntaxElement template_name = first_element(written.elements());
        if (!in_scope && template_name.is_identifier()) {
            LookupResult x = lookup_unqualified(
                tokens.identifier(template_name.token()), LookupFilter::Types);
            if (x.entity && !x.ambiguous && !x.unknown &&
                entity_table[index_of(x.entity)].kind ==
                    Entity::Kind::ClassType &&
                !class_template_of(declared_or_none(index_of(x.entity))) &&
                !entity_table[index_of(x.entity)].instantiation)
                return AnalysisResult::WellFormed;
        }
        Qualifiers cv = cv_none;
        in_destructor_name = true;
        AnalysisResult r = template_type(written, scope, in_scope, type, cv);
        in_destructor_name = false;
        if (r != AnalysisResult::WellFormed)
            return r;
        found = true;
        name_uses.resize(uses_before);
        return AnalysisResult::WellFormed;
    }
    if (!written.is_identifier())
        /* ~ decltype-specifier */
        return not_supported_because(
            n, "expr.prim.id.dtor",
            "a destructor name after ~ that is not an identifier");
    TokenIndex t = written.token();
    uint32_t id = tokens.identifier(t);
    if (in_scope && scope.class_scope(*this) &&
        entity_table[scope].name == id) {
        /* [class.pre]/2: the injected-class-name, the class's own name in
           its scope */
        type = entity_table[scope].type.unqualified();
        found = true;
        return AnalysisResult::WellFormed;
    }
    LookupResult x;
    if (in_scope)
        x = lookup_qualified(scope, id, LookupFilter::Types);
    else
        x = lookup_unqualified(id, LookupFilter::Types);
    /* [basic.lookup.classref]/2: an ambiguous name is clang's warning, and
       the other lookup then decides */
    if (x.ambiguous && !x.unknown) {
        /* found, naming no one type */
        found = true;
        return AnalysisResult::WellFormed;
    }
    if (x.ambiguous || x.unknown)
        return not_supported_because(
            n, "basic.lookup.classref",
            "an ambiguous or unknown type name after ~");
    if (!x.entity)
        return AnalysisResult::WellFormed;
    Entity::Kind k = entity_table[index_of(x.entity)].kind;
    if (k != Entity::Kind::ClassType && k != Entity::Kind::Enumeration &&
        k != Entity::Kind::TypedefName)
        /* (a class template's name, which the injected-class-name of the
           class hides in its scope) */
        return AnalysisResult::WellFormed;
    Qualifiers cv = cv_none;
    VTRY(r, named_member_type(n, t, declared_or_none(index_of(x.entity)),
                              "basic.lookup.classref", type, cv));
    name_uses.resize(uses_before);
    found = true;
    return AnalysisResult::WellFormed;
}

/* [class.dtor]/14, [class.access]/1: the destructor of class c that a use at
   `at` calls, 0 for a trivial one, which is checked as well */
AnalysisResult
SemanticAnalysis::called_destructor(TokenIndex at, sema::Class c,
                                    Optional<sema::Declared> &destructor)
{
    if (destructor_inaccessible(c)) {
        VTRY(denied, access_error(at,
                                  "a private or protected member's name can "
                                  "be used only by members and friends of "
                                  "the class in which it is declared",
                                  "class.access"));
    }
    destructor = declared_or_none(c.destructor(*this));
    if (!destructor)
        return AnalysisResult::WellFormed;
    return deleted_use(at, function_of(index_of(destructor)));
}

/*
 * [expr.prim.id.dtor]/1: the destructor's name, /2: for a pseudo-destructor
 * "T shall be a scalar type and the id-expression shall appear as the right
 * operand of a class member access that forms the postfix-expression of a
 * function call"; /3's examples.  [expr.ref]/3: "If the object expression is
 * of scalar type, E2 shall name the pseudo-destructor of that same type
 * (ignoring cv-qualifications)".  [basic.lookup.classref]/3: "If the
 * unqualified-id is ~type-name, the type-name is looked up in the context of
 * the entire postfix-expression.  If the type T of the object expression is
 * of a class type C, the type-name is also looked up in the scope of class
 * C.  At least one of the lookups shall find a name that refers to cv T";
 * [basic.lookup.qual]/6: "In a qualified-id of the form
 * nested-name-specifier_opt type-name :: ~ type-name the second type-name is
 * looked up in the same scope as the first."
 *
 * The call evaluates the object expression and, of a class with a
 * non-trivial destructor, calls it: [class.virtual]/16 "Explicit
 * qualification with the scope operator suppresses the virtual call
 * mechanism", so an unqualified p->~T() of a virtual destructor calls the
 * final overrider through the virtual table.  Of a scalar or of a class
 * with a trivial destructor it only evaluates the object expression
 * (the lifetime ends, [basic.life]/1); /5 of [expr.call]: the call has type
 * void.
 *
 * Not analysed: a destructor of a base class named through a derived
 * class's object (p->B::~B()), ~decltype(...), a temporary object of class
 * type.
 */
AnalysisResult SemanticAnalysis::destructor_call(SyntaxRef n,
                                                 ExpressionMeaning &m)
{
    SyntaxElement access = first_element(n.elements());
    bool arrow =
        first_element(access.elements(1)).is(PreprocessingOpOrPunc::Arrow);
    /* (p->template ~T(): the keyword, diagnosed by the caller, comes first) */
    uint32_t name_at = 2;
    if (PostfixOperationMemberAccess(access).template_keyword())
        name_at = 3;
    bool qualified =
        first_element(access.elements(name_at)).is(SyntaxKind::QualifiedId);
    SyntaxElement name = destructor_id(first_element(access.elements(name_at)));
    TokenIndex at = n.first_token();
    VTRY(r, member_object(access, arrow, true, m));
    const struct Type object = type_table[m.type.unqualified()];
    TypeIndex object_type = m.type.unqualified();
    /* [ext:gnu_vector_size] [impl.clang]: a vector's pseudo-destructor, as
       a scalar's */
    bool scalar = scalar_type(object_type) ||
                  object.kind == Type::Kind::Vector ||
                  object.kind == Type::Kind::ExtVector;
    if (object.kind != Type::Kind::ClassType && !scalar) {
        /* (void: a Microsoft extension, a pseudo-destructor on type void) */
        if ((fundamental_of(m.type) == FundamentalType::None &&
             object.kind != Type::Kind::Pointer) ||
            fundamental_of(m.type) == FundamentalType::Void)
            return not_supported_because(
                n, "expr.ref",
                "a destructor call on a type that is not a scalar or a class");
        return ill_formed(n,
                          "the object expression of a class member access "
                          "shall be of class type",
                          "expr.ref");
    }
    EntityIndex c = {};
    if (!scalar) {
        c = object.entity;
        require_complete(declared_or_none(c));
        if (entity_table[c].kind != Entity::Kind::ClassType)
            /* a class whose definition was not analysed */
            return not_supported_because(n, "class.pre",
                                         "a destructor call on a class type "
                                         "whose entity is not a class");
        if (!entity_table[c].details().size)
            return ill_formed(n,
                              "the class type shall be complete unless the "
                              "class member access appears in the "
                              "definition of that class",
                              "expr.ref");
    }
    /* the type-names: found, and naming the object's type */
    bool found = false;
    TypeIndex named = 0;
    if (qualified) {
        NestedNameSpecifier specifier =
            first_element(first_element(access.elements(name_at)).elements());
        uint32_t parts = 0;
        SyntaxElement first;
        for (auto part : specifier.parts()) {
            if (!parts)
                first = part.name;
            parts++;
        }
        sema::Scope scope;
        bool in_scope = specifier.global();
        TypeIndex qualifier = 0;
        bool names = true;
        for (auto part : specifier.parts())
            if (!part.name.is_identifier() || !part.scoped || part.has_template)
                names = false;
        if (names) {
            /* [basic.lookup.qual]/6: the nested-name-specifier's last name
               is a type-name, a typedef-name of a scalar type included
               (which no nominated scope is), and "the second type-name is
               looked up in the same scope as the first" */
            uint32_t seen = 0;
            for (auto part : specifier.parts()) {
                seen++;
                TokenIndex t = part.name.token();
                uint32_t id = tokens.identifier(t);
                bool last = seen == parts;
                LookupResult x;
                LookupFilter filter = LookupFilter::Scopes;
                if (last)
                    filter = LookupFilter::Types;
                if (in_scope)
                    x = lookup_qualified(scope, id, filter);
                else
                    x = lookup_unqualified(id, filter);
                if (last && !x.entity && !x.ambiguous && !x.unknown) {
                    /* N::~T with N a namespace: [basic.lookup.qual]/6's
                       form wants a type-name before ::~, and a namespace
                       has no destructor to name (clang: no member named
                       '~T' in namespace N) */
                    LookupResult space;
                    if (in_scope)
                        space =
                            lookup_qualified(scope, id, LookupFilter::Scopes);
                    else
                        space = lookup_unqualified(id, LookupFilter::Scopes);
                    if (space.entity &&
                        is_namespace(declared_or_none(index_of(space.entity))))
                        return ill_formed(n,
                                          "the name before :: ~ in a "
                                          "qualified destructor name shall "
                                          "be a type-name",
                                          "basic.lookup.qual");
                }
                if (x.ambiguous || x.unknown || !x.entity)
                    return not_supported_because(
                        n, "basic.lookup.qual",
                        "an ambiguous, unknown or missing name before :: ~");
                if (last) {
                    Qualifiers cv = cv_none;
                    VTRY(r7, named_member_type(
                                 n, t, declared_or_none(index_of(x.entity)),
                                 "basic.lookup.qual", qualifier, cv));
                    break;
                }
                EntityIndex next = index_of(x.entity);
                if (entity_table[next].kind == Entity::Kind::TypedefName) {
                    const struct Type &synonym =
                        type_table[entity_table[next].type.unqualified()];
                    if (synonym.kind != Type::Kind::ClassType)
                        return not_supported_because(
                            n, "basic.lookup.qual",
                            "a typedef before :: ~ that does not name a class");
                    next = synonym.entity;
                }
                if (!is_namespace(declared_or_none(next)) &&
                    entity_table[next].kind != Entity::Kind::ClassType)
                    return not_supported_because(
                        n, "basic.lookup.qual",
                        "a name before :: ~ that is neither a namespace nor a "
                        "class");
                scope = scope_at(next);
                in_scope = true;
            }
        } else {
            scalar_qualifier_allowed = true;
            /* (p->template Y<int>::~Y<int>(): a member template of the
               object's class, [basic.lookup.classref]/4) */
            Analysed<NominatedScope> analysed = nested_name_specifier(
                specifier, false, false, optional_scope(c));
            scalar_qualifier_allowed = false;
            VTRY_VALUE(nominated, analysed);
            if (nominated.scalar) {
                qualifier = nominated.scalar;
                scope = nominated.entity;
                in_scope = !scope.global() || nominated.global;
            } else {
                if (nominated.entity.global() ||
                    entity_table[nominated.entity].kind !=
                        Entity::Kind::ClassType)
                    return not_supported_because(
                        n, "basic.lookup.qual",
                        "a nested-name-specifier before ~ that does not name "
                        "a class");
                scope = nominated.entity;
                in_scope = true;
                qualifier = entity_table[scope].type.unqualified();
            }
        }
        VTRY(r5, destructor_type_name(n, name, in_scope, scope, named, found));
        if (!found || named != qualifier)
            return ill_formed(n,
                              "the second type-name of a destructor's "
                              "qualified name shall name the first's type",
                              "basic.lookup.qual");
        if (qualifier != object_type) {
            if (scalar)
                return ill_formed(n,
                                  "a pseudo-destructor shall name the "
                                  "object expression's type",
                                  "expr.ref");
            /* [expr.ref]/6.2: the object expression's class derived from
               the qualifier's, whose destructor it names: called on the
               base class subobject, not virtually ([class.virtual]/16) */
            const struct Type &base = type_table[qualifier];
            bool ambiguous = false;
            if (base.kind != Type::Kind::ClassType || !c ||
                !base_step(class_or_none(c), class_of(base.entity), ambiguous))
                return not_supported_because(
                    n, "expr.ref",
                    "a destructor name that does not match the object's "
                    "type");
            if (ambiguous)
                return ill_formed(n,
                                  "the base class named is ambiguous in the "
                                  "object's class",
                                  "class.member.lookup");
            VTRY(rb, to_base(at, class_of(base.entity), m));
            arrow = false;
            object_type = qualifier;
            c = base.entity;
            require_complete(declared_or_none(c));
        }
    } else {
        bool matches = false;
        bool ambiguous = false;
        if (c) {
            VTRY(r4, destructor_type_name(n, name, true, scope_at(c), named,
                                          found));
            matches = found && named == object_type;
            ambiguous = found && !named;
        }
        if (!matches) {
            VTRY(r3, destructor_type_name(n, name, false, global_scope(), named,
                                          found));
            matches = found && named == object_type;
            ambiguous = ambiguous || (found && !named);
        }
        /* [basic.lookup.classref]/2: whether a declaration of an ambiguous
           name denotes the object's type (clang then warns) is not known */
        if (!matches && ambiguous)
            return not_supported_because(n, "basic.lookup.classref",
                                         "an ambiguous type name after ~");
        if (!matches)
            return ill_formed(n,
                              "the type-name of a destructor's name shall "
                              "name the type of the object expression",
                              "basic.lookup.classref");
    }
    if (n.size() == 4)
        return ill_formed(n,
                          "to be a viable function, a candidate function "
                          "shall have enough parameters to agree in number "
                          "with the arguments in the list",
                          "over.match.viable");
    /* the call's value */
    ExpressionMeaning result;
    result.type = QualifiedType::make(
        type_table.fundamental(FundamentalType::Void), cv_none);
    result.category = ValueCategory::Prvalue;
    result.evaluation = Constness::NotConstant;
    Optional<sema::Declared> destructor;
    if (c) {
        VTRY(r2, called_destructor(at, class_of(c), destructor));
    }
    if (!destructor) {
        /* a pseudo-destructor, a trivial destructor: the object expression
           is evaluated (the pointer of p->~T(): *p is no access) and
           discarded */
        if (aggregate_prvalue(m))
            return not_supported_because(
                n, "class.temporary",
                "a pseudo-destructor call on a class or array prvalue");
        SemanticIndex operand = m.node;
        if (arrow)
            operand = semantics[operand].children()[0];
        m = result;
        m.node = operand;
        converted(m, ConversionKind::ToVoid);
        return AnalysisResult::WellFormed;
    }
    if (aggregate_prvalue(m))
        return not_supported_because(
            n, "class.temporary",
            "a destructor call on a class or array prvalue");
    if (entity_table[index_of(destructor)].virtual_ && !qualified) {
        /* [class.virtual]/16: the final overrider */
        ExpressionMeaning address;
        address.type =
            QualifiedType::make(type_table.pointer_to(m.type), cv_none);
        address.category = ValueCategory::Prvalue;
        address.evaluation = Constness::NotConstant;
        address.node =
            expression_node(SemanticNode::Kind::Address, address, at, m.node);
        ExpressionMeaning named_function;
        named_function.type = entity_table[index_of(destructor)].type;
        named_function.category = ValueCategory::Lvalue;
        named_function.evaluation = Constness::Constant;
        named_function.entity = declared_or_none(index_of(destructor));
        SemanticIndex callee =
            expression_node(SemanticNode::Kind::Entity, named_function, at,
                            index_of(destructor).index());
        result.node =
            expression_node(SemanticNode::Kind::Call, result, at, callee,
                            address.node, 1 /* a virtual call */);
        m = result;
        return AnalysisResult::WellFormed;
    }
    result.node = expression_node(SemanticNode::Kind::Destroy, result, at,
                                  m.node, index_of(destructor).index());
    m = result;
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
