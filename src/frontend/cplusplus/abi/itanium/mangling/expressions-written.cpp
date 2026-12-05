/*
 * mangling/expressions-written.cpp: [abi:expressions] of an expression as written in a dependent type, with
 * the names an alias template's instantiation bound in it (sema.h:
 * written_bindings) (doc/PLAN-mangling.md).
 */
#include "mangling-internal.h"

namespace cplusplus
{

/* the binding of name to an instantiation's pointer or reference
   parameter, whose argument's object or function is mangled for it */
const semantic_analysis::written_binding *
itanium_mangler::written_object_binding(SyntaxElement name) const
{
    if (!name.is_token() || !name.is_identifier())
        return nullptr;
    uint32_t id = analysis.token_identifier(name.token());
    for (uint32_t i = 0; i < written_count; i++) {
        const auto &b = analysis.written_bindings[written_first + i];
        if (b.identifier == id && b.specialization &&
            analysis.entity_table[b.specialization].kind !=
                entity::Kind::enumerator &&
            analysis.entity_table[b.specialization].kind !=
                entity::Kind::pack &&
            analysis.entity_table[b.specialization].kind !=
                entity::Kind::dependent_value)
            return &b;
    }
    return nullptr;
}

/* the element being expanded of the index pack name (value_pack) */
const semantic_analysis::written_binding *
itanium_mangler::written_value_binding(SyntaxElement name) const
{
    if (!name.is_token() || !name.is_identifier())
        return nullptr;
    uint32_t id = analysis.token_identifier(name.token());
    for (uint32_t i = 0; i < written_count; i++) {
        const auto &b = analysis.written_bindings[written_first + i];
        if (b.identifier == id && b.specialization &&
            b.element == pack_element &&
            analysis.entity_table[b.specialization].kind ==
                entity::Kind::enumerator)
            return &b;
    }
    return nullptr;
}

/* the number of elements the pattern of a pack expansion is expanded
   into, as clang does, for the index packs of the class it names; false
   when it names none (then sp <expression>) */
bool itanium_mangler::value_expansion(SyntaxElement pattern,
                                      uint32_t &count) const
{
    token_index first = 0, end = 0;
    if (pattern.is_node()) {
        first = pattern.first_token();
        end = pattern.end_token();
    } else {
        first = pattern.token();
        end = first + 1;
    }
    bool found = false;
    count = 0;
    /* [impl.clang] a call pattern whose pack an enclosing instantiation
       bound (std::declval<P>()... in a member of fn<R(P...)>): one resolved
       call per element (collect_written_calls), each an <expr-primary> */
    if (pattern.is_node()) {
        uint32_t node = SyntaxRef(pattern).index().index();
        for (uint32_t i = 0; i < written_count; i++) {
            const auto &b = analysis.written_bindings[written_first + i];
            if (!b.identifier && b.specialization && b.cast == node &&
                b.element != UINT32_MAX) {
                found = true;
                if (b.element + 1 > count)
                    count = b.element + 1;
            }
        }
        if (found)
            return true;
    }
    for (token_index t = first; t < end; t++) {
        uint32_t id = analysis.token_identifier(t);
        if (!id)
            continue;
        for (uint32_t i = 0; i < written_count; i++) {
            const auto &b = analysis.written_bindings[written_first + i];
            if (b.identifier != id || !b.specialization)
                continue;
            entity::Kind kind = analysis.entity_table[b.specialization].kind;
            if (kind == entity::Kind::pack) {
                found = true;
            } else if (kind == entity::Kind::enumerator) {
                found = true;
                if (b.element + 1 > count)
                    count = b.element + 1;
            }
        }
    }
    return found;
}

/* the specialization the call node calls, when none of its operands
   depends (collect_written_calls) */
entity_index itanium_mangler::written_call(SyntaxElement call) const
{
    SyntaxRef r = call;
    for (uint32_t i = 0; i < written_count; i++) {
        const auto &b = analysis.written_bindings[written_first + i];
        if (!b.identifier && b.specialization && b.cast == r.index().index() &&
            (b.element == UINT32_MAX || b.element == pack_element))
            return b.specialization;
    }
    return 0;
}

/* the type an alias template's instantiation bound the identifier name to,
   for the dependent_written type being mangled (the pack's element being
   mangled for a name bound to a pack) */
const semantic_analysis::written_binding *
itanium_mangler::written_binding(SyntaxElement name) const
{
    if (!name.is_token() || !name.is_identifier())
        return nullptr;
    uint32_t id = analysis.token_identifier(name.token());
    for (uint32_t i = 0; i < written_count; i++) {
        const auto &b = analysis.written_bindings[written_first + i];
        /* (a specialization: a value, no type) */
        if (b.identifier == id && !b.specialization &&
            (b.element == UINT32_MAX || b.element == pack_element))
            return &b;
    }
    return nullptr;
}

/* the <type> of a type-id written in a dependent expression: a name an
   alias template bound, one of the template's type parameters, or another
   type-id the analysis recorded with its node (collect_written_casts) */
bool itanium_mangler::type_of_written_operand(
    SyntaxElement a, qualified_type &t, fundamental_type &keyword_type) const
{
    t = qualified_type();
    keyword_type = fundamental_type::none;
    SyntaxElement inner = a;
    while (inner.is(syntax_kind::type_id, syntax_kind::type_specifier_seq) &&
           only_child(inner))
        inner = only_child(inner);
    if (inner.is_token()) {
        if (const auto *b = written_binding(inner)) {
            t = b->type;
            return true;
        }
        /* a simple-type-specifier keyword alone (unsigned(4), int()) */
        keyword_type = simple_type_keyword_alone(inner.keyword());
        if (keyword_type != fundamental_type::none)
            return true;
        if (!inner.is_identifier())
            return false;
        entity_index pe =
            analysis.constraint_parameter(encoding_template, inner.token());
        /* a template parameter of a class template whose specialization
           the template is a member of: the argument it is bound to there
           (clang mangles the member's signature with the class's
           arguments substituted) */
        if (pe && !analysis.constraint_parameter_is_own(encoding_template, pe))
            for (entity_index sc =
                     analysis.entity_table[encoding_template].enclosing;
                 sc; sc = analysis.entity_table[sc].enclosing) {
                const entity &k = analysis.entity_table[sc];
                if (k.kind != entity::Kind::class_type || !k.instantiation)
                    continue;
                entity_index held = analysis.entity_table.find(
                    sc, analysis.token_identifier(inner.token()));
                if (held &&
                    analysis.entity_table[held].kind ==
                        entity::Kind::typedef_name &&
                    analysis.entity_table[held].argument_bound) {
                    t = analysis.entity_table[held].type;
                    return true;
                }
                break;
            }
        if (pe &&
            analysis.entity_table[pe].kind == entity::Kind::typedef_name &&
            record(analysis.entity_table[pe].type).kind ==
                type::Kind::template_parameter) {
            t = analysis.entity_table[pe].type;
            return true;
        }
        /* another name: the type recorded with the type-id's node */
    }
    if (!a.is_node())
        return false;
    SyntaxRef ar = a;
    for (uint32_t i = 0; i < written_count; i++) {
        const auto &w = analysis.written_bindings[written_first + i];
        /* (a called specialization's binding is no type written) */
        if (!w.identifier && !w.specialization && !w.placeholder &&
            w.cast == ar.index().index()) {
            t = w.type;
            return true;
        }
    }
    /* in a requirement of a requires-expression, whose names the template's
       declaration binds, no type is recorded: N::C<A>(e) there */
    if (requirement_parameters && a.is(syntax_kind::simple_type_specifier,
                                       syntax_kind::simple_template_id))
        return analysis.constraint_type(encoding_template, a, t);
    return false;
}

/* the <type> of a type-id written in a dependent expression: a name an
   alias template bound, one of the template's type parameters, or another
   type-id the analysis recorded with its node (collect_written_casts);
   whether it depends on a template parameter in operand_dependent */
bool itanium_mangler::type_operand_of_written(SyntaxElement a)
{
    /* a decltype written in a requirement of a requires-expression, whose
       names the template's declaration binds: no type is recorded for it,
       [abi:mangle.decltype] Dt or DT <expression> E, its own candidate */
    if (requirement_parameters) {
        SyntaxElement inner = a;
        while (
            inner.is(syntax_kind::type_id, syntax_kind::type_specifier_seq) &&
            only_child(inner))
            inner = only_child(inner);
        if (inner.is_node() && inner.is(syntax_kind::decltype_specifier)) {
            DecltypeSpecifierWritten decltype_ =
                inner.decltype_specifier().written();
            if (!decltype_)
                return false;
            SyntaxElement operand = decltype_.operand();
            if (operand.is_token() || member_access_any(operand))
                enc.write(terminal::Dt_decltype_entity);
            else
                enc.write(terminal::DT_decltype_expression);
            if (!expression_of_written(operand))
                return false;
            enc.write(terminal::E_end);
            operand_dependent = true;
            candidate c;
            enc.add_candidate(c);
            return true;
        }
    }
    qualified_type t;
    fundamental_type keyword_type = fundamental_type::none;
    if (!type_of_written_operand(a, t, keyword_type))
        return false;
    if (keyword_type != fundamental_type::none)
        return builtin_type(keyword_type);
    if (analysis.type_depends_on_template_parameter(t))
        operand_dependent = true;
    return type(t);
}

/* [impl.clang] a cast's <type> is its result's: a cast to a reference
   type names the referenced type */
bool itanium_mangler::type_of_cast(qualified_type t)
{
    const struct type &r = record(t);
    if (r.kind == type::Kind::lvalue_reference ||
        r.kind == type::Kind::rvalue_reference)
        return type(r.operand);
    return type(t);
}

bool itanium_mangler::type_operand_of_cast(SyntaxElement a)
{
    qualified_type t;
    fundamental_type keyword_type = fundamental_type::none;
    if (!type_of_written_operand(a, t, keyword_type))
        return false;
    if (keyword_type != fundamental_type::none)
        return builtin_type(keyword_type);
    if (analysis.type_depends_on_template_parameter(t))
        operand_dependent = true;
    return type_of_cast(t);
}

/* [abi:expressions] of a unary fold over a pack bound by an alias
   template: expanded, as clang does, for the elements: ( pattern op ... )
   is op e0 (op e1 (... en)), ( ... op pattern ) is ((e0 op e1) op ...) */
bool itanium_mangler::fold_of_written(SyntaxElement fold)
{
    if (!fold.is(syntax_kind::fold_expression))
        return false;
    FoldExpression folded(fold);
    SyntaxElement pattern, op;
    bool right = false;
    if (FoldExpressionUnaryRightFold r = folded.unary_right_fold()) {
        right = true;
        pattern = r.pattern();
        op = r.op();
    } else if (FoldExpressionUnaryLeftFold l = folded.unary_left_fold()) {
        pattern = l.pattern();
        op = l.op();
    } else {
        return false;
    }
    itanium_operator code = operator_written(op, 2);
    if (code == itanium_operator::none || pack_element != UINT32_MAX)
        return false;
    /* the elements of the packs bound (one pack, or packs of one size) */
    uint32_t count = 0;
    for (uint32_t i = 0; i < written_count; i++) {
        const auto &b = analysis.written_bindings[written_first + i];
        if (b.element != UINT32_MAX && b.element + 1 > count)
            count = b.element + 1;
    }
    if (count < 2) {
        /* [abi:expressions] a fold over a pack of the template itself, not
           expanded: <expression> ::= fl|fr <operator-name> <expression>
           (the pattern names the pack by its position, T_) */
        if (right)
            enc.write(terminal::fr_right_fold);
        else
            enc.write(terminal::fl_left_fold);
        enc.write(code);
        return expression_of_written(pattern);
    }
    bool ok = true;
    if (right) {
        for (uint32_t k = 0; k < count && ok; k++) {
            if (k + 1 < count)
                enc.write(code);
            pack_element = k;
            ok = expression_of_written(pattern);
        }
    } else {
        for (uint32_t k = 1; k < count; k++)
            enc.write(code);
        for (uint32_t k = 0; k < count && ok; k++) {
            pack_element = k;
            ok = expression_of_written(pattern);
        }
    }
    pack_element = UINT32_MAX;
    return ok;
}

/* the types of an expanded pattern (collect_written_expansion), one after
   another; expanded false when none were recorded */
bool itanium_mangler::expansion_of_written(SyntaxElement a, bool &expanded)
{
    SyntaxRef ar = a;
    for (uint32_t i = 0; i < written_count; i++) {
        const auto &w = analysis.written_bindings[written_first + i];
        if (w.identifier || w.specialization || w.element == UINT32_MAX ||
            w.cast != ar.index().index())
            continue;
        expanded = true;
        qualified_type t = w.type;
        if (analysis.type_depends_on_template_parameter(t))
            operand_dependent = true;
        if (!type(t))
            return false;
    }
    return true;
}

/* whether a template argument written in a dependent expression is an
   <expr-primary> ([abi:mangle.template-arg]: no X ... E): a literal, an
   element of the class's index pack, an enumerator or a variable that is
   not a non-static member (max_k: L_ZN...5max_kEE) */
bool itanium_mangler::written_argument_is_primary(SyntaxElement a) const
{
    if (!a.is_token())
        return false;
    if (!a.is_identifier() || written_value_binding(a))
        return true;
    if (analysis.constraint_parameter(encoding_template, a.token()))
        return false;
    entity_index named = analysis.constraint_name(
        analysis.entity_table[encoding_template].enclosing, a.token());
    if (!named)
        return false;
    const entity &x = analysis.entity_table[named];
    return x.kind == entity::Kind::enumerator ||
           (x.kind == entity::Kind::variable && !x.nonstatic_member);
}

/* the <template-args> of template-id id written in a dependent expression:
   I, each argument a type (type_operand_of_written), a literal or X <expression> E,
   E; dependent whether one depends on a template parameter */
bool itanium_mangler::template_args_of_written(SyntaxElement id,
                                               bool &dependent)
{
    bool saved_dependent = operand_dependent;
    operand_dependent = false;
    bool value_argument = false;
    enc.write(terminal::I_template_args);
    owned_array<SyntaxElement> written;
    template_arguments_written(id, written);
    for (size_t k = 0; k < written.size(); k++) {
        SyntaxElement a = written[k];
        if (a.is(syntax_kind::type_id)) {
            bool expanded = false;
            if (!expansion_of_written(a, expanded))
                return false;
            if (expanded)
                continue;
            /* a template named alone, N::A ([temp.arg.template]): its
               <template-template-arg> */
            qualified_type named_type;
            fundamental_type keyword_type = fundamental_type::none;
            if (!type_of_written_operand(a, named_type, keyword_type)) {
                SyntaxRef ar = a;
                entity_index named_template{};
                for (uint32_t i = 0; i < written_count; i++) {
                    const auto &b =
                        analysis.written_bindings[written_first + i];
                    if (b.placeholder && b.cast == ar.index().index())
                        named_template = b.placeholder;
                }
                if (named_template) {
                    if (!template_template_arg(named_template, 0))
                        return false;
                    continue;
                }
            }
            if (!type_operand_of_written(a))
                return false;
            continue;
        }
        bool literal = written_argument_is_primary(a);
        if (!literal) {
            enc.write(terminal::X_template_arg_expression);
            value_argument = true;
        }
        if (!expression_of_written(a))
            return false;
        if (!literal)
            enc.write(terminal::E_end);
    }
    enc.write(terminal::E_end);
    dependent = operand_dependent || value_argument;
    operand_dependent = saved_dependent || dependent;
    return true;
}

/* the qualifier Q of Q::name written in a dependent expression, a name (a
   template parameter, one an alias template bound) or a template-id
   (collect_written_casts gave its type): [abi:expressions]'
   <unresolved-type> for a template parameter, or the
   <unresolved-qualifier-level> of a class template's dependent
   specialization, or of an alias template's as written ([impl.clang]
   libc++'s _CheckOptionalArgsCtor<_Up>::), its <source-name> and
   <template-args>, which E closes; none not mangled.  t its type */
itanium_mangler::qualifier_level
itanium_mangler::unresolved_qualifier_form(SyntaxElement q,
                                           qualified_type &t) const
{
    fundamental_type keyword_type = fundamental_type::none;
    if (q.is(syntax_kind::simple_template_id)) {
        SyntaxRef qr = q;
        bool found = false;
        for (uint32_t i = 0; i < written_count && !found; i++) {
            const auto &w = analysis.written_bindings[written_first + i];
            if (!w.identifier && w.cast == qr.index().index()) {
                t = w.type;
                found = true;
            }
        }
        if (!found)
            return qualifier_level::none;
    } else if (!q.is_token() || !q.is_identifier() ||
               !type_of_written_operand(q, t, keyword_type)) {
        return qualifier_level::none;
    }
    const struct type &r = record(t);
    /* (an alias template's template-id naming a parameter is mangled as
       written, below, as clang does) */
    if (r.kind == type::Kind::template_parameter && !t.cv() &&
        !q.is(syntax_kind::simple_template_id))
        return qualifier_level::template_param;
    if (r.kind == type::Kind::dependent && !t.cv() &&
        analysis.entity_table[r.entity].kind ==
            entity::Kind::template_specialization &&
        analysis.entity_table[r.entity].instantiation)
        return qualifier_level::specialization;
    if (template_id_written(q) && template_id_written(q).name().is_identifier())
        return qualifier_level::alias_template_id;
    return qualifier_level::none;
}

/* and writes it */
bool itanium_mangler::unresolved_qualifier_level(SyntaxElement q,
                                                 qualifier_level level,
                                                 qualified_type t)
{
    if (level == qualifier_level::template_param)
        return type(t);
    if (level == qualifier_level::specialization) {
        entity_index s = record(t).entity;
        return source_name(analysis.entity_table[s].name) &&
               template_args(s, 0, false);
    }
    bool dependent = false;
    return source_name(analysis.token_identifier(
               template_id_written(q).name().token())) &&
           template_args_of_written(q, dependent);
}

/* [abi:expressions] <expression> ::= sp <expression>, a pack expansion */
bool itanium_mangler::expression_list_of_written(SyntaxElement list)
{
    owned_array<SyntaxElement> items;
    for (auto item : list.items(syntax_kind::initializer_list))
        items.append(item);
    for (size_t i = 0; i < items.size(); i++) {
        if (items[i].is(preprocessing_op_or_punc::ELLIPSIS))
            continue;
        if (i + 1 < items.size() &&
            items[i + 1].is(preprocessing_op_or_punc::ELLIPSIS)) {
            uint32_t count = 0;
            if (value_expansion(items[i], count)) {
                scoped_value<uint32_t> element(pack_element, pack_element);
                for (uint32_t k = 0; k < count; k++) {
                    pack_element = k;
                    if (!expression_of_written(items[i]))
                        return false;
                }
                continue;
            }
            enc.write(terminal::sp_pack_expansion_expression);
        }
        if (!expression_of_written(items[i]))
            return false;
    }
    return true;
}

bool itanium_mangler::expression_of_written(SyntaxElement expression)
{
    if (expression_of_written_forms(expression))
        return true;
    refuse_expression(expression);
    return false;
}

bool itanium_mangler::expression_of_written_forms(SyntaxElement expression)
{
    /* the forms in the order they are tried: a later one may match what an
       earlier one could not mangle (T(e) as a call) */
    form (itanium_mangler::*const forms[])(SyntaxElement) = {
        &itanium_mangler::fold_of_written_expression,
        &itanium_mangler::vendor_type_trait_of_written,
        &itanium_mangler::sizeof_of_written,
        &itanium_mangler::template_id_of_written,
        &itanium_mangler::cast_of_written,
        &itanium_mangler::prefix_operator_of_written,
        &itanium_mangler::operator_of_written,
        &itanium_mangler::unresolved_name_of_written,
        &itanium_mangler::postfix_of_written,
        &itanium_mangler::primary_of_written,
    };
    for (auto f : forms) {
        form r = (this->*f)(expression);
        if (r != form::none)
            return r == form::mangled;
    }
    return false;
}

/* [abi:expressions] a fold over a pack an alias template bound (fold_of_written) */
itanium_mangler::form
itanium_mangler::fold_of_written_expression(SyntaxElement expression)
{
    if (expression.is(syntax_kind::fold_expression))
        return written_form(fold_of_written(expression));
    return form::none;
}

itanium_mangler::form
itanium_mangler::vendor_type_trait_of_written(SyntaxElement expression)
{
    /* [abi:expressions] a clang type trait of types, as clang mangles it:
       a vendor extended expression, u <source-name> <template-arg>* E
       (__is_same(T, U): u9__is_same <T> <U> E) */
    SyntaxElement trait;
    owned_array<SyntaxElement> arguments;
    if (type_trait_parts(expression, trait, arguments) && !arguments.empty()) {
        owned_buffer name;
        analysis.token_spelling(trait.token(), name.get());
        enc.write(terminal::u_vendor_type);
        enc.source_name(name.data(), name.size());
        for (SyntaxElement a : arguments) {
            if (!a.is(syntax_kind::type_id))
                return written_form(false);
            while (
                a.is(syntax_kind::type_id, syntax_kind::type_specifier_seq) &&
                only_child(a))
                a = only_child(a);
            const auto *b = written_binding(a);
            if (!b)
                return written_form(false);
            if (!type(b->type))
                return written_form(false);
        }
        enc.write(terminal::E_end);
        return written_form(true);
    }
    return form::none;
}

itanium_mangler::form
itanium_mangler::sizeof_of_written(SyntaxElement expression)
{
    /* [abi:expressions] sizeof ... ( P ), P a template parameter pack of
       the template or of the class template it is a member of:

           <expression> ::= sZ <template-param>

       [impl.clang] the parameter's position alone, T_ or T <n> _, at any
       depth */
    if (!expression.is(syntax_kind::unary_expression))
        return form::none;
    UnaryOperation unary(expression);
    if (UnaryOperationSizeofPack of = unary.sizeof_pack()) {
        /* (a pack an alias template's instantiation bound: [impl.clang]
           the alias's parameter's position) */
        uint32_t pack_id = analysis.token_identifier(of.pack().token());
        for (uint32_t i = 0; i < written_count; i++) {
            const auto &b = analysis.written_bindings[written_first + i];
            if (b.identifier == pack_id && b.pack_position) {
                sizeof_pack(b.pack_position - 1);
                return written_form(true);
            }
        }
        entity_index pe =
            analysis.constraint_parameter(encoding_template, of.pack().token());
        if (!pe)
            return written_form(false);
        sizeof_pack(analysis.entity_table[pe].value);
        return written_form(true);
    }
    /* [abi:expressions] sizeof and alignof of a type or an expression:

           <expression> ::= st <type>
                        ::= sz <expression>
                        ::= at <type>
                        ::= az <expression>

       [impl.clang] __alignof__ a vendor extended expression, u11__alignof__
       and its operand (a type, or X <expression> E), E */
    SyntaxElement keyword, operand;
    bool of_type = false;
    if (UnaryOperationOfType of = unary.of_type()) {
        keyword = of.keyword();
        operand = of.type();
        of_type = operand.is(syntax_kind::type_id);
    } else if (UnaryOperationOfExpression of_value = unary.of_expression()) {
        keyword = of_value.keyword();
        operand = of_value.operand();
    }
    if (keyword) {
        bool size = keyword.is(standard_keyword::sizeof_);
        owned_buffer spelling;
        analysis.token_spelling(keyword.token(), spelling.get());
        bool vendor = !size && spelling.size() == 11 &&
                      !memcmp(spelling.data(), "__alignof__", 11);
        if (vendor) {
            enc.write(terminal::u_vendor_type);
            enc.source_name("__alignof__");
            if (of_type) {
                if (!type_operand_of_written(operand))
                    return written_form(false);
            } else {
                enc.write(terminal::X_template_arg_expression);
                if (!expression_of_written(operand))
                    return written_form(false);
                enc.write(terminal::E_end);
            }
            enc.write(terminal::E_end);
            return written_form(true);
        }
        /* [abi:expressions] "If the operand of a sizeof or alignof
           operator is not instantiation-dependent it is encoded as an
           integer literal reflecting the result of the operator" (a type
           an alias template's instantiation bound, sizeof(R) of R = int:
           Lm4E) */
        if (of_type) {
            qualified_type known;
            fundamental_type keyword_type = fundamental_type::none;
            if (type_of_written_operand(operand, known, keyword_type) &&
                keyword_type == fundamental_type::none && known.bits &&
                !analysis.type_depends_on_template_parameter(known)) {
                uint64_t bytes = analysis.size_of_type(known);
                if (!size)
                    bytes = analysis.alignment_of_type(known);
                if (bytes)
                    return written_form(expr_primary_value(
                        fundamental_type::unsigned_long_int, false, bytes));
            }
        }
        if (of_type) {
            if (size)
                enc.write(terminal::st_sizeof_type);
            else
                enc.write(terminal::at_alignof_type);
            return written_form(type_operand_of_written(operand));
        }
        if (size)
            enc.write(terminal::sz_sizeof_expression);
        else
            enc.write(terminal::az_alignof_expression);
        return written_form(expression_of_written(operand));
    }
    return form::none;
}

itanium_mangler::form
itanium_mangler::template_id_of_written(SyntaxElement expression)
{
    /* [abi:expressions] f<args> named unqualified (a callee): an
       <unresolved-name>'s <simple-id>, <source-name> <template-args>,
       each argument a type or X <expression> E */
    SimpleTemplateIdTemplateId template_id = template_id_written(expression);
    if (template_id && template_id.name().is_identifier()) {
        SyntaxRef id = expression;
        for (uint32_t i = 0; i < written_count; i++) {
            const auto &b = analysis.written_bindings[written_first + i];
            if (!b.specialization || b.cast != id.index().index())
                continue;
            if (!expr_primary_external(b.specialization))
                return written_form(false);
            return written_form(true);
        }
        /* (a function template's name; an alias or class template's
           names a type, a functional cast: not mangled yet) */
        entity_index named = analysis.constraint_name(
            analysis.entity_table[encoding_template].enclosing,
            template_id.name().token());
        if (!named || (!analysis.names_function_template(named) &&
                       !analysis.names_member_template(named) &&
                       !analysis.names_variable_template(named)))
            return written_form(false);
        if (!source_name(analysis.token_identifier(template_id.name().token())))
            return written_form(false);
        /* (with no argument that depends on a template parameter the
           specialization is known, and clang names it, L _Z <encoding> E:
           not mangled yet) */
        bool dependent = false;
        if (!template_args_of_written(expression, dependent))
            return written_form(false);
        if (!dependent)
            return written_form(
                refuse("a call of a specialization its arguments "
                       "resolve (clang's L _Z <encoding> E)"));
        return written_form(true);
    }
    return form::none;
}

/* [abi:expressions] cv <type>'s operands: one expression, or _
   <expression>* E */
bool itanium_mangler::cast_arguments_of_written(SyntaxElement list)
{
    uint32_t count = 0;
    for (auto argument : list.items(syntax_kind::initializer_list)) {
        (void)argument;
        count++;
    }
    if (count != 1)
        enc.write(terminal::underscore);
    if (!expression_list_of_written(list))
        return false;
    if (count != 1)
        enc.write(terminal::E_end);
    return true;
}

/* [abi:expressions] the casts and the explicit type conversions, ( type-id ) e, the named casts, T(e), T{e}, T() */
itanium_mangler::form itanium_mangler::cast_of_written(SyntaxElement expression)
{
    /* [abi:expressions]: ( type-id ) cast-expression, cv <type>
       <expression>, the type analysed with the alias's names bound */
    CastNotationCast cast;
    if (expression.is(syntax_kind::cast_expression))
        cast = CastNotation(expression).cast();
    if (cast) {
        SyntaxRef r = expression;
        for (uint32_t i = 0; i < written_count; i++) {
            const auto &b = analysis.written_bindings[written_first + i];
            if (b.cast != r.index().index())
                continue;
            enc.write(terminal::cv_cast);
            return written_form(type_of_cast(b.type) &&
                                expression_of_written(cast.operand()));
        }
        return written_form(false);
    }
    /* [abi:expressions] the named casts,

           <expression> ::= dc <type> <expression>
                        ::= sc <type> <expression>
                        ::= cc <type> <expression>
                        ::= rc <type> <expression>
     */
    PostfixOperationNamedCast named;
    if (expression.is(syntax_kind::postfix_expression))
        named =
            expression.postfix_expression().postfix_operation().named_cast();
    if (named && named.type_id().is(syntax_kind::type_id)) {
        terminal named_cast = terminal::E_end;
        switch (named.keyword().keyword()) {
        case standard_keyword::dynamic_cast_:
            named_cast = terminal::dc_dynamic_cast_;
            break;
        case standard_keyword::static_cast_:
            named_cast = terminal::sc_static_cast_;
            break;
        case standard_keyword::const_cast_:
            named_cast = terminal::cc_const_cast_;
            break;
        case standard_keyword::reinterpret_cast_:
            named_cast = terminal::rc_reinterpret_cast_;
            break;
        default:
            break;
        }
        if (named_cast != terminal::E_end) {
            enc.write(named_cast);
            return written_form(type_operand_of_cast(named.type_id()) &&
                                expression_of_written(named.operand()));
        }
    }
    /* [abi:expressions] T(e), T(e, ...), T a type: a functional cast,

           <expression> ::= cv <type> <expression>
                        ::= cv <type> _ <expression>* E
     */
    written_call_parts parenthesized = parenthesized_of(expression);
    if (parenthesized.head && parenthesized.arguments) {
        SyntaxRef whole = expression;
        for (uint32_t i = 0; i < written_count; i++) {
            const auto &b = analysis.written_bindings[written_first + i];
            if (!b.placeholder || b.cast != whole.index().index())
                continue;
            enc.write(terminal::cv_cast);
            if (!template_template_arg(b.placeholder, 0))
                return written_form(false);
            return written_form(
                cast_arguments_of_written(parenthesized.arguments));
        }
    }
    /* (T a name, a keyword, a template-id or a simple-type-specifier) */
    SyntaxElement head = parenthesized.head;
    bool type_head =
        (head.is_token() &&
         (head.is_identifier() || head.keyword() != standard_keyword::none)) ||
        head.is(syntax_kind::simple_template_id,
                syntax_kind::simple_type_specifier);
    if (head && type_head && parenthesized.arguments) {
        qualified_type operand;
        fundamental_type keyword_type = fundamental_type::none;
        if (type_of_written_operand(head, operand, keyword_type)) {
            enc.write(terminal::cv_cast);
            if (!type_operand_of_written(head))
                return written_form(false);
            return written_form(
                cast_arguments_of_written(parenthesized.arguments));
        }
    }
    /* [abi:expressions] T{}, T a class the analysis recorded:

           <expression> ::= tl <type> <braced-expression>* E
     */
    SyntaxElement braced_type;
    BracedInitListBraced braced = braced_conversion_of(expression, braced_type);
    if (braced && braced_type.is_identifier() && !braced.elements()) {
        qualified_type operand;
        fundamental_type keyword_type = fundamental_type::none;
        if (type_of_written_operand(braced_type, operand, keyword_type)) {
            enc.write(terminal::tl_braced_cast);
            if (!type_operand_of_written(braced_type))
                return written_form(false);
            if (!default_constructor_arguments(operand))
                return written_form(false);
            enc.write(terminal::E_end);
            return written_form(true);
        }
    }
    /* T(), T an alias template's parameter or the template's own type
       parameter: cv <type> _ E */
    if (head && type_head && !parenthesized.arguments) {
        qualified_type operand;
        fundamental_type keyword_type = fundamental_type::none;
        if (type_of_written_operand(head, operand, keyword_type)) {
            enc.write(terminal::cv_cast);
            if (!type_operand_of_written(head))
                return written_form(false);
            enc.write(terminal::underscore);
            enc.write(terminal::E_end);
            return written_form(true);
        }
    }
    if (head.is_token() && head.keyword() == standard_keyword::void_ &&
        !parenthesized.arguments) {
        enc.write(terminal::cv_cast);
        enc.builtin_type(fundamental_type::void_);
        enc.write(terminal::underscore);
        enc.write(terminal::E_end);
        return written_form(true);
    }

    /* S<A>{x, y}: tl <type> <braced-expression>* E */
    if (braced) {
        SyntaxRef whole = expression;
        for (uint32_t i = 0; i < written_count; i++) {
            const auto &b = analysis.written_bindings[written_first + i];
            if (b.identifier || b.cast != whole.index().index())
                continue;
            enc.write(terminal::tl_braced_cast);
            if (!type(b.type))
                return written_form(false);
            if (braced.elements() &&
                !expression_list_of_written(braced.elements()))
                return written_form(false);
            if (!braced.elements() && !default_constructor_arguments(b.type))
                return written_form(false);
            enc.write(terminal::E_end);
            return written_form(true);
        }
    }
    return form::none;
}

/* [impl.clang] T{} of a class whose default constructor has parameters
   (Result(bool b = false)): clang mangles the constructor call's
   arguments, the default arguments as written (tlNS0_6ResultELb0EE; = 0
   for a bool is Li0E, = -1 ngLi1E); a class with no such constructor (an
   aggregate, X() with no parameter) has none.  A default argument other
   than a literal or a negated one is refused */
bool itanium_mangler::default_constructor_arguments(qualified_type t)
{
    const struct type r = record(t);
    if (r.kind != type::Kind::class_type || !r.entity)
        return true;
    const entity &c = analysis.entity_table[r.entity];
    if (c.kind != entity::Kind::class_type)
        return true;
    for (entity_index k : analysis.constructors_of(c)) {
        const entity &f = analysis.entity_table[k];
        const struct type &ft = analysis.type_table[f.type.unqualified()];
        if (ft.kind != type::Kind::function || !ft.parameter_count ||
            ft.variadic || f.details().default_arguments != ft.parameter_count)
            continue;
        for (uint32_t i = 0; i < ft.parameter_count; i++) {
            semantic_analysis::WrittenDefaultLiteral w =
                analysis.default_argument_literal(k, i);
            if (w.literal == literal_kind::none)
                return refuse("a default constructor's default argument "
                              "other than a literal or a negated one");
            if (w.negated)
                enc.write(itanium_operator::ng_negate);
            if (w.literal == literal_kind::pointer_literal)
                expr_primary_nullptr();
            else if (!expr_primary_value(w.type, false, w.value))
                return false;
        }
        return true;
    }
    return true;
}

itanium_mangler::form
itanium_mangler::prefix_operator_of_written(SyntaxElement expression)
{
    /* [abi:expressions] <unary operator-name> <expression> */
    UnaryOperationPrefix prefix;
    if (expression.is(syntax_kind::unary_expression))
        prefix = UnaryOperation(expression).prefix();
    if (prefix) {
        itanium_operator o = prefix_operator(operator_written(prefix.op(), 1));
        if (o != itanium_operator::none) {
            enc.write(o);
            return written_form(expression_of_written(prefix.operand()));
        }
    }
    return form::none;
}

/* [abi:expressions] the conditional, comma and binary operators, and parentheses, which are not mangled */
itanium_mangler::form
itanium_mangler::operator_of_written(SyntaxElement expression)
{
    /* [abi:expressions] c ? a : b is qu <expression> <expression>
       <expression> */
    ConditionalOperationConditional conditional;
    if (expression.is(syntax_kind::conditional_expression))
        conditional = ConditionalOperation(expression).conditional();
    if (conditional && conditional.then()) {
        enc.write(itanium_operator::qu_conditional);
        return written_form(expression_of_written(conditional.condition()) &&
                            expression_of_written(conditional.then()) &&
                            expression_of_written(conditional.otherwise()));
    }
    CommaExpressionComma comma;
    if (expression.is(syntax_kind::expression))
        comma = CommaExpression(expression).comma();
    if (comma) {
        enc.write(itanium_operator::cm_comma);
        return written_form(expression_of_written(comma.left()) &&
                            expression_of_written(comma.right()));
    }
    binary_parts binary = binary_of(expression);
    if (binary &&
        (expression.kind() == syntax_kind::additive_expression ||
         expression.kind() == syntax_kind::multiplicative_expression ||
         expression.kind() == syntax_kind::shift_expression ||
         expression.kind() == syntax_kind::relational_expression ||
         expression.kind() == syntax_kind::equality_expression ||
         expression.kind() == syntax_kind::and_expression ||
         expression.kind() == syntax_kind::exclusive_or_expression ||
         expression.kind() == syntax_kind::inclusive_or_expression ||
         expression.kind() == syntax_kind::logical_and_expression ||
         expression.kind() == syntax_kind::logical_or_expression)) {
        itanium_operator op = operator_written(binary.op, 2);
        if (op == itanium_operator::none)
            return written_form(false);
        enc.write(op);
        return written_form(expression_of_written(binary.left) &&
                            expression_of_written(binary.right));
    }
    ParenthesizedOrThisParenthesized parenthesized;
    if (expression.is(syntax_kind::primary_expression))
        parenthesized = ParenthesizedOrThis(expression).parenthesized();
    if (parenthesized)
        return written_form(expression_of_written(parenthesized.expression()));

    return form::none;
}

itanium_mangler::form
itanium_mangler::unresolved_name_of_written(SyntaxElement expression)
{
    /* (Q::template f<args>: the template keyword changes nothing mangled) */
    QualifiedIdWritten qualified;
    if (expression.is(syntax_kind::qualified_id))
        qualified = QualifiedId(expression).written();
    if (qualified &&
        qualified.qualifier().is(syntax_kind::nested_name_specifier)) {
        NestedNameSpecifier qual =
            qualified.qualifier().nested_name_specifier();
        SyntaxElement member = qualified.name();
        bool global = qual.global();
        /* the qualifier's names, Q:: or ns::...::Q:: (a name after
           template is not mangled yet) */
        owned_array<SyntaxElement> names;
        for (NestedNameSpecifier::Part part : qual.parts()) {
            if (part.has_template)
                return written_form(false);
            names.append(part.name);
        }
        SimpleTemplateIdTemplateId member_id = template_id_written(member);
        /* [abi:expressions] Q::name and Q::f<args>, Q a template
           parameter, a name an alias template bound or a dependent
           specialization of a class template:

               <unresolved-name> ::= sr <unresolved-type> <base-unresolved-name>
               <unresolved-name> ::= [gs] sr <unresolved-qualifier-level>+ E <base-unresolved-name>
               <base-unresolved-name> ::= <simple-id>
         */
        /* (ns::A<args>::name too: the namespaces' <source-name>s are the
           first <unresolved-qualifier-level>s, then the level; the names
           of members after it each a level of its <source-name>, as clang:
           llvm::remove_cvref_t<U>::UnionTrait::value) */
        size_t level_at = 0;
        if (!names.empty())
            level_at = names.size() - 1;
        for (size_t i = names.size(); i > 0; i--)
            if (names[i - 1].is(syntax_kind::simple_template_id))
                level_at = i - 1;
        bool others_named = true;
        for (size_t i = 0; i < names.size(); i++)
            if (i != level_at)
                others_named = others_named && names[i].is_identifier() &&
                               analysis.token_identifier(names[i].token());
        if (!global && others_named && !names.empty() &&
            (member.is_identifier() ||
             (member_id && member_id.name().is_identifier())) &&
            ((names[level_at].is_identifier() && names.size() == 1) ||
             names[level_at].is(syntax_kind::simple_template_id))) {
            qualified_type level_type;
            qualifier_level level =
                unresolved_qualifier_form(names[level_at], level_type);
            if (level == qualifier_level::template_param && names.size() > 1)
                level = qualifier_level::none;
            if (level != qualifier_level::none) {
                enc.write(terminal::sr_unresolved_scope);
                for (size_t i = 0; i < level_at; i++)
                    source_name(analysis.token_identifier(names[i].token()));
                if (!unresolved_qualifier_level(names[level_at], level,
                                                level_type))
                    return written_form(false);
                for (size_t i = level_at + 1; i < names.size(); i++)
                    source_name(analysis.token_identifier(names[i].token()));
                if (level != qualifier_level::template_param)
                    enc.write(terminal::E_end);
                if (member.is_identifier())
                    return written_form(
                        source_name(analysis.token_identifier(member.token())));
                bool dependent = false;
                return written_form(
                    source_name(
                        analysis.token_identifier(member_id.name().token())) &&
                    template_args_of_written(member, dependent));
            }
        }
        /* [abi:expressions] T::name, T a template type parameter, its
           type a <template-param>:

               <unresolved-name> ::= sr <unresolved-type> <base-unresolved-name>
         */
        if (member.is_identifier() && !global && names.size() == 1 &&
            names[0].is_identifier()) {
            entity_index pe = analysis.constraint_parameter(encoding_template,
                                                            names[0].token());
            if (pe &&
                analysis.entity_table[pe].kind == entity::Kind::typedef_name &&
                analysis.type_table[analysis.entity_table[pe]
                                        .type.unqualified()]
                        .kind == type::Kind::template_parameter) {
                enc.write(terminal::sr_unresolved_scope);
                return written_form(
                    type(analysis.entity_table[pe].type) &&
                    source_name(analysis.token_identifier(member.token())));
            }
        }
        /* T::A::name, T a template type parameter, the names between it
           and the member identifiers:

               <unresolved-name> ::= srN <unresolved-type> <unresolved-qualifier-level>+ E <base-unresolved-name>
         */
        if (member.is_identifier() && !global && names.size() >= 2 &&
            names[0].is_identifier()) {
            bool identifiers = true;
            for (SyntaxElement name : names)
                identifiers = identifiers && name.is_identifier();
            entity_index pe = analysis.constraint_parameter(encoding_template,
                                                            names[0].token());
            if (identifiers && pe &&
                analysis.entity_table[pe].kind == entity::Kind::typedef_name &&
                analysis.type_table[analysis.entity_table[pe]
                                        .type.unqualified()]
                        .kind == type::Kind::template_parameter) {
                enc.write(terminal::sr_unresolved_scope);
                enc.write(terminal::N_nested_name);
                if (!type(analysis.entity_table[pe].type))
                    return written_form(false);
                for (size_t i = 1; i < names.size(); i++)
                    if (!source_name(
                            analysis.token_identifier(names[i].token())))
                        return written_form(false);
                enc.write(terminal::E_end);
                return written_form(
                    source_name(analysis.token_identifier(member.token())));
            }
        }
        /* ns::C<args>::name: each namespace as written (std, not its
           inline namespace) a qualifier level, then the specialization:

               <unresolved-name> ::= [gs] sr <unresolved-qualifier-level>+ E <base-unresolved-name>
         */
        SimpleTemplateIdTemplateId last_id;
        if (!names.empty())
            last_id = template_id_written(names.back());
        if (member.is_identifier() && names.size() >= 2 && last_id &&
            last_id.name().is_identifier()) {
            if (global)
                enc.write(terminal::gs_global_scope);
            enc.write(terminal::sr_unresolved_scope);
            for (size_t i = 0; i + 1 < names.size(); i++) {
                if (!names[i].is_identifier() ||
                    !source_name(analysis.token_identifier(names[i].token())))
                    return written_form(false);
            }
            bool dependent = false;
            if (!source_name(
                    analysis.token_identifier(last_id.name().token())) ||
                !template_args_of_written(names.back(), dependent))
                return written_form(false);
            /* (with no dependent argument the member is known, and clang
               names it, L _Z <encoding> E: not mangled yet) */
            if (!dependent)
                return written_form(
                    refuse("a member of a specialization its arguments "
                           "resolve (clang's L _Z <encoding> E)"));
            enc.write(terminal::E_end);
            return written_form(
                source_name(analysis.token_identifier(member.token())));
        }
        if (member.is_identifier()) {
            entity_index scope = 0;
            bool first_lookup = !global;
            bool all_namespaces = true;
            for (SyntaxElement name : names) {
                if (!name.is_identifier())
                    return written_form(false);
                uint32_t id = analysis.token_identifier(name.token());
                entity_index next = 0;
                if (first_lookup) {
                    entity_index s =
                        analysis.entity_table[encoding_template].enclosing;
                    next = analysis.constraint_qualifier(s, id);
                    first_lookup = false;
                } else {
                    next = analysis.entity_table.find(scope, id);
                }
                if (!next)
                    return written_form(false);
                scope = next;
                /* (a class that is no specialization, Utils::f, is a
                   qualifier level as a namespace is) */
                all_namespaces =
                    all_namespaces &&
                    (analysis.entity_table[scope].kind ==
                         entity::Kind::namespace_entity ||
                     (analysis.entity_table[scope].kind ==
                          entity::Kind::class_type &&
                      !analysis.entity_table[scope].instantiation));
            }
            entity_index target = analysis.entity_table.find(
                scope, analysis.token_identifier(member.token()));
            /* ([namespace.unnamed]/1: a member of the namespace's unnamed
               namespace is found as the namespace's, json's
               ::nlohmann::to_json) */
            if (!target && analysis.entity_table[scope].kind ==
                               entity::Kind::namespace_entity)
                target = analysis.namespace_member(
                    scope, analysis.token_identifier(member.token()));
            if (target &&
                analysis.entity_table[target].kind == entity::Kind::enumerator)
                return written_form(expr_primary_of_enumerator(target));
            if (target &&
                analysis.entity_table[target].kind == entity::Kind::variable) {
                if (!expr_primary_external(target))
                    return written_form(false);
                return written_form(true);
            }
            /* [impl.clang] ns::f, a single function that is no template:
               lookup resolves it where the template is defined, and clang
               names it, L _Z <encoding> E */
            if (target && all_namespaces &&
                analysis.entity_table[target].kind == entity::Kind::function &&
                !analysis.entity_table[target].details().next_overload &&
                !analysis.names_function_template(target))
                return written_form(expr_primary_external(target));
            /* ns::f as a callee: [gs] sr <source-name of ns>+ E
               <source-name>, the namespaces as written (a function, or a
               name an inline namespace of ns holds); ::ns::f with gs */
            if (scope && all_namespaces &&
                (!target || analysis.entity_table[target].kind !=
                                entity::Kind::variable)) {
                if (global)
                    enc.write(terminal::gs_global_scope);
                enc.write(terminal::sr_unresolved_scope);
                for (SyntaxElement name : names)
                    if (!source_name(analysis.token_identifier(name.token())))
                        return written_form(false);
                enc.write(terminal::E_end);
                return written_form(
                    source_name(analysis.token_identifier(member.token())));
            }
            return written_form(false);
        }
        if (member_id && member_id.name().is_token()) {
            if (global)
                enc.write(terminal::gs_global_scope);
            enc.write(terminal::sr_unresolved_scope);
            for (SyntaxElement name : names) {
                if (!name.is_identifier())
                    return written_form(false);
                if (!source_name(analysis.token_identifier(name.token())))
                    return written_form(false);
            }
            enc.write(terminal::E_end);
            if (!source_name(
                    analysis.token_identifier(member_id.name().token())))
                return written_form(false);
            enc.write(terminal::I_template_args);
            owned_array<SyntaxElement> written;
            template_arguments_written(member, written);
            for (SyntaxElement a : written) {
                if (a.is(syntax_kind::type_id)) {
                    if (!type_operand_of_written(a))
                        return written_form(false);
                    continue;
                }
                while (a.is(syntax_kind::type_id,
                            syntax_kind::type_specifier_seq) &&
                       only_child(a))
                    a = only_child(a);
                if (!a.is_token())
                    return written_form(false);
                if (written_value_binding(a)) {
                    if (!expression_of_written(a))
                        return written_form(false);
                    continue;
                }
                if (const auto *b = written_binding(a)) {
                    if (!type(b->type))
                        return written_form(false);
                    continue;
                }
                entity_index pe =
                    analysis.constraint_parameter(encoding_template, a.token());
                if (!pe)
                    return written_form(false);
                if (leveled_template) {
                    if (!template_param_of_constraint(leveled_template, pe))
                        return written_form(false);
                } else if (!type(analysis.entity_table[pe].type)) {
                    return written_form(false);
                }
            }
            enc.write(terminal::E_end);
            return written_form(true);
        }
        return written_form(false);
    }

    return form::none;
}

/* [abi:mangle.template-param] a non-type template parameter named in an
   expression: [impl.clang] a requires-clause is mangled unsubstituted and
   keeps the parameter's level; a specialization's signature is substituted,
   which leaves the template's own parameters as T_ */
bool itanium_mangler::template_param_of_written(entity_index parameter)
{
    if (in_specialization_signature && !leveled_template &&
        analysis.constraint_parameter_is_own(encoding_template, parameter)) {
        template_param(analysis.entity_table[parameter].value);
        return true;
    }
    return template_param_of_constraint(encoding_template, parameter);
}

/* [abi:expressions] a call, a subscript and a member access */
itanium_mangler::form
itanium_mangler::postfix_of_written(SyntaxElement expression)
{
    if (!expression.is(syntax_kind::postfix_expression))
        return form::none;
    /* [abi:expressions] f(args): cl <expression> <expression>* E */
    written_call_parts call = parenthesized_of(expression);
    if (SyntaxElement base = call.head) {
        enc.write(itanium_operator::cl_call);
        entity_index resolved = written_call(expression);
        uint32_t unresolved_name = 0;
        if (!resolved && base.is_token() && !written_object_binding(base) &&
            !analysis.function_parameter_position(encoding_template,
                                                  base.token()))
            unresolved_name = analysis.token_identifier(base.token());
        if (resolved) {
            if (!expr_primary_external(resolved))
                return written_form(false);
        } else if (unresolved_name &&
                   analysis.builtin_spelled(unresolved_name)) {
            /* [lex.name]/3 a __builtin_ function is one declaration, no
               overload set for argument-dependent lookup: clang's
               <expr-primary> L _Z <source-name> E, as of a function it
               resolved (L_Z16__builtin_invokeE) */
            enc.write(terminal::L_expr_primary);
            enc.write(terminal::underscore_Z_mangled_name);
            if (!source_name(unresolved_name))
                return written_form(false);
            enc.write(terminal::E_end);
        } else if (unresolved_name) {
            /* [class.mfct.non-static]/2: a non-static member function
               named alone is (*this).name: dt de fpT <source-name> */
            entity_index member = analysis.entity_table.find(
                analysis.entity_table[encoding_template].enclosing,
                unresolved_name);
            if (member &&
                analysis.entity_table[member].kind == entity::Kind::function &&
                analysis.entity_table[member].nonstatic_member) {
                enc.write(terminal::dt_member_access);
                enc.write(itanium_operator::de_dereference);
                enc.write(terminal::fpT_this_parameter);
            }
            if (!source_name(unresolved_name))
                return written_form(false);
        } else if (!expression_of_written(base))
            return written_form(false);
        if (call.arguments && !expression_list_of_written(call.arguments))
            return written_form(false);
        enc.write(terminal::E_end);
        return written_form(true);
    }
    PostfixOperation operation =
        expression.postfix_expression().postfix_operation();
    /* [abi:expressions] e1[e2]: ix <expression> <expression> */
    if (PostfixOperationSubscript subscript = operation.subscript()) {
        if (!subscript.index())
            return form::none;
        enc.write(itanium_operator::ix_subscript);
        return written_form(expression_of_written(subscript.operand()) &&
                            expression_of_written(subscript.index()));
    }
    PostfixOperationMemberAccess access = operation.member_access();
    if (!access)
        return form::none;
    SyntaxElement member = access.member();
    auto member_access = [&] {
        if (access.op().is(preprocessing_op_or_punc::DOT))
            enc.write(terminal::dt_member_access);
        else
            enc.write(itanium_operator::pt_arrow);
    };
    /* e.template f<A>: dt <expression> <source-name> <template-args> */
    if (access.template_keyword()) {
        SimpleTemplateIdTemplateId id = template_id_written(member);
        if (!id)
            return form::none;
        if (!id.name().is_identifier())
            return written_form(false);
        member_access();
        bool dependent = false;
        return written_form(
            expression_of_written(access.object()) &&
            source_name(analysis.token_identifier(id.name().token())) &&
            template_args_of_written(member, dependent));
    }
    /* e.operator->: dt <expression> on <operator-name>, an operator
       token that names one operator whatever its operands (not (), []
       nor the array new and delete) */
    if (member.is(syntax_kind::operator_function_id)) {
        OperatorFunctionId id = member.operator_function_id();
        SyntaxElement symbol = id.symbol();
        if (id.is_array_form() ||
            symbol.is(preprocessing_op_or_punc::LEFT_PARENTHESIS) ||
            symbol.is(preprocessing_op_or_punc::LEFT_BRACKET))
            return form::none;
        itanium_operator named = operator_written(symbol, 2);
        if (named == itanium_operator::none ||
            operator_written(symbol, 1) != itanium_operator::none)
            return written_form(false);
        member_access();
        if (!expression_of_written(access.object()))
            return written_form(false);
        enc.write(terminal::on_operator_function_id);
        enc.write(named);
        return written_form(true);
    }
    if (member.is_token()) {
        member_access();
        return written_form(
            expression_of_written(access.object()) &&
            source_name(analysis.token_identifier(member.token())));
    }
    return form::none;
}

/* [abi:expressions] an <expression> that is one token: a function parameter, a template parameter, an object or enumerator named, a literal */
itanium_mangler::form
itanium_mangler::primary_of_written(SyntaxElement expression)
{
    if (!expression.is_token())
        return written_form(false);
    if (requirement_parameters && expression.is_identifier()) {
        uint32_t id = analysis.token_identifier(expression.token());
        for (uint32_t i = 0; i < requirement_parameters->size(); i++) {
            if ((*requirement_parameters)[i].name != id)
                continue;
            function_param(i + 1, (*requirement_parameters)[i].cv,
                           in_head_constraint);
            return written_form(true);
        }
    }
    uint32_t parameter = analysis.function_parameter_position(
        encoding_template, expression.token());
    if (parameter) {
        referenced_function_param(parameter);
        return written_form(true);
    }
    /* an instantiation's pointer or reference parameter: the argument,
       [abi:expressions] [ad] L _Z <encoding> E */
    if (const auto *b = written_object_binding(expression)) {
        if (record(b->type).kind != type::Kind::lvalue_reference)
            enc.write(itanium_operator::ad_address_of);
        if (!expr_primary_external(b->specialization))
            return written_form(false);
        return written_form(true);
    }
    /* a name an alias template bound to a value-dependent argument */
    if (expression.is_identifier()) {
        uint32_t id = analysis.token_identifier(expression.token());
        for (uint32_t i = 0; i < written_count; i++) {
            const auto &b = analysis.written_bindings[written_first + i];
            if (b.identifier == id && b.specialization &&
                analysis.entity_table[b.specialization].kind ==
                    entity::Kind::dependent_value)
                return written_form(
                    expression_of_bound_value(b.specialization));
        }
    }
    /* an element of the class's index pack: its value */
    if (const auto *b = written_value_binding(expression))
        return written_form(expr_primary_of_enumerator(b->specialization));
    /* [expr.prim.id] a non-static data member named in a member's
       signature, (*this).name: dt de fpT <source-name> */
    if (expression.is_identifier()) {
        entity_index member = analysis.entity_table.find(
            analysis.entity_table[encoding_template].enclosing,
            analysis.token_identifier(expression.token()));
        if (member && analysis.entity_table[member].nonstatic_member &&
            analysis.entity_table[member].kind == entity::Kind::variable) {
            enc.write(terminal::dt_member_access);
            enc.write(itanium_operator::de_dereference);
            enc.write(terminal::fpT_this_parameter);
            return written_form(
                source_name(analysis.token_identifier(expression.token())));
        }
    }
    /* a non-type template parameter: its <template-param>
       ([abi:mangle.template-param]) */
    if (expression.is_identifier())
        if (entity_index pe = analysis.constraint_parameter(encoding_template,
                                                            expression.token()))
            return written_form(template_param_of_written(pe));
    if (expression.is_identifier()) {
        entity_index named = analysis.constraint_name(
            analysis.entity_table[encoding_template].enclosing,
            expression.token());
        if (named &&
            analysis.entity_table[named].kind == entity::Kind::enumerator)
            return written_form(expr_primary_of_enumerator(named));
        /* [abi:expressions] a variable of a namespace or a static member of
           the template's scope, named in a dependent expression: its
           <expr-primary>, L _Z <encoding> E (a constant k: L_ZL1kE) */
        if (named &&
            analysis.entity_table[named].kind == entity::Kind::variable &&
            !analysis.entity_table[named].nonstatic_member)
            return written_form(expr_primary_external(named));
    }

    /* [abi:expressions] true and false: L b 1 E, L b 0 E */
    if (expression.is(standard_keyword::true_) ||
        expression.is(standard_keyword::false_)) {
        expr_primary_value(fundamental_type::bool_, false,
                           expression.is(standard_keyword::true_));
        return written_form(true);
    }
    /* [abi:mangling.literal]: nullptr is its type alone */
    if (expression.is(standard_keyword::nullptr_)) {
        expr_primary_nullptr();
        return written_form(true);
    }
    return written_form(expr_primary_of_integer_literal(expression.token()));
}

} // namespace cplusplus
