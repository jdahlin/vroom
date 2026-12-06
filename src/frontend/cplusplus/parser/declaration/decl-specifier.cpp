/*
 * decl-specifier.cpp: [dcl.spec] Specifiers, with [dcl.stc], [dcl.fct.spec],
 * [dcl.typedef], [dcl.constexpr], [dcl.constinit], [dcl.inline] (each a
 * keyword) and [dcl.type] with [dcl.type.simple], [dcl.type.elab],
 * [dcl.type.decltype], [dcl.spec.auto]: the type-specifiers.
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
 *
 *     decl-specifier-seq:
 *         decl-specifier attribute-specifier-seq_opt
 *         decl-specifier decl-specifier-seq
 */
#include "../../cplusplus-internal.h"

namespace cplusplus
{
namespace
{

/*
 * The name at tokens[ahead ...]: ::_opt (name ::)* name, where a name is an
 * identifier or a simple-template-id (template_opt after a '::'), looked
 * up as [basic.lookup.unqual] and [basic.lookup.qual] say.  *length is how
 * many tokens it has.  A name after a class's nested-name-specifier is
 * looked up in the class when the parser knows its members
 * ([class.qual]/1); after a type that depends on a template parameter it
 * is a member of an unknown specialization ([temp.dep.type]/6); after any
 * other type it is unknown.
 *
 * A name followed by < is a template-id when [temp.names]/2 says it names a
 * template (names_template): its template-argument-list is skipped by its
 * brackets, not parsed.  [temp.names]/4: a < after a member of an unknown
 * specialization begins a template-argument-list only after the keyword
 * template.  With template_ids, a < after any other name makes the name
 * unknown (a declaration's caller cannot tell a type from what follows).
 */
/* [temp.dep.type]/1: whether a template-argument-list, the tokens from
   first to end (its '<' and '>' included), names a template parameter or
   a dependent name: the specialization is then dependent, and so are the
   members it has ([temp.res]/4: not types without typename) */
static bool arguments_dependent(parser &p, unsigned first, unsigned end)
{
    for (unsigned i = first + 1; i + 1 < end; i++) {
        if (!p.at_identifier(i) ||
            p.at(preprocessing_op_or_punc::COLON_COLON, i - 1))
            continue;
        scope_index found = 0;
        bool found_dependent = false;
        p.names.lookup_unqualified(p.tokens.identifier(p.position + i), found,
                                   found_dependent);
        if (found_dependent)
            return true;
    }
    return false;
}

name_class classify(parser &p, unsigned ahead, unsigned *length,
                    bool template_ids)
{
    unsigned i = ahead;
    scope_index scope = p.names.current();
    bool qualified = false;
    if (p.at(preprocessing_op_or_punc::COLON_COLON, i)) {
        scope = declared_names::global_namespace;
        qualified = true;
        i++;
    }
    /* the class the nested-name-specifier so far names, whether the parser
       knows its members (its region is scope), and whether it is a
       dependent type */
    uint32_t class_name = 0;
    bool class_known = false, dependent = false;
    for (;;) {
        bool template_keyword = false;
        if (qualified && p.at(standard_keyword::template_, i)) {
            template_keyword = true;
            i++;
        }
        if (!p.at_identifier(i)) {
            *length = i - ahead;
            if (p.at(preprocessing_op_or_punc::TILDE, i) && class_name)
                return name_class::constructor;
            if (qualified && p.at(standard_keyword::operator_, i))
                return name_class::not_a_type;
            if (qualified)
                return name_class::unknown;
            return name_class::none;
        }
        uint32_t name = p.tokens.identifier(p.position + i);
        if (class_name) {
            /* [class.qual]/2: "the name is instead considered to name the
               constructor of class C" */
            *length = i + 1 - ahead;
            if (name == class_name &&
                (p.at(preprocessing_op_or_punc::LEFT_PARENTHESIS, i + 1) ||
                 p.at_attribute_specifier(i + 1)))
                return name_class::constructor;
        }
        bool opaque = class_name && !class_known;
        scope_index found = 0;
        name_kind kind = name_kind::not_declared;
        bool found_dependent = false;
        if (!opaque) {
            /* [basic.lookup.qual]/1: before a :: only namespaces, types
               and templates count */
            bool nested = p.at(preprocessing_op_or_punc::COLON_COLON, i + 1);
            /* a member class of an explicit specialization
               (MT<d::Obj>::Y::Y, LLVM's dsymutil YamlDMO) */
            if (qualified && nested)
                kind = p.lookup_qualified_or_specialization(
                    scope, name, found, found_dependent, true);
            else if (qualified)
                kind = p.lookup_qualified_or_specialization(scope, name, found,
                                                            found_dependent);
            else if (nested)
                kind = p.names.lookup_unqualified_nested(name, found,
                                                         found_dependent);
            else
                kind = p.names.lookup_unqualified(name, found, found_dependent);
            /* [ext:gnu_library_builtins] a builtin function clang declares
               at its first use: a function's name, no type */
            if (!qualified && kind == name_kind::not_declared &&
                p.names_compiler_builtin(name))
                kind = name_kind::function;
        }
        unsigned after = i + 1;
        bool arguments = false;
        /* a member of a type the parser cannot look into (or whose base is
           dependent, so lookup finds nothing in it) that is not dependent
           (an alias of a specialization), so written without template:
           [temp.names]/2 makes it a template-name when lookup finds a
           template, and a name that classes declare only as member class
           or alias templates is taken to be one, naming a type */
        bool member_type_template =
            (opaque || (qualified && kind == name_kind::not_declared)) &&
            !dependent && p.names.declared_only_as_member_type_template(name);
        if (p.at(preprocessing_op_or_punc::LESS, after) &&
            ((opaque && template_keyword) || member_type_template ||
             (!opaque &&
              p.names_template(kind, qualified, template_keyword)))) {
            unsigned end = p.angle_group_end(after);
            if (!end) {
                *length = after - ahead;
                return name_class::unknown;
            }
            if (p.at(preprocessing_op_or_punc::COLON_COLON, end) &&
                arguments_dependent(p, after, end))
                dependent = true;
            after = end;
            arguments = true;
        }
        if (p.at(preprocessing_op_or_punc::COLON_COLON, after)) {
            if (opaque) {
                /* [temp.res]/4: "In a nested-name-specifier that
                   immediately contains a nested-name-specifier that depends
                   on a template parameter, the identifier or
                   simple-template-id is implicitly assumed to name a type" */
                /* (in the reading that takes an unknown name for a type,
                   [dcl.ambig.res]/2, the whole qualified name is the
                   name) */
                if (!dependent && !(member_type_template && arguments) &&
                    !p.unknown_names_are_types) {
                    *length = after - ahead;
                    return name_class::unknown;
                }
                class_name = name;
            } else if (kind == name_kind::namespace_name && !arguments) {
                scope = found;
                class_name = 0;
            } else if (kind == name_kind::type_name ||
                       kind == name_kind::template_name) {
                class_name = name;
                /* [temp.dep.type]/1: a typedef-name of the current
                   instantiation is dependent, but its members are known */
                class_known =
                    found &&
                    (p.names.kind_of(found) == scope_kind::class_ ||
                     p.names.kind_of(found) == scope_kind::enumeration) &&
                    (!found_dependent || p.names.encloses_current(found));
                if (class_known)
                    scope = found;
                dependent = dependent || (found_dependent && !class_known);
            } else if (kind == name_kind::not_declared &&
                       (template_keyword || (class_name && dependent) ||
                        (member_type_template && arguments) ||
                        p.unknown_names_are_types)) {
                /* [temp.dep.type]/6: a member the parser finds nothing for
                   in a dependent specialization is a member of an unknown
                   specialization, and so are its members */
                class_name = name;
                class_known = false;
            } else {
                *length = after - ahead;
                return name_class::unknown;
            }
            qualified = true;
            i = after + 1;
            continue;
        }
        *length = after - ahead;
        if (opaque) {
            if (member_type_template && arguments)
                return name_class::type;
            if (!dependent)
                return name_class::unknown;
            return name_class::dependent;
        }
        if (arguments) {
            if (member_type_template)
                return name_class::type;
            switch (kind) {
            case name_kind::template_name:
                return name_class::type;
            case name_kind::concept_name:
                return name_class::concept_;
            case name_kind::not_declared:
                return name_class::unknown;
            default:
                return name_class::not_a_type;
            }
        }
        /* a variable's or an enumerator's name followed by < is no
           template-name ([temp.names]/2): (v < 2) is an expression */
        if (template_ids && p.at(preprocessing_op_or_punc::LESS, after) &&
            kind != name_kind::other)
            return name_class::unknown;
        /* nested-name-specifier template identifier with no
           template-argument-list names a template, not a type: a template
           template argument's id-expression ([temp.arg.template]/1,
           [temp.names]/5) */
        if (template_keyword)
            return name_class::not_a_type;
        switch (kind) {
        case name_kind::type_name:
        /* a class template's name alone: its injected-class-name in its
           scope ([temp.local]/1), or a placeholder for a deduced class type
           ([dcl.type.class.deduct]) */
        case name_kind::template_name:
            return name_class::type;
        case name_kind::concept_name:
            return name_class::concept_;
        case name_kind::not_declared:
            /* [temp.dep.type]/6: a member of a dependent specialization the
               parser finds nothing for (the primary template is incomplete,
               or the member is a base's) is a member of an unknown
               specialization: no type without typename ([temp.res]/4) */
            if (class_name && dependent)
                return name_class::dependent;
            /* [temp.res]/4 (as above): a member the parser finds nothing for
               in a specialization of a class template whose base is its
               parameter (template<class B> struct M : B) is the argument's:
               no type without typename.  M<A, I>::initialize(x); is a call,
               not a declaration */
            if (class_name && class_known && p.names.has_dependent_base(scope))
                return name_class::dependent;
            return name_class::unknown;
        default:
            return name_class::not_a_type;
        }
    }
}

/* the decl-specifiers that are no type-specifiers: storage-class-specifier
   ([dcl.stc]), function-specifier ([dcl.fct.spec]: virtual,
   explicit-specifier) and the keywords of [dcl.spec]/1 (friend among them) */
bool is_non_type_decl_specifier(standard_keyword k)
{
    switch (k) {
    case standard_keyword::static_:
    case standard_keyword::thread_local_:
    case standard_keyword::extern_:
    case standard_keyword::mutable_:
    case standard_keyword::register_:
    case standard_keyword::typedef_:
    case standard_keyword::constexpr_:
    case standard_keyword::consteval_:
    case standard_keyword::constinit_:
    case standard_keyword::inline_:
    case standard_keyword::friend_:
    case standard_keyword::virtual_:
    case standard_keyword::explicit_:
        return true;
    default:
        return false;
    }
}

/*
 * [dcl.type]/2: "As a general rule, at most one defining-type-specifier is
 * allowed in the complete decl-specifier-seq of a declaration or in a
 * defining-type-specifier-seq, and at most one type-specifier is allowed in
 * a type-specifier-seq. The only exceptions to this rule are the
 * following:
 *   - const can be combined with any type specifier except itself.
 *   - volatile can be combined with any type specifier except itself.
 *   - signed or unsigned can be combined with char, long, short, or int.
 *   - short or long can be combined with int.
 *   - long can be combined with double.
 *   - long can be combined with long."
 */
struct type_specifier_count {
    unsigned const_ = 0, volatile_ = 0, sign = 0, short_ = 0, long_ = 0;
    /* char, int, double, and every other defining-type-specifier */
    unsigned char_ = 0, int_ = 0, double_ = 0, other = 0;

    /* [ext:gnu_int128]: __int128, with signed or unsigned only */
    unsigned int128 = 0;
    /* [ext:gnu_float128]: __float128, alone */
    unsigned float128 = 0;
    /* [ext:clang_bit_int]: _BitInt(N), with signed or unsigned only (it is
       also counted in other) */
    unsigned bit_int = 0;

    unsigned base() const
    {
        return char_ + int_ + double_ + other + int128 + float128;
    }

    /* adds the specifier: false if the sequence now breaks the rule */
    bool add(standard_keyword k, extension_keyword ext)
    {
        /* [ext:gnu_complex]: a modifier, which analysis checks */
        if (ext == extension_keyword::complex)
            return true;
        if (ext == extension_keyword::float128) {
            float128++;
            return float128 == 1 && !char_ && !int_ && !double_ && !other &&
                   !short_ && !long_ && !sign && !int128;
        }
        if (ext == extension_keyword::int128) {
            int128++;
            return int128 == 1 && !char_ && !int_ && !double_ && !other &&
                   !short_ && !long_ && !float128;
        }
        if (ext == extension_keyword::bit_int) {
            bit_int++;
            other++;
            return base() == 1 && !short_ && !long_;
        }
        switch (k) {
        case standard_keyword::const_:
            return ++const_ == 1;
        case standard_keyword::volatile_:
            return ++volatile_ == 1;
        case standard_keyword::signed_:
        case standard_keyword::unsigned_:
            sign++;
            break;
        case standard_keyword::short_:
            short_++;
            break;
        case standard_keyword::long_:
            long_++;
            break;
        case standard_keyword::char_:
            char_++;
            break;
        case standard_keyword::int_:
            int_++;
            break;
        case standard_keyword::double_:
            double_++;
            break;
        default:
            other++;
            break;
        }
        if (base() > 1 || sign > 1 || short_ > 1 || long_ > 2 ||
            (short_ && long_))
            return false;
        if (sign && (double_ || other > bit_int || float128))
            return false;
        if ((short_ || long_) && (char_ || other || int128 || float128))
            return false;
        if (short_ && double_)
            return false;
        if (double_ && long_ > 1)
            return false;
        return true;
    }
};
} // namespace

VPRIV bool is_simple_type_keyword(standard_keyword k)
{
    switch (k) {
    case standard_keyword::char_:
    case standard_keyword::char8_t_:
    case standard_keyword::char16_t_:
    case standard_keyword::char32_t_:
    case standard_keyword::wchar_t_:
    case standard_keyword::bool_:
    case standard_keyword::short_:
    case standard_keyword::int_:
    case standard_keyword::long_:
    case standard_keyword::signed_:
    case standard_keyword::unsigned_:
    case standard_keyword::float_:
    case standard_keyword::double_:
    case standard_keyword::void_:
        return true;
    default:
        return false;
    }
}

name_class parser::classify_name(unsigned ahead, unsigned *length,
                                 bool template_ids)
{
    return classify(*this, ahead, length, template_ids);
}

bool parser::type_name_follows(unsigned ahead)
{
    unsigned length = 0;
    return classify_name(ahead, &length) == name_class::type;
}

/* whether a decl-specifier-seq starts at the current token (for
   [dcl.ambig.res]: whether a parameter-declaration-clause could start) */
bool parser::at_decl_specifier(bool unknown_names)
{
    standard_keyword k = keyword_of(peek());
    if (is_simple_type_keyword(k) || is_non_type_decl_specifier(k))
        return true;
    switch (k) {
    case standard_keyword::const_:
    case standard_keyword::volatile_:
    case standard_keyword::auto_:
    case standard_keyword::decltype_:
    case standard_keyword::class_:
    case standard_keyword::struct_:
    case standard_keyword::union_:
    case standard_keyword::enum_:
    case standard_keyword::typename_:
        return true;
    case standard_keyword::extension:
        /* a keyword that is a literal (__null) is an operand, and so is
           one that only an expression begins (__builtin_offsetof) */
        return peek().literal == literal_kind::none &&
               !at_expression_extension_keyword();
    default:
        break;
    }
    unsigned length = 0;
    name_class c = classify_name(0, &length);
    /* a type-constraint before auto: a placeholder-type-specifier */
    if (c == name_class::concept_)
        return at(standard_keyword::auto_, length) ||
               at(standard_keyword::decltype_, length);
    return c == name_class::type || (unknown_names && c == name_class::unknown);
}

/*
 * decl-specifier-seq, or with type_specifiers_only a
 * defining-type-specifier-seq ([dcl.type]/1):
 *
 *     defining-type-specifier-seq:
 *       defining-type-specifier attribute-specifier-seq_opt
 *       defining-type-specifier defining-type-specifier-seq
 *
 *     defining-type-specifier:
 *         type-specifier
 *         class-specifier
 *         enum-specifier
 *
 *     type-specifier:
 *       simple-type-specifier
 *       elaborated-type-specifier
 *       typename-specifier
 *       cv-qualifier
 *
 * [dcl.spec]/3: "If a type-name is encountered while parsing a
 * decl-specifier-seq, it is interpreted as part of the decl-specifier-seq
 * if and only if there is no previous defining-type-specifier other than a
 * cv-qualifier in the decl-specifier-seq."  Which combinations of
 * specifiers are allowed ([dcl.type]/2, [dcl.spec]/2) is a semantic rule,
 * not checked here.  Nothing (0, no failure) when there is no specifier.
 */
node_index parser::decl_specifier_seq(decl_specifier_facts &facts,
                                      bool type_specifiers_only)
{
    size_t mark = begin_node();
    token_index first = position;
    type_specifier_count count;
    token_index other_specifier = 0;
    /* the position just after a lone signed or unsigned, 0 otherwise */
    token_index sign_only_end = 0;
    bool has_other_specifier = false, has_auto = false;
    uint64_t dependent_before = names.dependent_found;
    for (;;) {
        /* [ext.gnu] GCC manual 6.39: "An attribute specifier list may
           appear immediately before a declarator ... and among the
           declaration specifiers"; not a specifier of its own */
        if (at_gnu_attribute()) {
            gnu_attribute_specifier();
            if (failed())
                return 0;
            continue;
        }
        /* [ext:gnu_restrict] a cv-qualifier ([dcl.decl]) */
        if (accept(extension_keyword::restrict) ||
            accept(extension_keyword::nullability))
            continue;
        /* [ext:clang_c11_thread_local]
         *     storage-class-specifier:
         *         _Thread_local
         * [ext:gnu_thread_local]
         *     storage-class-specifier:
         *         __thread
         */
        if (!type_specifiers_only && at(extension_keyword::c11_thread_local)) {
            other_specifier = position;
            has_other_specifier = true;
            add_token();
            continue;
        }
        standard_keyword k = keyword_of(peek());
        token_index specifier = position;
        /* before C++11 auto is a storage-class-specifier
           ([diff.cpp03.dcl.dcl]/1), so a type-name may follow it */
        bool storage_class_auto =
            k == standard_keyword::auto_ &&
            !tokens.files.behavior.has(language_feature::auto_type_specifier);
        bool type_specifier =
            !is_non_type_decl_specifier(k) && !storage_class_auto;
        if (storage_class_auto) {
            /* where only type-specifiers can be, auto is C++11's
               placeholder: [ext.clang] clang's extension of C++03, P9 */
            if (type_specifiers_only || facts.type_specifier_seq)
                return beyond_this_step();
            add_token();
        } else if (is_non_type_decl_specifier(k)) {
            if (type_specifiers_only)
                break;
            if (k == standard_keyword::typedef_) {
                facts.typedef_ = true;
                facts.typedef_at = position;
            } else {
                other_specifier = position;
                has_other_specifier = true;
                if (k == standard_keyword::friend_) {
                    facts.friend_ = true;
                    facts.friend_at = position;
                }
                if (k == standard_keyword::static_)
                    facts.static_ = true;
            }
            /* [dcl.typedef]/1: "The typedef specifier shall not be
               combined in a decl-specifier-seq with any other kind of
               specifier except a defining-type-specifier" */
            if (facts.typedef_ && has_other_specifier) {
                token_index at = position;
                if (k != standard_keyword::typedef_)
                    at = other_specifier;
                return violates("typedef combined only with "
                                "defining-type-specifiers",
                                "dcl.typedef", at);
            }
            if (k == standard_keyword::explicit_ &&
                at(preprocessing_op_or_punc::LEFT_PARENTHESIS, 1)) {
                explicit_specifier();
                if (failed())
                    return 0;
            } else {
                add_token();
            }
        } else if (k == standard_keyword::const_ ||
                   k == standard_keyword::volatile_) {
            add_token();
        } else if (is_simple_type_keyword(k)) {
            bool alone = !facts.has_defining_type_specifier &&
                         (k == standard_keyword::signed_ ||
                          k == standard_keyword::unsigned_);
            add_token();
            sign_only_end = position;
            if (!alone)
                sign_only_end = 0;
            facts.has_defining_type_specifier = true;
        } else if (k == standard_keyword::auto_) {
            /* placeholder-type-specifier: type-constraint_opt auto; the
               type-constraint is P7's */
            add_token();
            facts.has_defining_type_specifier = true;
        } else if (k == standard_keyword::decltype_) {
            /* decltype-specifier :: is a nested-name-specifier
               ([expr.prim.id.qual]): of a declarator's ptr-operator, or of
               a type-name that is a class's member (P5) */
            if (at(preprocessing_op_or_punc::COLON_COLON, group_end(1))) {
                if (facts.has_defining_type_specifier)
                    break;
                /* decltype-specifier :: type-name: no declarator-id is
                   qualified by a decltype-specifier ([dcl.meaning]
                   /1), so the name is a type's */
                simple_type_specifier_with_name();
            } else {
                decltype_specifier();
            }
            if (failed())
                return 0;
            facts.has_defining_type_specifier = true;
        } else if (k == standard_keyword::enum_) {
            enum_specifier_or_elaborated(facts);
            if (failed())
                return 0;
            facts.has_defining_type_specifier = true;
        } else if (k == standard_keyword::class_ ||
                   k == standard_keyword::struct_ ||
                   k == standard_keyword::union_) {
            elaborated_or_class_specifier(facts);
            if (failed())
                return 0;
            facts.has_defining_type_specifier = true;
        } else if (k == standard_keyword::typename_ &&
                   !at(preprocessing_op_or_punc::ELLIPSIS, 1)) {
            if (facts.has_defining_type_specifier)
                break;
            last_type_region = 0;
            typename_specifier();
            if (failed())
                return 0;
            facts.type_region = last_type_region;
            facts.has_defining_type_specifier = true;
        } else if (at(extension_keyword::type_transformation)) {
            /* [ext.clang] a simple-type-specifier */
            if (facts.has_defining_type_specifier)
                break;
            clang_type_transformation();
            if (failed())
                return 0;
            facts.has_defining_type_specifier = true;
        } else if (at(extension_keyword::atomic) &&
                   !at(preprocessing_op_or_punc::LEFT_PARENTHESIS, 1)) {
            /* [ext:clang_atomic] C's atomic type qualifier, not a
               defining-type-specifier */
            add_token();
            facts.count++;
            continue;
        } else if (at(extension_keyword::atomic) ||
                   at(extension_keyword::bit_int)) {
            /* [ext:clang_atomic], [ext:clang_bit_int] a
               simple-type-specifier; signed or unsigned _BitInt(N) is one
               ([ext:clang_bit_int]) */
            bool signed_bit_int = at(extension_keyword::bit_int) &&
                                  sign_only_end && sign_only_end == position;
            if (facts.has_defining_type_specifier && !signed_bit_int)
                break;
            if (at(extension_keyword::atomic))
                clang_atomic_type_specifier();
            else
                clang_bit_int_type_specifier();
            if (failed())
                return 0;
            facts.has_defining_type_specifier = true;
        } else if (at(extension_keyword::typeof_)) {
            /* [ext:gnu_typeof] a simple-type-specifier */
            if (facts.has_defining_type_specifier)
                break;
            gnu_typeof_specifier();
            if (failed())
                return 0;
            facts.has_defining_type_specifier = true;
        } else if (at(extension_keyword::int128)) {
            /* [ext:gnu_int128] a simple-type-specifier */
            add_token();
            facts.has_defining_type_specifier = true;
        } else if (at(extension_keyword::float128) ||
                   at(extension_keyword::float16) ||
                   at(extension_keyword::bfloat16)) {
            /* [ext:gnu_float128], [ext:clang_float16] a simple-type-specifier */
            add_token();
            facts.has_defining_type_specifier = true;
        } else if (at(extension_keyword::complex)) {
            /* [ext:gnu_complex] a modifier of float and double, as signed
               is of int; what it combines with is analysis's */
            add_token();
        } else if (k == standard_keyword::extension &&
                   peek().literal == literal_kind::none &&
                   !at_expression_extension_keyword()) {
            /* an extension's keyword (P9); one that is a literal, __null,
               is an operand, no decl-specifier */
            return beyond_this_step();
        } else if (at_identifier() ||
                   at(preprocessing_op_or_punc::COLON_COLON)) {
            if (facts.has_defining_type_specifier)
                break; /* [dcl.spec]/3 */
            /* [class.ctor]/1: "In a constructor declaration, each
               decl-specifier in the optional decl-specifier-seq shall be
               friend, inline, constexpr, or an explicit-specifier", and
               its declarator-id is the injected-class-name */
            if (facts.constructor_name && at_identifier() &&
                tokens.identifier(position) == facts.constructor_name &&
                constructor_parameters_follow(1))
                break;
            unsigned length = 0;
            name_class c = classify_name(0, &length);
            if (pack_index_follows() &&
                (c == name_class::type || c == name_class::unknown)) {
                /* [ext:clang_pack_indexing] a simple-type-specifier */
                clang_pack_index(syntax_kind::clang_pack_index_specifier);
                if (failed())
                    return 0;
                facts.has_defining_type_specifier = true;
            } else if (pack_index_follows() &&
                       (c == name_class::type || c == name_class::unknown)) {
                /* [ext:clang_pack_indexing] a simple-type-specifier */
                clang_pack_index(syntax_kind::clang_pack_index_specifier);
                if (failed())
                    return 0;
                facts.has_defining_type_specifier = true;
            } else if (c == name_class::concept_ &&
                       (at(standard_keyword::auto_, length) ||
                        at(standard_keyword::decltype_, length))) {
                /* placeholder-type-specifier: type-constraint auto,
                   type-constraint decltype(auto) ([dcl.spec.auto]) */
                size_t placeholder_mark = begin_node();
                token_index placeholder_first = position;
                type_constraint();
                if (failed())
                    return 0;
                if (at(standard_keyword::decltype_)) {
                    decltype_specifier();
                    if (failed())
                        return 0;
                } else {
                    add_token();
                }
                finish_node(syntax_kind::placeholder_type_specifier,
                            placeholder_mark, placeholder_first);
                facts.has_defining_type_specifier = true;
                k = standard_keyword::auto_;
            } else if (c == name_class::type ||
                       (c == name_class::dependent &&
                        facts.implicit_typename) ||
                       (c == name_class::unknown &&
                        (facts.alias_type_id ||
                         (facts.implicit_typename && length > 1) ||
                         (facts.count > 0 && length > 1 &&
                          (facts.type_specifier_seq ||
                           !at(preprocessing_op_or_punc::LEFT_PARENTHESIS,
                               length))) ||
                         (facts.type_specifier_seq && length > 1 &&
                          (at(preprocessing_op_or_punc::STAR, length) ||
                           at(preprocessing_op_or_punc::AMPERSAND, length) ||
                           at(preprocessing_op_or_punc::AMPERSAND_AMPERSAND,
                              length)))) &&
                        !facts.has_defining_type_specifier &&
                        !at(preprocessing_op_or_punc::LESS, length) &&
                        !at(preprocessing_op_or_punc::COLON_COLON, length))) {
                last_type_region = 0;
                simple_type_specifier_with_name();
                if (failed())
                    return 0;
                facts.type_region = last_type_region;
                facts.has_defining_type_specifier = true;
            } else if (c == name_class::unknown && unknown_names_are_types &&
                       !at(preprocessing_op_or_punc::LESS, length) &&
                       !at(preprocessing_op_or_punc::COLON_COLON, length)) {
                /* the reading in which the name is a type-name */
                for (unsigned i = 0; i < length; i++)
                    add_token();
                facts.has_defining_type_specifier = true;
            } else if (c == name_class::unknown) {
                /* a name the parser cannot classify where a type could be:
                   T x; with T undeclared is ill-formed, but the parser
                   cannot tell it from a type a later step declares */
                if (!facts.has_defining_type_specifier &&
                    (at_identifier(length) ||
                     at(preprocessing_op_or_punc::STAR, length) ||
                     at(preprocessing_op_or_punc::AMPERSAND, length) ||
                     at(preprocessing_op_or_punc::AMPERSAND_AMPERSAND,
                        length) ||
                     at(preprocessing_op_or_punc::LEFT_PARENTHESIS, length) ||
                     at(preprocessing_op_or_punc::LESS, length) ||
                     at(preprocessing_op_or_punc::COLON_COLON, length) ||
                     at(standard_keyword::const_, length) ||
                     at(standard_keyword::auto_, length) ||
                     at(standard_keyword::decltype_, length) ||
                     at_attribute_specifier(length) ||
                     at(preprocessing_op_or_punc::COMMA, length) ||
                     at(preprocessing_op_or_punc::RIGHT_PARENTHESIS, length) ||
                     at(preprocessing_op_or_punc::SEMICOLON, length))) {
                    /* [dcl.type.simple]/2: a type-name is a name lookup
                       finds declared as a type; one declared nowhere is
                       clang's "unknown type name" */
                    if (length == 1 && at_identifier() &&
                        undeclared_for_certain(tokens.identifier(position)))
                        return violates_whatever_the_names(
                            "a type-name that lookup finds declared, not "
                            "an undeclared name",
                            "basic.lookup.unqual", position);
                    return beyond_this_step();
                }
                /* in an expression's type-id (a cast, new T[n]), what
                   follows is read by what the name is */
                if (facts.type_specifier_seq)
                    unknown_name = true;
                break;
            } else {
                break; /* a declarator-id, or a constructor's */
            }
        } else {
            break;
        }
        facts.count++;
        if (k == standard_keyword::auto_ && !storage_class_auto)
            has_auto = true;
        if (type_specifier &&
            !count.add(k, extension_keyword_of(tokens[specifier]))) {
            /* auto int x: C++03's storage-class-specifier auto
               ([diff.cpp03.dcl.dcl]/1), in a later edition [ext.clang]
               clang's extension: P9 */
            /* [impl.clang] it is an error at namespace scope ("illegal
               storage class on file-scoped variable") and for a member
               ("storage class specified for a member declaration"), as
               C++03's auto was only for an object of block scope or a
               parameter (C++03 [dcl.stc]/2) */
            scope_kind in = names.kind_of(names.current());
            if (has_auto &&
                (in == scope_kind::namespace_ || in == scope_kind::class_))
                return violates_whatever_the_names(
                    "the placeholder auto, not C++03's storage-class-"
                    "specifier auto, outside a block or parameter",
                    "dcl.spec.auto", specifier);
            if (has_auto)
                return beyond_this_step();
            return violates("at most one defining-type-specifier, except "
                            "the combinations [dcl.type]/2 lists",
                            "dcl.type", specifier);
        }
        /* decl-specifier attribute-specifier-seq_opt: the
           attribute-specifier-seq ends the sequence ([dcl.spec]/1: it
           "appertains to the type determined by the preceding
           decl-specifiers") */
        if (at_attribute_specifier() && !at_gnu_attribute()) {
            attribute_specifier_seq(true);
            if (failed())
                return 0;
            facts.trailing_attributes = true;
            break;
        }
    }
    if (position == first)
        return 0;
    facts.dependent = names.dependent_found != dependent_before;
    /* [dcl.type.elab]/1: "An attribute-specifier-seq shall not appear in
       an elaborated-type-specifier unless the latter is the sole
       constituent of a declaration." */
    if (facts.elaborated_attributes &&
        (explicit_instantiation_ ||
         !(facts.count == 1 && !facts.trailing_attributes &&
           !type_specifiers_only && at(preprocessing_op_or_punc::SEMICOLON))))
        return violates("an attribute-specifier-seq in an "
                        "elaborated-type-specifier only when it is the sole "
                        "constituent of a declaration",
                        "dcl.type.elab", facts.elaborated_attributes_at);
    syntax_kind kind = syntax_kind::decl_specifier_seq;
    if (type_specifiers_only)
        kind = syntax_kind::defining_type_specifier_seq;
    if (facts.type_specifier_seq)
        kind = syntax_kind::type_specifier_seq;
    facts.node = finish_node(kind, mark, first);
    return facts.node;
}

/*
 * [dcl.type.simple]:
 *
 *     simple-type-specifier:
 *         nested-name-specifier_opt type-name
 *         nested-name-specifier template simple-template-id
 *         decltype-specifier
 *         placeholder-type-specifier
 *         nested-name-specifier_opt template-name
 *         ...
 *
 *     type-name:
 *         class-name
 *         enum-name
 *         typedef-name
 *
 * The first alternative: a type-name alone passes through as its token.
 */
node_index parser::simple_type_specifier_with_name()
{
    size_t mark = begin_node();
    token_index first = position;
    scope_index scope = 0;
    bool known = false;
    node_index qualifier = nested_name_specifier(&scope, &known);
    if (failed())
        return 0;
    bool template_keyword = qualifier && accept(standard_keyword::template_);
    if (!at_identifier())
        return expected("a type-name", "dcl.type.simple");
    uint32_t name = tokens.identifier(position);
    size_t name_mark = begin_node();
    token_index name_first = position;
    add_token();
    name_kind kind = name_kind::not_declared;
    bool dependent = false;
    scope_index region = 0;
    if (!qualifier)
        kind = names.lookup_unqualified(name, region, dependent);
    else if (known)
        kind =
            lookup_qualified_or_specialization(scope, name, region, dependent);
    if (kind == name_kind::template_name && !at(preprocessing_op_or_punc::LESS))
        tree.template_names_as_types.append(name_first);
    if (at(preprocessing_op_or_punc::LESS) && qualifier &&
        qualifier_dependent && !template_keyword)
        return violates("template before a dependent template-name",
                        "temp.names", name_first);
    if (at(preprocessing_op_or_punc::LESS)) {
        bool is_template_id;
        if (qualifier && (!known || kind == name_kind::not_declared))
            /* (or one classify() took for a member type template) */
            is_template_id =
                template_keyword ||
                (!qualifier_dependent &&
                 names.declared_only_as_member_type_template(name));
        else
            is_template_id =
                names_template(kind, qualifier != 0, template_keyword);
        if (is_template_id) {
            template_id_rest(name_mark, name_first,
                             syntax_kind::simple_template_id);
            if (failed())
                return 0;
        }
    } else if (template_keyword) {
        return expected("a simple-template-id after template",
                        "dcl.type.simple");
    }
    /* the class the type-name names (a class template's, for one of its
       specializations): a typedef-name of it names its members too.  Set
       after the template-argument-list, whose own type-names set it too
       ([dcl.typedef]/2: typedef duration<long, ratio<3>> hours;
       hours::rep). */
    last_type_region = region;
    if (!qualifier)
        return 0;
    return finish_node(syntax_kind::simple_type_specifier, mark, first);
}

/*
 * [dcl.type.elab]:
 *
 *     elaborated-type-specifier:
 *         class-key attribute-specifier-seq_opt nested-name-specifier_opt identifier
 *         class-key simple-template-id
 *         class-key nested-name-specifier template_opt simple-template-id
 *         elaborated-enum-specifier
 *
 * and, when a '{' or a base-clause follows the head, [class.pre]'s
 *
 *     class-specifier:
 *         class-head { member-specification_opt }
 *
 *     class-head:
 *         class-key attribute-specifier-seq_opt class-head-name class-virt-specifier_opt base-clause_opt
 *         class-key attribute-specifier-seq_opt base-clause_opt
 *
 *     class-head-name:
 *         nested-name-specifier_opt class-name
 *
 *     class-virt-specifier:
 *         final
 *
 *     class-name:
 *         identifier
 *         simple-template-id
 *
 *     class-key:
 *         class
 *         struct
 *         union
 *
 * Templates are P7's; elaborated-enum-specifier is enum-specifier.cpp's.  A
 * class-specifier makes the class's region in declared_names: its members'
 * scope ([basic.scope.class]), which the class-name carries.
 * [basic.scope.pdecl]/3: "The point of declaration for a class or class
 * template first declared by a class-specifier is immediately after the
 * identifier or simple-template-id (if any) in its class-head", so before
 * its base-clause.  [basic.scope.pdecl]/7: an elaborated-type-specifier
 * that names nothing declared yet declares the class, in the current scope
 * when it is the declaration "class-key attribute-specifier-seq_opt
 * identifier ;", else in "the smallest namespace or block scope that
 * contains the declaration", and as a friend nowhere lookup finds it
 * ([basic.scope.pdecl]/13).
 */
node_index parser::elaborated_or_class_specifier(decl_specifier_facts &facts)
{
    size_t mark = begin_node();
    token_index first = position;
    bool union_key = at_word("union");
    add_token(); /* class-key */
    token_index attributes_at = position;
    node_index attributes = attribute_specifier_seq();
    if (failed())
        return 0;
    /* [ext:clang_nullability] on a class: _Nullable lets pointers to it,
       a smart pointer's, be qualified; no effect here, so it is no part of
       the tree */
    while (extension_keyword_of(peek()) == extension_keyword::nullability &&
           spelled("_Nullable")) {
        consume();
        if (!at_attribute_specifier())
            break;
        node_index more = attribute_specifier_seq();
        if (failed())
            return 0;
        if (!attributes)
            attributes = more;
    }
    scope_index scope = 0;
    bool known = false;
    node_index qualifier = 0;
    size_t name_mark = begin_node();
    token_index name_first = position;
    if (nested_name_specifier_follows(0)) {
        qualifier = nested_name_specifier(&scope, &known);
        if (failed())
            return 0;
    }
    uint32_t name = 0;
    bool template_id = false;
    scope_index primary = 0;
    token_index template_id_first = 0, template_id_end = 0;
    if (qualifier)
        accept(standard_keyword::template_);
    if (at_identifier()) {
        name = tokens.identifier(position);
        size_t id_mark = begin_node();
        token_index id_first = position;
        add_token();
        if (at(preprocessing_op_or_punc::LESS)) {
            /* class-name: simple-template-id, a class template's partial or
               explicit specialization, or an elaborated name of one.
               [temp.names]/2: its name is a template-name, and
               [dcl.type.elab]/1 a class template's (one the parser cannot
               look up after a qualifier is taken as one) */
            if (!qualifier || known) {
                name_kind kind;
                if (qualifier)
                    kind = names.lookup_qualified(scope, name, primary);
                else
                    kind = names.lookup_unqualified(name, primary);
                /* (a name declared nowhere is not a later step's) */
                if (kind == name_kind::not_declared && !qualifier &&
                    undeclared_for_certain(name, true))
                    return violates_whatever_the_names(
                        "a class template's name before the "
                        "template-argument-list, not an undeclared name",
                        "dcl.type.elab", id_first);
                if (kind != name_kind::template_name)
                    return violates("a class template's name before the "
                                    "template-argument-list",
                                    "dcl.type.elab", id_first);
            }
            template_id_rest(id_mark, id_first,
                             syntax_kind::simple_template_id);
            if (failed())
                return 0;
            template_id = true;
            template_id_first = id_first;
            template_id_end = position;
        }
    } else if (qualifier) {
        return expected("an identifier after the nested-name-specifier",
                        "dcl.type.elab");
    }
    /* [dcl.type]/1: a type-specifier-seq (a type-id's) has no
       class-specifier: a '{' after its elaborated-type-specifier is the
       next production's */
    bool final_ = name && at_word("final") &&
                  (at(preprocessing_op_or_punc::LEFT_BRACE, 1) ||
                   at(preprocessing_op_or_punc::COLON, 1));
    bool definition = !facts.type_specifier_seq &&
                      (final_ || at(preprocessing_op_or_punc::LEFT_BRACE) ||
                       at(preprocessing_op_or_punc::COLON));
    if (definition) {
        /* [class.friend]/2: "A class shall not be defined in a friend
           declaration." */
        if (facts.friend_)
            return violates("no class defined in a friend declaration",
                            "class.friend", facts.friend_at);
        if (qualifier)
            finish_node(syntax_kind::class_head_name, name_mark, name_first);
        if (final_) {
            /* N3272 (C++11); before it [ext.clang] clang's extension: P9 */
            if (!tokens.files.behavior.has(language_feature::override_control))
                return beyond_this_step();
            add_token();
        }
        /* the class's region: in the namespace or class a
           nested-name-specifier names ([class.mem]/2: a class nested in
           another is its member), else in the current scope */
        scope_index outer = names.current();
        if (qualifier && known)
            names.reenter(scope);
        scope_index region = names.enter(scope_kind::class_);
        names.reenter(outer);
        if (name && !qualifier && !template_id) {
            names.define_class(names.declaring_scope(), name, region);
            names.declare(name, declared_kind(name_kind::type_name), region);
        } else if (name && known && !template_id) {
            names.define_class(scope, name, region);
            /* a member class declared in its class before (class
               const_iterator;) keeps its kind: a template-head before
               C<T>::X is the enclosing class template's ([temp.mem]/1:
               LLVM's IntervalMap<...>::const_iterator) */
            scope_index declared_region{};
            bool declared_dependent = false;
            name_kind kind = declared_kind(name_kind::type_name);
            if (kind == name_kind::template_name &&
                names.kind_of(scope) == scope_kind::class_ &&
                names.lookup_qualified(scope, name, declared_region,
                                       declared_dependent) ==
                    name_kind::type_name)
                kind = name_kind::type_name;
            names.declare_in(scope, name, kind, region);
        }
        if (at(preprocessing_op_or_punc::COLON)) {
            /* [basic.lookup.unqual]/7: after a qualified class-head-name,
               the nominated class's or namespace's names are found */
            if (qualifier && known && !names.within_template())
                names.reenter(scope);
            /* (in a template: from the class's own region, which the
               nominated class encloses, so the template's parameters stay
               found: LLVM's IntervalMap<...>::iterator : public
               const_iterator) */
            else if (qualifier && known)
                names.reenter(region);
            base_clause(region);
            names.reenter(outer);
            if (failed())
                return 0;
        }
        finish_node(syntax_kind::class_head, mark, first);
        if (!at(preprocessing_op_or_punc::LEFT_BRACE))
            return expected("'{' to begin the member-specification",
                            "class.pre");
        /* [temp.expl.spec]/7, [temp.class.spec.mfunc]/1: an explicit or a
           partial specialization has its own members, which a member
           defined outside it (a mem-initializer's names) finds */
        if (template_id && primary)
            specialization_regions.append({.primary = primary,
                                           .region = region,
                                           .first = template_id_first,
                                           .end = template_id_end});
        class_body(name, region, template_id);
        if (failed())
            return 0;
        /* [class.union.anon]/1: "The names of the members of an anonymous
           union are bound in the scope inherited from the scope of the
           anonymous union declaration"; an unnamed struct so is clang's
           extension: a name in the enclosing class finds them */
        if (!name && !qualifier && at(preprocessing_op_or_punc::SEMICOLON) &&
            (names.kind_of(names.declaring_scope()) == scope_kind::class_ ||
             (union_key && names.kind_of(names.declaring_scope()) ==
                               scope_kind::namespace_)))
            names.add_base(names.declaring_scope(), region);
        facts.declares_type = true;
        return finish_node(syntax_kind::class_specifier, mark, first);
    }
    if (!name)
        return expected("an identifier or '{'", "dcl.type.elab");
    facts.declares_type = true;
    facts.elaborated = true;
    facts.elaborated_at = first;
    facts.elaborated_declaring_form = !qualifier;
    /* [ext.gnu] GCC's attributes are not the standard's
       attribute-specifier-seq this rule is about */
    if (attributes && !only_gnu_attributes(tree, attributes)) {
        facts.elaborated_attributes = true;
        facts.elaborated_attributes_at = attributes_at;
    }
    name_kind found = name_kind::not_declared;
    if (!qualifier && !template_id)
        found = names.lookup_elaborated(name);
    /* [dcl.type.elab], [basic.scope.pdecl]/7: class-key identifier ;
       declares the class in this scope, whatever an enclosing one has; a
       type-id's 'new class P;' is no declaration */
    bool alone = !facts.type_specifier_seq && facts.count == 0 &&
                 at(preprocessing_op_or_punc::SEMICOLON);
    /* (a template-declaration's keeps the enclosing one's: refused where
       used, until templates are checked well enough to take it) */
    bool hides = alone && names.declaring_scope() == names.current() &&
                 !names.declares_here(name);
    if (!qualifier && !template_id && !facts.friend_ &&
        ((found != name_kind::type_name && found != name_kind::template_name) ||
         hides)) {
        /* the class's region, empty until a class-specifier defines it
           (names.define_class): a typedef-name of the class made before
           the definition finds its members */
        scope_index outer = names.current();
        scope_index region = names.enter(scope_kind::class_);
        names.reenter(outer);
        /* [temp.dep.type]: a class template's member class is a dependent
           type; declared and not yet defined, its members are unknown, so
           Segment::Delete(p); is no declaration ([temp.res]/6) */
        if (alone)
            names.declare(name, declared_kind(name_kind::type_name), region,
                          names.within_class_template_member());
        else
            names.declare_in(names.nearest_namespace_or_block(), name,
                             name_kind::type_name, region);
    }
    scope_index type_region = 0;
    names.types_only_lookups(true);
    if (!qualifier)
        names.lookup_unqualified(name, type_region);
    else if (scope)
        lookup_qualified_or_specialization(scope, name, type_region,
                                           none_value);
    names.types_only_lookups(false);
    if (type_region)
        facts.type_region = type_region;
    return finish_node(syntax_kind::elaborated_type_specifier, mark, first);
}

/*
 * [dcl.type.decltype]:
 *
 *     decltype-specifier:
 *       decltype ( expression )
 *
 * [dcl.spec.auto]:
 *
 *     placeholder-type-specifier:
 *       type-constraint_opt auto
 *       type-constraint_opt decltype ( auto )
 *
 * [dcl.type.decltype]/1: "For an expression E, the type denoted by
 * decltype(E) is defined as follows": whether E is an unparenthesized
 * id-expression or class member access is what the tree says (a
 * parenthesized one is a primary-expression node).
 */
node_index parser::decltype_specifier()
{
    /* [temp.names]/3: a > in brackets nested in a template-argument-list
       is an operator */
    flag_set greater(greater_is_operator, true);
    size_t mark = begin_node();
    token_index first = position;
    add_token();
    if (!at(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return expected("'(' after decltype", "dcl.type.decltype");
    syntax_kind kind = syntax_kind::decltype_specifier;
    if (at(standard_keyword::auto_, 1) &&
        at(preprocessing_op_or_punc::RIGHT_PARENTHESIS, 2)) {
        kind = syntax_kind::placeholder_type_specifier;
        add_token();
        add_token();
        add_token();
    } else {
        add_token();
        expression();
        if (failed())
            return 0;
        if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
            return expected("')' to close the operand of decltype",
                            "dcl.type.decltype");
    }
    return finish_node(kind, mark, first);
}

} // namespace cplusplus
