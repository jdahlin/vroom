/*
 * member-definition.cpp: [temp.mem.func], [temp.class.spec.mfunc],
 * [temp.static]: members of class templates (and of their partial
 * specializations) defined outside the class, and their definitions per
 * specialization ([temp.inst]).
 * Split from declared-templates.cpp, which has [temp.pre]'s declarations of
 * templates and what the kinds share.
 */
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "../../parser/template/declared-templates.h"

namespace cplusplus
{

namespace
{

/* an out-of-class qualifier's names (a leading :: starts the lookup at the
   global namespace: ::boost::parameter::keyword<T>::instance) */
struct Qualification {
    SyntaxElement outer, inner;
    size_t names = 0;
    /* every name after the first is an identifier: X<T>::Y::Z, the member
       classes of member classes */
    bool member_classes = false;

    explicit Qualification(SyntaxRef nested)
    {
        if (!nested)
            return;
        QualifierSegments path(nested);
        names = path.names.size();
        /* namespaces before a class template's name (::b::p::X<T>) are one
           name for these forms, the innermost: p::X<T> */
        size_t first = 0;
        while (first + 1 < names && path.names[first].is_identifier() &&
               path.names[first + 1].is_identifier())
            first++;
        if (first + 1 < names &&
            path.names[first + 1].is(SyntaxKind::SimpleTemplateId))
            names -= first;
        else
            first = 0;
        if (names > 0)
            outer = path.names[first];
        if (names > 1)
            inner = path.names[first + 1];
        member_classes = names > 1;
        for (size_t i = 1; i < names; i++)
            if (!path.names[first + i].is_identifier())
                member_classes = false;
    }
};

} // namespace

/* a function-definition's declarator-id S<A...>::f (behind ptr-operators):
   the simple-template-id, else 0 */
SyntaxRef
SemanticAnalysis::out_of_class_member(SyntaxRef definition,
                                      Optional<TokenIndex &> name) const
{
    SyntaxRef nested = out_of_class_nested(definition, name);
    if (!nested)
        return 0;
    Qualification path(nested);
    if (path.names == 1 && path.outer.is(SyntaxKind::SimpleTemplateId))
        return path.outer;
    if (path.names == 2 && path.outer.is_identifier() &&
        path.inner.is(SyntaxKind::SimpleTemplateId))
        return path.inner;
    return 0;
}

/* a function-definition's declarator-id X<A...>::Y<B...>::f: the first
   simple-template-id ([temp.mem]/1: a member of a member class template),
   else 0 */
SyntaxRef
SemanticAnalysis::out_of_class_member_class_function(SyntaxRef definition) const
{
    SyntaxRef nested = out_of_class_nested(definition, none_value);
    Qualification path(nested);
    if (path.names < 2 || !path.outer.is(SyntaxKind::SimpleTemplateId))
        return 0;
    if (path.names == 2 && path.inner.is(SyntaxKind::SimpleTemplateId))
        return path.outer;
    if (!path.member_classes)
        return {};
    return path.outer;
}

/* [temp.mem]/1: a member class of a member class template defined outside
   them, template<class T> template<class U> struct X<T>::Y<U>::D {...},
   and deeper, X<T>::Y<U>::Z<V>::D with a template-head for each: the
   class-head-name's nested-name-specifier when each of its names is a
   simple-template-id, one per template-head (heads; 0: any number), else
   0; and the class's name */
SyntaxRef SemanticAnalysis::member_class_of_member_template(
    SyntaxRef declaration, size_t heads, Optional<TokenIndex &> name) const
{
    SyntaxRef only = sole_decl_specifier(declaration);
    if (heads == 1 || !only || !only.is(SyntaxKind::ClassSpecifier))
        return {};
    auto head_name = only.class_specifier().class_head().class_head_name();
    SyntaxRef nested =
        head_name.qualified_class_head_name().nested_name_specifier();
    SyntaxElement class_name = last_element(head_name.elements());
    if (!nested || !class_name.is_identifier())
        return {};
    QualifierSegments path(nested);
    if (path.global || path.names.size() < 2 ||
        (heads && path.names.size() != heads))
        return {};
    for (SyntaxElement part : path.names)
        if (!part.is(SyntaxKind::SimpleTemplateId))
            return {};
    if (name)
        name.value() = class_name.token();
    return nested;
}

/* [temp.mem.class]/1: the member class a definition outside its class
   template defines, for the specialization: the class that holds it (the
   specialization, or its member class Y of X<T>::Y::Z: member_class_holder)
   and its name; 0 for a definition of another member */
Optional<sema::Class>
SemanticAnalysis::member_class_definition(const TemplateMemberDefinition &o,
                                          sema::Class specialization,
                                          TokenIndex &name)
{
    if (o.inner || !o.definition.is(SyntaxKind::SimpleDeclaration))
        return {};
    /* ([temp.mem]/1: of a member class template's specialization, the
       last record of the chain) */
    if (o.outer_record &&
        member_class_of_member_template(o.definition, 0, name))
        return specialization;
    SyntaxRef only = sole_decl_specifier(o.definition);
    if (!out_of_class_class_member(only, name))
        return {};
    return member_class_holder(only, specialization);
}

/* the nested-name-specifier of a member defined outside its class: a
   function's declarator-id's, or a class's class-head-name's; and the
   member's name */
SyntaxRef
SemanticAnalysis::member_definition_qualifier(SyntaxRef definition,
                                              Optional<TokenIndex &> name) const
{
    if (!definition.is(SyntaxKind::SimpleDeclaration))
        return out_of_class_nested(definition, name);
    SyntaxRef only = sole_decl_specifier(definition);
    if (!only || !only.is(SyntaxKind::ClassSpecifier))
        return {};
    auto head_name = only.class_specifier().class_head().class_head_name();
    if (name)
        name.value() = last_element(head_name.elements()).first_token();
    return head_name.qualified_class_head_name().nested_name_specifier();
}

/* the simple-template-id of the declarator-id S<A...>::m of a
   simple-declaration of one init-declarator (template<class T> int S<T>::m
   = 1;) or of one declarator without an initializer (template<class T> int
   S<T>::m;: [temp.static]/1, a definition, [basic.def]/2), else 0; and the
   member's name.  partial: the member's name may be a simple-template-id
   ([temp.class.spec.mfunc]: a member variable template's partial
   specialization, S<T>::v<U *>), its template-name the name */
SyntaxRef SemanticAnalysis::out_of_class_variable_member(
    SyntaxRef declaration, Optional<TokenIndex &> name, bool class_named,
    bool partial) const
{
    if (!declaration.is(SyntaxKind::SimpleDeclaration))
        return 0;
    /* ([ext:gnu_attributes] before the declaration are not among its
       parts) */
    SyntaxTail parts(declaration, leading_gnu_attributes(declaration));
    if (parts.size() != 3 || !parts[0].is(SyntaxKind::DeclSpecifierSeq) ||
        !parts[1].is(SyntaxKind::InitDeclarator, SyntaxKind::QualifiedId,
                     SyntaxKind::PtrDeclarator, SyntaxKind::NoptrDeclarator))
        return 0;
    auto item = parts[1];
    auto q = item;
    if (item.is(SyntaxKind::InitDeclarator)) {
        if (item.size() != 2)
            return 0;
        q = first_element(item.elements());
    }
    /* (behind ptr-operators: T *S<T>::m) */
    while (q.is(SyntaxKind::PtrDeclarator) && q.size())
        q = last_element(q.elements());
    /* ([ext:gnu_attributes] after the declarator-id: S<T>::m
       __attribute__((...))) */
    if (q.is(SyntaxKind::NoptrDeclarator) && q.size() >= 2 &&
        first_element(q.elements()).is(SyntaxKind::QualifiedId) &&
        first_element(q.elements(1)).is(SyntaxKind::GnuAttributeSpecifier))
        q = first_element(q.elements());
    /* (an array: S<T>::m[], S<T>::m[N]) */
    if (q.is(SyntaxKind::NoptrDeclarator) && q.size() >= 3 &&
        first_element(q.elements()) &&
        first_element(q.elements(1)).is(PreprocessingOpOrPunc::LeftBracket))
        q = first_element(q.elements());
    if (!q.is(SyntaxKind::QualifiedId))
        return 0;
    SyntaxElement nested, member_id;
    if (q.size() == 2) {
        nested = first_element(q.elements());
        member_id = last_element(q.elements());
    }
    if (partial && member_id.is(SyntaxKind::SimpleTemplateId)) {
        SyntaxElement template_name =
            SyntaxRef(member_id).simple_template_id().template_name();
        if (!template_name.is_identifier())
            return {};
        member_id = template_name;
    }
    if (!nested || !nested.is(SyntaxKind::NestedNameSpecifier) ||
        !member_id.is_identifier())
        return 0;
    Qualification path{SyntaxRef(nested)};
    /* ([temp.mem.class]/1: a member of a member class template of a class,
       A::S<T>::m) */
    if (path.names == 2 && path.outer.is_identifier() &&
        path.inner.is(SyntaxKind::SimpleTemplateId)) {
        if (name)
            name.value() = member_id.token();
        return path.inner;
    }
    /* ([temp.static]/1: a static data member of a member class of a class
       template, X<T>::Y::m or X<T>::Y::Z::m: the class template's id) */
    if (path.outer.is(SyntaxKind::SimpleTemplateId) && path.member_classes) {
        if (name)
            name.value() = member_id.token();
        return path.outer;
    }
    /* ([temp.expl.spec]/1: an explicit specialization names the
       specialization by any class name, an alias's too: C::m) */
    bool named = class_named && path.names == 1 && path.outer.is_identifier();
    if (path.names != 1 ||
        !(path.outer.is(SyntaxKind::SimpleTemplateId) || named))
        return 0;
    if (name)
        name.value() = member_id.token();
    /* (an identifier has no node of its own: the nested-name-specifier) */
    if (named)
        return nested;
    return path.outer;
}

SyntaxRef
SemanticAnalysis::out_of_class_partial_member(SyntaxRef declaration) const
{
    if (!out_of_class_variable_member(declaration, none_value, false, true) ||
        out_of_class_variable_member(declaration))
        return {};
    SyntaxElement id = DeclaratorParts::of_declaration(declaration).id;
    if (!id.is(SyntaxKind::QualifiedId))
        return {};
    SyntaxElement member = last_element(SyntaxRef(id).elements());
    if (!member.is(SyntaxKind::SimpleTemplateId))
        return {};
    return member;
}

/* a function-definition whose declarator-id is X<A...>::X<B...> */
bool SemanticAnalysis::out_of_class_constructor_template_id(
    SyntaxRef definition) const
{
    SyntaxRef nested = out_of_class_nested(definition, none_value);
    if (nested || !definition.is(SyntaxKind::FunctionDefinition))
        return false;
    SyntaxTail parts(definition, leading_gnu_attributes(definition));
    if (parts.size() != 2)
        return false;
    DeclaratorParts d(parts[0]);
    SyntaxElement qualifier = d.qualifier();
    SyntaxElement member = d.unqualified();
    if (!qualifier || !member.is(SyntaxKind::SimpleTemplateId))
        return false;
    Qualification path{SyntaxRef(qualifier)};
    if (path.names != 1 || !path.outer.is(SyntaxKind::SimpleTemplateId))
        return false;
    SyntaxElement class_name = path.outer.simple_template_id().template_name();
    SyntaxElement own = SyntaxRef(member).simple_template_id().template_name();
    return class_name.is_identifier() && own.is_identifier() &&
           tokens.identifier(class_name.token()) ==
               tokens.identifier(own.token());
}

/* [class.dtor]/1: a function-definition's declarator-id X<A...>::~Y<B...>
   whose class-name is not the nested-name-specifier's last
   simple-template-id as written (another template, or other arguments) */
bool SemanticAnalysis::out_of_class_destructor_mismatch(SyntaxRef definition)
{
    SyntaxRef nested = out_of_class_nested(definition, none_value);
    if (!nested)
        return false;
    SyntaxTail parts(definition, leading_gnu_attributes(definition));
    DeclaratorParts d(parts[parts.size() - 2]);
    SyntaxElement member = d.unqualified();
    if (!member.is(SyntaxKind::UnqualifiedId) || member.size() != 2 ||
        !last_element(member.elements()).is(SyntaxKind::SimpleTemplateId))
        return false;
    SyntaxElement written = last_element(member.elements());
    QualifierSegments path(nested);
    SyntaxElement last = path.names.back();
    /* (an identifier may be the class's injected-class-name,
       A<T>::A::~A<T>: which class it names is not judged here) */
    if (!last.is(SyntaxKind::SimpleTemplateId))
        return false;
    return !same_tokens(last, written);
}

/* a function-definition's declarator-id N::f (behind ptr-operators): the
   nested-name-specifier N::, else 0; and the member's name */
SyntaxRef
SemanticAnalysis::out_of_class_nested(SyntaxRef definition,
                                      Optional<TokenIndex &> name) const
{
    /* ([ext:gnu_attributes] before the declaration are not among its
       parts) */
    SyntaxTail parts(definition, leading_gnu_attributes(definition));
    /* (a constructor or destructor has no decl-specifier-seq) */
    size_t count = parts.size(), at = count - 2;
    /* ([dcl.decl]/4: a trailing requires-clause after the declarator) */
    if (count >= 3 &&
        parts[static_cast<uint32_t>(at)].is(SyntaxKind::RequiresClause)) {
        count--;
        at--;
    }
    if ((count != 3 && count != 2) ||
        parts[static_cast<uint32_t>(at)].is_token() ||
        (count == 3 && !parts[0].is(SyntaxKind::DeclSpecifierSeq)))
        return 0;
    DeclaratorParts d(parts[static_cast<uint32_t>(at)]);
    SyntaxElement nested = d.qualifier();
    /* ([dcl.meaning]/5: a parenthesized declarator-id, (S<T>::f)(int),
       stands alone in its parentheses) */
    if ((!d.noptr && d.direct) || !nested)
        return 0;
    SyntaxElement member = d.unqualified();
    /* (an operator function's name is made when the declarator is
       analysed: [over.oper]) */
    bool operator_name = static_cast<bool>(member.operator_function_id());
    bool conversion_name = member.is(SyntaxKind::ConversionFunctionId);
    /* ([class.dtor]/1: ~ and the class's name, an identifier or a
       simple-template-id) */
    SyntaxElement class_name;
    if (member.is(SyntaxKind::UnqualifiedId) && member.size() == 2) {
        class_name = last_element(member.elements());
        if (class_name.is(SyntaxKind::SimpleTemplateId))
            class_name =
                SyntaxRef(class_name).simple_template_id().template_name();
    }
    bool destructor = class_name.is_identifier();
    if (!operator_name && !conversion_name && !destructor &&
        !member.is_identifier())
        return 0;
    if (name && destructor)
        name.value() = class_name.token();
    else if (name && operator_name)
        name.value() = member.operator_function_id().operator_keyword().token();
    else if (name && conversion_name)
        name.value() = first_element(member.elements()).token();
    else if (name)
        name.value() = member.token();
    return nested;
}

namespace
{

/* [dcl.type.simple]: the fundamental type the simple-type-specifier
   keywords from first to end name; none if another token is among them or
   they name none */
FundamentalType keyword_fundamental(const Parser &p, TokenStream &tokens,
                                    TokenIndex first, TokenIndex end)
{
    unsigned signed_ = 0, unsigned_ = 0, short_ = 0, long_ = 0, char_ = 0,
             int_ = 0, alone = 0;
    FundamentalType single = FundamentalType::None;
    for (TokenIndex t = first; t < end; t++) {
        switch (p.keyword_of(tokens[t])) {
        case StandardKeyword::Signed:
            signed_++;
            break;
        case StandardKeyword::Unsigned:
            unsigned_++;
            break;
        case StandardKeyword::Short:
            short_++;
            break;
        case StandardKeyword::Long:
            long_++;
            break;
        case StandardKeyword::Char:
            char_++;
            break;
        case StandardKeyword::Int:
            int_++;
            break;
        case StandardKeyword::Bool:
            alone++;
            single = FundamentalType::Bool;
            break;
        case StandardKeyword::WcharT:
            alone++;
            single = FundamentalType::WcharT;
            break;
        case StandardKeyword::Char8T:
            alone++;
            single = FundamentalType::Char8T;
            break;
        case StandardKeyword::Char16T:
            alone++;
            single = FundamentalType::Char16T;
            break;
        case StandardKeyword::Char32T:
            alone++;
            single = FundamentalType::Char32T;
            break;
        default:
            return FundamentalType::None;
        }
    }
    unsigned sign = signed_ + unsigned_;
    if (alone) {
        if (alone + sign + short_ + long_ + char_ + int_ != 1)
            return FundamentalType::None;
        return single;
    }
    if (sign > 1 || int_ > 1 || char_ > 1 || (short_ && long_) ||
        (char_ && (short_ || long_ || int_)) || long_ > 2)
        return FundamentalType::None;
    if (char_) {
        if (signed_)
            return FundamentalType::SignedChar;
        if (unsigned_)
            return FundamentalType::UnsignedChar;
        return FundamentalType::Char;
    }
    if (!sign && !short_ && !long_ && !int_)
        return FundamentalType::None;
    if (short_) {
        if (unsigned_)
            return FundamentalType::UnsignedShortInt;
        return FundamentalType::ShortInt;
    }
    if (long_ == 1) {
        if (unsigned_)
            return FundamentalType::UnsignedLongInt;
        return FundamentalType::LongInt;
    }
    if (long_ == 2) {
        if (unsigned_)
            return FundamentalType::UnsignedLongLongInt;
        return FundamentalType::LongLongInt;
    }
    if (unsigned_)
        return FundamentalType::UnsignedInt;
    return FundamentalType::Int;
}

} // namespace

void SemanticAnalysis::written_enum_head(TokenIndex name,
                                         WrittenEnumHead &out) const
{
    TokenIndex key = name;
    while (key.index() &&
           syntax_parser.keyword_of(tokens[key]) != StandardKeyword::Enum)
        key = TokenIndex{key.index() - 1};
    StandardKeyword scope = syntax_parser.keyword_of(tokens[key + 1]);
    out.scoped =
        scope == StandardKeyword::Class || scope == StandardKeyword::Struct;
    TokenIndex first = name + 1;
    if (is_operator(tokens[first], PreprocessingOpOrPunc::Colon))
        first++;
    TokenIndex end = first;
    for (;; end++) {
        if (tokens[end].kind == TokenKind::EndOfFile)
            break;
        if (is_operator(tokens[end], PreprocessingOpOrPunc::LeftBrace) ||
            is_operator(tokens[end], PreprocessingOpOrPunc::Semicolon))
            break;
        common::buffer_string_append(out.base.get(), " ");
        tokens.spelling(end, out.base.get());
    }
    if (first < end)
        out.keyword_base =
            keyword_fundamental(syntax_parser, tokens, first, end);
    else if (out.scoped)
        out.keyword_base = FundamentalType::Int;
}

/* [dcl.enum]/3: "each redeclaration shall include an enum-base specifying
   the same underlying type as in the original declaration": a definition
   outside the class template, which [temp.mem.enum]/1 allows, redeclares the
   member enumeration */
SemanticAnalysis::EnumHeadMatch
SemanticAnalysis::member_enum_head_match(SyntaxRef class_definition,
                                         TokenIndex name) const
{
    WrittenEnumHead defined;
    written_enum_head(name, defined);
    for (TokenIndex t = class_definition.first_token();
         t < class_definition.end_token(); t++) {
        if (tokens[t].kind != TokenKind::Identifier ||
            tokens.identifier(t) != tokens.identifier(name))
            continue;
        StandardKeyword before = syntax_parser.keyword_of(tokens[t - 1]);
        if (before == StandardKeyword::Class ||
            before == StandardKeyword::Struct)
            before = syntax_parser.keyword_of(tokens[t - 2]);
        if (before != StandardKeyword::Enum)
            continue;
        WrittenEnumHead declared;
        written_enum_head(t, declared);
        bool declared_fixed = declared.scoped || declared.base.size(),
             defined_fixed = defined.scoped || defined.base.size();
        if (declared.scoped != defined.scoped ||
            declared_fixed != defined_fixed)
            return EnumHeadMatch::Different;
        if (declared.base.size() == defined.base.size() &&
            !memcmp(declared.base.data(), defined.base.data(),
                    declared.base.size()))
            return EnumHeadMatch::Same;
        if (declared.keyword_base == FundamentalType::None ||
            defined.keyword_base == FundamentalType::None)
            return EnumHeadMatch::Unknown;
        if (declared.keyword_base == defined.keyword_base)
            return EnumHeadMatch::Same;
        return EnumHeadMatch::Different;
    }
    return EnumHeadMatch::Unknown;
}

/* the first token of a qualified name in the decl-specifier-seq seq, with
   no typename before it, whose nested-name-specifier names a template
   parameter of names (T::type, Outer<T>::Inner): a dependent name that
   [temp.res]/2 assumes is no type; 0 when there is none */
TokenIndex SemanticAnalysis::dependent_name_without_typename(
    SyntaxElement seq, const OwnedArray<uint32_t> &names) const
{
    if (!seq.is(SyntaxKind::DeclSpecifierSeq))
        return {};
    TokenIndex start = {};
    bool dependent = false;
    for (TokenIndex t = seq.first_token(); t < seq.end_token(); t++) {
        const Token &x = tokens[t];
        if (syntax_parser.keyword_of(x) == StandardKeyword::Typename)
            return {};
        if (x.kind == TokenKind::Identifier) {
            if (!start)
                start = t;
            for (uint32_t name : names)
                if (name == tokens.identifier(t))
                    dependent = true;
            continue;
        }
        if (x.kind == TokenKind::OperatorOrPunctuator &&
            preprocessing_op_or_punc_primary(x.op_or_punc) ==
                PreprocessingOpOrPunc::ColonColon) {
            if (dependent)
                return start;
            break;
        }
    }
    return {};
}

/* a function-definition of a member of a member class of a class template
   (X<T>::Y::f) that has a default argument ([dcl.fct.default]/6: "default
   arguments ... shall not be specified in the definition of a member
   function outside its class") or a qualified type in its decl-specifier-seq
   without typename ([temp.res]/5): neither is judged here */
bool SemanticAnalysis::member_class_function_unjudged(
    const SyntaxTail &parts, const OwnedArray<uint32_t> &names) const
{
    size_t last = parts.size() - 1, declarator = last - 1;
    /* ([dcl.decl]/4: a trailing requires-clause behind the declarator) */
    bool constrained =
        parts[static_cast<uint32_t>(declarator)].is(SyntaxKind::RequiresClause);
    if (constrained)
        declarator--;
    size_t count = parts.size();
    if (constrained)
        count--;
    if (count == 3 && parts[0].is(SyntaxKind::DeclSpecifierSeq)) {
        bool typename_seen = false, qualified = false;
        /* (a qualification of namespaces only, written without template
           arguments before its last ::: std::coroutine_handle<void>, no
           typename to judge) */
        bool plain_chain = true;
        bool first_name = true;
        uint32_t depth = 0;
        for (TokenIndex t = parts[0].first_token(); t < parts[0].end_token();
             t++) {
            const Token &x = tokens[t];
            if (first_name && x.kind == TokenKind::Identifier) {
                first_name = false;
                LookupResult q =
                    lookup_unqualified(tokens.identifier(t), LookupFilter::Any);
                if (!q.entity || !is_namespace(q.entity))
                    plain_chain = false;
            }
            if (x.kind == TokenKind::OperatorOrPunctuator) {
                const PreprocessingOpOrPunc op =
                    preprocessing_op_or_punc_primary(x.op_or_punc);
                /* (the arguments' own qualifications are theirs) */
                if (op == PreprocessingOpOrPunc::Less) {
                    if (!depth)
                        plain_chain = false;
                    depth++;
                } else if (op == PreprocessingOpOrPunc::Greater && depth) {
                    depth--;
                } else if (op == PreprocessingOpOrPunc::GreaterGreater &&
                           depth > 1) {
                    depth -= 2;
                } else if (op == PreprocessingOpOrPunc::ColonColon && !depth &&
                           !plain_chain) {
                    qualified = true;
                }
            }
            if (syntax_parser.keyword_of(x) == StandardKeyword::Typename)
                typename_seen = true;
        }
        /* (one naming a template parameter: dependent_name_without_typename) */
        if (qualified && !typename_seen &&
            !dependent_name_without_typename(parts[0], names))
            return true;
    }
    bool in_params = false;
    for (TokenIndex t = parts[static_cast<uint32_t>(declarator)].first_token();
         t < parts[static_cast<uint32_t>(declarator)].end_token(); t++) {
        const Token &x = tokens[t];
        if (x.kind == TokenKind::OperatorOrPunctuator) {
            PreprocessingOpOrPunc op =
                preprocessing_op_or_punc_primary(x.op_or_punc);
            if (op == PreprocessingOpOrPunc::LeftParenthesis)
                in_params = true;
            else if (in_params && op == PreprocessingOpOrPunc::Equal)
                return true;
        }
    }
    return false;
}

/*
 * [temp.mem.func]/1: "A member function of a class template may be
 * defined outside of the class template definition in which it is
 * declared."  /1's "the template-arguments are the same as the
 * template-parameters" of its class: template<class T> R S<T>::f(P...)
 * {...}, or of a partial specialization's ([temp.class.spec.mfunc]/1:
 * "The template parameter list of a member of a class template partial
 * specialization shall match the template parameter list of the class
 * template partial specialization.  The template argument list of a member
 * of a class template partial specialization shall match the template
 * argument list of the class template partial specialization."), with the
 * class's parameter names (its body finds them in the class).  Analysed
 * for each specialization of the class there is or will be
 * (define_template_member).
 */
/* the set of member_name_pairs: whether key is in it (inserted when asked) */
bool SemanticAnalysis::member_name_pair(uint64_t key, bool insert)
{
    OwnedArray<uint64_t> &set = member_name_pairs;
    if (insert && 2 * (member_name_pairs_used + 1) > set.size()) {
        OwnedArray<uint64_t> old;
        for (uint64_t k : set)
            if (k)
                old.append(k);
        size_t grown = 1024;
        if (!set.empty())
            grown = 2 * set.size();
        set.resize(grown);
        for (uint64_t &k : set)
            k = 0;
        member_name_pairs_used = 0;
        for (uint64_t k : old)
            member_name_pair(k, true);
    }
    if (set.empty())
        return false;
    size_t mask = set.size() - 1;
    size_t i = static_cast<size_t>((key * 0x9E3779B97F4A7C15u) >> 20) & mask;
    while (set[i] && set[i] != key)
        i = (i + 1) & mask;
    if (set[i])
        return true;
    if (insert) {
        set[i] = key;
        member_name_pairs_used++;
    }
    return false;
}

static bool token_is_ellipsis(const Token &t)
{
    return t.kind == TokenKind::OperatorOrPunctuator &&
           preprocessing_op_or_punc_primary(t.op_or_punc) ==
               PreprocessingOpOrPunc::Ellipsis;
}

bool SemanticAnalysis::member_writes_name(SyntaxElement member, uint32_t name)
{
    /* OPTIMIZATION: a member asked about a third time is indexed */
    uint32_t at = member.index().index();
    while (member_name_asks.size() <= at)
        member_name_asks.append(0);
    uint64_t node = uint64_t{at} + 1;
    if (member_name_asks[at] < 2) {
        member_name_asks[at]++;
        for (TokenIndex t = member.first_token(); t < member.end_token(); t++)
            if (tokens[t].kind == TokenKind::Identifier &&
                tokens.identifier(t) == name)
                return true;
        return false;
    }
    if (member_name_asks[at] == 2) {
        member_name_asks[at]++;
        for (TokenIndex t = member.first_token(); t < member.end_token(); t++)
            if (tokens[t].kind == TokenKind::Identifier)
                member_name_pair(node << 32 | tokens.identifier(t), true);
    }
    return member_name_pair(node << 32 | name, false);
}

AnalysisResult SemanticAnalysis::member_definition_of_template(
    SyntaxRef n, SyntaxRef definition, SyntaxRef inner)
{
    sema::Scope outer = current_scope;
    const Optional<sema::Class> specialized_owner = specialized_member_owner;
    specialized_member_owner = {};
    OwnedArray<SyntaxRef> parameters;
    /* [class.access]/6: the template-head of a member's definition has the
       member's access too; of C::T<...>::m, at least that of C */
    Optional<sema::Scope> head_access = access_class;
    if (definition.is(SyntaxKind::FunctionDefinition)) {
        SyntaxRef qualified = out_of_class_nested(definition);
        Qualification path(qualified);
        if (path.names == 2 && path.outer.is_identifier()) {
            LookupResult first_part = lookup_unqualified(
                tokens.identifier(path.outer.token()), LookupFilter::Any);
            if (first_part.entity &&
                entity_table[first_part.entity].kind == Entity::Kind::ClassType)
                head_access = optional_scope(index_of(first_part.entity));
        }
    }
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        ScopedValue<Optional<sema::Scope>> access(access_class, head_access);
        VTRY_SET(
            r, template_head_parameters(n, parameters, true, true, true, true));
    }
    /* [temp.static]/1: a static data member's definition is a
       simple-declaration */
    bool variable = definition.is(SyntaxKind::SimpleDeclaration);
    SyntaxRef class_member = 0;
    /* [temp.mem.enum]/1: or a member enumeration's definition */
    SyntaxRef enum_nested = 0;
    TokenIndex enum_name = 0;
    if (variable) {
        SyntaxRef only = sole_decl_specifier(definition);
        if (only && only.is(SyntaxKind::ClassSpecifier))
            class_member = only;
        enum_nested = out_of_class_member_enum(only, enum_name);
        if (enum_nested && inner)
            return not_supported_because(n, "temp.mem",
                                         "a member enumeration of a member "
                                         "class template defined outside");
    }
    /* [temp.mem]/1: or a member class of a member class template,
       X<T>::Y<U>::D, a template-head for each simple-template-id */
    SyntaxRef member_template_class = {};
    TokenIndex member_template_class_name = {};
    if (class_member && inner) {
        size_t heads = 2;
        for (SyntaxRef h = inner.template_declaration().declaration();
             h.is(SyntaxKind::TemplateDeclaration);
             h = h.template_declaration().declaration())
            heads++;
        member_template_class = member_class_of_member_template(
            definition, heads, member_template_class_name);
    }
    SyntaxTail parts(definition, leading_gnu_attributes(definition));
    /* (a constructor or destructor has no decl-specifier-seq) */
    /* ([dcl.decl]/4: a trailing requires-clause, between the declarator and
       the body) */
    size_t unconstrained = parts.size();
    if (!variable && unconstrained >= 3 &&
        parts[static_cast<uint32_t>(unconstrained - 2)].is(
            SyntaxKind::RequiresClause))
        unconstrained--;
    if (!variable &&
        ((unconstrained != 3 && unconstrained != 2) ||
         !parts[parts.size() - 1].is(SyntaxKind::FunctionBody,
                                     SyntaxKind::FunctionTryBlock)))
        return not_supported_because(
            n, "temp.mem.func",
            "a member definition of a class template of an unhandled form");
    /* [temp.param]/12: "A default template-argument shall not be specified
       in the template-parameter-lists of the definition of a member of a
       class template that appears outside of the member's class." */
    for (SyntaxRef x : parameters)
        if (template_parameter_has_default(x)) {
            if (tokens.files.behavior.microsoft_extensions)
                return not_supported_because(x, "temp.param",
                                             "a default template argument on "
                                             "a member's out-of-class "
                                             "definition");
            return ill_formed(x,
                              "a default template argument on the "
                              "definition of a member of a class template",
                              "temp.param");
        }
    /* ... nor in the member template's own template-head */
    if (inner) {
        OwnedArray<SyntaxRef> own;
        VTRY(ri, template_head_parameters(inner, own, true, true, true, true));
        for (SyntaxRef x : own)
            if (template_parameter_has_default(x))
                return ill_formed(x,
                                  "cannot add a default template argument to "
                                  "the definition of a member of a class "
                                  "template",
                                  "temp.param");
    }
    SyntaxRef id = 0;
    TokenIndex class_member_name = 0;
    if (enum_nested) {
        QualifierSegments enum_path{SyntaxRef(enum_nested)};
        id = enum_path.names.back();
    } else if (member_template_class) {
        id = first_element(member_template_class.elements());
        class_member_name = member_template_class_name;
    } else if (class_member) {
        id = out_of_class_class_member(class_member, class_member_name,
                                       static_cast<bool>(inner));
    } else if (variable) {
        id = out_of_class_variable_member(definition, none_value, false,
                                          static_cast<bool>(inner));
    } else if (specialized_owner) {
        id = Qualification(out_of_class_nested(definition)).inner;
    } else {
        id = out_of_class_member(definition);
        if (!id) {
            id = out_of_class_member_class_function(definition);
            /* the template parameters' names of the template-heads */
            OwnedArray<uint32_t> names;
            OwnedArray<SyntaxRef> heads;
            VTRY(rh,
                 template_head_parameters(n, heads, true, true, true, true));
            for (SyntaxRef x : heads) {
                TemplateParameterParts form;
                if (template_parameter_form(x, form) && form.named)
                    names.append(tokens.identifier(form.id));
            }
            if (id && member_class_function_unjudged(parts, names))
                return not_supported_because(
                    n, "dcl.fct.default",
                    "an unjudged out-of-class definition of a member class's "
                    "function");
            /* [temp.res]/5 (C++20): the return type's qualified name is
               a type without typename (Outer<T>::Inner*
               Outer<T>::Inner::self(), CWG560); before C++20 clang's
               extension */
            if (id && !instantiation_depth &&
                !tokens.files.behavior.has(LanguageFeature::ImplicitTypename))
                if (TokenIndex missing =
                        dependent_name_without_typename(parts[0], names))
                    VTRY_SET(r,
                             recoverable_extension_used(
                                 DiagnosticId::SemaMissingTypename, missing));
        }
    }
    LookupResult x;
    Optional<sema::Declared> named;
    Optional<sema::Scope> owner_cls;
    if (specialized_owner)
        owner_cls = specialized_owner.value().scope();
    else if (!class_member) {
        SyntaxRef nested = enum_nested;
        if (!enum_nested && variable)
            nested = DeclaratorParts::of_declaration(definition)
                         .id.qualified_id()
                         .nested_name_specifier();
        else if (!enum_nested)
            nested = out_of_class_nested(definition);
        Qualification path(nested);
        if (path.names == 2 && path.outer.is_identifier() &&
            path.inner.is(SyntaxKind::SimpleTemplateId)) {
            LookupResult q = lookup_unqualified(
                tokens.identifier(path.outer.token()), LookupFilter::Any);
            if (q.entity &&
                (entity_table[q.entity].kind == Entity::Kind::ClassType ||
                 is_namespace(q.entity)))
                owner_cls = scope_at(index_of(q.entity));
        }
    }
    if (owner_cls) {
        SyntaxElement tname = id.simple_template_id().template_name();
        if (!tname || !tname.is_identifier())
            return not_supported_because(
                n, "temp.mem.func",
                "a member definition whose template-id is not resolved");
        x = lookup_qualified(owner_cls.value(),
                             tokens.identifier(tname.token()),
                             LookupFilter::Any);
        named = x.unknown_entity;
        if (!named)
            named = x.entity;
        if (x.ambiguous || !named)
            return not_supported_because(
                n, "temp.mem.func",
                "a member definition whose template-id is not resolved");
    } else if (!template_id_name(id, x, named)) {
        return not_supported_because(
            n, "temp.mem.func",
            "a member definition whose template-id is not resolved");
    }
    TemplateRef ct = class_template_of(named);
    if (!ct) {
        AnalysisResult refused = not_supported(n, "temp.mem.func");
        if (SyntaxElement template_name =
                id.simple_template_id().template_name())
            template_name_detail(template_name.token(), x, named);
        return refused;
    }
    if (function_templates[ct].name != index_of(named))
        return not_supported_because(
            n, "temp.mem.func",
            "the name is a class template's injected-class-name");
    if (function_templates[ct].primary)
        return not_supported_because(n, "temp.mem.func",
                                     "the class is a specialization's pattern");
    used(id.simple_template_id().template_name().token(),
         function_templates[ct].entity);
    sema::Scope expected_scope = scope_at(outer);
    if (owner_cls)
        expected_scope = owner_cls.value();
    /* [class.mfct]/2, [class.static.data]/3: "in a namespace scope enclosing
       the class definition": the class template's namespace is nested in the
       one the definition is in (found through a using-directive) */
    sema::Scope template_home =
        entity_table[function_templates[ct].entity].enclosing;
    if (!declared_in_scope_of(declared_of(function_templates[ct].entity),
                              expected_scope) &&
        !(expected_scope.namespace_scope() && template_home.namespace_scope() &&
          expected_scope.encloses(template_home)))
        return not_supported_because(
            n, "temp.mem.func",
            "the class template is declared in another scope");
    /* [class.static.data]/1: "The declaration of a static data member
       ... static ... the keyword static shall appear only in its
       declaration in the class" ([dcl.stc]/1: the storage class specifier
       is not part of a definition outside the class): clang, "'static'
       can only be specified inside the class definition" */
    if (variable && !class_member && !enum_nested && definition.size() &&
        first_element(definition.elements()).is(SyntaxKind::DeclSpecifierSeq)) {
        for (auto sp : first_element(definition.elements()).elements())
            if (sp.is(StandardKeyword::Static))
                return ill_formed(definition,
                                  "'static' can only be specified inside "
                                  "the class definition",
                                  "class.static.data");
    }
    uint32_t index = 0, first = 0;
    sema::Scope scope;
    {
        ScopedValue<Optional<sema::Scope>> access(access_class, head_access);
        VTRY_SET(r, template_parameter_scope(n, parameters, outer, 0, index,
                                             scope, first));
    }
    /* the template-id's arguments in terms of the parameters; what they
       record for claims is the template's */
    OwnedArray<TemplateArgument> arguments;
    partial_arguments++;
    declaring_specializations++;
    r = template_id_arguments_in(id, ct, scope, arguments);
    declaring_specializations--;
    partial_arguments--;
    if (r != AnalysisResult::WellFormed)
        return r;
    uint32_t pattern = 0;
    OwnedArray<TemplateArgument> deduced;
    partial_arguments++;
    declaring_specializations++;
    {
        ScopedValue<SyntaxRef> head(declaring_member_head, n);
        r = matching_specialization(id, ct, arguments.data(), arguments.size(),
                                    pattern, deduced);
    }
    declaring_specializations--;
    partial_arguments--;
    if (r != AnalysisResult::WellFormed)
        return r;
    TokenIndex after_declarator_id = 0;
    if (enum_nested) {
        after_declarator_id = enum_name + 1;
    } else if (class_member) {
        after_declarator_id = class_member_name + 1;
    } else if (variable) {
        SyntaxElement declarator = first_element(definition.elements(1));
        after_declarator_id = declarator.end_token();
        if (declarator.is(SyntaxKind::InitDeclarator))
            after_declarator_id =
                first_element(declarator.elements()).end_token();
    } else {
        TokenIndex name = 0;
        out_of_class_member(definition, name);
        after_declarator_id = name + 1;
    }
    const TemplateArgument *mine = arguments.data();
    auto mine_count = arguments.size();
    FunctionTemplate of = function_templates[ct];
    if (pattern) {
        of = function_templates[TemplateRef::from_number(pattern)];
        mine = deduced.data();
        mine_count = deduced.size();
    }
    /* [temp.mem.func]/1, [class.mfct]/2: a member of a class template
       declared only, which has no member to define (clang's "out-of-line
       definition ... from class without definition") */
    if (!pattern && !of.definition && of.parameter_count &&
        of.parameter_count == parameters.size() &&
        mine_count == parameters.size() &&
        same_template_parameters(first, of.first_parameter, of.parameter_count))
        return ill_formed(n,
                          "a member defined outside a class template that "
                          "has no definition",
                          "temp.mem.func");
    /* each argument the parameter of the same position, with the
       class's parameter's name */
    if (!of.definition || !of.parameter_count ||
        mine_count != parameters.size() ||
        of.parameter_count != parameters.size() ||
        !same_template_parameters(first, of.first_parameter, of.parameter_count,
                                  false))
        return not_supported_because(n, "temp.mem.func",
                                     "a member definition whose parameters do "
                                     "not match the class template's");
    /* (its own parameters: their inner defaults may differ from the
       class's, [temp.param]/12) */
    if (definition.is(SyntaxKind::FunctionDefinition)) {
        template_template_argument_counts(definition, first, parameters.size());
        generic_lambdas_before_cxx14(definition);
    }
    /* [temp.expl.spec]/17: the class the template-id names
       (template<class U> void A<int>::B<U>::g(), A<int> an implicit
       instantiation) is no template: its template-head would be
       template<> (clang: "template parameter list matching the
       non-templated nested type ... should be empty") */
    if (!pattern && !dependent_arguments(arguments))
        return ill_formed(n,
                          "a template parameter list matching a "
                          "non-templated nested type shall be empty",
                          "temp.expl.spec");
    for (uint32_t i = 0; i < mine_count; i++)
        if (!argument_is_parameter(
                mine[i], template_parameter_entities[first + i].value()))
            return not_supported_because(n, "temp.mem.func",
                                         "a member definition whose class "
                                         "arguments are not its parameters");
    /* (a member function or static data member of the class template
       itself takes its own parameter names when instantiated; the other
       members do not yet) */
    /* (a member of a member of the template, A<T>::B<U>::f, not either) */
    bool deeper = false;
    if (inner && definition.is(SyntaxKind::FunctionDefinition)) {
        SyntaxRef nested = out_of_class_nested(definition, none_value);
        deeper = !nested || nested.size() != 2;
    }
    if ((enum_nested || pattern || deeper) &&
        parameter_names_after_declarator(definition, after_declarator_id, first,
                                         of.first_parameter, mine_count))
        return not_supported_because(
            n, "basic.lookup.qual",
            "renamed class template parameters used in a member definition");
    if (enum_nested) {
        switch (member_enum_head_match(of.definition, enum_name)) {
        case EnumHeadMatch::Same:
            break;
        case EnumHeadMatch::Different:
            /* [dcl.enum]/3: "A scoped enumeration shall not be later
               redeclared as unscoped or with a different underlying type.
               An unscoped enumeration shall not be later redeclared as
               scoped" */
            return ill_formed(n,
                              "each redeclaration of an enumeration shall "
                              "have the same enum-key and underlying type",
                              "dcl.enum");
        case EnumHeadMatch::Unknown:
            return not_supported_because(
                n, "dcl.enum",
                "a member enumeration defined with an enum-base spelled "
                "otherwise than declared");
        }
    }
    if (!variable && !inner && of.definition.is(SyntaxKind::ClassSpecifier)) {
        /* [temp.mem]/1: "A member template of a class template that is
           defined outside of its class template definition shall be
           specified with a template-head equivalent to that of the class
           template followed by a template-head equivalent to that of the
           member template": a definition with the class's template-head
           alone, of a name only member templates of the class declare
           (each member that writes the name, a template-declaration) */
        TokenIndex name = 0;
        out_of_class_member(definition, name);
        uint32_t wanted = 0;
        if (name && tokens[name].kind == TokenKind::Identifier)
            wanted = tokens.identifier(name);
        bool by_template = false, by_other = false;
        for (auto member : of.definition.class_specifier()
                               .member_specification()
                               .elements()) {
            if (!wanted || member.is_token())
                continue;
            bool writes = member_writes_name(member, wanted);
            if (writes && member.is(SyntaxKind::TemplateDeclaration))
                by_template = true;
            else if (writes)
                by_other = true;
        }
        if (by_template && !by_other)
            return ill_formed_at_token(
                name,
                "a member template of a class template defined outside of "
                "its class template definition shall be specified with the "
                "class template's template-head followed by the member "
                "template's",
                "temp.mem");
    }
    if (!variable && !class_member && inner &&
        of.definition.is(SyntaxKind::ClassSpecifier)) {
        /* [temp.mem]/1: "shall be specified with a template-head equivalent
           to that of the class template followed by a template-head
           equivalent to that of the member template"; [temp.over.link]/6:
           equivalent heads have corresponding parameters with equivalent
           type-constraints and requires-clauses both there or both not.  The
           members of the class that write the function's name, templates
           with as many parameters: when a constraint is on one head and not
           on the other of each (whether two written constraints are the same
           is not judged here), nothing matches the definition */
        TokenIndex fname = 0;
        out_of_class_member(definition, fname);
        uint32_t fwanted = 0;
        if (fname && tokens[fname].kind == TokenKind::Identifier)
            fwanted = tokens.identifier(fname);
        bool candidate = false, compatible = false;
        for (auto member : of.definition.class_specifier()
                               .member_specification()
                               .elements()) {
            if (!fwanted || member.is_token())
                continue;
            bool writes = false;
            for (TokenIndex t = member.first_token(); t < member.end_token();
                 t++)
                if (tokens[t].kind == TokenKind::Identifier &&
                    tokens.identifier(t) == fwanted)
                    writes = true;
            if (!writes)
                continue;
            OwnedArray<SyntaxRef> pm, pi;
            if (!member.is(SyntaxKind::TemplateDeclaration) ||
                member.size() < 2 ||
                !first_element(member.elements())
                     .is(SyntaxKind::TemplateHead) ||
                !inner.size() ||
                !first_element(inner.elements()).is(SyntaxKind::TemplateHead) ||
                !template_head_list(first_element(member.elements()), pm) ||
                !template_head_list(first_element(inner.elements()), pi) ||
                pm.size() != pi.size()) {
                compatible = true;
                continue;
            }
            candidate = true;
            bool differs =
                !head_constraint(member) != !head_constraint(inner) ||
                !trailing_constraint(member) != !trailing_constraint(inner);
            for (size_t i = 0; i < pm.size(); i++) {
                TemplateParameterParts u, v;
                if (template_parameter_form(pm[i], u) &&
                    template_parameter_form(pi[i], v) &&
                    !u.constraint != !v.constraint)
                    differs = true;
            }
            if (!differs)
                compatible = true;
        }
        if (candidate && !compatible)
            return ill_formed_at_token(
                fname,
                "out-of-line definition of a member template does not match "
                "any declaration in the class: the template-head is not "
                "equivalent to the declared one",
                "temp.mem");
    }
    if (class_member && inner && !member_template_class &&
        of.definition.is(SyntaxKind::ClassSpecifier)) {
        /* [temp.mem]/1: the class template's member template the
           definition declares, with the template-head it was declared
           with: found by its name, a member that is a template-declaration
           of the class template (the definition is analysed per
           specialization, which finds the rest; a head with a
           requires-clause, or no such member, is not judged here) */
        uint32_t wanted = tokens.identifier(class_member_name);
        bool found = false;
        /* [temp.class.spec]/6: of a member class C (A<T>::C::B<U*>), C's
           member-specification */
        SyntaxRef holder = of.definition;
        SyntaxElement head_name = first_element(
            class_member.class_specifier().class_head().elements(1));
        Qualification nested_head{
            SyntaxRef(first_element(head_name.elements()))};
        if (nested_head.names == 2) {
            uint32_t member_class =
                tokens.identifier(nested_head.inner.token());
            holder = {};
            for (auto member : of.definition.class_specifier()
                                   .member_specification()
                                   .elements()) {
                if (member.is_token() ||
                    !member.is(SyntaxKind::MemberDeclaration))
                    continue;
                SyntaxRef c = sole_decl_specifier(member);
                if (!c || !c.is(SyntaxKind::ClassSpecifier))
                    continue;
                auto ch = c.class_specifier().class_head();
                SyntaxElement head_id;
                if (ch && ch.size() >= 2)
                    head_id = first_element(ch.elements(1));
                if (head_id && head_id.is_identifier() &&
                    tokens.identifier(head_id.token()) == member_class)
                    holder = c;
            }
            if (!holder)
                return not_supported_because(
                    n, "temp.mem",
                    "a member class template of a member class not defined "
                    "in its class");
        }
        for (auto member :
             holder.class_specifier().member_specification().elements()) {
            if (member.is_token() ||
                !member.is(SyntaxKind::TemplateDeclaration))
                continue;
            if (member.size() >= 2 && first_element(member.elements(1))
                                          .is(SyntaxKind::FunctionDefinition))
                continue;
            bool writes = member_writes_name(member, wanted);
            if (!writes)
                continue;
            found = true;
            if (head_constraint(member) || trailing_constraint(member))
                return not_supported_because(
                    n, "temp.mem",
                    "a member template definition with a constraint");
        }
        if (!found || head_constraint(inner) || trailing_constraint(inner))
            return not_supported_because(
                n, "temp.mem",
                "a constrained or undeclared out-of-class member template");
    }
    /* (C<A...>::B<U>::f of a specialized owner: a member of B<U>, as
       C::B<U>::f) */
    bool member_of_named = specialized_owner || out_of_class_member(definition);
    bool nested_member_template = false;
    if (!variable && inner && !member_of_named) {
        Qualification path(out_of_class_nested(definition));
        nested_member_template = path.names == 2 && path.inner.is_identifier();
    }
    if (!variable && inner && !member_of_named && !nested_member_template &&
        of.definition.is(SyntaxKind::ClassSpecifier)) {
        /* [temp.mem]/1, [basic.lookup.qual]/3: the member class template
           the second template-head and Y<U> name, declared in the class
           with its parameter names: where the definition's differ, a name
           after the declarator-id is the class's or the definition's, not
           judged here (as for the class's own parameters above); the
           definition is analysed for each specialization of the class */
        Qualification path(out_of_class_nested(definition));
        SyntaxElement y_name = path.inner.simple_template_id().template_name();
        if (!y_name || !y_name.is_identifier())
            return not_supported_because(
                n, "temp.mem",
                "a member class template definition with no template-name");
        uint32_t wanted = tokens.identifier(y_name.token());
        SyntaxRef declared = 0;
        for (auto member : of.definition.class_specifier()
                               .member_specification()
                               .elements()) {
            if (member.is_token())
                continue;
            bool writes = member_writes_name(member, wanted);
            if (!writes)
                continue;
            /* [temp.spec.partial]: a partial specialization of the member
               (template<class T> struct Y<T*>) declares no new template */
            bool specialization = false, declares = false;
            for (TokenIndex t = member.first_token() + 1;
                 t + 1 < member.end_token(); t++) {
                if (tokens[t].kind == TokenKind::Identifier &&
                    tokens.identifier(t) == wanted &&
                    (syntax_parser.keyword_of(tokens[t - 1]) ==
                         StandardKeyword::Class ||
                     syntax_parser.keyword_of(tokens[t - 1]) ==
                         StandardKeyword::Struct ||
                     syntax_parser.keyword_of(tokens[t - 1]) ==
                         StandardKeyword::Union))
                    declares = true;
                if (tokens[t].kind == TokenKind::Identifier &&
                    tokens.identifier(t) == wanted &&
                    tokens[t + 1].kind == TokenKind::OperatorOrPunctuator &&
                    preprocessing_op_or_punc_primary(
                        tokens[t + 1].op_or_punc) ==
                        PreprocessingOpOrPunc::Less &&
                    (syntax_parser.keyword_of(tokens[t - 1]) ==
                         StandardKeyword::Class ||
                     syntax_parser.keyword_of(tokens[t - 1]) ==
                         StandardKeyword::Struct ||
                     syntax_parser.keyword_of(tokens[t - 1]) ==
                         StandardKeyword::Union))
                    specialization = true;
            }
            /* (a data member or a function mentioning the template's name
               declares no class) */
            if (specialization || !declares)
                continue;
            if (declared || !member.is(SyntaxKind::TemplateDeclaration) ||
                member.size() != 2 ||
                !first_element(member.elements()).is(SyntaxKind::TemplateHead))
                return not_supported_because(
                    n, "temp.mem",
                    "a member class template not declared exactly once as a "
                    "template");
            declared = member;
        }
        OwnedArray<SyntaxRef> mine_parameters, class_parameters;
        if (!declared ||
            !template_head_list(first_element(inner.elements()),
                                mine_parameters) ||
            !template_head_list(first_element(declared.elements()),
                                class_parameters) ||
            mine_parameters.size() != class_parameters.size())
            return not_supported_because(n, "temp.mem",
                                         "a member class template definition "
                                         "with an unmatched template-head");
        TokenIndex declarator_name = 0;
        out_of_class_nested(definition, declarator_name);
        for (uint32_t i = 0; i < mine_parameters.size(); i++) {
            SyntaxRef a = mine_parameters[i], b = class_parameters[i];
            if (!a.is(SyntaxKind::TypeParameter) ||
                !b.is(SyntaxKind::TypeParameter))
                return not_supported_because(
                    n, "temp.mem",
                    "a member class template's member with a non-type or "
                    "template parameter");
            /* (class U, or an unnamed class: no name) */
            std::array<uint32_t, 2> names = {0, 0};
            std::array<SyntaxRef, 2> both = {a, b};
            for (size_t k = 0; k < 2; k++) {
                TokenIndex f = both[k].first_token();
                /* (a pack: typename... Args, the ellipsis before the name) */
                if (both[k].end_token() - f > 1 &&
                    token_is_ellipsis(tokens[f + 1]))
                    f++;
                if (both[k].end_token() - f == 1)
                    continue;
                if (tokens[f + 1].kind != TokenKind::Identifier)
                    return not_supported_because(
                        n, "temp.mem",
                        "a member class template parameter of an unhandled "
                        "form");
                names[k] = tokens.identifier(f + 1);
            }
            uint32_t a_name = names[0], b_name = names[1];
            if (a_name == b_name)
                continue;
            for (TokenIndex t = declarator_name + 1; t < definition.end_token();
                 t++)
                if (tokens[t].kind == TokenKind::Identifier &&
                    (tokens.identifier(t) == a_name ||
                     tokens.identifier(t) == b_name))
                    return not_supported_because(
                        n, "basic.lookup.qual",
                        "renamed member class template parameters used in the "
                        "definition");
        }
    }
    TemplateMemberDefinition record;
    record.first_parameter = first;
    record.declaration = n;
    record.definition = definition;
    record.inner = inner;
    record.template_entity = declared_or_none(function_templates[ct].entity);
    record.pattern = pattern;
    record.member_class =
        (!variable && inner && !member_of_named && !nested_member_template) ||
        member_template_class;
    return record_template_member(record);
}

/* the class (not a specialization of a class template) that a
   nested-name-specifier names, in the current scope; else 0 */
Optional<sema::Class> SemanticAnalysis::plain_class_nominated(SyntaxRef nested)
{
    if (!nested.is(SyntaxKind::NestedNameSpecifier))
        return {};
    size_t u = unsupported.size();
    NominatedScope scope;
    AnalysisResult r = AnalysisResult::WellFormed;
    /* [class.access]/6, /7: the names of the declarator-id of a member
       defined outside its class are checked as in that class (a private
       nested class is named by the nested-name-specifier) */
    Optional<sema::Scope> declarator_context =
        optional_scope(scope_of(qualifier_class(nested)));
    if (!declarator_context)
        declarator_context = access_class;
    ScopedValue<Optional<sema::Scope>> member_context(access_class,
                                                      declarator_context);
    /* [class.access]/6: a qualifier with a template-id (channel<void>::
       read_op) is not followed to its class here: its private names pass */
    bool unresolved = false;
    if (!qualifier_class(nested))
        for (auto part : NestedNameSpecifier(nested).parts())
            unresolved |= part.name.is(SyntaxKind::SimpleTemplateId);
    ScopedValue<bool> unresolved_qualifier(qualifier_unresolved, unresolved);
    {
        DiagnosticsSuppressedIf hush(diagnostics, true);
        /* [class.access]/6: the qualified declarator-id of a member's
           definition has the member's access (Outer::Private::member) */
        ScopedValue<Optional<sema::Scope>> access(
            access_class, optional_scope(scope_of(
                              qualifier_class(NestedNameSpecifier(nested)))));
        r = nested_name_specifier(nested, false).into(scope);
    }
    unsupported.resize(u);
    if (r != AnalysisResult::WellFormed || scope.dependent || scope.global)
        return {};
    if (scope.entity.is_global() ||
        entity_table[scope.entity].kind != Entity::Kind::ClassType ||
        !entity_table[scope.entity].details().size)
        return {};
    return scope.entity.as_class();
}

/*
 * [temp.mem]/1: "A member template can be defined within or outside its
 * class definition": template<class T> R C::f(P) {...} for a class C that
 * is no template; the definition of the member template C declares, as
 * define_member_template does for a specialization of a class template.
 */
AnalysisResult SemanticAnalysis::define_plain_member_template(
    SyntaxRef n, SyntaxRef definition, sema::Class c)
{
    /* [class.mfct]/2: in a namespace scope enclosing the class definition */
    if (!current_scope.encloses(c.enclosing()))
        return not_supported_because(n, "class.mfct",
                                     "a member template definition outside the "
                                     "class's enclosing namespaces");
    return define_member_template_of(c, n, n, definition, false);
}

/* [class.ctor]/1, [class.dtor]/1: the constructor or destructor of the
   specialization that a definition outside the class defines (they are not
   found by name); 0 for any other member */
Optional<sema::Function>
SemanticAnalysis::defined_special_member(sema::Class specialization,
                                         const TemplateMemberDefinition &o,
                                         TokenIndex name)
{
    if (tokens.identifier(name) != entity_table[specialization].name)
        return {};
    Optional<sema::Function> d =
        function_or_none(entity_table[specialization].details().destructor);
    if (d && (declared_by(declared_of(d.value()), o.definition) ||
              declared_by(declared_of(d.value()), o.declaration)))
        return d;
    for (sema::Function k : constructors_of(specialization))
        if (declared_by(declared_of(k), o.definition) ||
            declared_by(declared_of(k), o.declaration))
            return function_or_none(k);
    return {};
}

/*
 * [temp.inst]/4: "the implicit instantiation of a class template
 * specialization causes ... the implicit instantiation of the definitions
 * of ... member functions ... when used"; here with the class (as its
 * members defined in it).  The function-definition analysed again where
 * the class's template-parameters' names are its arguments: its
 * nested-name-specifier names the specialization, whose member it defines
 * ([class.mfct]/1), inline as the class's own member functions are
 * ([basic.def.odr]/13: emitted where used, weak).  Errors are the
 * instantiation's, not judged here ([temp.inst]/1; [impl.clang] clang reports
 * them at the definition "in instantiation of" the use): unsupported.
 */
/*
 * [temp.local]/1, [basic.scope.temp]/1: where the member definition o
 * names the class template's parameters otherwise than the class, its
 * names bound to the arguments of specialization x, found while the
 * definition is analysed for it (renamed_parameter)
 */
void SemanticAnalysis::record_renamed_parameters(
    const TemplateMemberDefinition &o, const InstantiationRecord &x)
{
    FunctionTemplate of =
        function_templates[entity_table[x.template_entity].template_record];
    uint32_t first = x.first_argument;
    if (x.pattern) {
        of = function_templates[TemplateRef::from_number(x.pattern)];
        first = x.first_deduced;
    }
    if (!x.specialization || !o.first_parameter ||
        !parameters_renamed(o.first_parameter, of.first_parameter,
                            of.parameter_count))
        return;
    for (const RenamedMemberDefinition &d : renamed_member_definitions)
        if (d.definition == o.definition && d.member_of == x.specialization)
            return;
    const sema::ScopeDeclaration scope =
        new_block_scope(declaring_scope(index_of(x.template_entity)));
    auto parameters =
        template_parameter_entities.run(o.first_parameter, of.parameter_count);
    auto arguments = template_arguments.run(first, of.parameter_count);
    for (uint32_t i = 0; i < of.parameter_count; i++)
        bind_template_argument(scope, declared_of(index_of(parameters[i])),
                               arguments[i]);
    renamed_member_definitions.append({.definition = o.definition,
                                       .member_of = x.specialization,
                                       .names = scope,
                                       .class_parameters = of.first_parameter,
                                       .parameter_count = of.parameter_count});
}

/* the class of a specialization that holds the member class a definition
   outside the template defines: the specialization, or its member class Y
   for X<T>::Y::Z, defined here if it was only declared */
Optional<sema::Class>
SemanticAnalysis::member_class_holder(SyntaxRef only,
                                      sema::Class specialization)
{
    SyntaxRef nested = only.class_specifier()
                           .class_head()
                           .class_head_name()
                           .qualified_class_head_name()
                           .nested_name_specifier();
    /* (each member class on the way, X<T>::Y::W::Z) */
    sema::Class holder = specialization;
    for (uint32_t i = 2; i + 1 < nested.size(); i += 2) {
        Optional<sema::Class> next = as_class(index_of(holder.scope().bound(
            tokens.identifier(first_element(nested.elements(i)).token()))));
        if (!next)
            return {};
        holder = next.value();
        define_deferred_member_class(holder);
    }
    return holder;
}

/* [class.mfct]/1: the class whose member the definition o defines, for the
   specialization of the class template: the specialization itself, or for
   a member of a member class, X<T>::Y::f, Y of the specialization (0 when
   the specialization has no such class) */
Optional<sema::Class>
SemanticAnalysis::member_definition_owner(const TemplateMemberDefinition &o,
                                          sema::Class specialization)
{
    SyntaxRef qualifier = out_of_class_nested(o.definition);
    Qualification path(qualifier);
    if (o.inner || !path.member_classes)
        return specialization;
    return nested_member_class(qualifier, specialization);
}

Optional<sema::Class>
SemanticAnalysis::nested_member_class(SyntaxRef qualifier,
                                      sema::Class specialization)
{
    QualifierSegments path(qualifier);
    sema::Class c = specialization;
    for (size_t i = 1; i < path.names.size(); i++) {
        Optional<sema::Class> next = as_class(index_of(
            c.scope().bound(tokens.identifier(path.names[i].token()))));
        if (!next || !entity_table[next.value()].defined)
            return {};
        c = next.value();
    }
    return c;
}

AnalysisResult SemanticAnalysis::define_template_member(uint32_t member,
                                                        uint32_t index,
                                                        bool recorded)
{
    size_t refusals_before = unsupported.size();
    const TemplateMemberDefinition o = template_member_definitions[member];
    const InstantiationRecord x = instantiations.at_index(index);
    /* (for this specialization only, not what defining it instantiates) */
    bool for_complete = defining_for_complete_specialization;
    ScopedValue<bool> nested(defining_for_complete_specialization, false);
    if (instantiation_depth >= 64)
        return not_supported_because(
            o.declaration, "temp.inst",
            "member definition instantiations nested too deeply");
    bool member_variable_template =
        o.inner && o.definition.is(SyntaxKind::SimpleDeclaration) &&
        out_of_class_variable_member(o.definition, none_value, false, true);
    if (o.member_class)
        return define_member_of_member_class(member, index, recorded);
    /* [temp.expl.spec]/1.7: a member enumeration explicitly specialized for
       this specialization has that definition, not the template's */
    if (!o.inner && o.definition.is(SyntaxKind::SimpleDeclaration)) {
        TokenIndex enum_name = {};
        if (out_of_class_member_enum(sole_decl_specifier(o.definition),
                                     enum_name)) {
            Optional<sema::Declared> me =
                find_declared(x.specialization, tokens.identifier(enum_name));
            for (sema::Declared e : explicitly_specialized_enumerations)
                if (me && e == me.value())
                    return AnalysisResult::WellFormed;
        }
        /* [temp.expl.spec]/7: an explicit specialization of a static data
           member (declared or defined before the template's definition) is
           never implicitly instantiated from the template */
        TokenIndex var_name = {};
        if (out_of_class_variable_member(o.definition, var_name)) {
            Optional<sema::Declared> mv =
                find_declared(x.specialization, tokens.identifier(var_name));
            if (mv && entity_table[mv].kind == Entity::Kind::Variable &&
                entity_table[mv].details().explicitly_instantiated ==
                    EntityDetails::InstantiationKind::Specialization)
                return AnalysisResult::WellFormed;
        }
    }
    /* [temp.expl.spec]/7: an explicit specialization of a member function
       of this specialization, declared before the template's definition,
       is never implicitly instantiated from it (the one function of its
       name) */
    if (!o.inner && o.definition.is(SyntaxKind::FunctionDefinition) &&
        x.specialization) {
        TokenIndex function_name = o.name;
        Optional<sema::Class> home =
            member_definition_owner(o, class_of(x.specialization));
        if (home) {
            Optional<sema::Declared> mf;
            if (conversion_function_id_of(o.definition))
                mf = own_conversion_functions(home.value());
            else if (function_name)
                mf = home.value().scope().bound(
                    tokens.identifier(function_name));
            if (mf && entity_table[mf].kind == Entity::Kind::Function &&
                !entity_table[mf].details().next_overload &&
                entity_table[mf].details().explicitly_instantiated ==
                    EntityDetails::InstantiationKind::Specialization)
                return AnalysisResult::WellFormed;
        }
    }
    record_renamed_parameters(o, x);
    if (o.inner && !member_variable_template)
        return define_member_template(member, index, recorded);
    FunctionTemplate of =
        function_templates[entity_table[x.template_entity].template_record];
    uint32_t first = x.first_argument;
    if (x.pattern) {
        of = function_templates[TemplateRef::from_number(x.pattern)];
        first = x.first_deduced;
    }
    sema::Scope scope_parent =
        scope_at(entity_table[x.template_entity].enclosing);
    bool variable = o.definition.is(SyntaxKind::SimpleDeclaration);
    /* [basic.lookup.unqual]/1: a member class of a member class template's
       specialization (X<T>::Y<U>::D) is defined from namespace scope, as
       written, so that lookup in it starts in the class it defines (the
       parameters' bindings are in this scope, the classes it is a member
       of are its own enclosing ones) */
    if (variable && o.outer_record)
        while (!scope_parent.is_global() &&
               entity_table[scope_parent].kind == Entity::Kind::ClassType)
            scope_parent = scope_parent.parent();
    const sema::ScopeDeclaration scope = new_block_scope(scope_parent);
    /* [temp.local]/1, [basic.scope.temp]/1: the definition's own parameter
       names ([impl.clang] clang does not find the class's, if they differ) */
    uint32_t names = o.first_parameter;
    auto parameters =
        template_parameter_entities.run(names, of.parameter_count);
    auto arguments = template_arguments.run(first, of.parameter_count);
    for (uint32_t i = 0; i < of.parameter_count; i++)
        bind_template_argument(scope, declared_of(index_of(parameters[i])),
                               arguments[i]);
    /* a parameter the class's declaration left unnamed: the class's
       members see the class template's names, so the definition's name of it
       is bound there ([temp.local], [basic.scope.temp]) */
    for (uint32_t i = 0; i < of.parameter_count && x.specialization; i++) {
        uint32_t mine =
            entity_table[template_parameter_entities[names + i]].name;
        if (mine &&
            !entity_table[template_parameter_entities[of.first_parameter + i]]
                 .name &&
            !entity_table.find(x.specialization, mine))
            bind_template_argument(
                scope_at(x.specialization),
                template_parameter_entities[names + i].value(),
                template_arguments[first + i]);
    }
    /* (the qualifier's outer class templates' parameters, as bound for
       their specializations, each level's) */
    for (TemplateMemberDefinition level = o; level.outer_record;
         level = template_member_definitions[level.outer_record - 1]) {
        const TemplateMemberDefinition outer =
            template_member_definitions[level.outer_record - 1];
        const InstantiationRecord ox =
            instantiations[InstantiationRef::from_number(
                level.outer_instantiation)];
        FunctionTemplate oof =
            function_templates[entity_table[ox.template_entity]
                                   .template_record];
        uint32_t ofirst = ox.first_argument;
        if (ox.pattern) {
            oof = function_templates[TemplateRef::from_number(ox.pattern)];
            ofirst = ox.first_deduced;
        }
        for (uint32_t i = 0; i < oof.parameter_count; i++)
            bind_template_argument(
                scope,
                declared_of(index_of(
                    template_parameter_entities[outer.first_parameter + i])),
                template_arguments[ofirst + i]);
    }
    InstantiationContext context;
    enter_instantiation(context, scope, o.declaration);
    template_member_scope = scope;
    declaration_access = Access::Public;
    instantiating = 0;
    class_instantiating = 0;
    /* [class.access]/6: the whole definition, its return type and
       qualified declarator-id too, has the access of the class whose member
       it defines (declarator_access_class does not follow a
       simple-template-id) */
    ScopedValue<Optional<sema::Scope>> member_access(
        access_class, optional_scope(x.specialization));
    AnalysisResult r = AnalysisResult::WellFormed;
    if (member_variable_template) {
        /* [temp.static]/1: the member variable template of this
           specialization takes the definition (variable_template_definition);
           [temp.class.spec.mfunc]: its partial specialization's, the one
           the class's instantiation declared */
        if (SyntaxRef partial = out_of_class_partial_member(o.definition)) {
            auto templates_before = function_templates.size();
            r = variable_partial_specialization(
                o.inner, o.definition, partial,
                optional_scope(x.specialization));
            /* [impl.clang] a specialization of the class instantiated before
               the definition does not get a partial specialization its class
               did not declare (clang's FIXME on PR17294: "not picking up
               partial specializations added after the primary template is
               instantiated") */
            /* (a template template parameter's record may precede it) */
            if (r == AnalysisResult::WellFormed && for_complete)
                for (size_t i = function_templates.size(); i > templates_before;
                     i--) {
                    const FunctionTemplate &made =
                        function_templates[TemplateRef::at(i - 1)];
                    if (made.is_variable && made.primary)
                        forget_template(i - 1);
                }
        } else
            r = variable_template_definition(o.inner, o.definition);
        leave_instantiation(context);
        if (r == AnalysisResult::WellFormed)
            return r;
        return member_definition_unsupported(o.declaration, recorded,
                                             refusals_before);
    }
    if (variable)
        r = simple_declaration(o.definition);
    else {
        /* [temp.inst]/4: a member nobody uses is not instantiated: what
           this definition's body needs waits for its function's use */
        defer_next_body_needs = true;
        /* (a constructor's or destructor's also where the definition
           comes after the specialization, record_template_member) */
        bool special = false;
        TokenIndex declared_name = o.name;
        if (declared_name && x.specialization)
            special = tokens.identifier(declared_name) ==
                      entity_table[x.specialization].name;
        bool defer_unneeded =
            (recorded || special) && x.specialization &&
            entity_table[x.specialization].details().explicitly_instantiated !=
                EntityDetails::InstantiationKind::Definition;
        skip_unneeded_member_body = defer_unneeded;
        skipped_member_body = {};
        r = function_definition(o.definition);
        defer_next_body_needs = false;
        skip_unneeded_member_body = false;
    }
    leave_instantiation(context);
    if (skipped_member_body) {
        PostponedBody b = {};
        b.c = declared_or_none(x.specialization);
        b.function = declared_or_none(index_of(skipped_member_body));
        b.member_definition = member + 1;
        b.instantiation = index;
        postponed_bodies.append(b);
        skipped_member_body = {};
        return AnalysisResult::WellFormed;
    }
    /* the member defined: the class's function this definition declares
       (last_declared may be a name its body declared) */
    Optional<sema::Declared> defined;
    if (r == AnalysisResult::WellFormed && variable) {
        SyntaxRef only = sole_decl_specifier(o.definition);
        TokenIndex class_name = 0;
        if (out_of_class_member_enum(only, class_name)) {
            Optional<sema::Declared> me =
                find_declared(x.specialization, tokens.identifier(class_name));
            if (me && entity_table[me].kind == Entity::Kind::Enumeration &&
                entity_table[me].defined)
                return r;
            r = AnalysisResult::Unsupported;
        } else if (Optional<sema::Class> class_holder = member_class_definition(
                       o, class_of(x.specialization), class_name)) {
            Optional<sema::Declared> mc = find_declared(
                class_holder.value(), tokens.identifier(class_name));
            if (mc && entity_table[mc].kind == Entity::Kind::ClassType &&
                entity_table[mc].defined)
                return r;
            r = AnalysisResult::Unsupported;
        } else {
            /* [temp.static]/1: the specialization's static data member */
            TokenIndex name = 0;
            out_of_class_variable_member(o.definition, name);
            /* (a member of a member class, X<T>::Y::m: Y's of the
               specialization) */
            Optional<sema::Scope> holder = optional_scope(x.specialization);
            SyntaxRef qualifier = DeclaratorParts::of_declaration(o.definition)
                                      .id.qualified_id()
                                      .nested_name_specifier();
            Qualification path(qualifier);
            if (path.member_classes) {
                holder = scope_of(
                    nested_member_class(qualifier, class_of(x.specialization)));
                if (!holder)
                    return member_definition_unsupported(
                        o.declaration, recorded, refusals_before);
            }
            Optional<sema::Declared> v =
                holder.value().bound(tokens.identifier(name));
            if (v && entity_table[v].kind == Entity::Kind::Variable &&
                (declared_by(v.value(), o.definition) ||
                 declared_by(v.value(), o.declaration)))
                defined = v;
            if (!defined)
                r = AnalysisResult::Unsupported;
        }
    } else if (r == AnalysisResult::WellFormed) {
        TokenIndex name = 0;
        out_of_class_member(o.definition, name);
        /* [class.mfct]/1: a member of a member class Y of the class
           template, X<T>::Y::f: the class is Y of the specialization */
        Optional<sema::Scope> owner = optional_scope(x.specialization);
        SyntaxRef qualifier = out_of_class_nested(o.definition);
        Qualification path(qualifier);
        if (!o.inner && path.member_classes) {
            owner = scope_of(
                nested_member_class(qualifier, class_of(x.specialization)));
            if (!owner)
                return member_definition_unsupported(o.declaration, recorded,
                                                     refusals_before);
        }
        if (Optional<sema::Function> special =
                defined_special_member(owner->to_class(), o, name))
            defined = declared_of(special.value());
        if (!defined) {
            uint32_t lookup_id = member_definition_lookup_id(o, name);
            /* (the overload this definition is the member's) */
            if (lookup_id)
                for (sema::Declared f :
                     overloads_of(owner.value().bound(lookup_id))) {
                    if (defined || !as_function(f))
                        break;
                    if (declared_by(f, o.definition) ||
                        declared_by(f, o.declaration))
                        defined = f;
                }
        }
        if (!defined)
            r = AnalysisResult::Unsupported;
    }
    if (r == AnalysisResult::WellFormed) {
        /* (a static data member of a class template is weak and emitted
           where used, as an inline variable: [basic.def.odr]/13) */
        if (!entity_table[defined.value()].inline_)
            entity_table[defined.value()].inline_for_linkage = true;
        entity_table[defined.value()].inline_ = true;
        return r;
    }
    /* [temp.inst]/1: a definition ill-formed for this specialization, with
       every construct analysed and the error reported: the template's
       definition is the declaration clang reports it at [impl.clang] */
    /* (a static data member of a class neither explicitly instantiated by
       a declaration nor excluded from one, not an array: those cases
       instantiate a definition clang does not [impl.clang], and stay
       refused until that is fixed) */
    /* (a member function's: [temp.inst]/4, defined where its definition
       is needed, which this analysis asks for there) */
    if (r == AnalysisResult::IllFormed && !variable &&
        unsupported.size() == refusals_before &&
        entity_table[x.specialization].details().explicitly_instantiated ==
            EntityDetails::InstantiationKind::None) {
        if (recorded)
            for (AnalysedDeclaration &d : declarations)
                if (recorded_as(d.node, o.declaration) &&
                    d.result == AnalysisResult::WellFormed)
                    d.result = AnalysisResult::IllFormed;
        return r;
    }
    bool judged =
        r == AnalysisResult::IllFormed && variable &&
        unsupported.size() == refusals_before &&
        entity_table[x.specialization].details().explicitly_instantiated !=
            EntityDetails::InstantiationKind::Declaration;
    if (judged) {
        TokenIndex name = {};
        out_of_class_variable_member(o.definition, name);
        Optional<sema::Declared> v;
        if (name)
            v = find_declared(x.specialization, tokens.identifier(name));
        judged = v && entity_table[v].kind == Entity::Kind::Variable &&
                 !entity_table[v].gnu_flags.has(
                     GnuFlag::ExcludeFromExplicitInstantiation) &&
                 type_table[entity_table[v].type.unqualified()].kind !=
                     Type::Kind::Array;
    }
    if (judged) {
        if (recorded)
            for (AnalysedDeclaration &d : declarations)
                if (recorded_as(d.node, o.declaration) &&
                    d.result == AnalysisResult::WellFormed)
                    d.result = AnalysisResult::IllFormed;
        return r;
    }
    return member_definition_unsupported(o.declaration, recorded,
                                         refusals_before);
}

/*
 * [temp.mem]/1: template<class T> template<class U> R X<T>::Y<U>::f(P) {...}
 * for the specialization of X that instantiations[index] made: the
 * definition is a member of the member class template Y of that
 * specialization, recorded for Y's specializations as a member of a class
 * template is (member_definition_of_template), with the qualifier's
 * parameters of X bound to the specialization's arguments.  The second
 * template-head is Y's own, and the qualifier's Y<U> its parameters.  A
 * member class of Y's member class template, X<T>::Y<U>::Z<V>::D, is
 * recorded for Y's specializations in turn, one simple-template-id of the
 * qualifier and one template-head a level (the records' outer_record chain).
 */
AnalysisResult SemanticAnalysis::define_member_of_member_class(uint32_t member,
                                                               uint32_t index,
                                                               bool recorded)
{
    size_t refusals_before = unsupported.size();
    const TemplateMemberDefinition o = template_member_definitions[member];
    const Optional<sema::Class> c =
        class_or_none(instantiations.at_index(index).specialization);
    TokenIndex declarator_name;
    SyntaxRef nested =
        member_definition_qualifier(o.definition, declarator_name);
    /* (the qualifier's simple-template-id of this level: one for each
       record of the chain) */
    size_t level = 1;
    for (uint32_t at = o.outer_record; at;
         at = template_member_definitions[at - 1].outer_record)
        level++;
    QualifierSegments path(nested);
    if (!c || !nested || path.names.size() <= level ||
        !path.names[level].is(SyntaxKind::SimpleTemplateId) ||
        head_constraint(o.inner) || trailing_constraint(o.inner))
        return member_definition_unsupported(o.declaration, recorded,
                                             refusals_before);
    /* [basic.lookup.qual]/1: Y, looked up in the specialization of X the
       qualifier's X<T> names for these arguments */
    SyntaxRef y_id = path.names[level];
    LookupResult found;
    Optional<sema::Declared> held;
    if (!template_id_name(y_id, found, held, scope_of(c)))
        return member_definition_unsupported(o.declaration, recorded,
                                             refusals_before);
    TemplateRef yt = class_template_of(held);
    if (!yt || function_templates[yt].name != index_of(held) ||
        function_templates[yt].primary || !function_templates[yt].is_class ||
        !function_templates[yt].definition ||
        entity_table[held].enclosing != c.value())
        return member_definition_unsupported(o.declaration, recorded,
                                             refusals_before);
    /* [temp.expl.spec]/16: Y explicitly specialized for this specialization
       of X has its own members, not the primary member template's */
    if (function_templates[yt].explicitly_specialized_member)
        return AnalysisResult::WellFormed;
    const FunctionTemplate d = function_templates[yt];
    used(y_id.simple_template_id().template_name().token(), d.entity);
    OwnedArray<SyntaxRef> parameters;
    /* (the template-head analysed at namespace scope, as written: Y's
       enclosing classes are the specializations of further levels) */
    sema::Scope home = entity_table[c.value()].enclosing;
    while (!home.is_global() &&
           entity_table[home].kind == Entity::Kind::ClassType)
        home = entity_table[home].enclosing;
    InstantiationContext context;
    enter_instantiation(context, scope_at(home), o.declaration);
    uint32_t number = 0, first = 0;
    sema::Scope scope;
    AnalysisResult r =
        template_head_parameters(o.inner, parameters, true, true, true, true);
    current_scope = c.value();
    if (r == AnalysisResult::WellFormed)
        r = template_parameter_scope(o.inner, parameters, c.value(), 0, number,
                                     scope, first);
    /* [temp.mem]/1: Y<U>'s arguments, analysed in the scope of the second
       template-head, are its own parameters in order ([temp.class]/3, as
       member_definition_of_template's) */
    OwnedArray<TemplateArgument> arguments;
    if (r == AnalysisResult::WellFormed) {
        partial_arguments++;
        declaring_specializations++;
        r = template_id_arguments_in(y_id, yt, scope, arguments);
        declaring_specializations--;
        partial_arguments--;
    }
    leave_instantiation(context);
    if (r != AnalysisResult::WellFormed ||
        d.parameter_count != parameters.size() ||
        arguments.size() != parameters.size() ||
        !same_template_parameters(first, d.first_parameter, d.parameter_count))
        return member_definition_unsupported(o.declaration, recorded,
                                             refusals_before);
    for (auto [i, parameter] :
         enumerate(template_parameter_entities.run(first, parameters.size())))
        if (!argument_is_parameter(arguments[i], parameter.value()))
            return member_definition_unsupported(o.declaration, recorded,
                                                 refusals_before);
    if (parameter_names_after_declarator(o.definition, declarator_name + 1,
                                         first, d.first_parameter,
                                         d.parameter_count))
        return not_supported_because(o.declaration, "basic.lookup.qual",
                                     "renamed class parameters used in a "
                                     "member class's member definition");
    TemplateMemberDefinition record;
    record.first_parameter = first;
    record.declaration = o.declaration;
    record.definition = o.definition;
    record.template_entity = declared_or_none(d.entity);
    record.outer_record = member + 1;
    record.outer_instantiation = index + 1;
    /* (a member class template of Y's further in: the next template-head
       is its own) */
    if (path.names.size() > level + 1) {
        record.inner = o.inner.template_declaration().declaration();
        record.member_class = true;
    }
    return record_template_member(record);
}

/*
 * [basic.lookup.qual]/3: "names following the qualified-id being declared
 * are looked up in the scope of the member's class", which finds the
 * class's template-parameter names (template_parameter_entities[theirs
 * ..]), not this definition's (mine ..), where the two differ: whether the
 * definition writes either name from token after on (such a definition is
 * not analysed)
 */
bool SemanticAnalysis::parameters_renamed(uint32_t mine, uint32_t theirs,
                                          uint32_t count) const
{
    for (uint32_t i = 0; i < count; i++) {
        uint32_t class_name =
            entity_table[template_parameter_entities[theirs + i]].name;
        if (class_name &&
            entity_table[template_parameter_entities[mine + i]].name !=
                class_name)
            return true;
    }
    return false;
}

bool SemanticAnalysis::parameter_names_after_declarator(SyntaxRef definition,
                                                        TokenIndex after,
                                                        uint32_t mine,
                                                        uint32_t theirs,
                                                        uint32_t count) const
{
    for (uint32_t i = 0; i < count; i++) {
        uint32_t mine_name =
            entity_table[template_parameter_entities[mine + i]].name;
        uint32_t class_name =
            entity_table[template_parameter_entities[theirs + i]].name;
        /* (a parameter the class's declaration left unnamed has no name
           to confuse the definition's with) */
        if (mine_name == class_name || !class_name)
            continue;
        for (TokenIndex t = after; t < definition.end_token(); t++)
            if (tokens[t].kind == TokenKind::Identifier &&
                (tokens.identifier(t) == mine_name ||
                 tokens.identifier(t) == class_name))
                return true;
    }
    return false;
}

/* a member definition of a class template recorded, and defined for the
   specializations of the class (of its pattern) defined before it */
AnalysisResult
SemanticAnalysis::record_template_member(const TemplateMemberDefinition &m)
{
    auto member = template_member_definitions.size();
    TemplateMemberDefinition recorded = m;
    recorded.name = member_definition_name(recorded);
    template_member_definitions.append(recorded);
    AnalysisResult result = AnalysisResult::WellFormed;
    /* (by the index of instantiations by template, brought up to date at
       each step: the loop's own instantiations are visited too, as by the
       scan of all it replaces) */
    for (uint32_t k =
             instantiations_of_templates().first(index_of(m.template_entity));
         k; k = instantiations_of_templates().after(k)) {
        const InstantiationRecord &y =
            instantiations[InstantiationRef::from_number(k)];
        if (index_of(y.template_entity) != index_of(m.template_entity) ||
            y.pattern != m.pattern || !y.specialization || y.defining ||
            entity_table[y.specialization].kind != Entity::Kind::ClassType ||
            !entity_table[y.specialization].defined)
            continue;
        /* [temp.inst]/4: ordinary members of an existing implicit
           specialization wait for use just as they do when the definition
           precedes the specialization.  Constructors and destructors still
           use the existing path: their explicit specializations are not
           tracked by the postponed-name lookup.  Explicit instantiations
           likewise retain their point-of-instantiation handling. */
        TokenIndex name = recorded.name;
        bool special = name && tokens.identifier(name) ==
                                   entity_table[y.specialization].name;
        AnalysisResult one{};
        /* [temp.explicit]/10: an explicit instantiation declaration
           instantiates nothing: its members wait for use, or for the
           explicit instantiation definition, as an implicit
           specialization's (their classes may be incomplete here).  An
           explicit instantiation definition before this definition
           instantiated the members defined then ([temp.explicit]/12:
           "only for those members that have been defined at the point of
           instantiation"): this one waits for use too (CWG 546) */
        EntityDetails::InstantiationKind explicit_kind =
            entity_table[y.specialization].details().explicitly_instantiated;
        ScopedValue<bool> complete(defining_for_complete_specialization, true);
        if (special ||
            explicit_kind == EntityDetails::InstantiationKind::Specialization)
            one = define_template_member(member, k - 1, false);
        else
            one = defer_or_define_member(member, k - 1, false);
        if (one != AnalysisResult::WellFormed &&
            result == AnalysisResult::WellFormed)
            result = one;
    }
    return result;
}

/* the parameters from first on, of another declaration of f, are named
   otherwise than f's own */
bool SemanticAnalysis::renames_parameters(const FunctionTemplate &f,
                                          uint32_t first) const
{
    for (uint32_t i = 0; i < f.parameter_count; i++)
        if (entity_table[template_parameter_entities[first + i]].name !=
            entity_table[template_parameters_of(f)[i]].name)
            return true;
    return false;
}

/* ... and are bound in the scopes of f's specializations to their arguments */
void SemanticAnalysis::bind_renamed_parameters(const FunctionTemplate &f,
                                               uint32_t first)
{
    for (uint32_t k = 0; k < instantiations.size(); k++) {
        const InstantiationRecord &x = instantiations.at_index(k);
        if (index_of(x.template_entity) != f.entity ||
            x.argument_count != f.parameter_count || !x.scope)
            continue;
        for (uint32_t i = 0; i < x.argument_count; i++)
            bind_template_argument(
                x.scope.value(), template_parameter_entities[first + i].value(),
                template_arguments[x.first_argument + i]);
    }
}

/* a member's definition outside its class that is not known to be
   well-formed for a specialization of the class: unsupported, and the
   declaration already analysed (recorded) too */
/* whether the analysed declaration node is the recorded declaration, or
   the template<> whose declaration it is ([temp.expl.spec]/16:
   template<> template<class U> R A<int>::B<U>::f()) */
bool SemanticAnalysis::recorded_as(SyntaxRef node, SyntaxRef declaration) const
{
    if (node == declaration)
        return true;
    return node.is(SyntaxKind::ExplicitSpecialization) && node.size() &&
           SyntaxRef(last_element(node.elements())) == declaration;
}

AnalysisResult SemanticAnalysis::member_definition_unsupported(
    SyntaxRef declaration, bool recorded, size_t refusals_before)
{
    size_t unsupported_before = unsupported.size();
    /* recorded in unsupported; this function returns its own result */
    (void)not_supported_since(
        declaration, "temp.inst",
        "an out-of-class member definition that fails for a specialization",
        refusals_before);
    if (!recorded)
        return AnalysisResult::Unsupported;
    for (AnalysedDeclaration &d : declarations) {
        if (!recorded_as(d.node, declaration) ||
            d.result != AnalysisResult::WellFormed)
            continue;
        d.result = AnalysisResult::Unsupported;
        d.first_unsupported = static_cast<uint32_t>(unsupported_before);
        d.has_unsupported = unsupported.size() > unsupported_before;
    }
    return AnalysisResult::Unsupported;
}

/*
 * [temp.mem]/1, [temp.mem.func]/1: the member function template of a
 * class template, defined outside it (template<class T> template<class U>
 * R S<T>::f(P) {...}), for the specialization of the class that
 * instantiations[index] made: the definition of the member template of the
 * specialization that declares it (the declaration's template-head and
 * function type the definition's, [temp.over.link]/7, the same parameter
 * names so that the body finds the declaration's), kept for its
 * specializations (instantiate_definition).
 */
AnalysisResult SemanticAnalysis::define_member_template(uint32_t member,
                                                        uint32_t index,
                                                        bool recorded)
{
    const TemplateMemberDefinition o = template_member_definitions[member];
    Optional<sema::Class> c =
        class_or_none(instantiations.at_index(index).specialization);
    if (o.definition.is(SyntaxKind::SimpleDeclaration)) {
        /* [temp.class.spec]/6: of a member class of the specialization
           (template<class T> template<class U> struct A<T>::C::B<U*>), the
           member class template is C's: C, looked up in the
           specialization */
        SyntaxRef only = sole_decl_specifier(o.definition);
        SyntaxElement head_name =
            first_element(only.class_specifier().class_head().elements(1));
        Qualification nested{SyntaxRef(first_element(head_name.elements()))};
        if (c && nested.names == 2) {
            LookupResult found = lookup_qualified(
                c.value(), tokens.identifier(nested.inner.token()),
                LookupFilter::Any);
            if (found.ambiguous || !found.entity ||
                entity_table[found.entity].kind != Entity::Kind::ClassType)
                return member_definition_unsupported(o.declaration, recorded,
                                                     unsupported.size());
            c = found.entity.value().as_class();
        }
        return define_member_class_template_of(c.value(), o.declaration,
                                               o.inner, o.definition, recorded);
    }
    /* [temp.mem]/1, [basic.lookup.qual]/1: of a member class of the
       specialization (template<class T> template<class U> S<T>::C::f), the
       member template is C's: C, looked up in the specialization */
    SyntaxRef nested = out_of_class_nested(o.definition);
    Qualification path(nested);
    if (c && path.names == 2 && path.inner.is_identifier()) {
        LookupResult found =
            lookup_qualified(c.value(), tokens.identifier(path.inner.token()),
                             LookupFilter::Any);
        if (found.ambiguous || !found.entity ||
            entity_table[found.entity].kind != Entity::Kind::ClassType)
            return member_definition_unsupported(o.declaration, recorded,
                                                 unsupported.size());
        c = found.entity.value().as_class();
        /* [temp.inst]/2: a member class of a class template specialization is
           not instantiated until needed; defer its out-of-class member
           template definitions until the member class itself is defined. */
        if (!entity_table[c.value()].defined)
            return AnalysisResult::WellFormed;
    }
    return define_member_template_of(c.value(), o.declaration, o.inner,
                                     o.definition, recorded, false, member + 1,
                                     index + 1);
}

/*
 * [temp.mem]/1: the member class template of a class template, defined
 * outside it (template<class T> template<class U> struct S<T>::X {...};),
 * for the specialization c: the member class template of c that declares X
 * takes the definition, as a class template declared before does
 * (class_template_definition); X<B> is then instantiated as any class
 * template's specialization (instantiate_class).
 */
AnalysisResult SemanticAnalysis::define_member_class_template_of(
    sema::Class c, SyntaxRef declaration, SyntaxRef inner, SyntaxRef definition,
    bool recorded, bool specialization)
{
    size_t refusals_before = unsupported.size();
    OwnedArray<SyntaxRef> parameters;
    InstantiationContext context;
    enter_instantiation(context, c.enclosing(), declaration);
    /* [temp.class.spec]/6: the head of a definition where a class encloses
       c (A<T>::C::B<U*>), as define_member_template_of's */
    if (entity_table[current_scope].kind == Entity::Kind::ClassType)
        template_member_scope = current_scope;
    SyntaxRef only = sole_decl_specifier(definition);
    TokenIndex name_token = 0;
    AnalysisResult r = AnalysisResult::WellFormed;
    if (!only || !out_of_class_class_member(only, name_token, true) ||
        template_head_parameters(inner, parameters, true, true, true, true) !=
            AnalysisResult::WellFormed ||
        head_constraint(inner) || trailing_constraint(inner)) {
        leave_instantiation(context);
        return member_definition_unsupported(declaration, recorded,
                                             refusals_before);
    }
    uint32_t name = tokens.identifier(name_token);
    current_scope = c;
    /* [temp.class.spec]/5: a partial specialization of the member class
       template, X<U*>: declared in the specialization as one written in
       its class is */
    SyntaxElement partial_name =
        first_element(only.class_specifier().class_head().elements(1));
    if (first_element(partial_name.elements(1))
            .is(SyntaxKind::SimpleTemplateId)) {
        member_partial_class = c;
        r = with_value(defining_class, {}, [&] {
            return class_specialization_definition(inner, only, parameters);
        });
        member_partial_class = {};
        leave_instantiation(context);
        if (r != AnalysisResult::WellFormed)
            return member_definition_unsupported(declaration, recorded,
                                                 refusals_before);
        return r;
    }
    uint32_t number = 0, first = 0;
    sema::Scope scope;
    r = template_parameter_scope(inner, parameters, c, name, number, scope,
                                 first);
    leave_instantiation(context);
    Optional<sema::Declared> held =
        declared_or_none(entity_table.find(c, name));
    TemplateRef declared = class_template_of(held);
    if (r != AnalysisResult::WellFormed || !held || !declared ||
        function_templates[declared].name != index_of(held) ||
        function_templates[declared].primary ||
        !function_templates[declared].is_class)
        return member_definition_unsupported(declaration, recorded,
                                             refusals_before);
    /* [temp.expl.spec]/16: an explicit specialization of the member class
       template for the implicit specialization c replaces the definition
       c's instantiation gave it, once, and before (/7) any specialization
       of it that the old definition would have made */
    bool replaces = false;
    /* [basic.def.odr]/1: its second such explicit specialization is a
       redefinition (CWG727's E<char>::F) */
    if (function_templates[declared].definition && specialization &&
        !recorded && function_templates[declared].explicitly_specialized_member)
        return ill_formed(declaration,
                          "a redefinition of an explicitly specialized member "
                          "class template",
                          "basic.def.odr");
    if (function_templates[declared].definition) {
        if (!specialization ||
            function_templates[declared].explicitly_specialized_member ||
            member_template_specialized(declared))
            return member_definition_unsupported(declaration, recorded,
                                                 refusals_before);
        replaces = true;
    }
    const FunctionTemplate d = function_templates[declared];
    /* [temp.over.link]/6: the same template-head */
    if (entity_table[d.entity].enclosing != c ||
        d.parameter_count != parameters.size() ||
        !same_template_parameters(first, d.first_parameter,
                                  d.parameter_count) ||
        !same_constraints(d.declaration, inner))
        return member_definition_unsupported(declaration, recorded,
                                             refusals_before);
    for (auto &parameter :
         template_parameter_entities.run(first, d.parameter_count))
        if (entity_table[parameter].kind != Entity::Kind::TemplateEntity)
            entity_table[parameter].template_record = declared;
    FunctionTemplate &record = function_templates[declared];
    record.declaration = inner;
    record.definition = only;
    record.first_parameter = first;
    /* [temp.class.spec.mfunc]/2: "If the primary member template is
       explicitly specialized for a given (implicit) specialization of the
       enclosing class template, the partial specializations of the member
       template are ignored for this specialization of the enclosing class
       template" */
    if (specialization)
        record.explicitly_specialized_member = true;
    if (replaces)
        ignore_partial_specializations(declared);
    entity_table[d.entity].defined = true;
    entity_table.add_declaration(d.entity, inner);
    return AnalysisResult::WellFormed;
}

/* whether class template t has a specialization (an instantiation
   record) already */
bool SemanticAnalysis::member_template_specialized(TemplateRef t) const
{
    const Optional<sema::Declared> e =
        declared_or_none(function_templates[t].entity);
    for (uint32_t k = instantiations_of_templates().first(index_of(e)); k;
         k = instantiations_of_templates().after(k))
        if (instantiations[InstantiationRef::from_number(k)].template_entity ==
            e)
            return true;
    return false;
}

/* the partial specializations of class template t declared so far, no
   longer matched (matching_specialization) */
void SemanticAnalysis::ignore_partial_specializations(TemplateRef t)
{
    auto by_primary = [](const FunctionTemplate &f) { return f.primary; };
    templates_by_primary.update(function_templates, by_primary);
    for (uint32_t n = templates_by_primary.first(t); n;
         n = templates_by_primary.after(n))
        if (function_templates.at_index(n - 1).primary == t)
            function_templates.at_index(n - 1).unusable = true;
}

/* the member template of class c that the template-declaration
   (declaration, whose template-head is inner) defines */
AnalysisResult SemanticAnalysis::define_member_template_of(
    sema::Class c, SyntaxRef declaration, SyntaxRef inner, SyntaxRef definition,
    bool recorded, bool allow_redefine, uint32_t outer_member,
    uint32_t outer_instantiation)
{
    size_t refusals_before = unsupported.size();
    OwnedArray<SyntaxRef> parameters;
    InstantiationContext context;
    enter_instantiation(context, c.enclosing(), declaration);
    /* [temp.mem]/1: the head of an out-of-class definition, also where a
       class encloses c (A::B::f) */
    template_member_scope = current_scope;
    if (template_head_parameters(inner, parameters, true, true, true, true) !=
        AnalysisResult::WellFormed) {
        leave_instantiation(context);
        return member_definition_unsupported(declaration, recorded,
                                             refusals_before);
    }
    for (SyntaxRef x : parameters)
        if (template_parameter_has_default(x)) {
            leave_instantiation(context);
            return member_definition_unsupported(declaration, recorded,
                                                 refusals_before);
        }
    current_scope = c;
    uint32_t number = 0, first = 0;
    sema::Scope scope;
    Specified s;
    DeclaratorMeaning m;
    QualifiedType type;
    uint32_t lead = leading_gnu_attributes(definition);
    AnalysisResult r =
        template_parameter_scope(inner, parameters, c, 0, number, scope, first);
    /* (the parameters' scope stands for the namespace of the qualified
       declarator-id, as define_template_member's) */
    template_member_scope = scope;
    /* [temp.local]/1, [basic.scope.temp]/1: the outer template-head's own
       parameter names, where they differ from the class's, name the
       specialization's arguments in the definition: bound in the member
       template's parameter scope, whose parent stays the class */
    if (r == AnalysisResult::WellFormed && outer_member) {
        const TemplateMemberDefinition od =
            template_member_definitions[outer_member - 1];
        const InstantiationRecord ox =
            instantiations[InstantiationRef::from_number(outer_instantiation)];
        FunctionTemplate oof =
            function_templates[entity_table[ox.template_entity]
                                   .template_record];
        uint32_t ofirst = ox.first_argument;
        if (ox.pattern) {
            oof = function_templates[TemplateRef::from_number(ox.pattern)];
            ofirst = ox.first_deduced;
        }
        for (uint32_t i = 0; od.first_parameter && i < oof.parameter_count;
             i++) {
            Optional<sema::Declared> pe =
                template_parameter_entities[od.first_parameter + i];
            if (!entity_table.find(scope, entity_table[pe].name))
                bind_template_argument(scope, pe.value(),
                                       template_arguments[ofirst + i]);
        }
    }
    if (r == AnalysisResult::WellFormed)
        r = function_template_declarator(definition, lead, c, scope, s, m,
                                         type);
    Qualifiers cv = function_cv;
    RefQualifier ref = function_ref;
    bool exceptions_specified = m.exceptions.written;
    bool adds_default_argument = false;
    for (const ParameterMeaning &p : function_parameters)
        adds_default_argument = adds_default_argument || p.default_argument;
    leave_instantiation(context);
    DeclarationTail tail(definition, lead);
    bool constructor =
        (tail.count > 0 && declares_special_member(c, tail.first)) ||
        (tail.count > 1 && tail.first.is(SyntaxKind::DeclSpecifierSeq) &&
         declares_special_member(c, tail.second));
    Optional<sema::Declared> held;
    if (r == AnalysisResult::WellFormed && constructor) {
        held =
            declared_or_none(entity_table[c].details().constructor_templates);
    } else if (r == AnalysisResult::WellFormed && m.has_id) {
        const Optional<sema::Declared> named =
            declared_or_none(entity_table.find(c, tokens.identifier(m.id)));
        held = named;
        if (held)
            held = member_templates_of(held);
        /* [dcl.meaning]/1: of a defined class, a name it has no member
           template of (none at all, or no template) is no previously
           declared member; one whose declaration was not analysed stays
           unjudged */
        if (!held && !recorded && c.defined() &&
            (!named ||
             (entity_table[named.value()].kind == Entity::Kind::Function &&
              !entity_table[named.value()].held_by_template)))
            return ill_formed_at_token(m.id,
                                       "when the declarator-id is qualified, "
                                       "the declaration shall refer to a "
                                       "previously declared member of the "
                                       "class",
                                       "dcl.meaning");
    }
    if (!held)
        return member_definition_unsupported(declaration, recorded,
                                             refusals_before);
    /* the declaration the definition matches: not defined yet, the same
       template-parameters and function type ([temp.over.link]/7) */
    OwnedArray<TemplateRef> group;
    function_template_overloads(held, group);
    auto count = parameters.size();
    /* [temp.over.link]: the declaration the template-head and type match;
       or, where a non-type parameter's type is spelled otherwise (libc++'s
       priority_queue names container_type in the class and _Container
       outside it), the one declaration of this signature there is */
    TemplateRef alike;
    TemplateRef matched;
    uint32_t alike_count = 0;
    for (TemplateRef g : group) {
        const FunctionTemplate f = function_templates[g];
        const Entity old = entity_table[f.entity];
        /* C++11 [dcl.constexpr]/8: a constexpr non-static member function
           is const, the definition's constexpr as the declaration's */
        bool implicit_const =
            s.constexpr_ && old.nonstatic_member &&
            tokens.files.behavior.edition < StandardEdition::Cplusplus14 &&
            old.has_qualifiers(cv | cv_const, ref);
        if (old.enclosing != c ||
            (!old.has_qualifiers(cv, ref) && !implicit_const) ||
            old.constexpr_ != s.constexpr_)
            continue;
        /* [temp.inst]/2: a member class defined within its enclosing
           specialization's instantiation (a data member of its type) took
           this definition when it was defined (define_deferred_member_class),
           and the specialization's own pass meets it again */
        if (f.definition == definition && !allow_redefine)
            return AnalysisResult::WellFormed;
        /* (one with a requires-clause is matched by it too, never by the
           signature alone) */
        if (!head_constraint(f.declaration) && !head_constraint(inner) &&
            !trailing_constraint(f.declaration) &&
            !trailing_constraint(inner) &&
            equivalent_template(f, inner, first, count, type, true)) {
            alike = g;
            alike_count++;
        }
        if (!matched && (allow_redefine || !f.definition) &&
            equivalent_template(f, inner, first, count, type))
            matched = g;
    }
    if (!matched && alike_count == 1 && !function_templates[alike].definition)
        matched = alike;
    if (matched) {
        /* [dcl.fct.default]/4: "Default arguments shall not be added in
           later declarations of a function template" */
        if (adds_default_argument)
            return ill_formed(declaration,
                              "default arguments shall not be added in later "
                              "declarations of a function template",
                              "dcl.fct.default");
        TemplateRef g = matched;
        const FunctionTemplate f = function_templates[g];
        const Entity old = entity_table[f.entity];
        const bool renamed = renames_parameters(f, first);
        if (renamed) {
            VTRY(merged,
                 merge_template_defaults(declaration, f.first_parameter, first,
                                         f.parameter_count, false));
        }
        /* a declaration (template<> template<class U> R C<int>::f(U);)
           redeclares the member template: nothing to define */
        if (definition.is(SyntaxKind::SimpleDeclaration)) {
            /* (a deleted template's redeclaration un-deletes it, and the
               exception specifications are not compared: not yet) */
            if (old.deleted || exceptions_specified ||
                (f.definition &&
                 f.definition.is(SyntaxKind::FunctionDefinition) &&
                 !f.definition.function_definition().function_body().plain()))
                return member_definition_unsupported(declaration, recorded,
                                                     refusals_before);
            return AnalysisResult::WellFormed;
        }
        FunctionTemplate &record = function_templates[g];
        /* [temp.mem]/1, [temp.constr.decl]/3: the member template's
           associated constraints are its own template-head's, not those of
           an enclosing template's head */
        if (head_constraint(declaration) || head_constraint(inner) ||
            trailing_constraint(inner))
            record.declaration = inner;
        else
            record.declaration = declaration;
        record.definition = definition;
        /* the outer template-head's renamed parameters, bound again in
           each specialization's scope (record_instantiation) */
        if (outer_member) {
            const TemplateMemberDefinition od =
                template_member_definitions[outer_member - 1];
            const InstantiationRecord ox =
                instantiations[InstantiationRef::from_number(
                    outer_instantiation)];
            const FunctionTemplate oof =
                function_templates[entity_table[ox.template_entity]
                                       .template_record];
            bool differs = false;
            for (uint32_t i = 0; od.first_parameter && i < oof.parameter_count;
                 i++)
                if (entity_table
                        [template_parameter_entities[od.first_parameter + i]]
                            .name !=
                    entity_table
                        [template_parameter_entities[oof.first_parameter + i]]
                            .name)
                    differs = true;
            if (differs) {
                record.outer_first_parameter = od.first_parameter;
                record.outer_instantiation = outer_instantiation;
            }
        }
        if (renamed) {
            record.declarator_first_parameter = f.first_parameter + 1;
            record.first_parameter = first;
            entity_table[f.entity].type = type;
            /* [temp.local]/1: specializations named before the definition
               (a call in a member function's body, analysed when the class
               completed) bind the declaration's parameter names; the
               definition's, which its body uses, are bound to the same
               arguments (clang's SymbolManager::acquire<SymExprT> defined
               as acquire<T>) */
            bind_renamed_parameters(f, first);
        }
        entity_table[f.entity].defined = true;
        return AnalysisResult::WellFormed;
    }
    /* [dcl.meaning]/1: of a defined class that is no specialization, a
       member template no declaration of which the definition matches
       (clang: "out-of-line definition of 'f' does not match any
       declaration"; C++11's constexpr member is const, [dcl.constexpr]/8,
       which the comparison above does not know) */
    if (!alike_count && !recorded && c.defined() && !c.instantiated())
        return ill_formed(declaration,
                          "an out-of-class definition of a member template "
                          "that matches no declaration of it",
                          "dcl.meaning");
    return member_definition_unsupported(declaration, recorded,
                                         refusals_before);
}

} // namespace cplusplus
