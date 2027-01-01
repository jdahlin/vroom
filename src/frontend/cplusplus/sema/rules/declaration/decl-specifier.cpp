/*
 * decl-specifier.cpp: [dcl.spec] Specifiers, [dcl.type.simple] Simple type
 * specifiers.
 *
 *     decl-specifier:
 *         storage-class-specifier
 *         defining-type-specifier
 *         function-specifier
 *         friend
 *         typedef
 *         constexpr
 *         consteval
 *         constinit
 *         inline
 */
module;

#include <initializer_list>
#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>

module cplusplus;

import :internal;
import :rules_declaration;
import :rules_basic;
import :rules_initialization;
import :rules_conversion;
import :rules_expression;
import :context;
import :rules_template;
import :rules_class;
import :rules_overload;
import :model;

extern "C++" {

namespace cplusplus::sema
{

/* [ext:gnu_complex]: the types _Complex takes (clang's): the standard
   integer and floating-point types but bool, and _Float16, __float128 and
   the character types */
static bool complex_part(FundamentalType part)
{
    Type type = Type::fundamental(part);
    if (part == FundamentalType::Bool || part == FundamentalType::Bfloat16 ||
        part == FundamentalType::Fp16 || part == FundamentalType::Int128 ||
        part == FundamentalType::UnsignedInt128 || is_bit_int(part))
        return false;
    return type.is_integral() || type.is_floating_point();
}

/* [dcl.stc]/1 */
static Checked storage_class_specifier(Context &context,
                                       SyntaxElement specifier,
                                       Optional<DeclSpecifiers &> specifiers);

/* clang's -Wduplicate-decl-specifier */
static void duplicate_specifier(Context &context, SyntaxElement specifier,
                                const char *word)
{
    context.extension_warning(context.location(specifier),
                              "duplicate-decl-specifier",
                              "duplicate '{}' declaration specifier", word);
}

/* `specifier`, of a declaration's entities, in a decl-specifier-seq that
   declares none that may have it (a parameter's, a type-id's) */
static Failed misplaced_specifier(Context &context, SyntaxElement specifier)
{
    switch (specifier.keyword()) {
    case StandardKeyword::Virtual:
        return context.ill_formed(specifier, "dcl.fct.spec",
                                  "'virtual' can only appear on "
                                  "non-static member functions");
    case StandardKeyword::Explicit:
        return context.ill_formed(specifier, "dcl.fct.spec",
                                  "'explicit' can only appear on "
                                  "non-static member functions");
    /* [dcl.typedef]/1: "it shall not be used in the decl-specifier-seq
       of a parameter-declaration nor in the decl-specifier-seq of a
       function-definition"; [temp.pre]/2: nor of a template's
       declaration */
    case StandardKeyword::Typedef:
        return context.ill_formed(specifier, "dcl.typedef",
                                  "typedef where no typedef-name "
                                  "can be declared");
    /* [dcl.constexpr]/1: on a variable or a function only, so not on
       a parameter-declaration */
    case StandardKeyword::Constexpr:
    case StandardKeyword::Consteval:
        return context.ill_formed(specifier, "dcl.constexpr",
                                  "constexpr or consteval on "
                                  "neither a variable nor a "
                                  "function");
    /* [dcl.constinit]/1: "applied only to a declaration of a
       variable with static or thread storage duration" */
    case StandardKeyword::Constinit:
        return context.ill_formed(specifier, "dcl.constinit",
                                  "function parameter cannot be "
                                  "constinit");
    /* [dcl.inline]/4: "The inline specifier shall not appear on ...
       the declaration of a function parameter"; /1: where else it is
       applied each declaration's rule checks */
    case StandardKeyword::Inline:
        return context.ill_formed(specifier, "dcl.inline",
                                  "'inline' can only appear on "
                                  "functions and non-local "
                                  "variables");
    default:
        return context.not_yet(specifier, "class.friend", "friend");
    }
}

/* [dcl.spec]/2: "At most one of the constexpr, consteval, and constinit
   keywords shall appear in a decl-specifier-seq." (clang's words; the first
   one is kept) */
static void constant_specifier(Context &context, SyntaxElement specifier,
                               ConstexprKind kind, ConstexprSpecifier &kept)
{
    const char *previous = "constexpr";
    if (kept.kind == ConstexprKind::Consteval)
        previous = "consteval";
    if (kept.kind == ConstexprKind::None)
        kept = {.kind = kind, .at = specifier};
    else if (kept.kind == kind)
        duplicate_specifier(context, specifier, previous);
    else
        context.ill_formed(specifier, "dcl.spec",
                           "cannot combine with previous '{}' declaration "
                           "specifier",
                           previous);
}

/* `specifier`, of the entities declared, noted in `specifiers`: each
   declaration's rule checks whether it may have it */
static void declaration_specifier(Context &context, SyntaxElement specifier,
                                  DeclSpecifiers &specifiers)
{
    switch (specifier.keyword()) {
    case StandardKeyword::Virtual:
        specifiers.virtual_ = specifier;
        return;
    case StandardKeyword::Friend:
        specifiers.friend_ = specifier;
        return;
    case StandardKeyword::Typedef:
        specifiers.typedef_ = true;
        return;
    case StandardKeyword::Constexpr:
        constant_specifier(context, specifier, ConstexprKind::Constexpr,
                           specifiers.constexpr_);
        specifiers.effects.constexpr_specifier = specifier;
        return;
    case StandardKeyword::Consteval:
        constant_specifier(context, specifier, ConstexprKind::Consteval,
                           specifiers.constexpr_);
        specifiers.effects.constexpr_specifier = specifier;
        return;
    case StandardKeyword::Constinit:
        if (specifiers.constinit_)
            duplicate_specifier(context, specifier, "constinit");
        specifiers.constinit_ = specifier;
        return;
    default:
        specifiers.inline_ = specifier;
        specifiers.effects.symbol.inline_written = true;
        return;
    }
}

/* OPTIMIZATION: [dcl.spec]/1 of the sequences the parser found plain, most of
   a program's: a type and cv-qualifiers, for which none of the rest of
   decl_specifier_seq has anything to do.  False: a combination of keywords that
   it is to report */
bool DeclarationRules::plain_specifiers(SyntaxRef written,
                                        Optional<DeclSpecifiers &> specifiers,
                                        const SpecifiersPlace &place,
                                        Analysed<Type> &result)
{
    CvQualifiers cv;
    SimpleTypeKeywords keywords;
    SyntaxElement name;
    for (SyntaxElement specifier : syntax::decl_specifiers(written)) {
        if (specifier.is_identifier()) {
            name = specifier;
            continue;
        }
        StandardKeyword keyword = specifier.keyword();
        if (keyword == StandardKeyword::Const)
            cv.const_ = true;
        else if (keyword == StandardKeyword::Volatile)
            cv.volatile_ = true;
        else if (*keywords.repeated(keyword) || !keywords.add(keyword))
            return false;
    }
    AliasAlignment alias;
    Type type = Type::placeholder();
    if (name) {
        if (!keywords.none())
            return false;
        bool deduces = specifiers && specifiers->class_template_allowed &&
                       !specifiers->typedef_ && !specifiers->friend_;
        auto named = type_name(name, alias, deduces, true);
        if (!named) {
            result = named;
            return true;
        }
        type = *named;
        if (type.as_deduced_class() && specifiers)
            specifiers->placeholder = name;
        /* [dcl.ref]/1: the cv-qualifiers of a reference are ignored */
        if (!type.as_reference())
            type = context.qualified(type, cv);
    } else {
        auto of = keywords.type();
        if (!of)
            return false;
        type = Type::fundamental(*of).qualified(cv);
    }
    if (alias)
        context.aligned_names++;
    if (specifiers) {
        specifiers->written = SyntaxElement(written);
        specifiers->alias = alias;
    }
    if (place.alias)
        *place.alias = alias;
    result = type;
    return true;
}

/* [dcl.spec]/1; [ext:gnu_vector_size]: a vector attribute among the
   specifiers is of the type they name (the cv-qualifiers the vector's) */
Analysed<Type>
DeclarationRules::decl_specifier_seq(SyntaxRef written, bool declarators,
                                     Optional<DeclSpecifiers &> specifiers,
                                     SpecifiersPlace place)
{
    if (written.has(SyntaxFact::Plain) &&
        !(specifiers && specifiers->attributes)) {
        Analysed<Type> type = Type::placeholder();
        if (plain_specifiers(written, specifiers, place, type))
            return type;
    }
    SpecifiersSoFar seq{.written = written,
                        .declarators = declarators,
                        .specifiers = specifiers,
                        .place = place,
                        .nullability = Nullability(context),
                        .befriends = specifiers && specifiers->friend_};
    if (specifiers) {
        AttributeEffects leading;
        SyntaxElement thread;
        if (Checked checked = type_making_attributes(
                context, specifiers->attributes, leading, thread);
            !checked)
            return checked.failure();
        take_made_type(leading, seq);
        if (thread)
            if (Checked checked = thread_specifier(thread, specifiers);
                !checked)
                return checked.failure();
    }
    /* [class.friend]/3: a friend's elaborated-type-specifier names a class
       (friend before or after it) */
    for (SyntaxElement specifier : syntax::decl_specifiers(written))
        seq.befriends =
            seq.befriends || (specifier.is_token() &&
                              specifier.keyword() == StandardKeyword::Friend);
    for (SyntaxElement specifier : syntax::decl_specifiers(written))
        if (Checked checked = decl_specifier(specifier, seq); !checked)
            return checked.failure();
    if (seq.alias)
        context.aligned_names++;
    if (specifiers) {
        specifiers->written = SyntaxElement(written);
        specifiers->alias = seq.alias;
        if (Checked checked = specifiers_combine(written, *specifiers);
            !checked)
            return checked.failure();
    }
    if (place.alias)
        *place.alias = seq.alias;
    if (specifiers && seq.vector.columns && !specifiers->typedef_)
        return matrix_of_no_typedef(context, seq.vector.at);
    auto type = specified_type(seq);
    if (!type)
        return type;
    if (Checked qualified = seq.nullability.qualifies(*type); !qualified)
        return qualified.failure();

    auto made = vector_type(context, seq.vector, *type);
    if (made)
        made = in_address_space(context, seq.space, *made);
    /* (a vector made of the type is another one) */
    if (made && !(*made == *type) && place.alias)
        *place.alias = {};
    if (made && seq.atomic)
        made = atomic_qualified(seq.atomic, *made);
    if (made && seq.ptrauth)
        for (SyntaxElement specifier : syntax::decl_specifiers(written))
            if (specifier.is(SyntaxKind::ClangPtrauthQualifier))
                ptrauth_qualifier(specifier, *made);
    return made;
}

/* [dcl.spec]/1: one decl-specifier, or an attribute among them */
Checked DeclarationRules::decl_specifier(SyntaxElement specifier,
                                         SpecifiersSoFar &seq)
{
    if (specifier.is_token()) {
        if (specifier.is_identifier())
            return type_name_specifier(specifier, seq);
        return keyword_specifier(specifier, seq);
    }
    if (specifier.is(SyntaxKind::AttributeSpecifierSeq,
                     SyntaxKind::AttributeSpecifier,
                     SyntaxKind::AlignmentSpecifier))
        return type_attributes(specifier, seq);
    if (specifier.is(SyntaxKind::GnuAttributeSpecifier))
        return gnu_attributes(specifier, seq);
    /* [dcl.spec.auto]: type-constraint_opt auto, or
       type-constraint_opt decltype ( auto ) */
    if (PlaceholderTypeSpecifier::accepts(specifier.kind())) {
        PlaceholderTypeSpecifier placeholder(specifier);
        const char *word = "auto";
        if (syntax::is_decltype_auto(placeholder))
            word = "decltype(auto)";
        if (Checked checked = placeholder_specifier(specifier, word, seq);
            !checked)
            return checked;
        seq.specifiers->type_constraint = placeholder.type_constraint();
        seq.decltype_auto = syntax::is_decltype_auto(placeholder);
        return done;
    }
    if (ExplicitSpecifier::accepts(specifier.kind())) {
        if (!seq.specifiers)
            return context.ill_formed(specifier, "dcl.fct.spec",
                                      "'explicit' can only appear on "
                                      "non-static member functions");
        return explicit_specifier(ExplicitSpecifier(specifier),
                                  *seq.specifiers);
    }
    /* (its signedness is written beside it: made after the others) */
    if (specifier.is(SyntaxKind::ClangBitIntTypeSpecifier)) {
        seq.bit_int = specifier;
        return done;
    }
    /* (of the type the others name: analysed after them) */
    if (specifier.is(SyntaxKind::ClangPtrauthQualifier)) {
        seq.ptrauth = specifier;
        return done;
    }
    if (SimpleTypeName::accepts(specifier.kind()))
        return type_name_specifier(specifier, seq);
    auto named = named_type_specifier(specifier, seq);
    if (!named)
        return named.failure();
    seq.named = *named;
    return done;
}

/* the attributes of `effects` that make another type of the one the
   specifiers name */
void DeclarationRules::take_made_type(AttributeEffects &effects,
                                      SpecifiersSoFar &seq)
{
    if (effects.vector.at)
        seq.vector = effects.take_vector();
    if (effects.space.at)
        seq.space = effects.take_space();
}

/* [dcl.spec]/1: "The optional attribute-specifier-seq in a
   decl-specifier-seq appertains to the type determined by the preceding
   decl-specifiers"; an alignment-specifier */
Checked DeclarationRules::type_attributes(SyntaxElement specifier,
                                          SpecifiersSoFar &seq)
{
    if (specifier.is(SyntaxKind::AlignmentSpecifier))
        return attributes(context, specifier, AttributeSubject::Type);
    AttributeEffects on_type;
    Optional<AttributeEffects &> effects;
    if (makes_type(context, specifier))
        effects = on_type;
    if (Checked checked =
            attributes(context, specifier, AttributeSubject::Type, effects);
        !checked)
        return checked;
    if (effects)
        take_made_type(on_type, seq);
    return no_effects(context, on_type);
}

/* [ext:gnu_attributes]: GNU's __attribute__ among the specifiers appertains
   to the declaration */
Checked DeclarationRules::gnu_attributes(SyntaxElement specifier,
                                         SpecifiersSoFar &seq)
{
    /* (after a class-specifier, the class's alignment: class_specifier; a
       __declspec's is the declarators') */
    if (seq.class_defined && !syntax::is_declspec(specifier)) {
        AttributeEffects rest;
        if (Checked checked = attributes(context, specifier,
                                         AttributeSubject::Declared, rest);
            !checked)
            return checked;
        rest.symbol = rest.symbol.without_alignment();
        if (rest.symbol.asks_nothing() && !rest.mode)
            return done;
    }
    Optional<AttributeEffects &> effects;
    AttributeEffects on_type;
    if (seq.specifiers)
        effects = seq.specifiers->effects;
    else if (seq.place.parameter)
        effects = seq.place.parameter;
    else if (makes_type(context, specifier))
        effects = on_type;
    if (Checked checked =
            attributes(context, specifier, AttributeSubject::Declared, effects);
        !checked)
        return checked;
    if (effects)
        take_made_type(*effects, seq);
    if (effects && effects->thread)
        if (Checked checked =
                thread_specifier(effects->take_thread(), seq.specifiers);
            !checked)
            return checked;
    return no_effects(context, on_type);
}

/* [dcl.spec.auto]/1: auto or decltype(auto), a placeholder for a type
   deduced from an initializer or from return statements (a parameter's is
   refused: an invented template parameter, [dcl.fct]/18) */
Checked DeclarationRules::placeholder_specifier(SyntaxElement specifier,
                                                const char *word,
                                                SpecifiersSoFar &seq)
{
    if (!seq.specifiers || !seq.specifiers->placeholder_allowed)
        /* [dcl.spec.auto]/2, /6: "A program that uses a placeholder type in a
           context not explicitly allowed in this subclause is ill-formed"
           (clang's words) */
        return context.ill_formed(specifier, "dcl.spec.auto",
                                  "'{}' not allowed {}", word,
                                  seq.place.without_placeholder);
    seq.specifiers->placeholder = specifier;
    return done;
}

/* [dcl.type.simple]: a type-name, or with a nested-name-specifier; one of a
   class template is a placeholder where a class may be deduced */
Checked DeclarationRules::type_name_specifier(SyntaxElement specifier,
                                              SpecifiersSoFar &seq)
{
    bool deduces = seq.specifiers && seq.specifiers->class_template_allowed &&
                   !seq.specifiers->typedef_ && !seq.specifiers->friend_;
    Analysed<Type> found = Failed();
    if (specifier.is_token())
        found = type_name(specifier, seq.alias, deduces, true);
    else
        found = qualified_type_name(SimpleTypeName(specifier), seq.alias,
                                    deduces, seq.place.needs_typename);
    if (!found)
        return found.failure();
    seq.named = *found;
    if (found->as_deduced_class())
        seq.class_template = specifier;
    return done;
}

/* [dcl.type]: another type-specifier that names or defines a type by
   itself */
Analysed<Type> DeclarationRules::named_type_specifier(SyntaxElement specifier,
                                                      SpecifiersSoFar &seq)
{
    /* [temp.names]/1: a class template's template-id names a class */
    if (SimpleTemplateId::accepts(specifier.kind()))
        return TemplateArgumentRules(*this).template_id_type(
            SimpleTemplateId(specifier), seq.alias);
    if (specifier.is(SyntaxKind::GnuTypeofSpecifier))
        return typeof_specifier(specifier, seq.alias);
    return DeclSpecifier(specifier).visit(Overloaded{
        [&](DeclSpecifier s) -> Analysed<Type> {
            return context.not_yet(s, syntax_kind_subclause(s.kind()),
                                   syntax_kind_name(s.kind()));
        },
        [&](ClassSpecifier s) -> Analysed<Type> {
            return class_among_specifiers(s, seq);
        },
        [&](ElaboratedClassSpecifier s) -> Analysed<Type> {
            /* (friend class X *f(); befriends f alone) */
            if (seq.befriends && !seq.declarators)
                return FriendRules(*this).friend_class(s);
            return ClassRules(*this, {.explicit_instantiation =
                                          seq.place.explicit_instantiation,
                                      .deferred = seq.place.deferred})
                .elaborated_class(s, !seq.declarators && seq.specifiers);
        },
        [&](EnumSpecifier s) -> Analysed<Type> {
            return EnumerationRules(*this).enum_specifier(s);
        },
        [&](ClangAtomicTypeSpecifier s) -> Analysed<Type> {
            return atomic_specifier(s);
        },
        [&](ClangPackIndexSpecifier s) -> Analysed<Type> {
            return pack_index_specifier(s);
        },
        [&](ClangTypeTransformation s) -> Analysed<Type> {
            /* ([impl.clang]: clang's keeps the operand's typedef-name) */
            uint32_t before = context.aligned_names;
            auto transformed = TypeTransformationRules(context).written(s);
            if (transformed && context.aligned_names != before)
                return context.not_yet(
                    specifier, "ext:clang_type_traits",
                    "a transformation of a typedef-name of another "
                    "alignment");
            return transformed;
        },
        [&](DecltypeSpecifier s) -> Analysed<Type> {
            return decltype_specifier(s, seq.alias);
        },
        [&](ElaboratedEnumSpecifier s) -> Analysed<Type> {
            if (seq.specifiers && seq.specifiers->friend_ && !seq.declarators)
                return EnumerationRules(*this).friend_enumeration(s);
            return EnumerationRules(*this).elaborated_enumeration(s);
        },
        [&](TypenameSpecifier s) -> Analysed<Type> {
            return typename_specifier(s);
        },
    });
}

/* [class.pre]: a class-specifier among the specifiers */
Analysed<Type> DeclarationRules::class_among_specifiers(ClassSpecifier written,
                                                        SpecifiersSoFar &seq)
{
    /* [class.union.anon]/1: an unnamed union with no declarator is an
       anonymous union (an unnamed struct so, clang's extension) */
    bool anonymous = !seq.declarators && !written.class_head().identifier() &&
                     !written.class_head().class_head_name();
    if (anonymous && !(seq.specifiers && seq.specifiers->anonymous_allowed))
        return context.not_yet(written, "class.union.anon",
                               "an unnamed class without a declarator");
    if (anonymous)
        seq.specifiers->anonymous = written;
    seq.class_defined = true;
    auto c = ClassRules(*this, {.explicit_instantiation =
                                    seq.place.explicit_instantiation,
                                .deferred = seq.place.deferred})
                 .class_specifier(written, none_value, seq.written);
    if (!c)
        return c.failure();
    return Type::of_class(*c);
}

/* a decl-specifier that is one keyword */
Checked DeclarationRules::keyword_specifier(SyntaxElement specifier,
                                            SpecifiersSoFar &seq)
{
    switch (specifier.keyword()) {
    /* [dcl.stc] */
    case StandardKeyword::Static:
    case StandardKeyword::Extern:
    case StandardKeyword::Mutable:
        return storage_class_specifier(context, specifier, seq.specifiers);
    /* [dcl.stc]/1: with static or extern, or alone */
    case StandardKeyword::ThreadLocal:
        return thread_specifier(specifier, seq.specifiers);
    /* [diff.cpp17.dcl.dcl]/1: register is no storage-class-specifier
       since C++17 (an unused keyword, [lex.key]) */
    case StandardKeyword::Register:
        if (seq.specifiers && seq.specifiers->register_allowed)
            seq.specifiers->register_ = specifier;
        else
            unused_register(specifier);
        return done;
    case StandardKeyword::Virtual:
    case StandardKeyword::Explicit:
    case StandardKeyword::Friend:
    case StandardKeyword::Typedef:
    case StandardKeyword::Constexpr:
    case StandardKeyword::Consteval:
    case StandardKeyword::Constinit:
    case StandardKeyword::Inline:
        if (!seq.specifiers)
            return misplaced_specifier(context, specifier);
        if (specifier.is(StandardKeyword::Explicit))
            return one_explicit(*seq.specifiers, specifier, false);
        declaration_specifier(context, specifier, *seq.specifiers);
        return done;
    /* [dcl.type.cv]/1; [dcl.type]/2: "const can be combined
       with any type specifier except itself" (volatile likewise);
       [impl.clang]: a repeated one is a warning */
    case StandardKeyword::Const:
        if (seq.cv.const_)
            duplicate_specifier(context, specifier, "const");
        seq.cv.const_ = true;
        return done;
    case StandardKeyword::Volatile:
        if (seq.cv.volatile_)
            duplicate_specifier(context, specifier, "volatile");
        seq.cv.volatile_ = true;
        return done;
    case StandardKeyword::Auto:
        return placeholder_specifier(specifier, "auto", seq);
    default:
        break;
    }
    switch (specifier.extension_keyword()) {
    case ExtensionKeyword::C11ThreadLocal:
        return thread_specifier(specifier, seq.specifiers);
    /* [ext:clang_c11_noreturn] (clang's words) */
    case ExtensionKeyword::C11Noreturn:
        if (!seq.specifiers)
            return context.ill_formed(specifier, "ext:clang_c11_noreturn",
                                      "'_Noreturn' can only appear on "
                                      "functions");
        if (seq.specifiers->effects.noreturn)
            duplicate_specifier(context, specifier, "_Noreturn");
        seq.specifiers->effects.noreturn = specifier;
        return done;
    /* [ext:gnu_restrict]: __restrict among the specifiers qualifies
       the pointer a typedef-name names */
    case ExtensionKeyword::Restrict:
        seq.cv.restrict_ = true;
        seq.restrict_ = specifier;
        return done;
    /* [ext:microsoft_unaligned]: among the specifiers, of the type
       they name */
    case ExtensionKeyword::Unaligned:
        seq.cv.unaligned_ = true;
        return done;
    /* [ext:clang_atomic]: C's qualifier */
    case ExtensionKeyword::Atomic:
        if (seq.atomic)
            duplicate_specifier(context, specifier, "_Atomic");
        seq.atomic = specifier;
        return done;
    /* (clang's words) */
    case ExtensionKeyword::Float128:
        if (!context.has_float128())
            return context.ill_formed(specifier, "ext:gnu_float128",
                                      "__float128 is not supported on this "
                                      "target");
        break;
    default:
        break;
    }
    if (is_convention_or_nullability(specifier)) {
        auto convention = calling_convention(context, specifier);
        if (!convention)
            return convention.failure();
        if (*convention)
            return done;
        return seq.nullability.add(specifier);
    }
    return simple_type_keyword(specifier, seq);
}

/* [dcl.type.simple]/3: one of the keywords that name a fundamental type
   together */
Checked DeclarationRules::simple_type_keyword(SyntaxElement specifier,
                                              SpecifiersSoFar &seq)
{
    /* [impl.clang]: a repeated one is a warning, and taken once */
    const char *repeated = seq.keywords.repeated(specifier.keyword());
    if (*repeated) {
        duplicate_specifier(context, specifier, repeated);
        return done;
    }
    bool added = seq.keywords.add(specifier.keyword());
    /* [impl.clang]: WebAssembly has neither */
    if (context.is_wasm() &&
        specifier.extension_keyword() == ExtensionKeyword::Float16)
        return context.ill_formed(specifier, "ext:clang_float16",
                                  "_Float16 is not supported on this target");
    if (context.is_wasm() &&
        specifier.extension_keyword() == ExtensionKeyword::Bfloat16)
        return context.ill_formed(specifier, "ext:clang_float16",
                                  "__bf16 is not supported on this target");
    if (specifier.extension_keyword() != ExtensionKeyword::None)
        added = seq.keywords.add(specifier.extension_keyword());
    if (!added)
        return context.not_yet(specifier, "dcl.type.simple",
                               "this type-specifier");
    /* [dcl.type]/2: "at most one defining-type-specifier", but for the
       combinations Table 14 has (checked after each keyword: the table
       is closed under taking a keyword away) */
    if (!seq.keywords.type())
        return context.ill_formed(specifier, "dcl.type",
                                  "a type-specifier that cannot be "
                                  "combined with the ones before it");
    return done;
}

/* [dcl.spec]: which of the specifiers of a declaration exclude each other */
Checked DeclarationRules::specifiers_combine(SyntaxRef written,
                                             const DeclSpecifiers &specifiers)
{
    bool constexpr_ = specifiers.constexpr_.kind != ConstexprKind::None;
    /* [dcl.typedef]/1: "The typedef specifier shall not be combined in a
       decl-specifier-seq with any other kind of specifier except a
       defining-type-specifier" */
    if (specifiers.typedef_ && constexpr_)
        return context.ill_formed(written, "dcl.typedef",
                                  "typedef combined with constexpr or "
                                  "consteval");
    if (specifiers.typedef_ && specifiers.effects.noreturn)
        return context.ill_formed(specifiers.effects.noreturn,
                                  "ext:clang_c11_noreturn",
                                  "'_Noreturn' can only appear on functions");
    if (specifiers.typedef_ && specifiers.thread_)
        return context.ill_formed(specifiers.thread_, "dcl.typedef",
                                  "typedef cannot be '{}'",
                                  thread_word(specifiers.thread_));
    if (specifiers.typedef_ && specifiers.constinit_)
        return context.ill_formed(specifiers.constinit_, "dcl.constinit",
                                  "typedef cannot be constinit");
    /* [dcl.spec]/2: "At most one of the constexpr, consteval, and constinit
       keywords shall appear in a decl-specifier-seq." */
    if (specifiers.constinit_ && constexpr_)
        return context.ill_formed(specifiers.constexpr_.at, "dcl.spec",
                                  "cannot combine with previous 'constinit' "
                                  "declaration specifier");
    return done;
}

/* [dcl.type]: the type all of the specifiers together specify */
Analysed<Type> DeclarationRules::specified_type(SpecifiersSoFar &seq)
{
    Optional<DeclSpecifiers &> specifiers = seq.specifiers;
    if (specifiers && specifiers->placeholder.is(StandardKeyword::Auto) &&
        !seq.restrict_ && (seq.named || seq.keywords.type())) {
        context.extension_warning(
            context.location(specifiers->placeholder), "auto-storage-class",
            "'auto' storage class specifier is not permitted in C++11, and "
            "will not be supported in future releases");
        specifiers->auto_storage = specifiers->placeholder;
        specifiers->placeholder = {};
    }
    bool placeholder = specifiers && specifiers->placeholder;
    /* [dcl.ref]/1: "Cv-qualified references are ill-formed except when
       the cv-qualifiers are introduced through the use of a typedef-name
       ..., in which case the cv-qualifiers are ignored" */
    if (seq.named && seq.named->as_reference())
        return *seq.named;
    if (seq.restrict_)
        if (Checked checked = restrict_applies(seq); !checked)
            return checked.failure();
    /* [ext:gnu_complex]: beside fundamental type keywords alone */
    if (seq.keywords.is_complex() && (seq.named || seq.bit_int || placeholder))
        return context.ill_formed(seq.written, "dcl.type",
                                  "'_Complex' cannot be combined with this "
                                  "type-specifier");
    if (placeholder)
        return placeholder_type(seq, *specifiers);
    if (seq.class_template)
        specifiers->placeholder = seq.class_template;
    if (seq.bit_int) {
        if (seq.named || !seq.keywords.signedness_only())
            return context.ill_formed(seq.bit_int, "ext:clang_bit_int",
                                      "_BitInt is combined with signed or "
                                      "unsigned alone");
        auto made = bit_int_specifier(
            ClangBitIntTypeSpecifier(seq.bit_int),
            seq.keywords.type() == Optional(FundamentalType::UnsignedInt));
        if (!made)
            return made;
        return made->qualified(seq.cv);
    }
    /* [dcl.type.cv]/1: the cv-qualifiers qualify the type the other
       specifiers name, those of a typedef-name kept (redundant ones are
       ignored) */
    if (seq.named)
        return context.qualified(*seq.named, seq.cv);
    auto type = seq.keywords.type();
    /* ([ext:clang_nullability] before a constructor's or destructor's
       name: of no type, void as clang has it) */
    if (!type)
        if (Checked none = seq.nullability.qualifies(
                Type::fundamental(FundamentalType::Void));
            !none)
            return none.failure();
    /* [class.ctor]/1, [class.dtor]/1: a constructor's or destructor's
       decl-specifier-seq has function-specifiers, inline or constexpr
       alone (the declarator says which it is) */
    if (!type && specifiers && !seq.cv.const_ && !seq.cv.volatile_ &&
        (specifiers->virtual_ || specifiers->explicit_ || specifiers->inline_ ||
         specifiers->friend_ ||
         specifiers->storage.kind == StorageClass::Static ||
         specifiers->constexpr_.kind != ConstexprKind::None)) {
        specifiers->typeless = true;
        return Type::fundamental(FundamentalType::Void);
    }
    if (!type && specifiers && (seq.cv.const_ || seq.cv.volatile_) &&
        context.scope().outside_template_parameters().kind() ==
            ScopeKind::Class) {
        specifiers->typeless = true;
        specifiers->only_qualifiers = true;
        return Type::fundamental(FundamentalType::Void);
    }
    if (!type && seq.keywords.none())
        context.unnamed_types.missing++;
    if (!type && seq.keywords.none())
        return context.ill_formed(seq.written, "dcl.type",
                                  "a type specifier is required for all "
                                  "declarations");
    if (!type)
        return context.not_yet(seq.written, "dcl.type",
                               "this combination of type-specifiers");
    Type fundamental = Type::fundamental(*type);
    if (!seq.keywords.is_complex())
        return fundamental.qualified(seq.cv);
    /* [ext:gnu_complex] */
    if (!complex_part(*type))
        return context.not_yet(seq.written, "ext:gnu_complex",
                               "a complex type of this type");
    return context.complex_of(fundamental).qualified(seq.cv);
}

/* [ext:gnu_restrict]: of a pointer alone (clang's words) */
Checked DeclarationRules::restrict_applies(const SpecifiersSoFar &seq)
{
    if (seq.named && seq.named->is_dependent()) {
        TypeTransformationRules(context).check_later(
            TypeTransformation::Restrict, *seq.named);
        return done;
    }
    if (seq.named && seq.named->as_pointer())
        return done;
    Type invalid = Type::fundamental(FundamentalType::Int);
    if (seq.named)
        invalid = *seq.named;
    else if (auto keyword_type = seq.keywords.type())
        invalid = Type::fundamental(*keyword_type);
    return context.ill_formed(seq.restrict_, "ext:gnu_restrict",
                              "restrict requires a pointer or reference "
                              "('{}' is invalid)",
                              invalid);
}

/* [dcl.spec.auto]/1: the placeholder type the specifiers are */
Analysed<Type>
DeclarationRules::placeholder_type(const SpecifiersSoFar &seq,
                                   const DeclSpecifiers &specifiers)
{
    /* [dcl.type]/2: "at most one defining-type-specifier": auto is one */
    if (seq.named || seq.keywords.type())
        return context.ill_formed(specifiers.placeholder, "dcl.type",
                                  "'auto' cannot be combined with a "
                                  "type-specifier");
    Type base = Type::placeholder();
    if (seq.decltype_auto && !(seq.cv == CvQualifiers()))
        return context.ill_formed(specifiers.placeholder,
                                  "dcl.type.auto.deduct",
                                  "'decltype(auto)' cannot be combined "
                                  "with other type specifiers");
    if (seq.decltype_auto)
        base = context.decltype_auto();
    if (specifiers.type_constraint && specifiers.constrains) {
        auto constrained = constrained_auto(specifiers.type_constraint, base);
        if (!constrained)
            return constrained;
        base = *constrained;
    }
    return base.qualified(seq.cv);
}

/* [ext:clang_bit_int] (C23 6.7.3.1): N is an integer constant expression,
   at least 2 for a signed one and 1 for an unsigned one */
Analysed<Type>
DeclarationRules::bit_int_specifier(ClangBitIntTypeSpecifier written,
                                    bool is_unsigned)
{
    SyntaxElement width = syntax::bit_int_width(written);
    ExpressionRules expressions(context);
    auto value = expressions.expression(width);
    if (!value)
        return value.failure();
    if (has_unexpanded_pack(context, *value))
        return context.not_yet(written, "temp.dep.constexpr",
                               "a _BitInt width that names a pack");
    if (value->is_value_dependent())
        return context.dependent_bit_int(*value, is_unsigned);
    return bit_int_of_width(*value, is_unsigned, context.location(width));
}

/* ... of the value `value` of its width, written at `at` */
Analysed<Type> DeclarationRules::bit_int_of_width(Expression value,
                                                  bool is_unsigned, Location at)
{
    Type read = value.type().loaded_type();
    if (!read.is_integral() && !read.is_unscoped_enumeration())
        return context.ill_formed(at, "ext:clang_bit_int",
                                  "a _BitInt width of no integral type");
    auto constant = InitializationRules(context).promoted_value(value);
    if (!constant)
        return constant.failure();
    if (!*constant)
        return context.ill_formed(at, "ext:clang_bit_int",
                                  "a _BitInt width that is not a constant "
                                  "expression");
    common::Int128 bits =
        context.integer_of(**constant, value.type().representation());
    common::Int128 least = 2;
    const char *signedness = "signed";
    if (is_unsigned) {
        least = 1;
        signedness = "unsigned";
    }
    if (bits < least)
        return context.ill_formed(
            at, "ext:clang_bit_int",
            "{} _BitInt must have a bit size of at least {}", signedness,
            static_cast<uint32_t>(least));
    if (bits > context.bit_int_maximum())
        return context.ill_formed(
            at, "ext:clang_bit_int",
            "{} _BitInt of bit sizes greater than {} not supported", signedness,
            context.bit_int_maximum());
    return Type::fundamental(
        bit_int_type(static_cast<unsigned>(bits), is_unsigned));
}

/* [dcl.name]/1: "the name of a type ... syntactically a declaration for a
   variable or function of that type that omits the name" */
Analysed<Type> DeclarationRules::type_id(SyntaxElement written,
                                         bool placeholder,
                                         Optional<AliasAlignment &> alias)
{
    if (context.doomed())
        return context.doomed_failure();
    cplusplus::TypeId view(written);
    DeclSpecifiers specifiers{.placeholder_allowed = true};
    Optional<DeclSpecifiers &> allowed;
    if (placeholder)
        allowed = specifiers;
    SyntaxElement abstract = view.abstract_declarator();
    NamedType named;
    if (Checked checked =
            named_type(view.type_specifier_seq(), abstract, allowed, named);
        !checked)
        return checked.failure();
    if (abstract && named.alias) {
        named.alias = kept_alias(named.specified, named.type, named.alias);
        if (Checked divides = aligned_elements(abstract, named.specified,
                                               named.type, named.alias);
            !divides)
            return divides.failure();
    }
    if (alias)
        *alias = named.alias;
    return named.type;
}

Analysed<Type> DeclarationRules::only_type_id(SyntaxElement written)
{
    Restore<bool> implied(context.typename_implied, true);
    return type_id(written);
}

Checked DeclarationRules::named_type(SyntaxElement specifiers,
                                     SyntaxElement abstract,
                                     Optional<DeclSpecifiers &> allowed,
                                     NamedType &named, SpecifiersPlace place)
{
    bool trailing = abstract &&
                    TrailingAbstractDeclarator::accepts(abstract.kind()) &&
                    TrailingAbstractDeclarator(abstract).trailing_return_type();
    Analysed<Type> type = named.type;
    if (trailing)
        type = trailing_type_id(SyntaxRef(specifiers),
                                TrailingAbstractDeclarator(abstract));
    else {
        place.alias = named.alias;
        type = decl_specifier_seq(specifiers, true, allowed, place);
    }
    if (!type)
        return type.failure();
    named.specified = *type;
    if (abstract && !trailing) {
        if (!syntax::PtrAbstractDeclarator::accepts(abstract.kind()))
            return context.not_yet(abstract,
                                   syntax_kind_subclause(abstract.kind()),
                                   syntax_kind_name(abstract.kind()));
        type = abstract_declarator(abstract, *type);
        if (!type)
            return type.failure();
    }
    named.type = *type;
    carry_alias(named.type, named.alias);
    return done;
}

/* whether a parameter of `abstract`'s function declarator has a name */
static bool names_parameter(Context &context,
                            TrailingAbstractDeclarator abstract)
{
    SyntaxElement clause = abstract.parameters_and_qualifiers();
    if (SyntaxElement inner = abstract.noptr_abstract_declarator();
        inner && !clause)
        clause = NoptrAbstractDeclarator(inner).parameters_and_qualifiers();
    if (!clause)
        return false;
    ScratchFrame<SyntaxElement> parameters(context.scratch);
    syntax::parameter_declarations(SyntaxRef(clause), &parameters);
    bool named = false;
    for (SyntaxElement one : parameters) {
        auto parts =
            syntax::parameter_declaration_parts(ParameterDeclaration(one));
        named =
            named || parts.identifier ||
            (parts.declarator && !parts.declarator.is_token() &&
             !syntax::PtrAbstractDeclarator::accepts(parts.declarator.kind()));
    }
    return named;
}

/* [dcl.fct]/2: `auto D1 ( parameters ) -> R` of a type-id: what the
   noptr-abstract-declarator makes of R ([dcl.spec.auto]: the placeholder
   stands for nothing else) */
Analysed<Type>
DeclarationRules::trailing_type_id(SyntaxRef written,
                                   TrailingAbstractDeclarator abstract)
{
    DeclSpecifiers specifiers{.placeholder_allowed = true};
    auto type = decl_specifier_seq(written, true, specifiers);
    if (!type)
        return type;
    if (specifiers.type_constraint)
        type = Type::fundamental(FundamentalType::Void);
    return trailing_type(*type, abstract);
}

/* ... of the type `specified` of the specifiers */
Analysed<Type> DeclarationRules::trailing_type(
    Type specified, TrailingAbstractDeclarator abstract, DeclaratorPlace place)
{
    if (!specified.is_placeholder() || specified.qualifiers().any())
        return context.ill_formed(abstract.trailing_return_type(), "dcl.fct",
                                  "a function with a trailing-return-type "
                                  "whose decl-specifier-seq is not auto");
    SyntaxElement inner = abstract.noptr_abstract_declarator();
    SyntaxElement own = abstract.parameters_and_qualifiers();
    AliasAlignment named;
    SyntaxElement written_return = abstract.trailing_return_type().type_id();
    /* (R may name a parameter: [basic.scope.param]/1) */
    SyntaxElement clause = own;
    if (!clause)
        clause = NoptrAbstractDeclarator(inner).parameters_and_qualifiers();
    auto returns = [&]() -> Analysed<Type> {
        if (!names_parameter(context, abstract))
            return type_id(written_return, place.trailing_placeholder, named);
        auto parameters =
            parameters_and_qualifiers(ParametersAndQualifiers(clause), false);
        if (!parameters)
            return parameters.failure();
        auto type = [&] {
            DeclaratorScope in(
                context,
                *context.parameter_list(*parameters).declarator_scope(),
                none_value);
            return type_id(written_return, place.trailing_placeholder, named);
        }();
        context.drop_parameters(*parameters);
        return type;
    }();
    if (!returns)
        return returns;
    if (named)
        return context.not_yet(abstract, "ext:gnu_attributes",
                               "a trailing-return-type of a type of another "
                               "alignment");
    if (returns->as_array() || returns->as_function_type())
        return context.ill_formed(abstract.trailing_return_type(), "dcl.fct",
                                  "a function returning an array or a "
                                  "function");
    Type made = *returns;
    if (own) {
        auto parameters =
            parameters_and_qualifiers(ParametersAndQualifiers(own), false);
        if (!parameters)
            return parameters.failure();
        auto function = function_type(abstract, made, *parameters);
        context.drop_parameters(*parameters);
        if (!function)
            return function;
        made = *function;
    }
    if (inner)
        return abstract_declarator(inner, made, false, place.parameter);
    return made;
}

/* [ext:gnu_attributes] the alignment of a typedef-name stays with an object
   of the named type, an array of it and a reference to it; a pointer,
   function or other type made of it drops it */
AliasAlignment kept_alias(Type specified, Type declared, AliasAlignment asked)
{
    declared = declared.without_reference();
    while (!(declared == specified)) {
        auto array = declared.as_array();
        if (!array) {
            /* (but for the cv-qualifiers added) */
            if (specified.as_array() ||
                !(declared.unqualified() == specified.unqualified()))
                return {};
            break;
        }
        declared = array->element();
    }
    return asked;
}

/* [impl.clang] "size of array element of type 'T' (N bytes) isn't a
   multiple of its alignment (M bytes)": not for a typedef-name of an array,
   whose alignment is the whole array's */
Checked DeclarationRules::aligned_elements(SyntaxElement at, Type specified,
                                           Type declared, AliasAlignment alias)
{
    declared = declared.without_reference();
    auto array = declared.as_array();
    if (!array || !alias.bytes || declared.is_dependent())
        return done;
    if (specified.as_array()) {
        auto layout = context.layout(declared);
        if (layout && layout->size % alias.bytes && !(declared == specified))
            return context.not_yet(
                at, "ext:gnu_attributes",
                "an array padded to its element's alignment");
        return done;
    }
    return aligned_element(at, array->element().element_type(), alias.bytes);
}

Checked DeclarationRules::aligned_element(SyntaxElement at, Type element,
                                          uint32_t alignment)
{
    auto layout = context.layout(element);
    if (!layout || layout->size % alignment == 0)
        return done;
    return context.ill_formed(
        at, "dcl.array",
        "size of array element of type '{}' ({} bytes) isn't a multiple of "
        "its alignment ({} bytes)",
        element, ModelInteger{.value = layout->size},
        ModelInteger{.value = alignment});
}

Analysed<Type> DeclarationRules::simple_type_specifier(
    SyntaxElement written, Optional<AliasAlignment &> alias, bool deduces)
{
    if (written.is_identifier())
        return type_name(written, alias, deduces);
    if (written.is_node() && SimpleTypeName::accepts(written.kind()))
        return qualified_type_name(SimpleTypeName(written), alias, deduces);
    /* (a call's callee that analysis found to be a type's name) */
    if (written.is_node() && QualifiedId::accepts(written.kind()))
        if (QualifiedId id(written); id.identifier())
            return type_named_in(id.nested_name_specifier(), id.identifier(),
                                 SimpleTemplateId(), {.deduces = deduces},
                                 alias);
    if (written.is_node() && DecltypeSpecifier::accepts(written.kind()))
        return decltype_specifier(DecltypeSpecifier(written));
    if (written.is(SyntaxKind::ClangAtomicTypeSpecifier))
        return atomic_specifier(ClangAtomicTypeSpecifier(written));
    if (written.is(SyntaxKind::ClangPackIndexSpecifier))
        return pack_index_specifier(ClangPackIndexSpecifier(written));
    if (written.is(SyntaxKind::GnuTypeofSpecifier))
        return typeof_specifier(written);
    if (written.is(SyntaxKind::ClangBitIntTypeSpecifier))
        return bit_int_specifier(ClangBitIntTypeSpecifier(written), false);
    if (written.is_node() && SimpleTemplateId::accepts(written.kind()))
        return TemplateArgumentRules(*this).template_id_type(
            SimpleTemplateId(written), alias);
    if (written.is_node() && TypenameSpecifier::accepts(written.kind()))
        return typename_specifier(TypenameSpecifier(written));
    if (written.is_node() && ClangTypeTransformation::accepts(written.kind()))
        return TypeTransformationRules(context).written(
            ClangTypeTransformation(written));
    /* [dcl.spec.auto]/4 (clang's words) */
    if (written.is(SyntaxKind::PlaceholderTypeSpecifier) &&
        syntax::is_decltype_auto(PlaceholderTypeSpecifier(written)))
        return context.ill_formed(written, "dcl.spec.auto",
                                  "'decltype(auto)' not allowed here");
    if (written.is_node())
        return context.not_yet(written, syntax_kind_subclause(written.kind()),
                               syntax_kind_name(written.kind()));
    SimpleTypeKeywords keywords;
    bool added = keywords.add(written.keyword());
    if (written.extension_keyword() != ExtensionKeyword::None)
        added = keywords.add(written.extension_keyword());
    auto type = keywords.type();
    if (!added || !type || keywords.is_complex())
        return context.not_yet(written, "dcl.type.simple",
                               "this type-specifier");
    return Type::fundamental(*type);
}

/*
 * [ext:clang_pack_indexing]:
 *
 *     clang-pack-index-specifier:
 *         identifier ... [ constant-expression ]
 *
 * a simple-type-specifier: the element of a pack of types
 */
Analysed<Type>
DeclarationRules::pack_index_specifier(ClangPackIndexSpecifier written)
{
    auto [identifier, subscript] = syntax::pack_index_words(written);
    auto pack = type_name(identifier, none_value, false);
    if (!pack)
        return pack.failure();
    UnexpandedPacks named;
    unexpanded_packs(context, *pack, named);
    if (named.empty())
        return context.ill_formed(identifier, "temp.variadic",
                                  "pack indexing of what is no parameter "
                                  "pack");
    auto index = ExpressionRules(context).pack_index(subscript);
    if (!index)
        return index.failure();
    return context.pack_indexed(*pack, *index);
}

/* [impl.clang]: the typedef-names every translation unit starts with,
   reserved ([lex.name]/3) and so of no declaration: __builtin_va_list
   (x86-64 System V's array of one __va_list_tag, AAPCS64's struct
   std::__va_list, Windows' char *), __int128's, WebAssembly's __externref_t
   and the vectors of Arm's scalable extension */
static Optional<Type> predeclared_type(Context &context,
                                       SyntaxElement identifier)
{
    if (context.spells(identifier, "__int128_t"))
        return Type::fundamental(FundamentalType::Int128);
    if (context.spells(identifier, "__uint128_t"))
        return Type::fundamental(FundamentalType::UnsignedInt128);
    if (context.is_wasm() && context.spells(identifier, "__externref_t"))
        return Type::fundamental(FundamentalType::Externref);
    if (context.is_arm64())
        for (auto which = static_cast<size_t>(FundamentalType::SveInt8);
             which <= static_cast<size_t>(FundamentalType::SveUint8x2); which++)
            if (context.spells(identifier, fundamental_types[which].spelling))
                return Type::fundamental(fundamental_types[which].type);
    if (!context.spells(identifier, "__builtin_va_list"))
        return none_value;
    return context.builtin_va_list(context.location(identifier));
}

/* [lex.name]/3, [impl.clang]: a reserved name clang declares a type of before
   the program, which is not analysed: tuples of vectors of Arm's scalable
   extension and the others of a target */
static bool is_type_of_clang(Context &context, SyntaxElement identifier)
{
    size_t length = 0;
    const char *spelled = context.spelling(context.name(identifier), &length);
    std::string_view name(spelled, length);
    static constexpr auto begin = std::to_array<std::string_view>(
        {"__SV", "__clang_sv", "__clang_arm_", "__rvv_", "__builtin_",
         "__NSConstantString", "__mfp8", "__va_list_tag"});
    return std::ranges::any_of(
        begin, [&](std::string_view start) { return name.starts_with(start); });
}

/* [dcl.type.simple]/2: "A type-specifier of the form typename_opt
   nested-name-specifier_opt template-name is a placeholder for a deduced
   class type" */
Analysed<Type> DeclarationRules::template_as_type(SyntaxElement identifier,
                                                  Template of, bool deduces)
{
    if (of.is_concept() || (of.templated() != DeclarationKind::Class &&
                            of.templated() != DeclarationKind::TypeAlias))
        return context.ill_formed(identifier, "dcl.type.simple",
                                  "a type-name that names no type");
    if (deduces)
        return context.deduced_class(of);
    return context.ill_formed(identifier, "dcl.type.class.deduct",
                              "use of class template '{}' requires template "
                              "arguments",
                              Declaration(of));
}

Analysed<Type> DeclarationRules::converted_type(SyntaxElement written)
{

    AliasAlignment named;
    auto type = simple_type_specifier(written, named, true);
    /* (a decltype-specifier, typename-specifier, ... may be of one) */
    bool may_name = named || !(written.is_token() ||
                               SimpleTypeName::accepts(written.kind()) ||
                               SimpleTemplateId::accepts(written.kind()));
    if (type && may_name && !own_alignment(context, *type, named))
        context.carry_alignment(*type, Context::Carried::Cast);
    return type;
}

Checked DeclarationRules::no_deduced_class(SyntaxElement at, Type specified,
                                           const char *what)
{
    if (!specified.as_deduced_class())
        return done;
    return context.ill_formed(at, "dcl.type.class.deduct",
                              "cannot form {} deduced class template "
                              "specialization type",
                              what);
}

/* [dcl.type.simple]/1: a type-name, an identifier; [class.name]/1: a
   class-name, found by unqualified name lookup ([basic.lookup.unqual]/1) */
Analysed<Type> DeclarationRules::type_name(SyntaxElement identifier,
                                           Optional<AliasAlignment &> alias,
                                           bool deduces, bool required)
{
    auto looked_up =
        NameLookup(context).unqualified(context.name(identifier), identifier);
    if (!looked_up)
        return looked_up.failure();
    auto found = looked_up->first();
    if (!found)
        if (auto predeclared = predeclared_type(context, identifier))
            return *predeclared;
    if (!found && is_type_of_clang(context, identifier))
        return context.not_yet(identifier, "lex.name",
                               "a builtin type of the implementation");
    if (!found)
        if (auto predeclared = predeclared_type(context, identifier))
            return *predeclared;
    /* [impl.clang]: with -fms-compatibility, a dependent base's */
    if (!found) {
        DependentBaseLookup bases(context);
        auto member = bases.known_type(identifier);
        if (!member && required)
            member = bases.assumed_member(identifier);
        if (member)
            return *member;
    }
    if (!found) {
        if (!context.is_trapping())
            context.unnamed_types.unknown++;
        const char *unknown = "unknown type name '{}'";
        if (context.within.type_argument &&
            *context.within.type_argument == context.location(identifier))
            unknown = "use of undeclared identifier '{}'";
        DiagnosticText message;
        context.format(message, unknown, context.name(identifier));
        return SpellingRules(context).undeclared(
            identifier, "basic.lookup.unqual", message.text(),
            SpellingRules::Wanted::Type);
    }
    if (Checked checked =
            AccessRules(context).accessible_found(identifier, *looked_up);
        !checked)
        return checked.failure();
    if (Checked one =
            AccessRules(context).injected_unambiguous(identifier, *looked_up);
        !one)
        return one.failure();
    /* [class.pre]/2: the injected-class-name is the class's once its `{` is
       seen: before it, in the base-clause, the name is the template's */
    if (auto c = found->as_class(); c && !looked_up->is_injected() &&
                                    context.instantiation_depth == 0 &&
                                    found->scope().is_template_parameters() &&
                                    !c->members().encloses(context.scope()))
        if (auto of = Specializations(context).template_of(*c))
            return template_as_type(identifier, *of, deduces);
    if (found->as_class() || found->as_type_alias() || found->as_enumeration())
        if (Checked usable =
                available(context, context.location(identifier), *found);
            !usable)
            return usable.failure();
    return found_type(identifier, *found, alias, deduces);
}

/* the type `found`, of the name `identifier`, denotes */
Analysed<Type> DeclarationRules::found_type(SyntaxElement identifier,
                                            Declaration found,
                                            Optional<AliasAlignment &> alias,
                                            bool deduces)
{
    /* [temp.dep.type]/1: inside a class template, its name is the current
       instantiation, the pattern class (an instantiation's substitution
       makes it the specialization) */
    if (found.as_class()) {
        if (alias)
            *alias = found.symbol_attributes().alias();
        return Type::of_class(found);
    }
    /* [dcl.enum]/1: an enum-name */
    if (auto enumeration = found.as_enumeration()) {
        if (alias)
            *alias = found.symbol_attributes().alias();
        return Type::of_enumeration(*enumeration);
    }
    if (found.as_type_alias()) {
        if (alias)
            *alias = found.symbol_attributes().alias();
        return *found.as_type_alias();
    }
    /* [namespace.udecl]/20: "the name introduced by the using-declaration is
       treated as a typedef-name" */
    if (auto introduced = introduced_typename(context, found))
        return *introduced;
    if (auto of = found.as_template())
        return template_as_type(identifier, *of, deduces);
    /* [temp.param]/3: a type-parameter's identifier is a typedef-name of
       a type not known until instantiation */
    if (found.as_template_parameter() == TemplateParameterKind::Type)
        return context.template_parameter_type(
            *found.template_parameter_position());
    return context.ill_formed(identifier, "dcl.type.simple",
                              "a type-name that names no type");
}

/* [dcl.type.simple]/1: "nested-name-specifier_opt type-name": the type
   the name names in the namespace, class or enumeration the
   nested-name-specifier nominates ([basic.lookup.qual]) */
Analysed<Type>
DeclarationRules::qualified_type_name(SimpleTypeName written,
                                      Optional<AliasAlignment &> alias,
                                      bool deduces, bool needs_typename)
{
    SyntaxElement identifier = written.identifier();
    /* "nested-name-specifier 'template'_opt simple-template-id": the
       template the nested-name-specifier's region declares */
    SimpleTemplateId template_id = syntax::qualified_template_id(written);
    if (template_id)
        identifier = template_id.template_id().name();
    if (!identifier || !written.nested_name_specifier())
        return context.not_yet(written, "dcl.type.simple",
                               "this simple-type-specifier");
    return type_named_in(
        written.nested_name_specifier(), identifier, template_id,
        {.template_ = template_id &&
                      syntax::template_keyword_before(written, template_id),
         .deduces = deduces,
         .needs_typename = needs_typename},
        alias);
}

/*
 * [temp.res]/5:
 *
 *     typename-specifier:
 *         'typename' nested-name-specifier identifier
 *         'typename' nested-name-specifier 'template'_opt simple-template-id
 *
 * "A qualified name used as the name in a class-or-decltype or an
 * elaborated-type-specifier is implicitly assumed to name a type", and
 * one after typename is: the type a dependent qualifier's member names
 * in each instantiation
 */
Analysed<Type> DeclarationRules::typename_specifier(TypenameSpecifier written)
{
    SyntaxElement identifier = written.identifier();
    SimpleTemplateId template_id = written.simple_template_id();
    if (template_id)
        identifier = template_id.template_id().name();
    return type_named_in(
        written.nested_name_specifier(), identifier, template_id,
        {.typename_ = true,
         .template_ = template_id &&
                      syntax::template_keyword_before(written, template_id)});
}

/* [expr.prim.req.type]/1:
 *
 *     type-requirement:
 *         typename nested-name-specifier_opt type-name ;
 */
Analysed<Type> DeclarationRules::type_requirement(TypeRequirement written)
{
    SyntaxElement identifier = written.identifier();
    SimpleTemplateId template_id = written.type_name();
    if (template_id)
        identifier = template_id.template_id().name();
    if (NestedNameSpecifier qualifier = written.nested_name_specifier())
        return type_named_in(qualifier, identifier, template_id,
                             {.typename_ = true});
    if (template_id)
        return simple_type_specifier(template_id);
    return simple_type_specifier(identifier);
}

/* [class.qual]/2: "In a lookup in which function names are not ignored and the
   nested-name-specifier nominates a class C: if the name specified after the
   nested-name-specifier, when looked up in C, is the injected-class-name of C
   ... the name is instead considered to name the constructor of class C"
   ([impl.clang] with typename or template before it, an extension) */
Checked DeclarationRules::no_constructor_name(SyntaxElement identifier,
                                              QualifiedRegion region,
                                              const LookupResult &found,
                                              ConstructorNameContext in)
{
    if (in.class_name || region.kind() != QualifiedRegion::Kind::Class ||
        !found.is_injected() ||
        !names_own_class(found, *region.owner()->as_class()))
        return done;
    const char *what = "type";
    if (in.template_name)
        what = "template name";
    if (!in.typename_ && !in.template_)
        return context.ill_formed(identifier, "class.qual",
                                  "qualified reference to '{}' is a "
                                  "constructor name rather than a {} in this "
                                  "context",
                                  context.name(identifier), what);
    const char *keyword = "typename";
    if (in.template_)
        keyword = "template";
    context.extension_warning(
        context.location(identifier), "injected-class-name",
        "ISO C++ specifies that qualified reference to '{}' is a constructor "
        "name rather than a {} in this context, despite preceding '{}' "
        "keyword",
        context.name(identifier), what, keyword);
    if (context.is_trapping())
        return Failed{Failure::Diagnosed};
    return done;
}

/* (analysis goes on; clang's words, of its extension that a system header
   may use) */
void DeclarationRules::unused_register(SyntaxElement specifier)
{
    Location at = context.location(specifier);
    if (!context.has(LanguageFeature::RegisterStorageClass) &&
        !context.in_system_header(at) && !context.in_system_macro(at))
        context.ill_formed(at, "dcl.stc",
                           "ISO C++17 does not allow 'register' storage class "
                           "specifier");
}

bool names_own_class(const LookupResult &found, Class c)
{
    auto first = found.first();
    auto named = first->as_class();
    return named && Declaration(*named) == Declaration(c);
}

/* [dcl.type.simple], [temp.res]/5: the type `identifier` names in what
   `qualifier` nominates; of a dependent qualifier, its member's type,
   known at instantiation (without typename, in a function body only in
   [temp.res]/5's implicit typename contexts) */
Analysed<Type> DeclarationRules::type_named_in(
    NestedNameSpecifier qualifier_written, SyntaxElement identifier,
    SimpleTemplateId template_id, ConstructorNameContext in_context,
    Optional<AliasAlignment &> alias)
{
    auto named = qualifier(context, qualifier_written);
    if (!named)
        return named.failure();
    if (named->dependent) {
        /* [temp.res]/5, /6: elsewhere in a function body it names no
           type (clang's words) */
        if (!in_context.typename_ &&
            (in_context.needs_typename ||
             (!context.typename_implied && context.enclosing_return_type())))
            return context.ill_formed(identifier, "temp.res",
                                      "missing 'typename' prior to dependent "
                                      "type name '{}::{}'",
                                      *named->dependent,
                                      context.name(identifier));
        Optional<SpecializationIndex> arguments;
        if (template_id) {
            if (Checked keyword = TemplateArgumentRules::after_template_keyword(
                    context, identifier);
                !keyword)
                return keyword.failure();
            auto given = TemplateArgumentRules(*this).dependent_arguments(
                template_id.template_id().arguments());
            if (!given)
                return given.failure();
            arguments = *given;
        }
        return context.dependent_name_type(*named->dependent,
                                           context.name(identifier), arguments);
    }
    Optional<QualifiedRegion> region = named->region;
    Name name = context.name(identifier);
    auto in = QualifiedNameRules(context).lookup(*region, name, identifier);
    if (!in)
        return in.failure();
    if (Checked checked =
            AccessRules(context).accessible_found(identifier, *in);
        !checked)
        return checked.failure();
    /* clang: "no type named 'v' in namespace 'N'" when it finds nothing
       or no type */
    Optional<Declaration> found = in->first();
    /* [temp.dep.type]/6: a member of an unknown specialization, of a
       dependent base ([namespace.udecl]/20: introduced by a
       using-declaration or not) */
    if (region->kind() == QualifiedRegion::Kind::Class) {
        Class of = *region->owner()->as_class();
        /* ([temp.mem.class]/1: or of a member class defined later, as each
           specialization has it) */
        bool later = !of.is_defined() && !context.in_definition_of(of);
        bool unknown =
            !found && of.is_pattern() && (of.dependent_base_count() || later);
        Optional<SpecializationIndex> arguments;
        if (unknown && template_id) {
            auto given = TemplateArgumentRules(*this).dependent_arguments(
                template_id.template_id().arguments());
            if (!given)
                return given.failure();
            arguments = *given;
        }
        /* (one with typename names the base's type, found_type()) */
        Optional<BaseUsing> introduced;
        if (found && !template_id)
            introduced = found->as_base_using();
        if (unknown || (introduced && !introduced->typename_))
            return context.dependent_name_type(Type::of_class(of), name,
                                               arguments);
    }
    if (!found || found->as_variable() || found->as_function() ||
        found->as_namespace() || found->as_enumerator())
        return not_found_in(context, identifier, *region, "type");
    in_context.template_name = static_cast<bool>(template_id);
    if (Checked checked =
            no_constructor_name(identifier, *region, *in, in_context);
        !checked)
        return checked.failure();
    if (template_id) {
        auto of = found->as_template();
        if (in->is_injected())
            of = injected_template(*found);
        if (!of)
            return context.ill_formed(identifier, "temp.names",
                                      "'{}' is not a template", name);
        return TemplateArgumentRules(*this).template_id_type(template_id, *of,
                                                             alias);
    }
    if (Checked one =
            AccessRules(context).injected_unambiguous(identifier, *in);
        !one)
        return one.failure();
    if (!found->as_template() && found->scope().is_template_parameters())
        return context.not_yet(identifier, "temp.dep.type",
                               "a type of a template");
    if (found->as_class() || found->as_type_alias() || found->as_enumeration())
        if (Checked usable =
                available(context, context.location(identifier), *found);
            !usable)
            return usable.failure();
    return found_type(identifier, *found, alias, in_context.deduces);
}

/* the keywords Table 14 is made of, each a 2-bit field of a key */
static constexpr std::array table_14_keywords{
    StandardKeyword::Char,    StandardKeyword::Char8T,
    StandardKeyword::Char16T, StandardKeyword::Char32T,
    StandardKeyword::Bool,    StandardKeyword::Unsigned,
    StandardKeyword::Signed,  StandardKeyword::Int,
    StandardKeyword::Short,   StandardKeyword::Long,
    StandardKeyword::WcharT,  StandardKeyword::Float,
    StandardKeyword::Double,  StandardKeyword::Void,
};
static_assert(2 * table_14_keywords.size() <= 30);
/* [ext:gnu_int128]: the field of __int128, after the table's keywords */
static constexpr uint32_t int128_field = 2 * table_14_keywords.size();

/* the field of a keyword in a key; 32 (no field: a shift by it is no
   constant expression) for a keyword not among them */
static constexpr uint32_t field_of(StandardKeyword keyword)
{
    uint32_t field = 0;
    for (StandardKeyword k : table_14_keywords) {
        if (k == keyword)
            return field;
        field += 2;
    }
    return 32;
}

/* a row's key: its keywords counted, each in its field */
static constexpr uint32_t key_of(std::initializer_list<StandardKeyword> row)
{
    uint32_t key = 0;
    for (StandardKeyword k : row)
        key += 1u << field_of(k);
    return key;
}

/* [dcl.type.simple]/2, Table 14 "simple-type-specifiers and the types they
   specify": its rows of keywords, in the table's order (the rows of a
   type-name, simple-template-id, decltype-specifier, placeholder and
   template-name are rules of their own) */
using Kw = StandardKeyword;
struct Table14Row {
    uint32_t key;
    FundamentalType type;
};
static constexpr Table14Row row(FundamentalType type,
                                std::initializer_list<StandardKeyword> keywords)
{
    return {.key = key_of(keywords), .type = type};
}
static constexpr std::array table_14{
    row(FundamentalType::Char, {Kw::Char}),
    row(FundamentalType::UnsignedChar, {Kw::Unsigned, Kw::Char}),
    row(FundamentalType::SignedChar, {Kw::Signed, Kw::Char}),
    row(FundamentalType::Char8T, {Kw::Char8T}),
    row(FundamentalType::Char16T, {Kw::Char16T}),
    row(FundamentalType::Char32T, {Kw::Char32T}),
    row(FundamentalType::Bool, {Kw::Bool}),
    row(FundamentalType::UnsignedInt, {Kw::Unsigned}),
    row(FundamentalType::UnsignedInt, {Kw::Unsigned, Kw::Int}),
    row(FundamentalType::Int, {Kw::Signed}),
    row(FundamentalType::Int, {Kw::Signed, Kw::Int}),
    row(FundamentalType::Int, {Kw::Int}),
    row(FundamentalType::UnsignedShortInt, {Kw::Unsigned, Kw::Short, Kw::Int}),
    row(FundamentalType::UnsignedShortInt, {Kw::Unsigned, Kw::Short}),
    row(FundamentalType::UnsignedLongInt, {Kw::Unsigned, Kw::Long, Kw::Int}),
    row(FundamentalType::UnsignedLongInt, {Kw::Unsigned, Kw::Long}),
    row(FundamentalType::UnsignedLongLongInt,
        {Kw::Unsigned, Kw::Long, Kw::Long, Kw::Int}),
    row(FundamentalType::UnsignedLongLongInt,
        {Kw::Unsigned, Kw::Long, Kw::Long}),
    row(FundamentalType::LongInt, {Kw::Signed, Kw::Long, Kw::Int}),
    row(FundamentalType::LongInt, {Kw::Signed, Kw::Long}),
    row(FundamentalType::LongLongInt,
        {Kw::Signed, Kw::Long, Kw::Long, Kw::Int}),
    row(FundamentalType::LongLongInt, {Kw::Signed, Kw::Long, Kw::Long}),
    row(FundamentalType::LongLongInt, {Kw::Long, Kw::Long, Kw::Int}),
    row(FundamentalType::LongLongInt, {Kw::Long, Kw::Long}),
    row(FundamentalType::LongInt, {Kw::Long, Kw::Int}),
    row(FundamentalType::LongInt, {Kw::Long}),
    row(FundamentalType::ShortInt, {Kw::Signed, Kw::Short, Kw::Int}),
    row(FundamentalType::ShortInt, {Kw::Signed, Kw::Short}),
    row(FundamentalType::ShortInt, {Kw::Short, Kw::Int}),
    row(FundamentalType::ShortInt, {Kw::Short}),
    row(FundamentalType::WcharT, {Kw::WcharT}),
    row(FundamentalType::Float, {Kw::Float}),
    row(FundamentalType::Double, {Kw::Double}),
    row(FundamentalType::LongDouble, {Kw::Long, Kw::Double}),
    row(FundamentalType::Void, {Kw::Void}),
    /* [ext:gnu_int128]: __int128, signed __int128 and unsigned __int128 */
    Table14Row{.key = 1u << int128_field, .type = FundamentalType::Int128},
    Table14Row{.key = key_of({Kw::Signed}) + (1u << int128_field),
               .type = FundamentalType::Int128},
    Table14Row{.key = key_of({Kw::Unsigned}) + (1u << int128_field),
               .type = FundamentalType::UnsignedInt128},
};

/* the index of the row of key, table_14.size() for none */
static constexpr uint32_t row_index(uint32_t key)
{
    uint32_t i = 0;
    while (i < table_14.size() && table_14[i].key != key)
        i++;
    return i;
}

/* the table is closed under taking a keyword away (every part of a row is
   a row): a decl-specifier-seq that is no row yet can become none, so the
   [dcl.type]/2 check can be made after each keyword */
static constexpr bool table_14_is_closed()
{
    for (const auto &row : table_14)
        for (uint32_t field = 0; field < 32; field += 2)
            if (((row.key >> field) & 3) &&
                row_index(row.key - (1u << field)) == table_14.size() &&
                row.key != 1u << field)
                return false;
    return true;
}
static_assert(table_14_is_closed());

bool SimpleTypeKeywords::add(StandardKeyword keyword)
{
    uint32_t field = field_of(keyword);
    if (field == 32)
        return false;
    /* (a field saturates: three of a keyword are no row) */
    if (((key >> field) & 3) < 3)
        key += 1u << field;
    return true;
}

const char *SimpleTypeKeywords::repeated(StandardKeyword keyword) const
{
    uint32_t field = field_of(keyword);
    if (field == 32 || !((key >> field) & 3))
        return "";
    switch (keyword) {
    case StandardKeyword::Short:
        return "short";
    case StandardKeyword::Signed:
        return "signed";
    case StandardKeyword::Unsigned:
        return "unsigned";
    default:
        return "";
    }
}

bool SimpleTypeKeywords::signedness_only() const
{
    bool none = key == 0;
    bool one = key == key_of({StandardKeyword::Signed}) ||
               key == key_of({StandardKeyword::Unsigned});
    return (none || one) && alone_count == 0 && complexes == 0;
}

bool SimpleTypeKeywords::add(ExtensionKeyword keyword)
{
    switch (keyword) {
    case ExtensionKeyword::Int128:
        if (((key >> int128_field) & 3) < 3)
            key += 1u << int128_field;
        return true;
    /* [ext:microsoft_type_keywords]: long long (clang's name of it) */
    case ExtensionKeyword::Int64:
        return add(StandardKeyword::Long) && add(StandardKeyword::Long);
    case ExtensionKeyword::Complex:
        /* (clang warns of a repeated one and takes it once) */
        complexes = 1;
        return true;
    case ExtensionKeyword::Float16:
        alone = FundamentalType::Float16;
        alone_count++;
        return true;
    case ExtensionKeyword::Bfloat16:
        alone = FundamentalType::Bfloat16;
        alone_count++;
        return true;
    /* [ext:clang_float16] */
    case ExtensionKeyword::Fp16:
        alone = FundamentalType::Fp16;
        alone_count++;
        return true;
    /* [ext:gnu_float128] */
    case ExtensionKeyword::Float128:
        alone = FundamentalType::Float128;
        alone_count++;
        return true;
    default:
        return false;
    }
}

Optional<FundamentalType> SimpleTypeKeywords::type() const
{
    /* [ext:gnu_complex]: _Complex alone is _Complex double (clang's
       extension) */
    if (complexes == 1 && alone_count == 0 && key == 0)
        return FundamentalType::Double;
    /* [ext:clang_float16]: _Float16 and __bf16 combine with no other
       keyword */
    if (alone_count == 1 && key == 0)
        return alone;
    if (alone_count != 0)
        return none_value;
    uint32_t i = row_index(key);
    if (i == table_14.size())
        return none_value;
    return table_14[i].type;
}

ThreadStorage DeclSpecifiers::thread_storage() const
{
    if (!thread_)
        return ThreadStorage::None;
    if (thread_.is(StandardKeyword::ThreadLocal) || thread_by_code)
        return ThreadStorage::Dynamic;
    return ThreadStorage::Static;
}

const char *DeclarationRules::thread_word(SyntaxElement specifier) const
{
    if (specifier.is(StandardKeyword::ThreadLocal))
        return "thread_local";
    if (specifier.is_identifier())
        return "__declspec(thread)";
    OwnedBuffer written;
    if (context.spelling(specifier, written.get()) == strlen("__thread"))
        return "__thread";
    return "_Thread_local";
}

/* [dcl.stc]/1: thread_local; [ext:gnu_thread_local],
   [ext:clang_c11_thread_local]: __thread, _Thread_local (clang's words) */
Checked
DeclarationRules::thread_specifier(SyntaxElement specifier,
                                   Optional<DeclSpecifiers &> specifiers)
{
    if (!specifiers)
        return context.ill_formed(specifier, "dcl.stc",
                                  "'{}' is only allowed on variable "
                                  "declarations",
                                  thread_word(specifier));
    if (!specifiers->thread_allowed)
        return context.not_yet(specifier, "basic.stc.thread",
                               "thread storage duration here");
    if (specifiers->thread_) {
        if (strcmp(thread_word(specifiers->thread_), thread_word(specifier)))
            return context.ill_formed(specifier, "dcl.stc",
                                      "cannot combine with previous '{}' "
                                      "declaration specifier",
                                      thread_word(specifiers->thread_));
        context.extension_warning(
            context.location(specifier), "duplicate-decl-specifier",
            "duplicate '{}' declaration specifier", thread_word(specifier));
    }
    specifiers->thread_ = specifier;
    specifiers->thread_by_code =
        specifier.is_identifier() && context.microsoft_layout();
    return done;
}

/* [dcl.stc]/1: "At most one storage-class-specifier shall appear in a
   given decl-specifier-seq" (one with typedef: a syntax error) */
static Checked storage_class_specifier(Context &context,
                                       SyntaxElement specifier,
                                       Optional<DeclSpecifiers &> specifiers)
{
    /* [dcl.stc]/4, /5: no static or extern "function parameters" (nor
       mutable: /8) */
    if (!specifiers) {
        return context.ill_formed(
            specifier, "dcl.stc",
            "a storage-class-specifier where no variable or "
            "function is declared");
    }
    if (specifiers->storage.kind != StorageClass::None) {
        return context.ill_formed(specifier, "dcl.stc",
                                  "a second storage-class-specifier");
    }
    /* [dcl.link]/8: of "A declaration directly contained in a
       linkage-specification": "Such a declaration shall not specify a
       storage class."
       ([impl.clang]: extern is one it may) */
    if (specifier.is(StandardKeyword::Static) && context.linkage_directly() &&
        context.scope().kind() == ScopeKind::Namespace)
        return context.ill_formed(specifier, "dcl.link",
                                  "cannot combine with previous 'extern' "
                                  "declaration specifier");
    specifiers->storage.at = specifier;
    specifiers->storage.kind = StorageClass::Static;
    if (specifier.is(StandardKeyword::Extern))
        specifiers->storage.kind = StorageClass::Extern;
    if (specifier.is(StandardKeyword::Mutable))
        specifiers->storage.kind = StorageClass::Mutable;
    return done;
}

void DeclarationRules::carry_alias(Type declared, AliasAlignment alias,
                                   bool function)
{
    if (!alias)
        return;
    if (auto type = declared.as_function_type()) {
        declared = type->return_type();
        function = true;
    }
    if (function)
        context.carry_alignment(declared, Context::Carried::Result);
    /* (a pointer to one of an array's elements) */
    if (declared.as_array())
        context.carry_alignment(declared, Context::Carried::Pointee);
    declared = declared.element_type();
    if (auto reference = declared.as_reference())
        context.carry_alignment(reference->referred(),
                                Context::Carried::Pointee);
    while (auto pointer = declared.as_pointer()) {
        declared = pointer->pointee();
        context.carry_alignment(declared, Context::Carried::Pointee);
    }
}

Checked DeclarationRules::take_alias(DeclaratorMeaning &meaning, Type specified,
                                     AliasAlignment alias, bool object)
{
    carry_alias(meaning.type, alias, meaning.function);
    if (!alias || meaning.function || meaning.type.as_function_type() ||
        (!object && meaning.type.as_reference()))
        return done;
    AliasAlignment kept = kept_alias(specified, meaning.type, alias);
    if (!kept)
        return done;
    if (Checked divides =
            aligned_elements(meaning.id, specified, meaning.type, kept);
        !divides)
        return divides;
    SymbolAttributes &asked = meaning.effects.symbol;
    if (kept.dependent) {
        if (asked.dependent_alignment)
            return context.not_yet(meaning.id, "dcl.align",
                                   "a second dependent alignment");
        asked.dependent_alignment = kept.dependent;
        asked.dependent_of_alias = true;
        return done;
    }
    asked.alias_alignment = kept.bytes;
    /* (an object is at least as aligned as its type: a smaller alignment
       is kept for alignof and for what is reached through it) */
    if (!object || meaning.type.as_reference())
        return done;
    Type element = meaning.type.element_type();
    if (!element.is_dependent())
        if (auto natural = context.layout(element);
            natural && kept.bytes > natural->alignment)
            asked.alignment = std::max(asked.alignment, kept.bytes);
    return done;
}

bool own_alignment(const Context &context, Type type, AliasAlignment named)
{
    if (!named.bytes || named.dependent || type.is_dependent())
        return false;
    auto natural = context.layout(type);
    return natural && named.bytes == natural->alignment;
}

/* a variable's or member's own: a reference one of none may still refer to
   an object of a typedef-name's */
static Optional<AliasAlignment> declared_alias(const Context &context,
                                               AliasAlignment alias, Type type)
{
    if (!alias && type.as_reference() &&
        context.carries_alignment(type.as_reference()->referred(),
                                  Context::Carried::Pointee))
        return none_value;
    return alias;
}

/* of two operands' common type: what both have */
static Optional<AliasAlignment> common_alias(const Context &context,
                                             Expression a, Expression b)
{
    Optional<AliasAlignment> one = expression_alias(context, a);
    Optional<AliasAlignment> other = expression_alias(context, b);
    if (!one || !other)
        return none_value;
    if (one->bytes != other->bytes)
        return AliasAlignment{};
    return one;
}

/* of what `pointer` points to */
static Optional<AliasAlignment> pointee_alias(const Context &context,
                                              Expression pointer)
{
    while ((pointer.kind() == ExpressionKind::Conversion &&
            !pointer.is_explicit()) ||
           pointer.kind() == ExpressionKind::LvalueToRvalue)
        pointer = pointer.operand();
    if (pointer.type().as_array())
        return expression_alias(context, pointer);
    AliasAlignment own;
    switch (pointer.kind()) {
    case ExpressionKind::AddressOf:
        return expression_alias(context, pointer.operand());
    case ExpressionKind::Binary:
        if (pointer.left().type().as_pointer() ||
            pointer.left().type().as_array())
            return pointee_alias(context, pointer.left());
        return pointee_alias(context, pointer.right());
    case ExpressionKind::Name:
        if (auto variable = pointer.named().as_variable())
            own = variable->symbol_attributes().alias();
        break;
    case ExpressionKind::Member:
        own = pointer.accessed_member().symbol_attributes().alias();
        break;
    default:
        return none_value;
    }
    auto type = pointer.type().as_pointer();
    if (!own && type &&
        context.carries_alignment(type->pointee(), Context::Carried::Pointee))
        return none_value;
    return own;
}

/* the function parameter of a template's specialization, or of its pattern,
   that `variable` is was declared as a template parameter alone: its type is
   the template argument */
static bool of_template_argument(Variable variable)
{
    if (variable.type().without_reference().as_template_parameter())
        return true;
    /* (one of a declaration being substituted, whose function is not made) */
    if (auto from = Declaration(variable).instantiated_from())
        if (auto declared = from->as_variable())
            return static_cast<bool>(
                declared->type().without_reference().as_template_parameter());
    Scope scope = Declaration(variable).scope();
    auto made = scope.function();
    if (!made)
        return false;
    auto from = Declaration(*made).instantiated_from();
    if (auto special = made->specialization())
        from = special->of().definition().pattern();
    Optional<Function> pattern;
    if (from)
        pattern = from->as_function();
    if (!pattern || !pattern->parameter_scope())
        return false;
    /* (the same named parameters in both scopes, but for a pack's) */
    auto written = pattern->parameter_scope()->begin();
    for (Declaration parameter : scope) {
        if (written == pattern->parameter_scope()->end())
            return false;
        auto declared = (*written).as_variable();
        if (!declared || declared->type().as_pack_expansion())
            return false;
        if (parameter == Declaration(variable))
            return static_cast<bool>(
                declared->type().without_reference().as_template_parameter());
        ++written;
    }
    return false;
}

/* [impl.clang] a template argument's type is without its typedef-names: the
   result of a call of `callee`, of such a type, is of none */
static bool called_through_argument(Expression callee)
{
    while (
        callee.kind() == ExpressionKind::LvalueToRvalue ||
        callee.kind() == ExpressionKind::Indirection ||
        (callee.kind() == ExpressionKind::Conversion && !callee.is_explicit()))
        callee = callee.operand();
    if (callee.kind() != ExpressionKind::Name)
        return false;
    auto variable = callee.named().as_variable();
    return variable && of_template_argument(*variable);
}

Optional<AliasAlignment> expression_alias(const Context &context, Expression e)
{
    if (!context.has_realigned(e.type()))
        return AliasAlignment{};
    switch (e.kind()) {
    case ExpressionKind::Literal:
    case ExpressionKind::StringLiteral:
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
    case ExpressionKind::Noexcept:
    case ExpressionKind::OffsetOf:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::ConstantProbe:
    case ExpressionKind::Logical:
        return AliasAlignment{};
    case ExpressionKind::Name:
        if (auto variable = e.named().as_variable()) {
            /* ([dcl.struct.bind]: of the element's declared type) */
            if (variable->binding())
                return none_value;
            return declared_alias(context,
                                  variable->symbol_attributes().alias(),
                                  variable->type());
        }
        return AliasAlignment{};
    case ExpressionKind::Member:
        return declared_alias(context,
                              e.accessed_member().symbol_attributes().alias(),
                              e.accessed_member().type());
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Materialize:
    case ExpressionKind::Unary:
    case ExpressionKind::PostIncrement:
        return expression_alias(context, e.operand());
    case ExpressionKind::Assignment:
        return expression_alias(context, e.assigned_object());
    case ExpressionKind::Comma:
        return expression_alias(context, e.right());
    case ExpressionKind::Conditional:
        return common_alias(context, e.if_true(), e.if_false());
    case ExpressionKind::Binary:
    case ExpressionKind::Elementwise:
        return common_alias(context, e.left(), e.right());
    case ExpressionKind::Aggregate:
    case ExpressionKind::Construct:
        /* (of the type named, as a cast is) */
        if (context.carries_alignment(e.type(), Context::Carried::Cast))
            return none_value;
        return AliasAlignment{};
    case ExpressionKind::Conversion:
        /* (of the type the cast names, whatever its operand's is) */
        if (e.is_explicit()) {
            if (context.carries_alignment(e.type(), Context::Carried::Cast))
                return none_value;
            return AliasAlignment{};
        }
        if (e.operand().type().unqualified() == e.type().unqualified())
            return expression_alias(context, e.operand());
        return AliasAlignment{};
    case ExpressionKind::IndirectCall:
        if (called_through_argument(e.callee()))
            return AliasAlignment{};
        return none_value;
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
        if (context.carries_alignment(e.type(), Context::Carried::Result))
            return none_value;
        return AliasAlignment{};
    case ExpressionKind::Indirection:
        return pointee_alias(context, e.operand());
    default:
        return none_value;
    }
}

} // namespace cplusplus::sema

} // extern "C++"
