/*
 * simple-declaration.cpp: [dcl.pre] Declarations: preamble.
 *
 *     declaration-seq:
 *         declaration
 *         declaration-seq declaration
 */
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

namespace
{

/* how many of a declaration's parts precede its decl-specifier-seq */
uint32_t specifiers_position(SyntaxRef declaration, SyntaxRef specifiers)
{
    uint32_t position = 0;
    for (SyntaxElement part : declaration.elements()) {
        if (part.is(SyntaxKind::DeclSpecifierSeq) && part.index() == specifiers)
            break;
        position++;
    }
    return position;
}

} // namespace

/*
 *     empty-declaration:
 *         ';'
 *
 * [dcl.pre]/7: "An empty-declaration has no effect."
 */
/* [class.static.data]/3 (C++11, C++14): a constexpr static data member is
   initialized in its class and "the namespace scope definition shall not
   contain an initializer"; from C++17 the member is inline
   ([dcl.constexpr]/1) and that declaration a redundant redeclaration
   ([depr.static.constexpr]/1): A::x names a constexpr static data member
   of class A */
bool SemanticAnalysis::constexpr_member_redeclaration(
    const DeclaratorMeaning &m) const
{
    if (m.qualifier.is_global() || !is_class_entity(m.qualifier))
        return false;
    Optional<sema::Declared> e =
        find_declared(m.qualifier, tokens.identifier(m.id));
    return e && entity_table[e].kind == Entity::Kind::Variable &&
           entity_table[e].constexpr_;
}

/* [dcl.constexpr]/10 "shall be initialized", which the member's in-class
   initializer ([class.static.data]/4: a const one of literal type) has
   done: [ext.clang] clang accepts constexpr on the definition of a
   static const member (V8's SwissNameDictionary::kGroupWidth) */
bool SemanticAnalysis::member_initialized_in_class(
    const DeclaratorMeaning &m) const
{
    if (m.qualifier.is_global() || !is_class_entity(m.qualifier))
        return false;
    Optional<sema::Declared> e =
        find_declared(m.qualifier, tokens.identifier(m.id));
    if (!e || entity_table[e].kind != Entity::Kind::Variable ||
        entity_table[e].nonstatic_member)
        return false;
    return entity_table[e].initializer_declared &&
           entity_table[e].type.cv().has(cv_const);
}

AnalysisResult SemanticAnalysis::empty_declaration(EmptyDeclaration)
{
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.pre]/6: "In a static_assert-declaration, the constant-expression
 * shall be a contextually converted constant expression of type bool.  If
 * the value of the expression when so converted is true, the declaration
 * has no effect.  Otherwise, the program is ill-formed".
 *
 * An expression that is not a constant expression is left unsupported:
 * analysis takes some expressions for ones that are not (an invocation of
 * a constexpr function, until the evaluator has its rules).
 */
AnalysisResult
SemanticAnalysis::static_assert_declaration(StaticAssertDeclaration n)
{
    /* static_assert ( constant-expression [, string-literal] ) ; */
    if (n.size() < 5)
        return not_supported_because(n, "dcl.pre",
                                     "a static_assert of unexpected shape");
    bool constant = false, value = false;
    /* static_assert ( expression , message ) ; */
    DeclarationTail written(n, 2);
    SyntaxElement asserted = written.first;
    unsigned temporaries_before = constant_only_temporaries;
    constant_only++;
    AnalysisResult r = bool_constant_expression(n, asserted, constant, value);
    constant_only--;
    if (r != AnalysisResult::WellFormed)
        return r;
    /* (a member of a temporary let through for the evaluator, which may
       be wrong about it: only a true assertion is believed) */
    if (constant_only_temporaries != temporaries_before &&
        (!constant || !value))
        return not_supported_because(
            n, "class.temporary",
            "a static_assert on a temporary's member that does not hold");
    if (!constant)
        return not_a_constant_expression(n);
    if (!value) {
        /* [dcl.pre]: "the resulting diagnostic message should include the
           text of the static_assert-message"; the expression is where
           [impl.clang] reports it */
        OwnedBuffer message;
        if (n.size() > 5 && written.third.is_token())
            tokens.spelling(written.third.token(), message.get());
        const char *words = message.data();
        size_t length = message.size();
        if (length > 1 && !words[length - 1])
            length--;
        if (length >= 2 && words[0] == '"' && words[length - 1] == '"') {
            words++;
            length -= 2;
        }
        std::array<char, 512> text;
        if (length)
            snprintf(text.data(), sizeof text, "static assertion failed: %.*s",
                     static_cast<int>(length), words);
        else
            snprintf(text.data(), sizeof text, "static assertion failed");
        /* (an expression of one token, `false`, has no node) */
        if (asserted.is_token())
            return ill_formed_at_token(asserted.token(), text.data(),
                                       "dcl.pre");
        return ill_formed(asserted, text.data(), "dcl.pre");
    }
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.typedef]/2: "A typedef-name can also be introduced by an
 * alias-declaration.  The identifier following the using keyword becomes a
 * typedef-name and the optional attribute-specifier-seq following the
 * identifier appertains to that typedef-name."  Its defining-type-id
 * neither defines nor declares a class or enumeration here, and the
 * alias-declaration has no attributes.
 */
Analysed<SemanticAnalysis::TypedefMeaning>
SemanticAnalysis::alias_type(AliasDeclaration n, bool may_define)
{
    TypedefMeaning alias;
    alias.name = n.identifier().token();
    ScopedValue<uint32_t> declaring(declaring_alias,
                                    tokens.identifier(alias.name));
    QualifiedType &type = alias.type;
    /* using identifier attribute-specifier-seq_opt = defining-type-id ;
       the attributes only those that change nothing vcc generates and
       [ext:gnu_attributes] aligned, mode, vector_size and clang's
       ext_vector_type */
    uint32_t type_at = 3;
    GnuAttributeSet g;
    SyntaxElement attributed;
    if (n.size() == 6)
        attributed = first_element(n.elements(2));
    if (n.size() == 6 && (attributes_without_effect(attributed) ||
                          gnu_attributes_without_effect(attributed))) {
        /* (GNU's too: libc++'s _LIBCPP_DEPRECATED_IN_CXX17, a diagnostic) */
        type_at = 4;
    } else if (n.size() == 6 && !attributed.is_token()) {
        g.ext_vector.allowed =
            tokens.files.behavior.has(Extension::ClangExtVectorType);
        if (attributed.is(SyntaxKind::AttributeSpecifierSeq)) {
            for (SyntaxElement each : attributed.elements()) {
                VTRY(r, gnu_attribute_specifier(each, g));
            }
        } else {
            VTRY(r, gnu_attribute_specifier(attributed, g));
        }
        /* (nodebug: no line rows of a function's own, nothing for a type) */
        if (g.gnu_flags.without(GnuFlag::Mode | GnuFlag::VectorSize |
                                GnuFlag::Nodebug) ||
            g.section || g.abi_tag)
            return not_supported_because(
                n, "dcl.attr",
                "a __declspec or attribute before a using alias");
        type_at = 4;
    }
    SyntaxElement id;
    if (n.size() == type_at + 2)
        id = first_element(n.elements(type_at));
    if (!id || !id.is(SyntaxKind::DefiningTypeId))
        return not_supported_because(
            n, "dcl.attr", "an alias-declaration of unexpected shape");
    SyntaxElement defining = first_element(id.elements());
    if (!id.size() || id.size() > 2 || defining.is_token())
        return not_supported_because(
            n, "dcl.typedef", "an alias with no defining-type-id specifiers");
    /* (a simple-template-id counts as declares_class too: the
       class-specifiers are looked for; an elaborated-type-specifier names
       the class or enumeration, [dcl.type.elab]) */
    for (SyntaxElement k : defining.elements()) {
        /* [dcl.typedef]/2: "The defining-type-specifier-seq of the
           defining-type-id shall not define a class or enumeration if the
           alias-declaration is the declaration of a template-declaration";
           otherwise a class or enumeration may be defined (LLVM's
           MCSymbol: using NameEntryStorageTy = union { ... };
           TargetSubtargetInfo: using AntiDepBreakMode = enum { ... }) */
        if (may_define &&
            k.is(SyntaxKind::ClassSpecifier, SyntaxKind::EnumSpecifier))
            continue;
        if (k.is(SyntaxKind::ClassSpecifier, SyntaxKind::EnumSpecifier))
            return not_supported_because(
                n, "dcl.typedef", "a type defined or elaborated in this alias");
    }
    Specified s;
    /* [dcl.spec.auto]/3 and [dcl.fct]/2: auto before a declarator with a
       trailing-return-type in an alias-declaration (using f = auto (*)() -> R) */
    SyntaxElement abstract = last_element(id.elements());
    if (id.size() == 2 && abstract.is(SyntaxKind::AbstractDeclarator) &&
        has_trailing_return_type(abstract))
        placeholder_allowed = true;
    else
        placeholder_forbidden = "in an alias-declaration";
    /* [ext:clang_ext_vector_type] also after the type-specifier */
    s.ext_vector.allowed =
        tokens.files.behavior.has(Extension::ClangExtVectorType);
    /* [ext:gnu_vector_size] a vector of the type: using V = T __attribute__((vector_size(N))) */
    s.vector_size_allowed = true;
    VTRY(r, decl_specifier_seq(defining, s, false));
    if (s.ext_vector.given())
        g.ext_vector = s.ext_vector;
    if (!s.has_type || (s.declares_enumeration && !may_define) || s.typedef_ ||
        s.static_ || s.extern_ || s.inline_ || s.constexpr_ ||
        s.gnu_flags.without(GnuFlag::VectorSize) || s.aligned)
        return not_supported_because(n, "dcl.typedef",
                                     "these specifiers in this alias");
    type = s.type;
    if (id.size() == 2) {
        DeclaratorMeaning m;
        /* [ext:clang_vla] a block-scope alias's bounds may be run-time */
        ScopedValue<bool> run_time(variable_length_declarator,
                                   function_state.active);
        r = declarator(current_declaration, abstract, type, m);
        if (r == AnalysisResult::WellFormed && m.has_id)
            return not_supported_because(
                n, "dcl.name", "an alias type-id that declares a name");
        if (r != AnalysisResult::WellFormed)
            return r;
    }
    if ((g.mode || g.vector_bytes) && depends_on_template_parameter(type))
        return not_supported_because(
            n, "ext.gnu",
            "a mode or vector_size attribute on a dependent type");
    if (g.mode) {
        VTRY_SET(r, gnu_mode_type(n, g.mode, type));
    }
    if (g.vector_bytes) {
        VTRY_SET(r, gnu_vector_type(n, g.vector_bytes, type));
    }
    if (g.ext_vector.given()) {
        VTRY_SET(r, clang_ext_vector_type(n, g, type));
    }
    VTRY_SET(r, typedef_name_alignment(n, type, g.aligned, s.type,
                                       typedef_alignment_of(s, type),
                                       alias.alignment));
    return alias;
}

void SemanticAnalysis::set_typedef_alignment(sema::Declared declared,
                                             uint32_t alignment)
{
    if (!alignment)
        return;
    Entity &named = entity_table[declared];
    if (named.kind == Entity::Kind::TypedefName)
        entity_table.set(named, &EntityDetails::alignment, alignment);
    else if (named.kind == Entity::Kind::ClassType ||
             named.kind == Entity::Kind::Enumeration)
        entity_table.set(named, &EntityDetails::self_typedef_alignment,
                         alignment);
}

void SemanticAnalysis::lower_alignment(QualifiedType type, uint32_t alignment)
{
    const TypeIndex t = element_type(type).unqualified();
    for (LoweredAlignment &lowered : lowered_alignments)
        if (lowered.type == t) {
            common::keep_min(lowered.alignment, alignment);
            return;
        }
    lowered_alignments.append({.type = t, .alignment = alignment});
}

uint32_t SemanticAnalysis::lowest_typedef_alignment(QualifiedType t) const
{
    const TypeIndex of = element_type(t).unqualified();
    for (const LoweredAlignment &lowered : lowered_alignments)
        if (lowered.type == of)
            return lowered.alignment;
    return UINT32_MAX;
}

sema::Typedef SemanticAnalysis::make_typedef_name(sema::Scope scope,
                                                  uint32_t name,
                                                  QualifiedType type)
{
    const sema::TypedefDeclaration e = new_typedef(name, scope);
    e.declare_type(type);
    e.define();
    entity_table.bind(scope, name, e);
    return typedef_of(e);
}

Analysed<SemanticAnalysis::TypedefMeaning>
SemanticAnalysis::typedef_declarator(SyntaxRef declaration, TokenIndex id,
                                     QualifiedType type, const Specified &s,
                                     uint64_t aligned)
{
    TypedefMeaning t{.name = id, .type = type, .alignment = 0};
    /* [ext:clang_nullability] a nullability specifier is for a pointer
       (a dependent type is checked in its specializations) */
    const Type::Kind kind = type_table[type.unqualified()].kind;
    if (s.nullability &&
        (kind == Type::Kind::Fundamental || kind == Type::Kind::Enumeration))
        return ill_formed(declaration,
                          "a nullability specifier cannot be applied to a "
                          "non-pointer type",
                          "ext.clang");
    VTRY(r, typedef_name_alignment(declaration, type, aligned, s.type,
                                   typedef_alignment_of(s, type), t.alignment));
    return t;
}

/*
 * [ext:gnu_attributes] [impl.clang] aligned below its own alignment on the
 * typedef-name that a declaration gives the unnamed class it defines
 * (<bits/link.h>'s La_x86_64_vector): the class has no other name, so the
 * alignment is made its own.  Its members and size are laid out already,
 * and the size stays a multiple of the smaller power of two.
 */
void SemanticAnalysis::lower_unnamed_class_alignment(QualifiedType type,
                                                     uint64_t asked)
{
    const struct Type &record = type_table[type.unqualified()];
    if (type.cv() || record.kind != Type::Kind::ClassType)
        return;
    Entity &named = entity_table[record.entity];
    if (named.name || named.details().linkage_name || !named.defined ||
        asked >= named.details().alignment)
        return;
    entity_table.set(named, &EntityDetails::alignment,
                     static_cast<uint32_t>(asked));
}

/*
 * [ext:gnu_attributes] aligned on a typedef-name changes the alignment of
 * the type through that name (a type the type table does not tell apart
 * from the aliased one): asked is the declaration's attribute, inherited
 * that of the typedef-name named, its specifiers'; 0 where the type's own says the same
 * (linux/types.h's __u128, __aligned_u64).  A smaller one than the type's
 * own (clang lets a typedef decrease it) is not supported, except for a
 * vector's (<xmmintrin.h>'s __m128_u, aligned(1)) or an arithmetic type's
 * (gcc's <xmmintrin.h> __x86_float_u).  The type itself keeps its own; code
 * generation claims no more than the lowest for an object of it that is
 * reached through a pointer (lower_alignment).
 */
AnalysisResult SemanticAnalysis::typedef_name_alignment(
    SyntaxRef at, QualifiedType type, uint64_t asked, QualifiedType named,
    uint32_t inherited, uint32_t &alignment)
{
    alignment = 0;
    if (type_table[type.unqualified()].kind == Type::Kind::Function)
        return AnalysisResult::WellFormed;
    if (asked) {
        uint64_t natural = alignment_of_type(type);
        if (asked < natural &&
            !is_vector_kind(type_table[type.unqualified()].kind) &&
            !is_arithmetic(type))
            return not_supported_because(
                at, "ext.gnu", "a typedef alignment below the type's own");
        if (asked < natural)
            lower_alignment(type, static_cast<uint32_t>(asked));
        if (asked > natural)
            alignment = static_cast<uint32_t>(asked);
        /* (a vector's lower one is its data members': <amxintrin.h>'s
           __tile1024i) */
        if (asked < natural &&
            is_vector_kind(type_table[type.unqualified()].kind)) {
            alignment = static_cast<uint32_t>(asked);
            return AnalysisResult::WellFormed;
        }
    }
    common::keep_max(alignment, inherited);
    return array_element_alignment(at, type, named, inherited);
}

AnalysisResult SemanticAnalysis::alias_declaration(AliasDeclaration n)
{
    /* (a member alias goes the class's way; one at block scope in a
       member function's body is a local typedef, [dcl.typedef]/2) */
    if (defining_class && !function_state.active)
        return not_supported_because(n, "class.mem",
                                     "an alias-declaration in a class here");
    /* (clang's error for a run-time bound outside a function: "variable
       length array declaration not allowed at file scope") */
    ScopedValue<bool> constant_bound(constant_bound_declarator,
                                     !function_state.active);
    VTRY_VALUE(alias, alias_type(n, true));
    Optional<sema::Declared> declared;
    AnalysisResult r = declare(
        n, alias.name, Entity::Kind::TypedefName, alias.type,
        alias.specifiers(), ExceptionSpecification{}, false, false, declared);
    if (r == AnalysisResult::WellFormed)
        set_typedef_alignment(declared.value(), alias.alignment);
    /* [ext:clang_vla] the bound is evaluated where the alias is declared */
    if (r == AnalysisResult::WellFormed && function_state.active &&
        has_variable_bound(alias.type)) {
        VTRY_SET(r,
                 variable_length_declaration(n, alias.type, true, false, true));
        block_variables.append(declared.value());
        JumpPoint point;
        point.scope = current_scope;
        point.at = alias.name;
        function_state.initialized.append(point);
    }
    last_declared = declared;
    return r;
}

/* [dcl.attr.fallthrough]/1, [dcl.attr.likelihood]/1: the token of a
   standard fallthrough, likely or unlikely among the tokens [first, end) of
   attributes, else 0; these "may be applied to" a null statement, a label
   or a statement only (clang: "cannot be applied to a declaration") */
TokenIndex SemanticAnalysis::statement_only_attribute(TokenIndex first,
                                                      TokenIndex end) const
{
    for (TokenIndex t = first; t < end; t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        if (!standard_attribute_token(t, first, "fallthrough") &&
            !standard_attribute_token(t, first, "likely") &&
            !standard_attribute_token(t, first, "unlikely"))
            continue;
        return t;
    }
    return {};
}

/* whether token t, which is no earlier than first, spells the unscoped
   attribute-token NAME (not gnu::NAME, not a namespace) */
bool SemanticAnalysis::standard_attribute_token(TokenIndex t, TokenIndex first,
                                                const char *name) const
{
    if (tokens[t].kind != TokenKind::Identifier || t <= first)
        return false;
    OwnedBuffer spelling;
    tokens.spelling(t, spelling.get());
    size_t length = strlen(name);
    return spelling.size() == length &&
           !memcmp(spelling.data(), name, length) &&
           !is_operator(tokens[t - 1], PreprocessingOpOrPunc::ColonColon) &&
           !is_operator(tokens[t + 1], PreprocessingOpOrPunc::ColonColon);
}

/*
 *     simple-declaration:
 *         decl-specifier-seq init-declarator-list_opt ;
 *         attribute-specifier-seq decl-specifier-seq init-declarator-list ;
 *         attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ identifier-list ] initializer ;
 */
AnalysisResult SemanticAnalysis::simple_declaration(SyntaxRef n)
{
    /* (a pass_object_size parameter of a member function, which no member
       path consumes, is no mark of this declaration) */
    pass_object_size_seen = false;
    uint32_t k = 0;
    for (SyntaxElement part : n.elements()) {
        if (part.is_token())
            break;
        if (gnu_or_without_effect(part) ||
            part.is(SyntaxKind::AlignmentSpecifier)) {
            k++;
            continue;
        }
        if (part.is(SyntaxKind::AttributeSpecifierSeq)) {
            bool ok = true;
            for (SyntaxElement e : part.elements())
                if (!gnu_or_without_effect(e) &&
                    !e.is(SyntaxKind::AlignmentSpecifier))
                    ok = false;
            if (ok) {
                k++;
                continue;
            }
        }
        break;
    }
    SyntaxTail tail(n, k);
    if (k >= n.size() || !tail[0].is(SyntaxKind::DeclSpecifierSeq)) {
        /* [dcl.attr.fallthrough]/1, [dcl.attr.likelihood]/1: these
           attribute-tokens "may be applied to" a null statement, a label or
           a statement; clang: "'fallthrough' attribute cannot be applied to
           a declaration" */
        TokenIndex attributes_end = n.end_token();
        for (SyntaxElement part : n.elements(k))
            if (part.is(SyntaxKind::DeclSpecifierSeq)) {
                attributes_end = part.first_token();
                break;
            }
        if (TokenIndex t =
                statement_only_attribute(n.first_token(), attributes_end))
            return ill_formed_at_token(
                t, "this attribute cannot be applied to a declaration",
                "dcl.attr");
        return not_supported_because(
            n, "dcl.attr",
            "leading attributes that are not ones without effect");
    }
    return init_declarators(n, tail[0], false);
}

/* [ext:gnu_attributes] the number of gnu-attribute-specifiers (or
   attribute-specifier-seqs of them alone) a declaration begins with: GCC
   applies them to the declaration, as the decl-specifier-seq's */
uint32_t SemanticAnalysis::leading_gnu_attributes(SyntaxRef n) const
{
    uint32_t k = 0;
    for (SyntaxElement part : n.elements()) {
        if (part.is_token() || !gnu_or_without_effect(part))
            break;
        k++;
    }
    return k;
}

/* [ext:gnu_attributes] whether two abi_tag string-literals are the same tag
   (a member's declaration and its definition write it twice) */
bool SemanticAnalysis::same_abi_tag(TokenIndex a, TokenIndex b) const
{
    if (a == b)
        return true;
    OwnedBuffer x, y;
    tokens.spelling(a, x.get());
    tokens.spelling(b, y.get());
    return x.size() == y.size() && !memcmp(x.data(), y.data(), x.size());
}

/* GCC's attributes, or standard ones without effect
   (attributes_without_effect), which gnu_attribute_specifier passes over:
   [[nodiscard]] before libc++'s functions */
bool SemanticAnalysis::gnu_or_without_effect(SyntaxRef n) const
{
    GnuFlags flags;
    if (n.is(SyntaxKind::AttributeSpecifier))
        return attributes_as_gnu(n, flags);
    if (!n.is(SyntaxKind::AttributeSpecifierSeq))
        return only_gnu_attributes(tree, n);
    for (SyntaxElement c : n.elements()) {
        if (c.is_token())
            return false;
        if (!c.is(SyntaxKind::GnuAttributeSpecifier) &&
            !gnu_or_without_effect(c))
            return false;
    }
    return true;
}

/*
 * [dcl.fct.def.general]/1:
 *
 *     function-definition:
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator virt-specifier-seq_opt function-body
 *         attribute-specifier-seq_opt decl-specifier-seq_opt declarator requires-clause function-body
 *
 * The declarator's type and name are analysed as a declaration's; the
 * function-body is not yet ([stmt]).
 */
AnalysisResult
SemanticAnalysis::function_definition(FunctionDefinition definition)
{
    if (!definition)
        return not_supported_because(current_declaration, "dcl.fct.def.general",
                                     "a missing function definition");
    SyntaxRef n = definition;
    defaulted_or_deleted_extension(definition);
    bool postponable = function_definition_postponable;
    function_definition_postponable = false;
    uint32_t k = leading_gnu_attributes(n);
    SyntaxTail tail(n, k);
    if (k >= n.size())
        return not_supported_because(
            n, "dcl.fct.def.general",
            "a function definition with only attributes");
    /* [dcl.attr.grammar]/4: an attribute leading_gnu_attributes did not
       pass over appertains to the function, and there are no rules for
       what it changes */
    if (tail[0].is(SyntaxKind::AttributeSpecifierSeq,
                   SyntaxKind::AttributeSpecifier))
        return not_supported_because(
            n, "dcl.attr",
            "leading attributes that are not ones without effect");
    if (!tail[0].is(SyntaxKind::DeclSpecifierSeq))
        /* [class.mem]/12: a constructor or destructor (or a conversion
           function) defined outside its class */
        return special_member_definition(n, k);
    bool constexpr_specified = false, inline_specified = false;
    if (tail.size() == 3 &&
        function_specifiers_only(tail[0], constexpr_specified, none_value,
                                 none_value, inline_specified))
        /* the same, constexpr or inline ([class.ctor]/1): a
           decl-specifier-seq of those alone has no type, so names no other
           function */
        return special_member_definition(n, k + 1);
    if (!n.size())
        return not_supported_because(n, "dcl.fct.def.general",
                                     "a function definition with no parts");
    VTRY(r, init_declarators(n, tail[0], true));
    Optional<sema::Function> f = function_or_none(index_of(last_declared));
    if (!f)
        return not_supported_because(
            n, "dcl.fct.def.general",
            "a function definition that declares no function");
    /* function-body: compound-statement, function-try-block, = delete ; a
       ctor-initializer and = default are not analysed yet */
    auto body = definition.function_body();
    if (body.deleted())
        return deleted_definition(n, f.value());
    if (body.defaulted()) {
        /* [class.compare.default]/1: a comparison operator function of
           class C defaulted outside it: a member of C, or a friend of C
           whose first parameter is const C& or C */
        if (Optional<sema::Class> c = defaulted_comparison_class(f.value())) {
            VTRY(signature,
                 defaulted_comparison_signature(n, f.value(), c.value()));
            ScopedValue<Optional<sema::Class>> compared(defaulted_comparison,
                                                        c);
            last_declared = f.value();
            /* (inline only as declared: [dcl.fct.def.default]/5's
               definition outside the class is not implicitly inline) */
            bool declared_inline = entity_table[f.value()].inline_;
            AnalysisResult defined = analyse_function_body(n, body);
            entity_table[f.value()].inline_ = declared_inline;
            return defined;
        }
        /* [impl.clang] a defaulted ++ or -- (rejected by the parser)
           stays declared */
        if (entity_table[f.value()].name ==
                operator_name(PreprocessingOpOrPunc::PlusPlus) ||
            entity_table[f.value()].name ==
                operator_name(PreprocessingOpOrPunc::MinusMinus))
            return recovered_error_at(n.first_token(),
                                      "only a special member function or a "
                                      "comparison operator function is "
                                      "explicitly defaulted",
                                      "dcl.fct.def.default");
        /* [class.compare.default]/1: "a friend of C" when not a member */
        const Entity &e = entity_table[f.value()];
        if (entity_table[e.enclosing].kind != Entity::Kind::ClassType &&
            (e.name == operator_name(PreprocessingOpOrPunc::EqualEqual) ||
             e.name == operator_name(PreprocessingOpOrPunc::ExclamationEqual) ||
             e.name == operator_name(PreprocessingOpOrPunc::Spaceship)))
            return ill_formed(n,
                              "a defaulted comparison operator function "
                              "shall be a member or a friend of its class",
                              "class.compare.default");
        return defaulted_assignment_definition(n, f.value());
    }
    /* [class.base.init]/1: a ctor-initializer is in the definition of a
       constructor ([dcl.fct.def.general]/1's grammar allows it to any) */
    if (body.any_ctor_initializer() &&
        entity_table[f.value()].special != Entity::SpecialMember::Constructor)
        return ill_formed(n, "only a constructor has a ctor-initializer",
                          "class.base.init");
    if (!body.plain() && !(body.try_handlers() && !body.try_ctor_initializer()))
        return not_supported_because(n, "dcl.fct.def.general",
                                     "this form of function body");
    if (postponable && postpone_inline_definition(n, f.value()))
        return AnalysisResult::WellFormed;
    size_t unsupported_before = unsupported.size();
    AnalysisResult result = analyse_any_function_body(n, body);
    return defer_unsupported_body(n, f.value(), unsupported_before, result);
}

/*
 * OPTIMIZATION: an inline function of namespace scope defined in a header
 * is analysed when it is odr-used, as a class's inline member is
 * (queue_body_until_used); most never are.  An error in an unused one is
 * not diagnosed; the main file's are analysed where they are.
 */
bool SemanticAnalysis::postpone_inline_definition(SyntaxRef n, sema::Function f)
{
    Entity &x = entity_table[f];
    if (!x.inline_ || x.constexpr_ || x.placeholder_return || x.virtual_ ||
        x.member_definition_needed || x.member_body_deferred ||
        instantiation_depth || !is_namespace(declared_or_none(x.enclosing)) ||
        !current_scope.namespace_scope() ||
        (x.gnu_flags &
         (GnuFlag::Used | GnuFlag::Constructor | GnuFlag::Destructor)) ||
        in_main_file(n.first_token()))
        return false;
    x.defined = false;
    x.member_body_deferred = true;
    PostponedBody b{.c = f,
                    .body = n,
                    .scope = current_scope,
                    .declaration = current_declaration,
                    .function = f};
    b.free_function = true;
    b.first_parameter = postponed_parameters.size();
    b.parameter_count = function_parameters.size();
    for (const ParameterMeaning &p : function_parameters)
        postponed_parameters.append(p);
    postponed_bodies.append(b);
    return true;
}

/*
 * A static or inline function of a system header whose body analysis does
 * not support is left undefined, and a use of it is a refusal when lowered
 * (as an instantiated member function's, instantiated_member_body): clang
 * emits no code for one that nothing uses, and <immintrin.h> defines
 * hundreds of them over the __builtin_ia32_ functions vcc has no rules for.
 */
AnalysisResult SemanticAnalysis::defer_unsupported_body(SyntaxRef n,
                                                        sema::Function f,
                                                        size_t before,
                                                        AnalysisResult r)
{
    if (r != AnalysisResult::Unsupported || unsupported.size() <= before)
        return r;
    const Entity &x = entity_table[f];
    if (x.linkage_of_name != Entity::Linkage::Internal && !x.inline_)
        return r;
    if (!in_system_header(n.first_token()))
        return r;
    body_failures.append(unsupported[before]);
    entity_table.set(entity_table[f], &EntityDetails::unsupported_body,
                     body_failures.size());
    entity_table[f].defined = false;
    unsupported.resize(before);
    return AnalysisResult::WellFormed;
}

/*
 * [class.access]/6: "All access controls in [class.access] affect the
 * ability to access a class member name from a declaration of a particular
 * entity, including parts of the declaration preceding the name of the
 * entity being declared and, if the entity is a class, the
 * base-specifiers" and /7: "the declarator-id of a member defined outside
 * its class is in the class's scope for access": the decl-specifier-seq of
 * a member declared by a qualified declarator-id (`const C::P *C::f()`)
 * names private members of C as C's member does.  The class the first
 * declarator's qualified declarator-id nominates by identifiers (a class or
 * a typedef of one), 0 if there is none or the lookup is not as simple (the
 * declarator then reports it).
 */
Optional<sema::Class>
SemanticAnalysis::declarator_access_class(SyntaxRef declaration) const
{
    if (at_block_scope() || function_state.active || defining_class)
        return {};
    DeclaratorParts first = DeclaratorParts::of_declaration(declaration);
    if (!first.qualifier())
        return {};
    auto nested = first.id.qualified_id().nested_name_specifier();
    if (!nested)
        return {};
    return qualifier_class(nested);
}

/* the class a nested-name-specifier of plain names nominates, as
   declarator_access_class (a qualified class-head-name's too), or 0; with
   a template-id among the names, the class of the plain names before it */
Optional<sema::Class>
SemanticAnalysis::qualifier_class(NestedNameSpecifier nested) const
{
    sema::Scope scope;
    bool qualified = false;
    if (nested.global())
        qualified = true;
    for (auto part : nested.parts()) {
        /* a template-id (A::B<T>::m) or a decltype ends the plain prefix:
           the names after it are checked as in the last class found */
        if (!part.name.is_identifier() || !part.scoped)
            break;
        uint32_t name = tokens.identifier(part.name.token());
        LookupResult r;
        if (qualified)
            r = lookup_qualified(scope, name, LookupFilter::Scopes);
        else
            r = lookup_unqualified(name, LookupFilter::Scopes);
        if (r.ambiguous || r.unknown || !r.entity)
            return {};
        sema::Declared e = r.entity.value();
        if (entity_table[e].kind == Entity::Kind::TypedefName) {
            const struct Type &named =
                type_table[entity_table[e].type.unqualified()];
            if (named.kind != Type::Kind::ClassType)
                return {};
            e = declared_of(named.entity);
        }
        if (entity_table[e].kind != Entity::Kind::ClassType &&
            entity_table[e].kind != Entity::Kind::NamespaceEntity)
            return {};
        scope = scope_at(e);
        qualified = true;
    }
    if (scope.is_global() ||
        entity_table[scope].kind != Entity::Kind::ClassType)
        return {};
    return scope.as_class();
}

/* [class.access]/6: the class template S of a declarator-id S<R::Inline>::f
   (a member of its explicit specialization), whose friendship R grants
   while the declarator, qualifier included, is analysed */
SemanticAnalysis::ClassHeadContext
SemanticAnalysis::declarator_template_qualifier(SyntaxRef declaration) const
{
    ClassHeadContext named;
    if (at_block_scope() || function_state.active || defining_class)
        return named;
    DeclaratorParts first = DeclaratorParts::of_declaration(declaration);
    if (!first.qualifier())
        return named;
    auto nested = first.id.qualified_id().nested_name_specifier();
    if (!nested)
        return named;
    /* (the qualifier's last template-id alone: S<R::Inline>::f, and not
       A<T>::B<U>::f, a member of a member) */
    size_t templates = 0;
    for (auto part : nested.parts())
        templates += part.name.is(SyntaxKind::SimpleTemplateId);
    if (templates != 1)
        return named;
    for (auto part : nested.parts()) {
        if (!part.name.is(SyntaxKind::SimpleTemplateId))
            continue;
        SyntaxElement id = first_element(part.name.elements());
        if (!id.is_identifier())
            break;
        /* (a template named without qualification: a qualified one is left,
           its name looked up here may be another's) */
        if (id.token() > 0 &&
            tokens[id.token() - 1].kind == TokenKind::OperatorOrPunctuator &&
            preprocessing_op_or_punc_primary(
                tokens[id.token() - 1].op_or_punc) ==
                PreprocessingOpOrPunc::ColonColon)
            break;
        uint32_t name = tokens.identifier(id.token());
        LookupResult r = lookup_unqualified(name, LookupFilter::Scopes);
        named.scope = current_scope;
        if (!r.ambiguous && !r.unknown && r.entity)
            named.scope = entity_table[r.entity].enclosing;
        named.name = name;
        break;
    }
    return named;
}

/* The scope and name of an unqualified declarator-id at namespace scope
   (friend_function_head), empty elsewhere. */
SemanticAnalysis::ClassHeadContext
SemanticAnalysis::declarator_function_name(SyntaxRef declaration)
{
    ClassHeadContext named;
    if (function_state.active || defining_class ||
        !current_scope.namespace_scope())
        return named;
    SyntaxElement id = DeclaratorParts::of_declaration(declaration).id;
    if (!id)
        return named;
    TokenIndex at = {};
    if (id.is(SyntaxKind::QualifiedId)) {
        /* [class.access]/6: void A::f(B::t x) {}, A::f a friend of B: the
           member function's name, in its class */
        auto nested = id.qualified_id().nested_name_specifier();
        TokenIndex last = id.end_token() - 1;
        Optional<sema::Class> owner;
        if (nested)
            owner = qualifier_class(nested);
        if (!owner || tokens[last].kind != TokenKind::Identifier)
            return named;
        named.scope = scope_of(owner);
        named.name = tokens.identifier(last);
        return named;
    }
    if (id.is_identifier()) {
        at = id.token();
    } else if (id.is(SyntaxKind::OperatorFunctionId) &&
               id.operator_function_id().operator_keyword().is_token()) {
        name_operator_declarator(id);
        at = id.operator_function_id().operator_keyword().token();
    } else {
        return named;
    }
    named.scope = current_scope;
    named.name = tokens.identifier(at);
    return named;
}

/* whether the declarator d only names: an identifier, perhaps in parentheses
   or with attributes, and no declarator operator */
bool SemanticAnalysis::plain_name(SyntaxElement d) const
{
    if (d.is_identifier())
        return true;
    if (d.is_token())
        return false;
    TokenIndex end = tree[d.index()].end_token;
    unsigned names = 0, brackets = 0;
    for (TokenIndex t = d.first_token(); t < end; t++) {
        if (tokens[t].kind == TokenKind::Identifier) {
            if (!brackets)
                names++;
            continue;
        }
        if (tokens[t].kind != TokenKind::OperatorOrPunctuator)
            return false;
        PreprocessingOpOrPunc op = tokens[t].op_or_punc;
        if (op == PreprocessingOpOrPunc::LeftBracket &&
            (brackets || (t + 1 < end && tokens[t + 1].op_or_punc == op)))
            brackets++;
        else if (op == PreprocessingOpOrPunc::RightBracket && brackets)
            brackets--;
        else if (!brackets && op != PreprocessingOpOrPunc::LeftParenthesis &&
                 op != PreprocessingOpOrPunc::RightParenthesis)
            return false;
    }
    return names == 1;
}

/*
 * The declarators of a simple-declaration, or the one of a
 * function-definition.  [dcl.decl]/3: "Each init-declarator in a declaration
 * is analyzed separately as if it was in a declaration by itself."  The
 * declaration is ill-formed if one of them is, and unsupported if one is.
 */
AnalysisResult SemanticAnalysis::init_declarators(SyntaxRef declaration,
                                                  SyntaxRef specifiers,
                                                  bool definition)
{
    Specified s;
    /* [basic.scope.pdecl]/7.1: "for a declaration of the form" class-key
       attribute-specifier-seq_opt identifier ; "the identifier is declared to
       be a class-name in the scope that contains the declaration" */
    sole_elaborated = {};
    if (!definition && specifiers.size() == 1 &&
        first_element(specifiers.elements())
            .is(SyntaxKind::ElaboratedTypeSpecifier)) {
        bool declarators = false;
        bool after = false;
        for (SyntaxElement c : declaration.elements()) {
            if (!c.is_token() && c.index() == specifiers) {
                after = true;
                continue;
            }
            if (after && !c.is(PreprocessingOpOrPunc::Semicolon))
                declarators = true;
        }
        if (!declarators)
            sole_elaborated = first_element(specifiers.elements());
    }
    placeholder_allowed = true;
    /* (a declaration nested in an initializer has its own) */
    ScopedValue<QualifiedType> deduced(declaration_deduced, QualifiedType());
    ScopedValue<bool> group(placeholder_group, false);
    /* (a template's declaration being substituted keeps its context) */
    Optional<sema::Scope> declarator_context =
        optional_scope(scope_of(declarator_access_class(declaration)));
    if (!declarator_context)
        declarator_context = access_class;
    ScopedValue<Optional<sema::Scope>> member_context(access_class,
                                                      declarator_context);
    ScopedValue<ClassHeadContext> function_context(
        friend_function_head, declarator_function_name(declaration));
    ClassHeadContext template_qualifier =
        declarator_template_qualifier(declaration);
    /* (one declarator alone: a later one is no member of its class) */
    size_t declarators = 0;
    for (SyntaxElement c : declaration.elements())
        if (c.is(PreprocessingOpOrPunc::Comma))
            declarators++;
    if (!template_qualifier.name || declarators)
        template_qualifier = friend_head;
    ScopedValue<ClassHeadContext> qualifier_context(friend_head,
                                                    template_qualifier);
    /* [dcl.type.class.deduct]/1: a placeholder for a deduced class type
       (C b(args); or O::C b(args);) */
    AnalysisResult r = AnalysisResult::WellFormed;
    bool ctad_done = false;
    /* the closures kept for a deduction's lambda-expressions live until the
       declaration, whose initializer analyses them again, is done */
    struct ClosureReuseScope {
        SemanticAnalysis &sa;
        ClosureKey saved;
        explicit ClosureReuseScope(SemanticAnalysis &a)
            : sa(a), saved(a.closure_reuse)
        {
        }
        ~ClosureReuseScope()
        {
            if (sa.closure_reuse != saved) {
                size_t kept = 0;
                for (auto &member_closure : sa.member_closures)
                    if (member_closure.member != sa.closure_reuse)
                        sa.member_closures[kept++] = member_closure;
                sa.member_closures.resize(kept);
            }
            sa.closure_reuse = saved;
        }
    } reuse_scope(*this);
    /* [expr.prim.lambda.closure]/1: a lambda-expression of a declaration's
       initializer outside a function body, which the overload resolution of
       the initialization analyses again (a trial per candidate), is one
       closure type: kept for the declaration */
    if (!function_state.active && !closure_reuse && !instantiation_depth)
        closure_reuse = ClosureKey::of_node(declaration.index());
    if (!definition && specifiers.size() == 1 && declaration.size() >= 3) {
        SyntaxElement sole = first_element(specifiers.elements());
        TemplateRef ct = {};
        if (sole.is_identifier()) {
            LookupResult found = lookup_unqualified(
                tokens.identifier(sole.token()), LookupFilter::Any);
            ct = class_template_for_deduction(found.unknown_entity);
        } else if (sole.is(SyntaxKind::SimpleTypeSpecifier) &&
                   sole.size() == 2 &&
                   first_element(sole.elements())
                       .is(SyntaxKind::NestedNameSpecifier) &&
                   last_element(sole.elements()).is_identifier()) {
            NominatedScope ns;
            if (nested_name_specifier(first_element(sole.elements()))
                    .into(ns) == AnalysisResult::WellFormed) {
                uint32_t nm =
                    tokens.identifier(last_element(sole.elements()).token());
                Optional<sema::Declared> held;
                if (is_namespace(declared_or_none(ns.entity)))
                    held = lookup_in_namespace(ns.entity, nm, LookupFilter::Any)
                               .unknown_entity;
                else if (is_class_entity(ns.entity))
                    held = scope_at(ns.entity).bound(nm);
                ct = class_template_for_deduction(held);
            }
        }
        if (ct && !function_templates[ct].is_alias) {
            uint32_t spec_at = specifiers_position(declaration, specifiers);
            DeclarationTail following(declaration, spec_at);
            SyntaxElement item = following.second;
            DeclarationTail initialized(SyntaxRef(item), 0);
            if (following.count > 1 && item.is(SyntaxKind::InitDeclarator) &&
                item.size() == 2 && initialized.first.is_identifier() &&
                initialized.second.is(SyntaxKind::Initializer,
                                      SyntaxKind::BracedInitList,
                                      SyntaxKind::BraceOrEqualInitializer)) {
                Optional<sema::Declared> deduced_c;
                /* a lambda-expression among the arguments is one closure
                   for the deduction and the initialization
                   ([expr.prim.lambda.closure]/1: one closure type per
                   lambda-expression evaluated) */
                closure_reuse = ClosureKey::of_node(item.index());
                r = deduced_class(initialized.second, ct, deduced_c);
                if (r == AnalysisResult::WellFormed && deduced_c) {
                    s.type = entity_table[deduced_c].type;
                    s.has_type = true;
                    ctad_done = true;
                }
            }
        }
    }
    /* [ext:clang_ext_vector_type] a typedef's, applied by
       declare_with_initializer */
    s.ext_vector.allowed = true;
    if (!ctad_done && r == AnalysisResult::WellFormed)
        r = decl_specifier_seq(specifiers, s, false);
    sole_elaborated = {};
    if (r != AnalysisResult::WellFormed)
        return r;
    uint32_t first = specifiers_position(declaration, specifiers);
    uint32_t leading = first;
    for (SyntaxElement part : declaration.elements()) {
        if (!leading)
            break;
        leading--;
        /* [dcl.align]/1, [ext:gnu_attributes] before the decl-specifier-seq */
        auto apply_lead = [&](SyntaxElement elem) -> AnalysisResult {
            if (elem.is(SyntaxKind::AlignmentSpecifier)) {
                uint64_t a = 0;
                VTRY(ar, alignment_specifier(elem.alignment_specifier(), a));
                if (a > s.aligned)
                    s.aligned = static_cast<uint32_t>(a);
                common::keep_max(s.alignas_lead, a);
                return AnalysisResult::WellFormed;
            }
            /* (a vector_size here is the decl-specifiers') */
            ScopedValue<bool> vector(s.vector_size_allowed, true);
            return gnu_attribute_specifier(elem, s);
        };
        if (part.is(SyntaxKind::AttributeSpecifierSeq)) {
            for (SyntaxElement e : part.elements()) {
                VTRY_SET(r, apply_lead(e));
            }
        } else {
            VTRY_SET(r, apply_lead(part));
        }
    }
    /* [ext:gnu_vector_size] a leading one: of the specifiers' type */
    if (s.vector_bytes) {
        if (!s.type.unqualified() ||
            type_table[s.type.unqualified()].kind != Type::Kind::Fundamental)
            return not_supported_because(
                declaration, "ext.gnu",
                "a leading vector_size attribute on a type that is no "
                "fundamental type");
        const Qualifiers cv = s.type.cv();
        VTRY(vectored, gnu_vector_type(declaration, s.vector_bytes, s.type));
        s.type = QualifiedType::make(s.type.unqualified(), cv);
        s.vector_bytes = 0;
    }
    OwnedArray<SyntaxElement> items;
    uint32_t position = first;
    for (SyntaxElement c : declaration.elements(first + 1)) {
        uint32_t i = ++position;
        if (c.is(SyntaxKind::FunctionBody, SyntaxKind::FunctionTryBlock))
            break;
        /* [dcl.decl]/4: a function template's trailing requires-clause,
           checked at deduction (template_constraints_satisfied); a member
           of a class template defined outside it repeats its declaration's */
        if ((instantiating || template_member_scope) &&
            c.is(SyntaxKind::RequiresClause))
            continue;
        /* [dcl.decl]/4: "The optional requires-clause in an init-declarator
           or member-declarator shall be present only if the declarator
           declares a templated function."  Outside every template, nothing
           is templated ([temp.pre]/8) but an abbreviated function
           template ([dcl.fct]/22) */
        if (c.is(SyntaxKind::RequiresClause) &&
            !abbreviated_function(declaration))
            return ill_formed(c,
                              "a requires-clause on a declarator that "
                              "declares no templated function",
                              "dcl.decl");
        /* [dcl.struct.bind]/1: ref-qualifier_opt [ identifier-list ] */
        if (c.is(PreprocessingOpOrPunc::LeftBracket,
                 PreprocessingOpOrPunc::Ampersand,
                 PreprocessingOpOrPunc::AmpersandAmpersand))
            return structured_binding_declaration(declaration, i, s,
                                                  none_value);
        /* a declarator that is only its identifier is the token */
        if (c.is_token()) {
            if (tokens[c.token()].kind != TokenKind::Identifier)
                break;
            items.append(c);
            continue;
        }
        if (c.is(SyntaxKind::InitDeclaratorList,
                 SyntaxKind::MemberDeclaratorList)) {
            for (SyntaxElement item : c.elements()) {
                if (!item.is_token() || item.is_identifier())
                    items.append(item);
            }
        } else {
            items.append(c);
        }
    }
    /* [dcl.pre]/5: "the optional init-declarator-list can be omitted only
       when declaring a class or enumeration": the decl-specifier-seq has
       neither (it would be unsupported), and [ext.clang] clang accepts it with
       a warning */
    /* [dcl.constexpr]/1: "The constexpr specifier shall be applied only
       to the definition of a variable or variable template or the
       declaration of a function or function template" */
    if (items.empty() && s.constexpr_)
        return ill_formed(declaration,
                          "the constexpr specifier shall be applied only to "
                          "the definition of a variable or variable template "
                          "or the declaration of a function or function "
                          "template",
                          "dcl.constexpr");
    if (items.empty() && s.declares_class) {
        /* [dcl.pre]/5: without a declarator the decl-specifier-seq "shall
           introduce one or more names": an unnamed enumeration introduces
           none when it has no enumerator either (clang's "does not declare
           anything", an error under -pedantic-errors) */
        for (SyntaxElement c : specifiers.elements()) {
            if (!c.is(SyntaxKind::EnumSpecifier))
                continue;
            bool named = false;
            for (SyntaxElement h : SyntaxRef(c.index()).elements()) {
                if (h.is_identifier() || h.is(SyntaxKind::EnumeratorList,
                                              SyntaxKind::EnumeratorDefinition,
                                              SyntaxKind::Enumerator))
                    named = true;
                if (!h.is(SyntaxKind::EnumHead))
                    continue;
                for (SyntaxElement part : SyntaxRef(h.index()).elements())
                    if (part.is_identifier() ||
                        part.is(SyntaxKind::EnumHeadName))
                        named = true;
            }
            if (!named &&
                extension_used(DiagnosticId::SemaUnnamedEnumerationNoDeclarator,
                               declaration.first_token()) !=
                    AnalysisResult::WellFormed)
                return AnalysisResult::IllFormed;
        }
        /* [dcl.pre]/5: a class declared: a storage class or other
           specifier with it is [dcl.pre]/5's "ill-formed" or clang's
           warning, not analysed */
        bool anonymous = declares_unnamed_class(specifiers);
        /* (clang ignores a typedef, and a storage class or cv-qualifier
           beside a class or enumeration it declares, with a warning
           (-Wmissing-declarations) [impl.clang]: the type is declared;
           an anonymous union's or struct's, and inline or constexpr
           (clang's error), stay as below) */
        bool other =
            (s.static_ && !(anonymous && current_scope.namespace_scope())) ||
            s.extern_ || s.type.cv();
        if ((s.typedef_ || (other && !anonymous)) && !s.inline_ &&
            !s.constexpr_)
            return AnalysisResult::WellFormed;
        if (s.typedef_ ||
            (s.static_ && !(anonymous && current_scope.namespace_scope())) ||
            s.extern_ || s.inline_ || s.constexpr_ || s.type.cv())
            return not_supported_because(
                declaration, "dcl.pre",
                "a storage class or qualifier on an unnamed class declaration");
        /* [class.union.anon]/1: an anonymous union declares an unnamed
           object (an unnamed struct so, clang's extension); in a
           namespace, a static one is a variable ([class.union.anon]/3) */
        if (anonymous) {
            if (current_scope.namespace_scope() ||
                entity_table[current_scope].kind == Entity::Kind::BlockScope)
                return anonymous_union_member(current_scope, declaration, s,
                                              Access::Public);
            return not_supported_because(
                declaration, "class.union.anon",
                "an unnamed union outside a namespace, block or class");
        }
        return AnalysisResult::WellFormed;
    }
    if (items.empty())
        return extension_used(DiagnosticId::SemaNoDeclarator,
                              declaration.first_token());
    placeholder_group = items.size() > 1 && contains_placeholder(s.type);
    AnalysisResult result = AnalysisResult::WellFormed;
    /* [dcl.type.class.deduct]/1: C b(args) with other decl-specifiers
       (static C b{x};) or several declarators: deduced for each */
    const QualifiedType written_type = s.type;
    TemplateRef deduced_template = {};
    if (!definition && !ctad_done) {
        if (Optional<sema::Declared> named =
                placeholder_class_template(written_type))
            deduced_template = class_template_for_deduction(named);
    }
    if (deduced_template && function_templates[deduced_template].is_alias)
        deduced_template = {};
    QualifiedType first_deduced;
    for (SyntaxElement item : items) {
        s.type = written_type;
        SyntaxElement initializer;
        if (item.is(SyntaxKind::InitDeclarator) && item.size() == 2 &&
            plain_name(first_element(item.elements())))
            initializer = last_element(item.elements());
        /* (C a; with no initializer is deduced from no arguments) */
        if (deduced_template &&
            (plain_name(item) ||
             (initializer &&
              initializer.is(SyntaxKind::Initializer,
                             SyntaxKind::BracedInitList,
                             SyntaxKind::BraceOrEqualInitializer)))) {
            /* [dcl.type.class.deduct]/1: "of an initializing declaration" */
            if (!initializer && s.extern_)
                return ill_formed(declaration,
                                  "a variable of a deduced class type needs an "
                                  "initializer",
                                  "dcl.type.class.deduct");
            Optional<sema::Declared> deduced_c;
            closure_reuse = ClosureKey::of_node(item.index());
            r = deduced_class(initializer, deduced_template, deduced_c);
            if (r == AnalysisResult::IllFormed)
                return r;
            if (r == AnalysisResult::WellFormed && deduced_c) {
                s.type =
                    add_cv(entity_table[deduced_c].type, written_type.cv());
                /* [dcl.spec.auto]/[dcl.type.class.deduct]: the same
                   specialization for every declarator */
                if (first_deduced.unqualified() && !(s.type == first_deduced))
                    return ill_formed(item,
                                      "the deduced class types of the "
                                      "declarators differ",
                                      "dcl.spec.auto");
                first_deduced = s.type;
            } else if (r != AnalysisResult::WellFormed) {
                return r;
            }
        }
        /* (a call of an invalid specialization excuses its own
           declarator's initializer only) */
        invalid_specialization_called = false;
        r = init_declarator(declaration, item, s, definition);
        if (r == AnalysisResult::IllFormed)
            result = r;
        else if (r == AnalysisResult::Unsupported &&
                 result == AnalysisResult::WellFormed)
            result = r;
    }
    return result;
}

/* [dcl.init]/12: variable e of type type, defined without an initializer
   (a static data member's declaration in its class too):
   default-initialized; constructed is set when a constructor does it */
/* [dcl.stc]/1: "If thread_local appears in any declaration of a variable it
   shall be present in all declarations of that entity" */
AnalysisResult SemanticAnalysis::thread_local_mismatch(SyntaxRef declaration)
{
    return ill_formed(declaration,
                      "thread_local shall be present in all declarations of "
                      "a variable that has it",
                      "dcl.stc");
}

/* [ext:clang_c11_thread_local] a _Thread_local, __thread or
   __declspec(thread) variable (static thread storage, not C++11's
   thread_local): clang requires its initialization be constant ("initializer
   for thread-local variable must be a constant expression") */
bool SemanticAnalysis::static_thread_local(
    Optional<sema::Variable> variable) const
{
    return variable && variable.value().entity().c11_thread_local &&
           !variable.value().entity().cxx_thread_local;
}

AnalysisResult SemanticAnalysis::dynamic_constinit(SyntaxRef declaration,
                                                   sema::Variable variable)
{
    if (static_thread_local(variable) && !entity_table[variable].constinit_)
        return ill_formed(declaration,
                          "the initializer of a _Thread_local, __thread or "
                          "__declspec(thread) variable shall be a constant "
                          "expression",
                          "ext.clang");
    return ill_formed(declaration,
                      "a variable declared with the constinit specifier "
                      "shall have constant initialization",
                      "dcl.constinit");
}

/*
 * [dcl.constinit]/2: "If a variable declared with the constinit specifier
 * has dynamic initialization, the program is ill-formed."
 * [basic.start.static]/2: constant initialization is what the evaluator
 * finds constant; its value then is the initializer, which lowering emits as
 * data.  What is not known to be constant is not claimed either way.
 */
AnalysisResult SemanticAnalysis::constant_initialized(
    SyntaxRef declaration, QualifiedType type, InitializedValue &value,
    Optional<sema::Variable> variable_handle)
{
    QualifiedType element = type;
    element = element_type(element);
    const Type::Kind kind = type_table[type.unqualified()].kind;
    const Type::Kind element_kind = type_table[element.unqualified()].kind;
    const bool object = !(element == type) ||
                        element_kind == Type::Kind::ClassType ||
                        element_kind == Type::Kind::Pointer ||
                        element_kind == Type::Kind::PointerToMember ||
                        element_kind == Type::Kind::Complex;
    if (value.evaluation != Constness::Constant && value.node) {
        /* (a reference stays as analysis left it: the evaluator takes one
           bound to what another reference names for constant) */
        if (object) {
            /* (an object the analysis takes for no constant may be one:
               [expr.const]/5's temporaries within the evaluation) */
            SemanticIndex data = {};
            Constness c = evaluate_variable(type, value.node,
                                            semantics[value.node].at, data);
            value.evaluation = c;
            if (c == Constness::Constant && data)
                value.node = data;
        } else if (value.evaluation == Constness::Unknown &&
                   kind != Type::Kind::LvalueReference &&
                   kind != Type::Kind::RvalueReference) {
            ConstantValue v;
            bool constant = false;
            VTRY(r, evaluate_constant(declaration, value.node, v, constant));
            if (constant && v.kind == ConstantValue::Kind::LongDouble) {
                /* a long double literal no double holds: constant
                   initialization, the initializer stays what the
                   variable's data is made from; the evaluator keeps the
                   value for its readers */
                value.evaluation = Constness::Constant;
                if (variable_handle)
                    keep_long_double_value(variable_handle.value(), v);
            } else if (constant) {
                ExpressionMeaning folded;
                folded.type = semantics[value.node].type;
                folded.category = ValueCategory::Prvalue;
                evaluated_meaning(folded, v);
                value.node = expression_node(SemanticNode::Kind::Constant,
                                             folded, semantics[value.node].at);
                value.evaluation = Constness::Constant;
                value.value = folded.value;
            }
        }
    }
    if (value.evaluation == Constness::NotConstant)
        return dynamic_constinit(declaration,
                                 variable_of(index_of(variable_handle)));
    if (value.evaluation != Constness::Constant)
        return not_supported_because(
            declaration, "dcl.constinit",
            "constinit initialization not known to be constant");
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::default_initialize_variable(
    SyntaxRef declaration, sema::Variable e, QualifiedType type,
    bool constexpr_variable, bool &constructed)
{
    /* [dcl.init]/12: "If no initializer is specified for an object,
       the object is default-initialized"; [dcl.init]/7.1: "If T is a
       (possibly cv-qualified) class type, constructors are considered.
       The applicable constructors are enumerated ([over.match.ctor]),
       and the best one for the initializer () is chosen through
       overload resolution" */
    QualifiedType object = element_type(type);
    Optional<sema::Class> record = element_class(object);
    /* [temp.inst]/2: the object's class is instantiated, an array's
       elements' too, before its constructors are asked for */
    if (record)
        require_complete(record.value());
    if (record && record->declared() &&
        default_constructor_deleted(record.value())) {
        /* C++03 has no deleted functions: the implicit default
           constructor's definition is ill-formed ([class.ctor]/7 there),
           reported at the class */
        /* (C++03: [impl.clang] the error is the class's, the
           declaration that uses it is well-formed) */
        if (cxx03_default_used(record.value()))
            return AnalysisResult::WellFormed;
        if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences))
            return not_supported_because(
                declaration, "class.default.ctor",
                "a deleted default constructor before C++11");
        return ill_formed(declaration,
                          "the defaulted default constructor is defined "
                          "as deleted",
                          "class.default.ctor");
    }
    if (record && record->declared() && record->has_constructors() &&
        !record->constructs_nothing()) {
        /* [dcl.init]/7.2: "If T is an array type, each element is
           default-initialized": one element's construction, which the
           lowering repeats for each, first to last, the elements of an
           array of arrays as one sequence ([dcl.array]/6) */
        const struct Type array = type_table[type.unqualified()];
        if (!(object == type) && (!array.bound_known || !array.bound))
            return not_supported_because(declaration, "dcl.init",
                                         "default construction of this array");
        OwnedArray<ExpressionMeaning> none;
        InitializedValue value;
        /* a constructor body instantiated here leaves the claims of what
           follows their place */
        ScopedValue place(claim_place);
        ScopedValue claims(claim_scope);
        VTRY(r, construct(declaration, object, none, {}, value));
        /* (an implicit constructor's default member initializers may use
           a member before its lifetime, which the evaluator does not
           see: unless they name nothing, `uint32_t bits_ = 0;`) */
        bool written = false;
        for (sema::Function k : constructors_of(record.value()))
            if (!entity_table[k].implicit &&
                signature(k).parameter_count() ==
                    entity_table[k].details().default_arguments)
                written = true;
        if (constexpr_variable && entity_table[e].automatic && !written &&
            !default_initializers_name_nothing(record.value())) {
            /* (a constexpr variable not known to be unusable) */
            entity_table[e].usable = Constness::Unknown;
            entity_table[e].constexpr_ = true;
            return not_supported_because(
                declaration, "dcl.init",
                "a constexpr local default-initialized by an implicit "
                "constructor");
        }
        /* [basic.start.static]/2: constant initialization for a static
           variable default-initialized by a constexpr constructor */
        if ((!entity_table[e].automatic || constexpr_variable) && value.node) {
            SemanticIndex data = {};
            Constness c = Constness::Unknown;
            /* [class.default.ctor]/4: a constructor of a class with
               virtual bases is not constexpr */
            /* [impl.clang] and before C++11 no constructor is constexpr */
            if (!entity_table[record.value()].details().virtual_base_count &&
                tokens.files.behavior.edition >= StandardEdition::Cplusplus11)
                c = evaluate_variable(object, value.node,
                                      semantics[value.node].at, data, e);
            /* each element's value, an array's elements alike */
            if (c == Constness::Constant && data && !(object == type))
                data = repeated_value(type, data, semantics[value.node].at);
            /* an element that keeps its own address is not like the
               others: no data of one element names it */
            if (c == Constness::Constant && !data && !(object == type))
                c = evaluate_variable(type, value.node,
                                      semantics[value.node].at, data, e);
            if (c == Constness::Constant && data)
                value.node = data;
            /* [dcl.constinit]/2: static initialization only if the
               evaluator ran the constructor */
            bool constant_required =
                entity_table[e].constinit_ || static_thread_local(e);
            if (constant_required && c == Constness::NotConstant)
                return dynamic_constinit(declaration, e);
            if (constant_required && c != Constness::Constant)
                return not_supported_because(
                    declaration, "dcl.constinit",
                    "constinit initialization not known to be constant");
            if (c != Constness::Constant && constexpr_variable) {
                /* (a constexpr variable whose initialization is not
                   followed is not known to be unusable) */
                entity_table[e].usable = Constness::Unknown;
                return not_supported_because(
                    declaration, "dcl.init",
                    "a constexpr initialization that is not followed");
            }
            /* [expr.const]/3: a constexpr variable is usable in constant
               expressions; the evaluator reads the object's value from
               its definition, as for an initialized class object */
            if (constexpr_variable) {
                entity_table[e].usable = Constness::Unknown;
                entity_table[e].constexpr_ = true;
            }
        }
        entity_table[e].definition = value.node;
        constructed = true;
    }
    return AnalysisResult::WellFormed;
}

/*
 * [basic.start.static]/2: "Constant initialization is performed if a variable
 * or temporary object with static or thread storage duration is
 * constant-initialized": a variable that is neither constexpr nor constinit,
 * made by constructors, is one where the evaluator finds the construction
 * constant.  Its value is then data; otherwise it stays dynamic.
 */
void SemanticAnalysis::constant_construction(sema::Variable variable,
                                             QualifiedType type,
                                             InitializedValue &value)
{
    if (entity_table[variable].automatic || !value.node ||
        value.evaluation == Constness::Constant)
        return;
    /* one construction, an aggregate's list (whose default member
       initializers may name its other members) or an array's */
    const SemanticNode::Kind made = semantics[value.node].kind;
    if (made != SemanticNode::Kind::Construct &&
        made != SemanticNode::Kind::InitializerList)
        return;
    const Optional<sema::Class> record = element_class(element_type(type));
    /* [class.default.ctor]/4: a constructor of a class with virtual bases
       is not constexpr */
    if ((!record || !record->declared()) ||
        entity_table[record.value()].details().virtual_base_count)
        return;
    SemanticIndex data = {};
    if (evaluate_variable(type, value.node, semantics[value.node].at, data,
                          variable) != Constness::Constant ||
        !data)
        return;
    value.node = data;
    value.evaluation = Constness::Constant;
}

/*
 * One init-declarator: its declarator, the name it declares, and the
 * initializer.  [basic.scope.pdecl]/1: "The point of declaration for a name
 * is immediately after its complete declarator and before its initializer
 * (if any)".
 */
AnalysisResult SemanticAnalysis::init_declarator(SyntaxRef declaration,
                                                 SyntaxElement item,
                                                 const Specified &s,
                                                 bool definition)
{
    SyntaxElement d = item;
    SyntaxElement init;
    bool initialized = false;
    if (item.is(SyntaxKind::InitDeclarator, SyntaxKind::MemberDeclarator)) {
        if (item.size() != 2 ||
            last_element(item.elements()).is(SyntaxKind::RequiresClause))
            return not_supported_because(
                item, "dcl.decl",
                "an init-declarator with a requires-clause or extra parts");
        d = first_element(item.elements());
        init = last_element(item.elements());
        initialized = true;
    }
    /* [ext:gnu_attributes] a namespace-scope function's enable_if
       conditions on its parameters are evaluated per call
       (enable_if_declared), as a constructor's (abseil's ABSL_BAD_CALL_IF)
       */
    bool namespace_function = !function_state.active;
    size_t pending = pending_enable_ifs.size();
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        ScopedValue<bool> deferral(enable_if_deferral_allowed,
                                   enable_if_deferral_allowed ||
                                       namespace_function);
        r = declare_with_initializer(declaration, d, init, initialized, s,
                                     definition);
    }
    if (namespace_function && pending_enable_ifs.size() != pending) {
        if (r == AnalysisResult::WellFormed && last_declared &&
            entity_table[last_declared].kind == Entity::Kind::Function)
            enable_if_declared(declaration, last_declared_function());
        else
            pending_enable_ifs.resize(pending);
    }
    return r;
}

AnalysisResult SemanticAnalysis::declare_with_initializer(
    SyntaxRef declaration, SyntaxElement d, SyntaxElement init,
    bool initialized, const Specified &s, bool definition,
    Optional<const ExpressionMeaning &> supplied)
{
    last_declared = {};
    ScopedValue<bool> constant_declarator(declarator_constant,
                                          s.constexpr_ || s.constinit_);
    QualifiedType type = s.type;
    DeclaratorMeaning m;
    m.ext_vector.allowed = s.ext_vector.allowed;
    m.alignas_allowed = true;
    function_cv = cv_none;
    function_ref = RefQualifier::None;
    /* the parameters of this declarator's function declarator, if it has
       one (function sets them) */
    function_parameters.clear();
    /* [ext:clang_vla] an automatic variable's array bounds may be run-time
       values */
    bool variable_length = function_state.active && !s.static_ && !s.extern_ &&
                           !s.constexpr_ && !s.cxx_thread_local &&
                           !s.c11_thread_local;
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        ScopedValue<bool> run_time(variable_length_declarator, variable_length);
        ScopedValue<bool> with_initializer(initialized_declarator, initialized);
        /* (clang's error for a run-time bound: at namespace scope, or of a
           block-scope variable of static storage duration; a block-scope
           typedef's may be variable) */
        ScopedValue<bool> constant_bound(constant_bound_declarator,
                                         !variable_length);
        VTRY_SET(r, declarator(declaration, d, type, m));
    }
    /* [dcl.align]/1: "An alignment-specifier may be applied to a variable
       or to a class data member, ... It shall not be applied to a typedef,
       ... " (clang: only variables, data members and tag types) */
    if (m.alignas_suffix &&
        (s.typedef_ ||
         type_table[type.unqualified()].kind == Type::Kind::Function))
        return ill_formed(declaration,
                          "an alignment-specifier applies only to "
                          "variables, data members and tag types",
                          "dcl.align");
    /* [dcl.align]/5: "The combined effect of all alignment-specifiers in a
       declaration shall not specify an alignment that is less strict than
       the alignment that would be required for the entity being declared
       if all alignment-specifiers appertaining to it were omitted" */
    uint64_t asked = s.alignas_lead;
    common::keep_max(asked, m.alignas_suffix_value);
    if (asked) {
        QualifiedType element = type;
        while (type_table[element.unqualified()].kind == Type::Kind::Array ||
               type_table[element.unqualified()].kind == Type::Kind::Atomic)
            element = type_table[element.unqualified()].operand;
        const struct Type &record = type_table[element.unqualified()];
        uint64_t natural = 0;
        if (record.kind == Type::Kind::ClassType)
            natural = entity_table[record.entity].details().alignment;
        else if (record.kind == Type::Kind::Fundamental &&
                 record.fundamental != FundamentalType::BuiltinVaList &&
                 record.fundamental != FundamentalType::BuiltinVaListTag)
            natural = alignment_of_type(element);
        if (natural && asked < natural)
            return ill_formed(declaration,
                              "the alignment requested is less than the "
                              "minimum alignment of the type",
                              "dcl.align");
    }
    if (has_variable_bound(type)) {
        VTRY_SET(r,
                 variable_length_declaration(declaration, type, variable_length,
                                             initialized, s.typedef_));
    }
    if (!m.has_id)
        return not_supported_because(declaration, "dcl.meaning",
                                     "a declarator that declares no name");
    bool has_default_arguments = false;
    for (const ParameterMeaning &p : function_parameters)
        if (p.default_argument)
            has_default_arguments = true;
    /* [dcl.fct.default]/6: "Except for member functions of class
       templates, the default arguments in a member function definition
       that appears outside of the class definition are added to the set of
       default arguments provided by the member function declaration in the
       class definition": a member of a class that is no template's
       (default_arguments, analysed as the class's own) */
    const Entity &qualifier_class = entity_table[m.qualifier];
    bool added_member_defaults =
        !m.qualifier.is_global() && has_default_arguments &&
        qualifier_class.kind == Entity::Kind::ClassType &&
        qualifier_class.defined && !qualifier_class.instantiation &&
        !qualifier_class.held_by_template;
    if (!m.qualifier.is_global() && has_default_arguments &&
        !added_member_defaults) {
        /* what calls of the member have is not known */
        LookupResult found = lookup_qualified(
            m.qualifier, tokens.identifier(m.id), LookupFilter::Any);
        if (found.entity &&
            entity_table[found.entity].kind == Entity::Kind::Function) {
            OwnedArray<sema::Function> set;
            overload_set(function_or_none(index_of(found.entity)), set);
            for (sema::Function f : set)
                entity_table[f].unknown_defaults = true;
        }
        return not_supported_because(
            declaration, "dcl.fct.default",
            "default arguments on a redeclared function here");
    }
    if (tokens.files.behavior.microsoft_extensions && s.declares_class) {
        /* Microsoft's class-virt-specifiers, struct X sealed { }: the
           parser takes the word for a declarator-id */
        OwnedBuffer spelling;
        tokens.spelling(m.id, spelling.get());
        if ((spelling.size() == 6 && !memcmp(spelling.data(), "sealed", 6)) ||
            (spelling.size() == 8 && !memcmp(spelling.data(), "abstract", 8)))
            return not_supported_because(
                declaration, "dcl.type.elab",
                "a sealed or abstract class specifier");
    }
    /* [ext:gnu_attributes] the declaration's and the declarator's */
    GnuAttributeSet g = m;
    join_gnu_attributes(g, s);
    uint64_t &aligned = g.aligned;
    g.gnu_flags -= GnuFlag::Aligned | GnuFlag::Packed | GnuFlag::Mode |
                   GnuFlag::VectorSize;
    const GnuFlags gnu_flags = g.gnu_flags;
    if (m.mode) {
        /* mode: the type of a typedef-name or of a variable */
        if (!m.qualifier.is_global() || m.qualified_namespace)
            return not_supported_because(
                declaration, "ext.gnu", "a mode attribute on a qualified name");
        r = gnu_mode_type(declaration, m.mode, type);
        if (r != AnalysisResult::WellFormed)
            return r;
    }
    if (m.vector_bytes) {
        if (!m.qualifier.is_global() || m.qualified_namespace)
            return not_supported_because(
                declaration, "ext.gnu",
                "a vector_size attribute on a qualified name");
        r = gnu_vector_type(declaration, m.vector_bytes, type);
        if (r != AnalysisResult::WellFormed)
            return r;
    }
    if (g.ext_vector.given()) {
        /* [ext:clang_ext_vector_type] only a typedef-name's */
        if (!s.typedef_ || !m.qualifier.is_global() || m.qualified_namespace)
            return not_supported_because(
                declaration, "ext.clang",
                "ext_vector_type on a declaration that is no typedef");
        r = clang_ext_vector_type(declaration, g, type);
        if (r != AnalysisResult::WellFormed)
            return r;
    }
    bool is_function_type =
        type_table[type.unqualified()].kind == Type::Kind::Function;
    uint32_t typedef_alignment = 0;
    if (s.typedef_ && !is_function_type) {
        if (s.declares_class && aligned)
            lower_unnamed_class_alignment(type, aligned);
        VTRY_VALUE(t, typedef_declarator(declaration, m.id, type, s, aligned));
        typedef_alignment = t.alignment;
        aligned = 0;
    }
    /* [ext:gnu_attributes] an object of a typedef-name's type declared
       with aligned */
    uint32_t object_alignment = 0;
    if (!s.typedef_ && !is_function_type) {
        object_alignment = typedef_alignment_of(s, type);
        /* (an object of a lower one is as aligned as its type) */
        if (object_alignment && object_alignment < alignment_of_type(type))
            object_alignment = 0;
    }
    if (!is_function_type) {
        VTRY(checked, array_element_alignment(declaration, type, s.type,
                                              typedef_alignment_of(s, type)));
    }
    /* what a definition outside its class or namespace may repeat or add:
       [dcl.attr.noreturn]/1 noreturn, the marks its first declaration has,
       a symbol's attributes (abseil's ABSL_ATTRIBUTE_WEAK SetCode), and for a
       member function nodebug, nothrow (its exception specification,
       member_redeclaration) and [ext:microsoft_declspec] dllimport */
    const bool qualified = !m.qualifier.is_global() || m.qualified_namespace;
    const bool defines_variable = !is_function_type && !s.typedef_;
    GnuFlags allowed = gnu_visibility_flags;
    if (is_function_type)
        allowed |= GnuFlag::Noinline | GnuFlag::AlwaysInline | GnuFlag::Weak |
                   GnuFlag::Noreturn | GnuFlag::NoInstrument |
                   GnuFlag::NoStackProtector;
    if (!m.qualifier.is_global())
        allowed |= GnuFlag::AbiTag | GnuFlag::AlwaysInline | GnuFlag::Noinline |
                   GnuFlag::ExcludeFromExplicitInstantiation |
                   GnuFlag::PreserveMost | GnuFlag::PreserveAll |
                   GnuFlag::NoInstrument | GnuFlag::NoStackProtector |
                   GnuFlag::Noreturn;
    if (!m.qualifier.is_global() && is_function_type)
        allowed |= GnuFlag::Nodebug | GnuFlag::Nothrow | GnuFlag::Dllimport |
                   GnuFlag::EnableIf;
    if (!m.qualifier.is_global() && defines_variable)
        allowed |= GnuFlag::Section | GnuFlag::Used | GnuFlag::NoDestroy |
                   GnuFlag::RequireConstantInitialization;
    /* ([dcl.align]/6: the defining declaration of a variable may have an
       alignment its other declarations have not) */
    if ((aligned && !defines_variable) ||
        (qualified && gnu_flags.without(allowed)))
        return not_supported_because(
            declaration, "ext.gnu",
            "a GNU attribute on this typedef, function or qualified name");
    /* [basic.lookup.qual]/3: "names following the qualified-id are looked up in
       the scope of the member's class or namespace": the initializer of a
       static data member, or of a namespace's variable, defined by a qualified
       name is analysed there */
    struct ScopeRestore {
        sema::Scope &scope;
        sema::Scope saved;
        ~ScopeRestore()
        {
            scope = saved;
        }
    } restore = {.scope = current_scope, .saved = current_scope};
    sema::Scope declared_in_scope = scope_at(current_scope);
    if (!m.qualifier.is_global() && instantiating &&
        type_table[type.unqualified()].kind == Type::Kind::Function) {
        /* [temp.mem]/1: the definition outside the class of a member
           function template's specialization declares the specialization
           (instantiate_definition) */
        Optional<sema::Declared> declared;
        VTRY(r3, declare_specialization(declaration, m.id, type, s,
                                        m.exceptions, declared));
        last_declared = declared;
        return r3;
    }
    if (!m.qualifier.is_global() &&
        type_table[type.unqualified()].kind == Type::Kind::Function) {
        if (initialized)
            return not_supported_because(
                declaration, "dcl.init",
                "an initializer on a member function's redeclaration");
        AnalysisResult redeclared =
            member_redeclaration(declaration, m.id, m.qualifier.to_class(),
                                 type, s, m.exceptions, definition);
        /* [ext:gnu_attributes] the definition's inlining hints are the
           member's (V8's ALWAYS_INLINE), and so is nodebug */
        if (redeclared == AnalysisResult::WellFormed && last_declared)
            entity_table[last_declared].gnu_flags |=
                gnu_flags &
                (GnuFlag::Noinline | GnuFlag::AlwaysInline |
                 GnuFlag::PreserveMost | GnuFlag::PreserveAll | GnuFlag::Weak |
                 GnuFlag::Selectany | GnuFlag::Nodebug | GnuFlag::NoInstrument |
                 GnuFlag::NoStackProtector);
        /* [except.spec]/4 (C++98 /2): [ext:gnu_attributes] nothrow on
           the definition makes its exception specification non-throwing,
           which must be the member's (clang: "exception specification in
           declaration does not match previous declaration") */
        ExceptionSpecification::Allowance member_allows =
            ExceptionSpecification::Allowance::None;
        if (redeclared == AnalysisResult::WellFormed && last_declared)
            member_allows = entity_table[last_declared].exceptions.allows;
        if (gnu_flags.has(GnuFlag::Nothrow) &&
            (member_allows == ExceptionSpecification::Allowance::All ||
             member_allows == ExceptionSpecification::Allowance::Types ||
             member_allows == ExceptionSpecification::Allowance::Implicit))
            return ill_formed(declaration,
                              "a redeclaration's exception specification "
                              "shall be its first declaration's",
                              "except.spec");
        if (gnu_flags.has(GnuFlag::Nothrow) &&
            member_allows == ExceptionSpecification::Allowance::Unknown)
            return not_supported_because(
                declaration, "except.spec",
                "nothrow on the definition of a member whose exception "
                "specification is not known");
        if (redeclared != AnalysisResult::WellFormed ||
            !added_member_defaults || !last_declared)
            return redeclared;
        /* (/6: added to the class's set, analysed as its own in the class's
           scope) */
        sema::Declared defined = last_declared.value();
        ScopedValue keep_declared(last_declared);
        ScopedValue<sema::Scope> in_class(current_scope, m.qualifier);
        ScopedValue<bool> as_member(analysing_member_defaults, true);
        AnalysisResult added =
            default_arguments(declaration, defined, Entity::Kind::Function);
        if (added != AnalysisResult::WellFormed)
            entity_table[defined].unknown_defaults = true;
        return added;
    }
    /* [dcl.fct]/6: "A function type with a cv-qualifier-seq or a
       ref-qualifier ... shall appear only as the function type for a
       non-static member function" (a member function template's
       specialization's is: [temp.mem]) */
    if (function_qualified() &&
        !(instantiating &&
          !is_namespace(declared_or_none(
              entity_table[instantiations[InstantiationRef::from_number(
                                              instantiating)]
                               .template_entity]
                  .enclosing))))
        return ill_formed_at_token(m.id,
                                   "a function type with a cv-qualifier-seq "
                                   "shall appear only as the function type "
                                   "for a non-static member function",
                                   "dcl.fct");
    /* [stmt.pre]/4: "The declarator shall not specify a function or an
       array." */
    if (in_condition &&
        (type_table[type.unqualified()].kind == Type::Kind::Function ||
         type_table[type.unqualified()].kind == Type::Kind::Array))
        return ill_formed_at_token(m.id,
                                   "the declarator of a condition shall not "
                                   "specify a function or an array",
                                   "stmt.pre");
    Entity::Kind kind = Entity::Kind::Variable;
    if (s.typedef_)
        kind = Entity::Kind::TypedefName;
    else if (type_table[type.unqualified()].kind == Type::Kind::Function)
        kind = Entity::Kind::Function;
    bool placeholder = contains_placeholder(type);
    if (placeholder && kind == Entity::Kind::Variable && initialized) {
        VTRY(pr, redeclared_placeholder_variable(declaration, m, init, type,
                                                 placeholder));
    }
    if (placeholder || kind == Entity::Kind::Function) {
        VTRY_SET(r, placeholder_declaration(declaration, m, type, kind,
                                            placeholder, initialized));
    }
    /* [ext:gnu_attributes] noreturn on what is no function (a pointer to
       function, a typedef-name): GCC and clang make it part of the
       function type pointed to */
    if (m.noreturn_suffix && kind != Entity::Kind::Function)
        return ill_formed_at_token(m.noreturn_suffix,
                                   "noreturn applies to a function only",
                                   "dcl.attr.noreturn");
    if (gnu_flags.has(GnuFlag::Noreturn) && kind != Entity::Kind::Function)
        return not_supported_because(declaration, "ext.gnu",
                                     "noreturn on something not a function");
    /* [ext:gnu_attributes] require_constant_initialization: on a variable
       with static or thread storage duration (clang: "only applies to
       global variables"), the declarator's own definition or a static data
       member's (LLVM's options structs' Default) */
    bool require_constant_initialization =
        gnu_flags.has(GnuFlag::RequireConstantInitialization);
    /* (its subjects are clang's ErrorDiag list: on anything else, an
       automatic variable or no variable, it is an error) */
    if (require_constant_initialization &&
        (kind != Entity::Kind::Variable ||
         (at_block_scope() && !s.static_ && !s.extern_ && !s.c11_thread_local)))
        return ill_formed(declaration,
                          "require_constant_initialization only applies to "
                          "variables with static or thread storage duration",
                          "ext.gnu");
    if (require_constant_initialization &&
        (kind != Entity::Kind::Variable || m.qualified_namespace ||
         !(current_scope.namespace_scope() || function_state.active) ||
         (at_block_scope() && !s.static_ && !s.extern_ && !s.c11_thread_local)))
        return not_supported_because(
            declaration, "ext.gnu",
            "require_constant_initialization on this declaration");
    /* [dcl.constinit]/1: "The constinit specifier shall be applied only
       to a declaration of a variable with static or thread storage
       duration." */
    if (s.constinit_ &&
        (kind != Entity::Kind::Variable ||
         (at_block_scope() && !s.static_ && !s.extern_ && !s.c11_thread_local)))
        return ill_formed(declaration,
                          "the constinit specifier shall be applied only to "
                          "a declaration of a variable with static or "
                          "thread storage duration",
                          "dcl.constinit");
    /* [dcl.constexpr]/2: consteval only on a function */
    if (s.consteval_ && kind != Entity::Kind::Function)
        return ill_formed(declaration,
                          "the consteval specifier shall be applied only to "
                          "the declaration of a function or function "
                          "template",
                          "dcl.constexpr");
    /* [depr.static.constexpr]/1: the member, inline and initialized in its
       class, redeclared without an initializer outside it (in a template's
       member definition too) is not initialized again */
    bool redundant =
        !m.qualifier.is_global() && !initialized && !variable_instantiating &&
        tokens.files.behavior.edition >= StandardEdition::Cplusplus17 &&
        constexpr_member_redeclaration(m);
    /* (a definition whose member has its initializer from the class) */
    bool initialized_in_class =
        !initialized &&
        (constexpr_member_redeclaration(m) || member_initialized_in_class(m));
    if (redundant && s.constexpr_)
        type = add_cv(type, cv_const);
    if (s.constexpr_ && kind == Entity::Kind::Variable && !redundant) {
        /* [dcl.constexpr]/10: "A constexpr specifier used in an object
           declaration declares the object as const.  Such an object shall
           have literal type and shall be initialized." */
        QualifiedType element = type;
        while (type_table[element.unqualified()].kind == Type::Kind::Array ||
               type_table[element.unqualified()].kind == Type::Kind::Atomic)
            element = type_table[element.unqualified()].operand;
        const struct Type record = type_table[element.unqualified()];
        if (record.kind == Type::Kind::ClassType &&
            literal_type(element) == Constness::NotConstant)
            return ill_formed_at_token(m.id,
                                       "a constexpr object shall have "
                                       "literal type",
                                       "dcl.constexpr");
        if (record.kind == Type::Kind::None)
            return not_supported_because(declaration, "basic.types",
                                         "an object whose type is unknown");
        /* an object of class type default-initialized: its default
           constructor ([dcl.init]/7.1), which the evaluator does not run
           here yet, except a trivial one of a class without non-static
           data members, which leaves nothing to evaluate
           ([dcl.init]/7.1) */
        /* [depr.static.constexpr]/1: a member's redundant redeclaration
           initializes nothing, whatever its type */
        bool undefined = !initialized && !initialized_in_class;
        if (undefined && record.kind == Type::Kind::ClassType) {
            const Entity &c = entity_table[record.entity];
            /* a class with a default constructor that does something is
               default-initialized below, and its evaluation must be a
               constant ([dcl.constexpr]/10) */
            bool by_constructor = class_of(element).has_constructors() &&
                                  !class_of(element).constructs_nothing();
            /* [dcl.constexpr]/10: "In any constexpr variable declaration,
               the full-expression of the initialization shall be a
               constant expression": the default-initialization of a class
               with no user-provided constructor leaves a member without a
               default member initializer indeterminate
               ([dcl.init]/7.2, [expr.const]/5.8), so none is
               const-default-constructible ([dcl.init]/7) */
            if (!by_constructor &&
                !entity_table[record.entity].details().dynamic &&
                !class_of(element).has_constructors() && c.member_count &&
                !const_default_constructible(class_of(element)))
                return ill_formed_at_token(m.id,
                                           "a constexpr object shall be "
                                           "initialized: its default "
                                           "initialization leaves a member "
                                           "indeterminate",
                                           "dcl.constexpr");
            if (!by_constructor &&
                (entity_table[record.entity].details().dynamic ||
                 c.member_count ||
                 (class_of(element).has_constructors() &&
                  !class_of(element).constructs_nothing())))
                return not_supported_because(
                    declaration, "dcl.init",
                    "default-initialization of this class object");
        } else if (undefined)
            return ill_formed_at_token(m.id,
                                       "a constexpr object shall be "
                                       "initialized",
                                       "dcl.constexpr");
        type = add_cv(type, cv_const);
    }
    if (initialized && kind != Entity::Kind::Variable)
        /* an initializer for a typedef-name or a function: a rule not found
           yet */
        return not_supported_because(
            declaration, "dcl.init",
            "an initializer on a typedef-name or function");
    {
        /* a reference to an array of unknown bound: [ext.clang] clang gives it
           the bound of the braced-init-list it is bound to */
        const struct Type &referred = type_table[type.unqualified()];
        if (initialized &&
            (referred.kind == Type::Kind::LvalueReference ||
             referred.kind == Type::Kind::RvalueReference) &&
            type_table[referred.operand.unqualified()].kind ==
                Type::Kind::Array &&
            !type_table[referred.operand.unqualified()].bound_known)
            return not_supported_because(
                declaration, "dcl.init.ref",
                "a reference to an array of unknown bound");
    }
    Optional<sema::Declared> declared_entity;
    if (redundant) {
        /* [depr.static.constexpr]/1: the member, inline and defined in its
           class, redeclared without an initializer: no second definition */
        declared_entity = declared_or_none(
            entity_table.find(m.qualifier, tokens.identifier(m.id)));
        entity_table.add_declaration(index_of(declared_entity), declaration);
        /* (a class specialization's member is instantiated where it is
           used, [temp.inst]/1; another is defined here) */
        if (!entity_table[m.qualifier].instantiation)
            weak_static_members.append(variable_of(index_of(declared_entity)));
        /* (lowered from here: clang defines it, internal in an unnamed
           namespace, whether it is used or not) */
        if (!entity_table[m.qualifier].instantiation)
            declare_name(declaration, declared_entity.value(), m.id, type,
                         declarations_claimable);
        current_scope = m.qualifier;
    } else if (!m.qualifier.is_global() &&
               (instantiating || variable_instantiating)) {
        bool var_inst = variable_instantiating != 0;
        if (var_inst)
            r = declare(declaration, m.id, kind, type, s, m.exceptions,
                        definition, initialized, declared_entity);
        else
            r = declare_specialization(declaration, m.id, type, s, m.exceptions,
                                       declared_entity);
        if (r == AnalysisResult::WellFormed && !var_inst)
            current_scope = m.qualifier;
    } else if (!m.qualifier.is_global()) {
        r = static_member_definition(declaration, m.id, m.qualifier.to_class(),
                                     type, s, definition, declared_entity);
        if (r == AnalysisResult::WellFormed)
            current_scope = m.qualifier;
        if (r == AnalysisResult::WellFormed && s.constexpr_ && !s.inline_ &&
            kind == Entity::Kind::Variable &&
            tokens.files.behavior.edition >= StandardEdition::Cplusplus17)
            weak_static_members.append(variable_of(index_of(declared_entity)));
    } else {
        qualified_declarator = m.qualified_namespace;
        qualified_scope = m.namespace_qualifier;
        declarator_flags = m.gnu_flags;
        declarator_constinit = require_constant_initialization;
        r = declare(declaration, m.id, kind, type, s, m.exceptions, definition,
                    initialized, declared_entity);
        declarator_flags = {};
        declarator_constinit = false;
        qualified_declarator = false;
        if (r == AnalysisResult::WellFormed && m.qualified_namespace)
            current_scope = declaring_scope(index_of(declared_entity));
        /* (a function template specialization's definition: its default
           arguments are those instantiate gave it, [temp.inst]/12) */
        if (r == AnalysisResult::WellFormed &&
            !(kind == Entity::Kind::Function &&
              entity_table[declared_entity].instantiation)) {
            r = default_arguments(declaration, declared_entity.value(), kind);
            if (r != AnalysisResult::WellFormed &&
                kind == Entity::Kind::Function && declared_entity) {
                entity_table[declared_entity].unknown_defaults = true;
                if (r == AnalysisResult::IllFormed)
                    entity_table[declared_entity].defaults_in_error = true;
            }
        }
        if (r == AnalysisResult::WellFormed && m.operator_function &&
            kind == Entity::Kind::Function) {
            entity_table[declared_entity].operator_function = true;
            entity_table.set(entity_table[declared_entity],
                             &EntityDetails::implemented, m.implemented);
            entity_table.set(entity_table[declared_entity],
                             &EntityDetails::allocation, m.allocation);
            r = operator_function_declaration(
                declaration, function_of(index_of(declared_entity)));
        }
        if (r == AnalysisResult::WellFormed && m.literal_operator)
            r = literal_operator_declaration(
                declaration,
                function_or_variable_of(index_of(declared_entity)));
    }
    last_declared = declared_entity;
    /* what declare made of the declarator: from here on a function or a
       variable, or neither (a typedef-name, a refused declaration) */
    const Optional<sema::Function> function =
        as_function(index_of(declared_entity));
    const Optional<sema::Variable> variable =
        as_variable(index_of(declared_entity));
    /* a read of the variable whose value stays unknown (its initializer
       evaluated to unknown, or the declaration is refused after this) is
       refused for this declaration: the evaluator names it
       (entity::holder) */
    if (r == AnalysisResult::WellFormed && variable && initialized)
        entity_table[variable.value()].holder = declaration;
    if (r == AnalysisResult::WellFormed && variable && initialized)
        entity_table[variable.value()].initializer_declared = true;
    if (r == AnalysisResult::WellFormed && kind == Entity::Kind::Variable &&
        (s.constinit_ || require_constant_initialization)) {
        /* [dcl.constinit]/1: "If the specifier is applied to any
           declaration of a variable, it shall be applied to the
           initializing declaration": one added to a later declaration is
           clang's "added after initialization" when the variable was
           defined before, not analysed */
        Entity &x = entity_table[declared_entity];
        /* (a static data member initialized in its class: clang's "added
           after initialization") */
        /* (clang's attribute there is a warning, -Wrequire-constant-
           initialization's "added after initialization": the variable's
           initialization was checked without it) */
        if (!m.qualifier.is_global() && !initialized && !x.constinit_ &&
            x.definition && !s.constinit_)
            return AnalysisResult::WellFormed;
        if (!m.qualifier.is_global() && !initialized && !x.constinit_ &&
            x.definition)
            return ill_formed(declaration,
                              "the constinit specifier shall be applied to "
                              "the initializing declaration",
                              "dcl.constinit");
        /* (an extern redeclaration after the definition: the same, the
           attribute clang's warning and constinit its error, "added after
           initialization of variable") */
        if (s.extern_ && !initialized && x.defined && !x.constinit_ &&
            !s.constinit_)
            return AnalysisResult::WellFormed;
        if (s.extern_ && !initialized && x.defined && !x.constinit_)
            return ill_formed(declaration,
                              "the constinit specifier shall be applied to "
                              "the initializing declaration",
                              "dcl.constinit");
        x.constinit_ = true;
    }
    if (r == AnalysisResult::WellFormed && placeholder &&
        kind == Entity::Kind::Function)
        entity_table[function.value()].placeholder_return = true;
    if (r == AnalysisResult::WellFormed)
        set_typedef_alignment(declared_entity.value(), typedef_alignment);
    if (r == AnalysisResult::WellFormed && g.gnu_priority && !s.typedef_ &&
        !(gnu_flags & (GnuFlag::Constructor | GnuFlag::Destructor))) {
        /* [ext:gnu_attributes] init_priority(N): "the order of dynamic
           initialization of namespace-scope objects" (GCC, Attribute
           Syntax); on a static data member or a local variable not
           analysed */
        Entity &x = entity_table[declared_entity];
        if (x.kind == Entity::Kind::Function)
            return ill_formed(declaration,
                              "init_priority applies only to variables",
                              "ext.gnu");
        /* [impl.clang] (a static data member defined at namespace scope is a file-scope
           definition, as clang takes it) */
        const bool at_file_scope =
            is_namespace(declared_or_none(x.enclosing)) ||
            (is_class_entity(x.enclosing) && !m.qualifier.is_global());
        if (x.kind != Entity::Kind::Variable || x.automatic || !at_file_scope ||
            !element_class(x.type))
            /* (clang: "can only use 'init_priority' attribute on
               file-scope definitions of objects of class type") */
            return ill_formed(declaration,
                              "init_priority applies only to file-scope "
                              "definitions of objects of class type",
                              "ext.gnu");
        entity_table.set(x, &EntityDetails::gnu_priority, g.gnu_priority);
    }
    if (r == AnalysisResult::WellFormed && pass_object_size_seen && function)
        entity_table[function.value()].gnu_flags |= GnuFlag::PassObjectSize;
    pass_object_size_seen = false;
    if (r == AnalysisResult::WellFormed && !s.typedef_ &&
        (aligned || gnu_flags || object_alignment)) {
        Entity &x = entity_table[declared_entity];
        /* GCC: "The section attribute specifies that a function lives in
           a particular section"; on a variable of automatic storage
           duration it is an error (clang: "'section' attribute only
           applies to functions, global variables ...") */
        /* [ext:gnu_attributes] weakref: clang's "weakref declaration of
           'X' must also have an alias attribute", "declaration of 'X' must
           be in a global context", "weakref declaration must have internal
           linkage"; alias alone defines an alias symbol, which code
           generation does not make */
        if (gnu_flags.has(GnuFlag::WeakRef) && !gnu_flags.has(GnuFlag::Alias))
            return ill_formed(declaration,
                              "a weakref declaration shall also have an "
                              "alias attribute",
                              "ext.gnu");
        if (gnu_flags.has(GnuFlag::WeakRef) &&
            (x.automatic || !is_namespace(declared_or_none(x.enclosing))))
            return ill_formed(declaration,
                              "a weakref declaration shall be in a global "
                              "context",
                              "ext.gnu");
        if (gnu_flags.has(GnuFlag::WeakRef) &&
            x.linkage_of_name != Entity::Linkage::Internal)
            return ill_formed(declaration,
                              "a weakref declaration shall have internal "
                              "linkage",
                              "ext.gnu");
        if (gnu_flags.has(GnuFlag::Alias) && !gnu_flags.has(GnuFlag::WeakRef))
            return not_supported_because(declaration, "ext.gnu",
                                         "an alias attribute");
        if (gnu_flags.has(GnuFlag::Section) && x.automatic)
            return not_supported_because(
                declaration, "ext.gnu",
                "a section attribute on an automatic variable");
        /* [ext:gnu_attributes] a weak symbol is one other units may
           replace: an entity of internal linkage cannot be weak (clang:
           "weak declaration cannot have internal linkage"; an object of
           an unnamed class is [impl.clang] not internal to it) */
        if (gnu_flags.has(GnuFlag::Weak) && !x.automatic &&
            (x.kind == Entity::Kind::Variable ||
             x.kind == Entity::Kind::Function) &&
            x.linkage_of_name == Entity::Linkage::Internal &&
            !unnamed_class_object(x.type))
            return ill_formed(declaration,
                              "a weak declaration cannot have internal "
                              "linkage",
                              "ext.gnu");
        if ((gnu_flags & (GnuFlag::AbiTag | GnuFlag::HiddenVisibility |
                          GnuFlag::ProtectedVisibility)) &&
            (x.automatic ||
             (x.abi_tag && g.abi_tag && !same_abi_tag(x.abi_tag, g.abi_tag)) ||
             (!m.qualifier.is_global() && g.abi_tag && !x.abi_tag)))
            /* a local's, a second tag, or a tag the member's declaration
               lacks (clang: it must precede the definition) */
            return not_supported_because(
                declaration, "ext.gnu",
                "an abi_tag or visibility attribute on this declaration");
        /* "constructor" and "destructor" apply to a function, "cleanup" to
           a variable of automatic storage duration whose type needs no
           destruction of its own (the function runs, then C++'s
           destructor: not analysed) and whose cleanup function takes one
           parameter, a pointer */
        if ((gnu_flags & (GnuFlag::Constructor | GnuFlag::Destructor)) &&
            (x.kind != Entity::Kind::Function ||
             (gnu_flags.has(GnuFlag::Constructor) &&
              gnu_flags.has(GnuFlag::Destructor))))
            return not_supported_because(declaration, "ext.gnu",
                                         "a constructor or destructor "
                                         "attribute not alone on a function");
        if (gnu_flags.has(GnuFlag::Cleanup)) {
            Optional<sema::Class> k = element_class(x.type);
            if (!x.automatic_variable() || (k && !k->trivial()) ||
                !gnu_cleanup_takes_pointer(g.gnu_cleanup.value()))
                return not_supported_because(
                    declaration, "ext.gnu",
                    "a cleanup attribute on this variable or function");
            entity_table.set(x, &EntityDetails::gnu_cleanup,
                             index_of(g.gnu_cleanup));
            /* [basic.def.odr]: leaving the scope calls it (a header's
               inline function is analysed only when used) */
            mark_needed(function_or_variable_of(index_of(g.gnu_cleanup)));
        }
        set_gnu_attributes(function_or_variable_of(index_of(declared_entity)),
                           g, gnu_flags);
        if (object_alignment > x.details().alignment) {
            if (!x.details().alignment)
                entity_table.set(x, &EntityDetails::alignment_of_typedef, true);
            entity_table.set(x, &EntityDetails::alignment, object_alignment);
        }
        if (gnu_flags.has(GnuFlag::DiagnoseIf))
            diagnose_if_declared(declaration,
                                 function_of(index_of(declared_entity)));
    }
    /* [ext:clang_c11_thread_local] _Thread_local: a variable of thread
       storage duration; clang: "'_Thread_local' variables must have global
       storage" (at block scope, static too) */
    /* [ext:microsoft_declspec] __declspec(thread) beside a keyword that
       gives thread storage duration (clang: "already has a thread-local
       storage specifier"); on anything but a variable it is ignored
       (clang's -Wignored-attributes) */
    bool ms_thread = s.gnu_flags.has(GnuFlag::MsThread);
    if (r == AnalysisResult::WellFormed && ms_thread && s.thread_keyword)
        return ill_formed(declaration,
                          "a variable has one thread storage specifier: "
                          "__declspec(thread) beside _Thread_local, __thread "
                          "or thread_local",
                          "ext.gnu");
    bool ms_thread_ignored = ms_thread && !s.thread_keyword && !variable;
    if (r == AnalysisResult::WellFormed && s.c11_thread_local &&
        !ms_thread_ignored) {
        Entity &x = entity_table[declared_entity];
        if (x.kind != Entity::Kind::Variable)
            return ill_formed(declaration,
                              "_Thread_local applies only to a variable",
                              "ext.clang");
        if (!s.cxx_thread_local && !s.static_ && !s.extern_ &&
            m.qualifier.is_global() && at_block_scope())
            return ill_formed(declaration,
                              "a _Thread_local variable at block scope is "
                              "declared static",
                              "ext.clang");
        /* (an earlier declaration without it) */
        if (!x.c11_thread_local && !specialization_declares_member &&
            !variable_instantiating &&
            (!m.qualifier.is_global() ||
             x.first_declaration != x.last_declaration))
            return thread_local_mismatch(declaration);
        x.c11_thread_local = true;
        thread_locals_declared = true;
        x.cxx_thread_local |= s.cxx_thread_local;
    }
    if (r == AnalysisResult::WellFormed && !s.c11_thread_local && variable &&
        entity_table[variable.value()].c11_thread_local &&
        !specialization_declares_member && !variable_instantiating)
        return thread_local_mismatch(declaration);
    /* C++03 [dcl.stc]/2: auto only on a variable of block scope */
    if (r == AnalysisResult::WellFormed && s.auto_storage && function)
        return ill_formed(declaration, "auto applies only to variables",
                          "dcl.stc");
    /* [dcl.stc]: register only on a variable of block scope.
       [ext:gnu_asm_labels] GNU's local register variables name a machine
       register, which an asm operand of the variable is in (GCC manual
       6.48.5.2); a global one has no rules */
    bool register_variable = false;
    if (r == AnalysisResult::WellFormed && s.register_) {
        if (m.asm_label && at_block_scope() && variable &&
            entity_table[variable.value()].automatic_variable()) {
            OwnedBuffer spelled;
            tokens.spelling(m.asm_label, spelled.get());
            int number = gnu_register_unknown;
            if (spelled.size() >= 2 && spelled.data()[0] == '"')
                number = gnu_register_variable_number(
                    x86_64_target(), spelled.data() + 1, spelled.size() - 2);
            if (number == gnu_register_foreign)
                return ill_formed_at_token(
                    m.asm_label, "unknown register name in asm", "ext.gnu");
            if (number == gnu_register_unknown)
                return not_supported_because(
                    declaration, "ext.gnu",
                    "a register variable in a register this front end does "
                    "not know");
            entity_table.set(entity_table[declared_entity],
                             &EntityDetails::asm_label, m.asm_label);
            register_variable = true;
        }
        if (m.asm_label && !register_variable)
            return not_supported_because(declaration, "ext.gnu",
                                         "a register variable in a register");
        if (!at_block_scope() || !variable)
            return ill_formed(declaration,
                              "register applies only to variables of block "
                              "scope and function parameters",
                              "dcl.stc");
    }
    /* [ext:gnu_asm_labels] the symbol of a function or variable with
       static storage duration; a later declaration may leave it out, a
       different one is clang's error */
    if (r == AnalysisResult::WellFormed && m.asm_label && !register_variable) {
        Entity &x = entity_table[declared_entity];
        if (s.typedef_ || x.automatic || !m.qualifier.is_global() ||
            m.qualified_namespace ||
            (x.kind != Entity::Kind::Function &&
             x.kind != Entity::Kind::Variable))
            return not_supported_because(declaration, "ext.gnu",
                                         "an asm label on this declaration");
        if (x.details().asm_label &&
            !same_token_spelling(x.details().asm_label, m.asm_label))
            return not_supported_because(
                declaration, "ext.gnu",
                "a redeclaration with a different asm label");
        entity_table.set(x, &EntityDetails::asm_label, m.asm_label);
    }
    /* [dcl.array]/8: the bound of an earlier declaration (declare took it)
       is the one the initializer fills */
    if (r == AnalysisResult::WellFormed && kind == Entity::Kind::Variable &&
        type_table[type.unqualified()].kind == Type::Kind::Array &&
        !type_table[type.unqualified()].bound_known) {
        QualifiedType known = entity_table[declared_entity].type;
        const struct Type &k = type_table[known.unqualified()];
        if (k.kind == Type::Kind::Array && k.bound_known)
            type = known;
    }
    /* [dcl.link]/1: "All functions and variables whose names have external
       linkage ... have a language linkage"; /5: the linkage-specification's
       ([dcl.link]/6: a later declaration without one keeps it) */
    if (r == AnalysisResult::WellFormed && c_language && !at_block_scope() &&
        (kind == Entity::Kind::Function || kind == Entity::Kind::Variable) &&
        !(kind == Entity::Kind::Function &&
          s.gnu_flags.has(GnuFlag::Overloadable)) &&
        entity_table[declared_entity].linkage_of_name !=
            Entity::Linkage::Internal)
        entity_table.give_c_linkage(index_of(declared_entity));
    /* [impl.clang] no_destroy: only for a variable of static or thread
       storage duration, whose destructor is then not odr-used */
    const bool no_destroy = gnu_flags.has(GnuFlag::NoDestroy);
    /* (a redeclaration keeps what an earlier one gave the entity) */
    const bool destructor_unused =
        no_destroy ||
        (kind == Entity::Kind::Variable &&
         entity_table[declared_entity].gnu_flags.has(GnuFlag::NoDestroy));
    if (r == AnalysisResult::WellFormed && no_destroy &&
        (kind != Entity::Kind::Variable ||
         entity_table[declared_entity].automatic))
        return ill_formed(declaration,
                          "no_destroy attribute can only be applied to a "
                          "variable with static or thread storage duration",
                          "ext.gnu");
    if (r == AnalysisResult::WellFormed && kind == Entity::Kind::Variable &&
        entity_table[declared_entity].defined && !destructor_unused)
        require_destructor_definition(type);
    /* [ext:clang_vla] a variable length array is an automatic variable's */
    if (r == AnalysisResult::WellFormed && kind == Entity::Kind::Variable &&
        variable_length_array(type) && !entity_table[declared_entity].automatic)
        return not_supported_because(
            declaration, "dcl.array",
            "a variable length array that is not automatic");
    /* the declaration statement's variables (statement), and a typedef
       whose variable length array bound is evaluated there */
    if (r == AnalysisResult::WellFormed && function_state.active &&
        (kind == Entity::Kind::Variable ||
         (kind == Entity::Kind::TypedefName && has_variable_bound(type))) &&
        declared_in_scope == current_scope &&
        !is_namespace(
            declared_or_none(entity_table[declared_entity].enclosing)))
        block_variables.append(declared_entity.value());
    /* [class.dtor]/16, [dcl.fct.def.delete]/2: "the destructor is
       potentially invoked" for an object defined here: a deleted one is
       ill-formed (as clang) [impl.clang] */
    if (r == AnalysisResult::WellFormed && kind == Entity::Kind::Variable &&
        entity_table[declared_entity].defined && !s.extern_ &&
        !destructor_unused && !entity_table[declared_entity].nonstatic_member) {
        Optional<sema::Class> record = element_class(element_type(type));
        if (record && record->declared() && destructor_deleted(record.value()))
            return ill_formed(declaration,
                              "a program that refers to a deleted function "
                              "implicitly or explicitly is ill-formed: the "
                              "destructor of the object is deleted",
                              "class.dtor");
        /* [class.access]/1: a private or protected one is named from
           here, by the declaration's context */
        if (record && record->declared() &&
            destructor_inaccessible(record.value())) {
            VTRY(denied,
                 access_error(declaration,
                              "the destructor of the object is potentially "
                              "invoked and it is private or protected",
                              "class.access"));
        }
    }
    bool default_constructed = false;
    if (r == AnalysisResult::WellFormed && !initialized &&
        !initialized_in_class && kind == Entity::Kind::Variable &&
        entity_table[declared_entity].defined && !s.extern_) {
        VTRY(r2, default_initialize_variable(
                     declaration, variable_of(index_of(declared_entity)), type,
                     s.constexpr_, default_constructed));
        /* (a constexpr object of a class whose default constructor is
           trivial: no value, nothing to construct) */
        if (s.constexpr_ && !default_constructed)
            entity_table[declared_entity].constexpr_ = true;
    }
    if (r == AnalysisResult::WellFormed && !initialized &&
        entity_table[declared_entity].automatic && function_state.active &&
        !tokens.files.behavior.has(LanguageFeature::RvalueReferences)) {
        /* C++03's [stmt.dcl]/3: "unless the variable has POD type and is
           declared without an initializer" (one default constructed is
           recorded below) */
        Optional<sema::Class> k =
            element_class(entity_table[declared_entity].type);
        bool pod = true;
        if (k && k->declared() && !default_constructed &&
            !class_property_trait(
                static_cast<int>(UnaryTraitKind::IsPod),
                QualifiedType::make(entity_table[k.value()].type.unqualified(),
                                    cv_none),
                pod))
            return not_supported_because(
                declaration, "stmt.dcl",
                "a class variable before C++11 whose POD-ness is not known");
        if (!pod && function_state.active) {
            JumpPoint point;
            point.scope = current_scope;
            point.at = m.id;
            function_state.initialized.append(point);
        }
    }
    /* [ext:gnu_labels_as_values] a computed goto shall not leave the scope
       of a variable with a non-trivial destructor (clang's "jump exits
       scope of variable with non-trivial destructor") */
    if (r == AnalysisResult::WellFormed && function_state.active &&
        entity_table[declared_entity].automatic && default_constructed &&
        !tokens.files.behavior.microsoft_extensions &&
        !tokens.files.behavior.microsoft_compatibility) {
        /* [stmt.dcl]/3: a non-vacuous initialization is a declaration with
           initialization (Microsoft's modes make the jump past one a
           warning, which analysis does not tell apart) */
        JumpPoint point;
        point.scope = current_scope;
        point.at = m.id;
        function_state.initialized.append(point);
    }
    /* [ext:clang_vla] clang: "jump bypasses initialization of variable
       length array", initialized or not, or of a variably modified type's
       variable or typedef */
    if (r == AnalysisResult::WellFormed && has_variable_bound(type) &&
        (entity_table[declared_entity].automatic ||
         entity_table[declared_entity].kind == Entity::Kind::TypedefName) &&
        function_state.active) {
        JumpPoint point;
        point.scope = current_scope;
        point.at = m.id;
        function_state.initialized.append(point);
    }
    if (r == AnalysisResult::WellFormed && function_state.active &&
        entity_table[declared_entity].automatic) {
        Optional<sema::Class> k =
            element_class(entity_table[declared_entity].type);
        if (k && k->declared() &&
            entity_table[k.value()].details().destructor) {
            JumpPoint point;
            point.scope = current_scope;
            point.at = m.id;
            function_state.destroyed.append(point);
        }
    }
    if (r != AnalysisResult::WellFormed || !initialized)
        return r;
    /* [stmt.dcl]/3: a local variable with automatic storage duration and an
       initializer, which a jump shall not bypass */
    if (entity_table[declared_entity].automatic && function_state.active) {
        JumpPoint point;
        point.scope = current_scope;
        point.at = m.id;
        function_state.initialized.append(point);
    }
    /* until the initializer is analysed (and if it is unsupported) the
       value of a variable that may be usable in constant expressions is
       unknown */
    {
        Qualifiers cv = cv_of(type_table, type);
        if (s.constexpr_ ||
            (cv.has(cv_const) && !cv.has(cv_volatile) && is_integral(type)))
            entity_table[declared_entity].usable = Constness::Unknown;
    }
    InitializedValue value;
    value.evaluation = Constness::Unknown;
    value.value = 0;
    QualifiedType before = type;
    {
        const struct Type t = type_table[type.unqualified()];
        entity_table[declared_entity].bound_unknown =
            t.kind == Type::Kind::Array && !t.bound_known;
    }
    uint32_t calls_before = constexpr_calls;
    /* [dcl.constexpr]/10: a constexpr variable of scalar type at namespace
       or class scope is initialized by a constant expression, its value
       folded below (or the declaration is ill-formed): its temporaries live
       only in the constant evaluation, as a static_assert's */
    unsigned constant_scalar = 0;
    if (s.constexpr_ && !entity_table[declared_entity].automatic &&
        !function_state.active &&
        (is_arithmetic(type) ||
         type_table[type.unqualified()].kind == Type::Kind::Enumeration))
        constant_scalar = 1;
    ScopedValue<unsigned> constant_initializer(constant_only,
                                               constant_only + constant_scalar);
    unsigned temporaries_before = constant_only_temporaries;
    if (supplied) {
        /* an initializer analysis made, "= E" ([stmt.ranged]/1) */
        ExpressionMeaning given = supplied.value();
        ScopedValue<Optional<sema::Variable>> deducing(
            deducing_variable, as_variable(index_of(declared_entity)));
        if (placeholder)
            r = deduced_initialization(
                declaration, given, false, InitForm::Copy,
                variable_of(index_of(declared_entity)), type, value);
        else
            r = initialize_with(declaration, given, type, InitForm::Copy)
                    .into(value);
    } else if (placeholder) {
        ScopedValue<Optional<sema::Variable>> deducing(
            deducing_variable, as_variable(index_of(declared_entity)));
        r = deduced_initializer(init, variable_of(index_of(declared_entity)),
                                type, value);
    }
    if (!placeholder && !supplied) {
        /* (a constexpr reference to a static temporary: the evaluator has
           no rule for it) */
        ScopedValue<Optional<sema::Variable>> initializing(
            initializing_variable, as_variable(index_of(declared_entity)));
        declared_initializer = !s.constexpr_;
        r = initializer(init, type, value);
        declared_initializer = false;
    }
    if (declared_entity && r == AnalysisResult::IllFormed)
        entity_table[declared_entity].initializer_in_error = true;
    if (r != AnalysisResult::WellFormed)
        return r;
    if (kind == Entity::Kind::Variable && m.exceptions.written) {
        /* a pointer to function's own exception specification, before
           C++17 not part of its type ([except.spec]/5 of C++14) */
        entity_table[declared_entity].exceptions = m.exceptions;
        VTRY(superset, pointer_exceptions_superset(declaration, m.exceptions,
                                                   value.node));
    }
    entity_table[declared_entity].bound_unknown = false;
    if (!(before == type)) {
        /* [dcl.array]/7: an array of unknown bound completed by its
           initializer, whether or not what follows is analysed */
        entity_table[declared_entity].type = type;
        /* (not the last name: a lambda in the initializer declared its own) */
        for (size_t k = declared_names.size(); k-- > 0;)
            if (declared_names[k].entity == declared_entity) {
                declared_names[k].type = type;
                break;
            }
    }
    /* [stmt.ranged]/1: "= *begin" reads the variable begin, which is not
       usable in constant expressions ([expr.const]) */
    if (supplied && !s.constexpr_)
        value.evaluation = Constness::NotConstant;
    /* [expr.const]/5.16 allows the modification of an object "whose
       lifetime began within the evaluation of E" (a temporary bound to a
       member of the object being initialized), which the analysis takes
       for one that is not a constant expression: the evaluator decides
       for an object of class type */
    if (s.constexpr_ && value.node &&
        value.evaluation == Constness::NotConstant) {
        QualifiedType element = type;
        while (type_table[element.unqualified()].kind == Type::Kind::Array ||
               type_table[element.unqualified()].kind == Type::Kind::Atomic)
            element = type_table[element.unqualified()].operand;
        if (type_table[element.unqualified()].kind == Type::Kind::ClassType)
            value.evaluation = Constness::Unknown;
    }
    /* [basic.start.static]/2: "Constant initialization is performed if a
       variable or temporary object with static or thread storage duration
       is constant-initialized": whether an initializer that invokes a
       constexpr function is one is the evaluator's; its value becomes the
       initializer, which lowering emits as data */
    if ((s.constexpr_ || s.constinit_ || declarator_constinit ||
         entity_table[declared_entity].constinit_) &&
        value.evaluation == Constness::Unknown &&
        (type_table[type.unqualified()].kind == Type::Kind::LvalueReference ||
         type_table[type.unqualified()].kind == Type::Kind::RvalueReference) &&
        value.node) {
        value.evaluation = evaluate_reference_binding(
            value.node, entity_table[declared_entity].automatic,
            variable_or_none(index_of(declared_entity)));
        /* (bound through a comma: the object the evaluation found, as
           data, which lowering emits for the binding) */
        SemanticIndex bound = semantics[value.node]
                                  .as<SemanticNode::Kind::BindReference>()
                                  .operand();
        if (value.evaluation == Constness::Constant &&
            semantics[value.node].kind == SemanticNode::Kind::BindReference &&
            bound && semantics[bound].kind == SemanticNode::Kind::Comma &&
            !entity_table[declared_entity].automatic) {
            SemanticIndex data = {};
            if (evaluate_variable(
                    type, value.node, semantics[value.node].at, data,
                    variable_or_none(index_of(declared_entity))) ==
                    Constness::Constant &&
                data)
                value.node = data;
        }
    }
    /* [expr.const]/3: a const integral local may be usable in constant
       expressions, which decides whether a lambda that names it captures
       it: evaluated, not refused if the evaluator cannot tell (it is then
       unknown, as before) */
    if (entity_table[declared_entity].automatic && !s.constexpr_ &&
        value.node && value.evaluation == Constness::Unknown &&
        entity_table[declared_entity].usable == Constness::Unknown) {
        ConstantValue v;
        Constness c = evaluate_value(value.node, v);
        if (c == Constness::NotConstant) {
            value.evaluation = c;
        } else if (c == Constness::Constant) {
            ExpressionMeaning folded;
            folded.type = semantics[value.node].type;
            folded.category = ValueCategory::Prvalue;
            evaluated_meaning(folded, v);
            value.node = expression_node(SemanticNode::Kind::Constant, folded,
                                         semantics[value.node].at);
            value.evaluation = Constness::Constant;
            value.value = folded.value;
        }
    }
    /* [dcl.constinit]/2: a constinit variable's initialization is checked
       as a constexpr variable's is */
    bool constinit_here = s.constinit_ || declarator_constinit ||
                          entity_table[declared_entity].constinit_;
    /* [ext:gnu_vector_size] (a vector's list, cast or operator is analysed
       as not constant: the evaluator says) */
    bool vector_constexpr =
        s.constexpr_ && is_vector_kind(type_table[type.unqualified()].kind) &&
        value.evaluation == Constness::NotConstant;
    if (((s.constexpr_ || constinit_here ||
          (!entity_table[declared_entity].automatic &&
           constexpr_calls != calls_before)) &&
         value.evaluation == Constness::Unknown) ||
        vector_constexpr) {
        /* an initializer with no tree (a list of a class's members, ...)
           the evaluator cannot run */
        QualifiedType element = type;
        while (type_table[element.unqualified()].kind == Type::Kind::Array ||
               type_table[element.unqualified()].kind == Type::Kind::Atomic)
            element = type_table[element.unqualified()].operand;
        /* (an array: the evaluator runs its initialization element by
           element, whatever the element type) */
        bool of_class =
            type_table[element.unqualified()].kind == Type::Kind::ClassType ||
            type_table[element.unqualified()].kind == Type::Kind::Pointer ||
            type_table[element.unqualified()].kind ==
                Type::Kind::PointerToMember ||
            !(element == type);
        if (!value.node) {
            if (s.constexpr_)
                return not_supported_because(
                    declaration, expr_const_reason(),
                    "a constexpr variable with no initializer value");
        } else if (of_class ||
                   is_vector_kind(type_table[type.unqualified()].kind) ||
                   type_table[type.unqualified()].kind == Type::Kind::Complex) {
            /* an object of class type: the evaluator checks that its
               initialization is a constant expression, and lowering
               initializes it as written (a variable that is not constexpr
               is initialized dynamically, which gives the same value) */
            /* (a constinit variable of a class with no user-provided
               constructor in the initialization: a list, a value
               initialization or a defaulted default constructor; the
               evaluator is not asked of a constexpr constructor's
               uninitialized subobjects or union members, [dcl.constinit]/2) */
            bool defaulted_construction =
                semantics[value.node].kind == SemanticNode::Kind::Zero ||
                semantics[value.node].kind ==
                    SemanticNode::Kind::InitializerList ||
                (semantics[value.node].kind == SemanticNode::Kind::Construct &&
                 semantics[value.node].declared_b().entity().special ==
                     Entity::SpecialMember::Constructor &&
                 defaults_member(class_of(element),
                                 ImplicitMember::DefaultConstructor));
            /* (a constructor of the class's own: asked, but only a
               constant answer is taken, as the constexpr constructor may
               leave subobjects uninitialized, which constinit allows,
               [dcl.constinit]/2, [dcl.constexpr]/4) */
            bool own_construction =
                !defaulted_construction && !s.constexpr_ && constinit_here &&
                semantics[value.node].kind == SemanticNode::Kind::Construct;
            /* (or an address constant: a pointer to a function, an object
               or a string literal, [expr.const]/13) */
            bool address_constant =
                type_table[type.unqualified()].kind == Type::Kind::Pointer ||
                type_table[type.unqualified()].kind ==
                    Type::Kind::PointerToMember;
            if (own_construction) {
                SemanticIndex data = {};
                /* (data: the value as a tree, which lowering emits; none,
                   and the initialization stays dynamic, unproved) */
                if (evaluate_variable(
                        type, value.node, semantics[value.node].at, data,
                        variable_or_none(index_of(declared_entity))) ==
                        Constness::Constant &&
                    data) {
                    value.evaluation = Constness::Constant;
                    value.node = data;
                }
            } else if (!s.constexpr_ && !constinit_here) {
                /* [basic.start.static]/2: a variable a constexpr call
                   initializes (a pointer, a class object, an array) is
                   constant-initialized when the whole is a constant
                   expression: its value as data, else dynamic */
                SemanticIndex data = {};
                if (evaluate_variable(
                        type, value.node, semantics[value.node].at, data,
                        variable_or_none(index_of(declared_entity))) ==
                        Constness::Constant &&
                    data) {
                    value.evaluation = Constness::Constant;
                    value.node = data;
                }
            } else if (s.constexpr_ ||
                       (constinit_here &&
                        (defaulted_construction || address_constant))) {
                SemanticIndex data = {};
                Constness c = evaluate_variable(
                    type, value.node, semantics[value.node].at, data,
                    variable_or_none(index_of(declared_entity)));
                if (vector_constexpr) {
                    /* what the evaluator does not follow is left to the
                       check below */
                    if (c != Constness::Constant || !data)
                        c = Constness::NotConstant;
                    else
                        value.evaluation = Constness::Constant;
                }
                if (c == Constness::Constant && !s.constexpr_)
                    value.evaluation = Constness::Constant;
                if (c == Constness::Unknown) {
                    AnalysisResult refused =
                        not_supported(declaration, expr_const_reason());
                    evaluator_stop_detail();
                    return refused;
                }
                if (c == Constness::NotConstant)
                    value.evaluation = Constness::NotConstant;
                /* [basic.start.static]/2: constant initialization, its
                   value as data */
                if (data)
                    value.node = data;
            }
        } else if (s.constexpr_ &&
                   keep_wide_value(variable_of(index_of(declared_entity)),
                                   value.node)) {
            /* (a 128-bit value: the evaluator's, the initializer as
               written) */
        } else if (type_table[type.unqualified()].kind ==
                       Type::Kind::LvalueReference ||
                   type_table[type.unqualified()].kind ==
                       Type::Kind::RvalueReference) {
            /* [expr.const]/13: a reference bound to the result of a
               constexpr call or constant initializer that names an object of
               static storage duration is initialized statically, as data */
            SemanticIndex data = {};
            Constness c = evaluate_variable(
                type, value.node, semantics[value.node].at, data,
                variable_or_none(index_of(declared_entity)));
            if (!s.constexpr_ && !constinit_here) {
                if (c == Constness::Constant && data) {
                    value.evaluation = c;
                    value.node = data;
                }
            } else if (c == Constness::Unknown) {
                if (s.constexpr_) {
                    AnalysisResult refused =
                        not_supported(declaration, expr_const_reason());
                    evaluator_stop_detail();
                    return refused;
                }
            } else {
                value.evaluation = c;
                if (c == Constness::Constant && data)
                    value.node = data;
            }
        } else {
            ConstantValue v;
            bool constant = false;
            VTRY_SET(r,
                     evaluate_constant(declaration, value.node, v, constant));
            if (constant && v.kind == ConstantValue::Kind::LongDouble) {
                /* (a use of the variable is not folded; the evaluator's
                   readers have the value) */
                keep_long_double_value(variable_of(index_of(declared_entity)),
                                       v);
            } else if (constant) {
                ExpressionMeaning folded;
                folded.type = semantics[value.node].type;
                folded.category = ValueCategory::Prvalue;
                evaluated_meaning(folded, v);
                value.node = expression_node(SemanticNode::Kind::Constant,
                                             folded, semantics[value.node].at);
                value.evaluation = Constness::Constant;
                value.value = folded.value;
            } else if (s.constexpr_) {
                value.evaluation = Constness::NotConstant;
            }
        }
    }
    /* [expr.const]/2, /14: the initializer of a const variable of
       integral or enumeration type that analysis did not fold is
       manifestly constant-evaluated, the try at constant initialization
       (std::is_constant_evaluated() is true in it); a value is that, else
       the initialization is dynamic, [impl.clang] whose value clang still
       emits as data when it folds (is_constant_evaluated() false there) */
    const bool const_integral =
        cv_of(type_table, type) == cv_const &&
        (is_integral(type) ||
         type_table[type.unqualified()].kind == Type::Kind::Enumeration);
    /* ([basic.start.static]/2: and a floating variable of static storage
       duration, constant-initialized the same way) */
    const bool static_floating =
        !entity_table[declared_entity].automatic && is_floating(type);
    if (!s.constexpr_ && !constinit_here && value.node &&
        value.evaluation == Constness::Unknown &&
        (const_integral || static_floating)) {
        ConstantValue v;
        Constness c = evaluate_value(value.node, v, true);
        SemanticIndex written = value.node;
        if (c == Constness::NotConstant) {
            value.evaluation = Constness::NotConstant;
            entity_table[declared_entity].unusable_initializer =
                refuted_by_rule(written);
            if (function_state.active ||
                evaluate_value(written, v, false) != Constness::Constant)
                v = ConstantValue();
        }
        if ((c == Constness::Constant || c == Constness::NotConstant) &&
            (v.kind == ConstantValue::Kind::Integer ||
             (static_floating && v.kind == ConstantValue::Kind::Floating))) {
            ExpressionMeaning folded;
            folded.type = semantics[written].type;
            folded.category = ValueCategory::Prvalue;
            evaluated_meaning(folded, v);
            value.node = expression_node(SemanticNode::Kind::Constant, folded,
                                         semantics[written].at);
            if (c == Constness::Constant) {
                value.evaluation = Constness::Constant;
                value.value = folded.value;
            }
        }
    }
    if (!s.constexpr_ && !constinit_here)
        constant_construction(variable_of(index_of(declared_entity)), type,
                              value);
    /* (a value not folded, a 128-bit one, is lowered as written, with the
       temporaries constant_only let through; one the evaluator calls not
       constant may be an error of ours) */
    if (constant_only_temporaries != temporaries_before && value.node &&
        semantics[value.node].kind != SemanticNode::Kind::Constant)
        return not_supported_because(
            declaration, "class.temporary",
            "a constexpr initializer with temporaries that is not folded");
    const struct Type record = type_table[type.unqualified()];
    /* [basic.def]/5: "In the definition of an object, the type of that
       object shall not be an incomplete type" */
    if (record.kind == Type::Kind::Array && !record.bound_known)
        return ill_formed_at_token(m.id,
                                   "in the definition of an object, the type "
                                   "of that object shall not be an "
                                   "incomplete type",
                                   "basic.def");
    if (entity_table[declared_entity].constinit_ ||
        static_thread_local(variable_or_none(index_of(declared_entity)))) {
        VTRY(made,
             constant_initialized(declaration, type, value,
                                  variable_or_none(index_of(declared_entity))));
    }
    Entity &e = entity_table[declared_entity];
    e.definition = value.node;
    if (!function_state.active) {
        DefinitionRecord d2;
        d2.declaration = current_declaration;
        d2.entity = index_of(declared_entity);
        definitions.append(d2);
    }
    /* [dcl.constexpr]/10: "In any constexpr variable declaration, the
       full-expression of the initialization shall be a constant
       expression" */
    /* [basic.start.static]/2: constant initialization, the value as data */
    InitializedValue lanes_value;
    if (s.constexpr_ && value.evaluation == Constness::NotConstant &&
        splat_call_value(declaration, value.node, type, lanes_value)) {
        value.node = lanes_value.node;
        value.evaluation = Constness::Constant;
        entity_table[declared_entity].definition = value.node;
    }
    if (s.constexpr_ && value.evaluation == Constness::NotConstant) {
        /* [ext:gnu_vector_size] a vector computed by a function or by lane
           operators: the evaluator has no rules for it, so whether it is a
           constant is not known */
        QualifiedType lanes = type;
        lanes = element_type(lanes);
        if (is_vector_kind(type_table[lanes.unqualified()].kind) &&
            !evaluation_trace.not_constant_certain)
            return not_supported_because(declaration, "expr.const",
                                         "a computed constexpr vector");
    }
    /* [expr.const]/2: a const variable of integral or enumeration type
       whose initializer a rule of [expr.const]/5 makes no constant
       expression is not constant-initialized, so not usable (/3) */
    if (!s.constexpr_ && value.evaluation == Constness::NotConstant &&
        type.cv().has(cv_const) && value.node &&
        semantics[value.node].kind != SemanticNode::Kind::Constant &&
        (is_integral(type) ||
         type_table[type.unqualified()].kind == Type::Kind::Enumeration) &&
        refuted_by_rule(value.node))
        entity_table[declared_entity].unusable_initializer = true;
    if (s.constexpr_) {
        if (value.evaluation == Constness::NotConstant) {
            entity_table[declared_entity].usable = Constness::NotConstant;
            /* (only when the evaluator applies a rule of [expr.const]/5
               to it: a not constant the analysis folded without one may
               be an error of ours) */
            if (value.node && refuted_by_rule(value.node))
                entity_table[declared_entity].unusable_initializer = true;
        }
        if (value.evaluation == Constness::NotConstant &&
            !invalid_specialization_called)
            return ill_formed_at_token(m.id,
                                       "in any constexpr variable "
                                       "declaration, the full-expression of "
                                       "the initialization shall be a "
                                       "constant expression",
                                       "dcl.constexpr");
    }
    /* [expr.const]/3: "A variable is usable in constant expressions after
       its initializing declaration is encountered if it is a constexpr
       variable, or it is a constant-initialized variable of
       const-qualified integral or enumeration type." */
    Qualifiers cv = cv_of(type_table, type);
    bool integral_const =
        cv.has(cv_const) && !cv.has(cv_volatile) &&
        ((record.kind == Type::Kind::Fundamental && is_integral(type)) ||
         record.kind == Type::Kind::Enumeration);
    e.usable = Constness::NotConstant;
    /* [impl.clang] a weak variable's initializer "is not considered
       constant because it may be different at runtime" ([ext:gnu_attributes]
       weak): not usable in constant expressions */
    if (e.gnu_flags.has(GnuFlag::Weak))
        integral_const = false;
    if (s.constexpr_ || integral_const) {
        e.usable = value.evaluation;
        e.value = value.value;
        e.constexpr_ = s.constexpr_;
        /* (a constexpr one's too, whose initializer is still checked) */
        if (e.gnu_flags.has(GnuFlag::Weak) && e.usable == Constness::Constant)
            e.usable = Constness::NotConstant;
    }
    /* [expr.const]/3: a variable of reference type is potentially-constant
       too; bound to a variable of static storage duration, its
       initialization is a constant expression ([expr.const]/11: that
       object's address is a permitted result) */
    if ((record.kind == Type::Kind::LvalueReference ||
         record.kind == Type::Kind::RvalueReference) &&
        !e.gnu_flags.has(GnuFlag::Weak)) {
        SemanticIndex bound = value.node;
        if (bound && semantics[bound].kind == SemanticNode::Kind::BindReference)
            bound = semantics[bound]
                        .as<SemanticNode::Kind::BindReference>()
                        .operand();
        if (bound && semantics[bound].kind == SemanticNode::Kind::Entity) {
            sema::Declared referent = semantics[bound].declared_a();
            const Entity &r2 = entity_table[referent];
            if (r2.kind == Entity::Kind::Variable && !r2.automatic &&
                !r2.c11_thread_local &&
                type_table[r2.type.unqualified()].kind !=
                    Type::Kind::LvalueReference &&
                type_table[r2.type.unqualified()].kind !=
                    Type::Kind::RvalueReference)
                entity_table.set(entity_table[declared_entity],
                                 &EntityDetails::constant_referent,
                                 referent.index());
        }
    }
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
