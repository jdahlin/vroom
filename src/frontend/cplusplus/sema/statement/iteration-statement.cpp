/*
 * iteration-statement.cpp: [stmt.iter] Iteration statements, with [stmt.while],
 * [stmt.do], [stmt.for] and [stmt.ranged].
 *
 *     iteration-statement:
 *         while ( condition ) statement
 *         do statement while ( expression ) ;
 *         for ( init-statement condition_opt ; expression_opt ) statement
 *         for ( init-statement_opt for-range-declaration : for-range-initializer ) statement
 *
 *     for-range-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq declarator
 *         attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ identifier-list ]
 *
 *     for-range-initializer:
 *         expr-or-braced-init-list
 *
 * Which for statement it is: the range-based one has a ':' after its last
 * ';' (scan_parenthesized).  The range-based for statement is N2930's
 * (C++11), its init-statement P0614R1's (C++20); before them they are
 * [ext.clang] clang's extensions, P9's.  The structured binding of the
 * second for-range-declaration is P5's (structured-binding.cpp analyses it);
 * for-range-initializer passes its operand on.
 */
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"
#include "../../parser/statement/ambiguity-resolution.h"

namespace cplusplus
{

/*
 * [stmt.iter]/1:
 *
 *     iteration-statement:
 *         while ( condition ) statement
 *         do statement while ( expression ) ;
 *         for ( init-statement condition_opt ; expression_opt ) statement
 *         for ( init-statement_opt for-range-declaration : for-range-initializer ) statement
 *
 * The range-based for is range_based_for's.
 */
AnalysisResult SemanticAnalysis::iteration_statement(IterationStatement n,
                                                     SemanticIndex &built)
{
    StandardKeyword k = leading_keyword(n);
    if (k == StandardKeyword::None)
        return not_supported_because(
            n, "stmt.iter", "an iteration statement with no leading keyword");
    const sema::Scope outer = current_scope;
    Optional<sema::Declared> statement_scope = {};
    AnalysisResult result = AnalysisResult::WellFormed;
    ExpressionMeaning m;
    TokenIndex at = first_element(n.elements()).token();
    SemanticIndex body = {}, init = {}, step_node = {};
    if (k == StandardKeyword::Do) {
        /* do statement while ( expression ) ; */
        if (n.size() != 7)
            return not_supported_because(n, "stmt.do",
                                         "a do statement of unexpected shape");
        function_state.loops++;
        function_state.breakable++;
        result = substatement(n.body(), {}, body);
        function_state.loops--;
        function_state.breakable--;
        /* [stmt.do]/1: "The expression is contextually converted to bool;
           if that conversion is ill-formed, the program is ill-formed." */
        AnalysisResult r = expression(n.do_expression(), m);
        if (r == AnalysisResult::WellFormed)
            r = contextual_bool(n, m);
        built =
            statement_node(SemanticNode::Kind::DoStatement, at, body, m.node);
        return worse(result, r);
    }
    if (k == StandardKeyword::While) {
        if (n.size() != 5)
            return not_supported_because(
                n, "stmt.while", "a while statement of unexpected shape");
        if (n.while_condition().is(SyntaxKind::Condition))
            statement_scope = open_scope({}, false).declared();
        result = condition(n.while_condition(), false, m);
    } else if (k == StandardKeyword::For) {
        if (n.size() < 6)
            return not_supported_because(n, "stmt.for",
                                         "a for statement with too few parts");
        {
            uint32_t i = 0;
            for (SyntaxElement part : n.elements()) {
                if (part.is(SyntaxKind::ForRangeDeclaration))
                    return range_based_for(n, i, built);
                i++;
            }
        }
        /* for ( init-statement condition_opt ; expression_opt ) statement:
           the init-statement ends with its own ; */
        if (!n.for_shaped())
            return not_supported_because(n, "stmt.for",
                                         "a for statement of unexpected shape");
        SyntaxElement init_syntax = n.for_init_statement();
        SyntaxElement cond = n.for_condition(), step = n.for_expression();
        bool has_cond = static_cast<bool>(cond),
             has_step = static_cast<bool>(step);
        if (!init_syntax.is(SyntaxKind::ExpressionStatement) ||
            (has_cond && cond.is(SyntaxKind::Condition)))
            statement_scope = open_scope({}, false).declared();
        result = with_value(declarations_claimable, false,
                            [&] { return statement(init_syntax, init); });
        if (has_cond)
            result = worse(result, condition(cond, false, m));
        if (has_step) {
            ExpressionMeaning e;
            result = worse(result, expression(step, e));
            step_node = e.node;
        }
    } else {
        return not_supported_because(
            n, "stmt.iter", "a loop keyword other than do, while or for");
    }
    function_state.loops++;
    function_state.breakable++;
    result = worse(result, substatement(n.body(), statement_scope, body));
    function_state.loops--;
    function_state.breakable--;
    current_scope = outer;
    if (k == StandardKeyword::While)
        built = statement_node(SemanticNode::Kind::WhileStatement, at, m.node,
                               body);
    else
        built = statement_node(SemanticNode::Kind::ForStatement, at, init,
                               m.node, step_node, body);
    return result;
}

/* a variable [stmt.ranged]/1 defines for exposition only (unnamed, in
   the current scope) of type type, initialized by m: its declaration
   statement, and the variable named (an lvalue) in named */
AnalysisResult SemanticAnalysis::exposition_variable(
    SyntaxRef n, TokenIndex at, ExpressionMeaning &m, QualifiedType type,
    bool named, SemanticIndex &declaration, ExpressionMeaning &variable)
{
    auto v = make_automatic_variable(current_scope, 0, QualifiedType());
    InitializedValue value;
    ScopedValue<QualifiedType> deduced(declaration_deduced, QualifiedType());
    VTRY(r, deduced_initialization(n, m, named, InitForm::Copy, variable_of(v),
                                   type, value));
    entity_table[v].definition = value.node;
    declaration = statement_node(SemanticNode::Kind::DeclarationStatement, at,
                                 v.index(), value.node);
    variable = ExpressionMeaning();
    return named_entity(at, declared_of(v), variable, false);
}

/* [stmt.ranged]/1: begin-expr or end-expr (name begin or end) for range,
   the variable range named: range.name() (member, of class type) or
   name(range) */
AnalysisResult SemanticAnalysis::range_call(
    SyntaxRef n, TokenIndex at, const ExpressionMeaning &range, uint32_t name,
    bool member, ExpressionMeaning &m,
    Optional<const ExpressionMeaning &> argument, SyntaxElement braced)
{
    OwnedArray<SyntaxElement> arguments;
    OwnedArray<ExpressionMeaning> early;
    OwnedArray<sema::Function> set;
    ExpressionMeaning f = range;
    SemanticIndex object = {};
    Optional<sema::Function> chosen = {};
    AnalysisResult r = AnalysisResult::WellFormed;
    if (member) {
        bool ambiguous = false;
        const sema::Class c = class_of(range.type);
        if (braced) {
            /* ([stmt.return.coroutine]/2: p.return_value({...})) */
            arguments.append(braced);
        }
        if (argument) {
            /* ([expr.await]/3.2: p.await_transform(e)) */
            arguments.append(SyntaxElement());
            early.append(argument.value());
        }
        const Optional<sema::Declared> e =
            class_member_lookup(c, name, ambiguous);
        if (argument && !ambiguous && e &&
            member_templates_of(e.value())) {
            /* ([expr.await]/3.2: p.await_transform(e) of member
               templates, a lone one or beside plain functions) */
            return member_template_call(n, e.value(), range, arguments, early,
                                        {}, {}, m);
        }
        if (ambiguous || !e ||
            e.value().entity().kind != Entity::Kind::Function)
            /* a member template, a data member, a type */
            return not_supported_because(
                n, "stmt.ranged",
                "a begin or end member that is no plain function");
        for (sema::Declared overload : overloads_of(e.value()))
            if (contains_placeholder(signature(overload).result()))
                deduce_member_body_now(function_of(overload));
        overloaded_callee = at;
        r = member_access(at, e.value(), f);
        overloaded_callee = {};
        if (r != AnalysisResult::WellFormed)
            return r;
        if (f.node && semantics[f.node].kind == SemanticNode::Kind::Comma &&
            entity_table[e].kind == Entity::Kind::Function &&
            !entity_table[e].nonstatic_member) {
            /* a static member function named through the object */
            chosen = e;
            overload_set(function_or_none(chosen), set);
            if (set.size() > 1) {
                VTRY_SET(r, resolve_call(n, arguments, early, set, object, f));
                chosen = semantics[f.node].entity_b();
            }
            return call_with(n, f, f.type, object, function_or_none(chosen),
                             arguments, early, m);
        }
        if (!f.node ||
            semantics[f.node].kind != SemanticNode::Kind::BoundMemberFunction)
            return not_supported_because(
                n, "stmt.ranged",
                "a begin or end member that gives no bound call");
        object = semantics[f.node]
                     .as<SemanticNode::Kind::BoundMemberFunction>()
                     .object();
        chosen = semantics[f.node].function_or_none_b();
        overload_set(chosen, set);
    } else {
        /* "where begin and end are looked up in the associated namespaces
           ([basic.lookup.argdep]).  [Note 1: Ordinary unqualified lookup
           ([basic.lookup.unqual]) is not performed. -- end note]" */
        OwnedArray<QualifiedType> types;
        types.append(range.type);
        OwnedArray<sema::Function> found;
        OwnedArray<sema::Declared> templates;
        if (!argument_dependent_lookup(name, types, found, {}, templates))
            return not_supported_because(
                n, "basic.lookup.argdep",
                "begin or end with unknown argument-dependent lookup");
        arguments.append(SyntaxElement());
        early.append(range);
        if (!templates.empty()) {
            /* [temp.over]/1: the function templates' specializations are
               candidates beside the functions found */
            OwnedArray<TemplateRef> group;
            for (sema::Declared held : templates) {
                OwnedArray<TemplateRef> one;
                function_template_overloads(held, one);
                for (TemplateRef t : one)
                    if (!function_templates[t].hidden_friend)
                        group.append(t);
            }
            OwnedArray<sema::Function> functions;
            for (sema::Function e : found)
                overload_set(e, functions);
            for (sema::Declared held : templates)
                inline_set_functions(held, functions);
            OwnedArray<OverloadCandidate> candidates;
            OwnedArray<uint32_t> first_arguments;
            OwnedArray<TemplateArgument> all;
            function_candidates(functions, false, candidates, first_arguments);
            VTRY(added,
                 template_candidates(n, group, {early.data(), 1}, candidates,
                                     first_arguments, all, none_value, {},
                                     none_value, none_value));
            if (candidates.empty())
                return not_supported_because(
                    n, "temp.over",
                    "a begin or end call where deduction left no candidate");
            size_t best = 0;
            VTRY_SET(r,
                     best_viable_function(n, candidates, none_value, early,
                                          best, none_value, true, none_value));
            Optional<sema::Declared> selected =
                declared_or_none(candidates[best].function.value());
            if (candidates[best].template_index) {
                const FunctionTemplate ft =
                    function_templates[candidates[best].template_index];
                VTRY_SET(r, instantiate(n, template_name_of(ft.entity),
                                        &all[first_arguments[best]],
                                        ft.parameter_count, selected));
            }
            f = ExpressionMeaning();
            overloaded_callee = at;
            r = named_entity(at, selected.value(), f, false);
            overloaded_callee = {};
            if (r != AnalysisResult::WellFormed)
                return r;
            return call_with(n, f, f.type, {}, {}, arguments, early, m);
        }
        for (sema::Function e : found)
            overload_set(e, set);
        if (set.empty())
            return ill_formed(n,
                              "begin-expr and end-expr are begin(range) and "
                              "end(range), where begin and end are looked up "
                              "in the associated namespaces",
                              "stmt.ranged");
        f = ExpressionMeaning();
        overloaded_callee = at;
        r = named_entity(at, declared_of(set[0]), f, false);
        overloaded_callee = {};
        if (r != AnalysisResult::WellFormed)
            return r;
    }
    if (set.size() > 1) {
        VTRY_SET(r, resolve_call(n, arguments, early, set, object, f));
        if (member)
            chosen = semantics[f.node].function_or_none_b();
    }
    return call_with(n, f, f.type, object, chosen, arguments, early, m);
}

/*
 * [stmt.ranged]/1: "The range-based for statement
 *
 *     for ( init-statement_opt for-range-declaration : for-range-initializer ) statement
 *
 * is equivalent to
 *
 *     {
 *         init-statement_opt
 *         auto &&range = for-range-initializer ;
 *         auto begin = begin-expr ;
 *         auto end = end-expr ;
 *         for ( ; begin != end; ++begin ) {
 *             for-range-declaration = * begin ;
 *             statement
 *         }
 *     }"
 *
 * built as that: the block, its declarations and the for statement, of
 * the variables range, begin and end unnamed.  declaration is the index
 * of the for-range-declaration among n's children.
 */
AnalysisResult SemanticAnalysis::range_based_for(SyntaxRef n,
                                                 uint32_t declaration,
                                                 SemanticIndex &built)
{
    if (declaration + 5 != n.size())
        return not_supported_because(n, "stmt.ranged",
                                     "a range-based for of unexpected shape");
    SyntaxElement range_declaration = first_element(n.elements(declaration));
    SyntaxElement initializer = first_element(n.elements(declaration + 2));
    TokenIndex at = first_element(n.elements(declaration + 1)).token();
    ScopedValue outer(current_scope);
    const sema::Declared statement_scope = open_scope({}, false).declared();
    OwnedArray<SemanticIndex> items;
    AnalysisResult result = AnalysisResult::WellFormed;
    /* the init-statement */
    if (declaration == 3) {
        SemanticIndex init = {};
        result = with_value(declarations_claimable, false, [&] {
            return statement(first_element(n.elements(2)), init);
        });
        if (result != AnalysisResult::WellFormed) {
            return result;
        }
        items.append(init);
    } else if (declaration != 2) {
        return not_supported_because(
            n, "stmt.ranged",
            "an unexpected part before the for-range-declaration");
    }
    ExpressionMeaning m;
    AnalysisResult r = AnalysisResult::WellFormed;
    if (initializer.is(SyntaxKind::BracedInitList)) {
        /* [stmt.ranged]/1, [dcl.type.auto.deduct]/4: a braced-init-list
           range deduces an array of the common element type */
        OwnedArray<SyntaxElement> clauses;
        OwnedArray<uint32_t> packs;
        VTRY_SET(r, list_clauses(initializer, clauses, packs));
        if (r != AnalysisResult::WellFormed)
            return r;
        /* [temp.variadic]/5, /7: a pack expansion in the list is its pattern
           once for each element of the pack; clause_packs holds them only
           while the clauses are analysed */
        Optional<const OwnedArray<uint32_t> &> saved_packs = clause_packs;
        /* [dcl.type.auto.deduct]/4: nothing is deduced from {} */
        if (clauses.empty())
            return ill_formed(n,
                              "the element type cannot be deduced from "
                              "an empty braced range",
                              "dcl.type.auto.deduct");
        QualifiedType elem;
        for (size_t i = 0; i < clauses.size(); i++) {
            /* [temp.deduct.call]/1: a braced-init-list element is a
               non-deduced context for the element type; the others give it
               (for (auto &[n, v] : {std::pair{"a", 1}, {"b", 2}})) */
            if (clauses[i].is(SyntaxKind::BracedInitList))
                continue;
            ExpressionMeaning item;
            clause_packs = packs;
            r = clause_expression(clauses, i, item);
            clause_packs = saved_packs;
            if (r != AnalysisResult::WellFormed)
                return r;
            QualifiedType t = item.type;
            const struct Type &tr = type_table[t.unqualified()];
            if (tr.kind == Type::Kind::Array)
                t = QualifiedType::make(type_table.pointer_to(tr.operand),
                                        cv_none);
            else if (tr.kind == Type::Kind::Function)
                t = QualifiedType::make(type_table.pointer_to(t), cv_none);
            else
                t = QualifiedType::make(t.unqualified(), cv_none);
            if (!elem.unqualified())
                elem = t;
            else if (t != elem)
                return not_supported_because(
                    n, "stmt.ranged",
                    "a braced range with elements of different types");
        }
        if (!elem.unqualified())
            return ill_formed(n,
                              "the element type cannot be deduced "
                              "from a braced range of braced lists",
                              "dcl.type.auto.deduct");
        const Optional<sema::Declared> std_ns =
            sema::Scope().bound(tokens.files.identifiers.intern("std", 3) + 1);
        Optional<sema::Declared> ilist_tmpl = {};
        if (const Optional<sema::Namespace> ns = as_namespace(index_of(std_ns)))
            ilist_tmpl = ns.value().scope().bound(
                tokens.files.identifiers.intern("initializer_list", 16) + 1);
        TemplateRef ct = {};
        if (ilist_tmpl)
            ct = class_template_of(ilist_tmpl);
        if (!ct)
            return not_supported_because(
                n, "stmt.ranged",
                "a braced range with no std::initializer_list template");
        TemplateArgument targ;
        targ.kind = TemplateArgument::KindT::Type;
        targ.type = elem;
        Optional<sema::Declared> ilist_class;
        require_complete_class++;
        r = instantiate_class(initializer, ct, &targ, 1, ilist_class);
        require_complete_class--;
        if (r != AnalysisResult::WellFormed || !ilist_class)
            return r;
        QualifiedType ilist_type = entity_table[ilist_class].type;
        InitializedValue ilist_val;
        clause_packs = packs;
        r = class_list_initialization(initializer, clauses, ilist_type, false,
                                      ilist_val);
        clause_packs = saved_packs;
        if (r != AnalysisResult::WellFormed)
            return r;
        m.type = ilist_type;
        m.category = ValueCategory::Prvalue;
        m.evaluation = ilist_val.evaluation;
        m.node = ilist_val.node;
    } else {
        /* auto &&range = for-range-initializer ; "if the for-range-initializer
           is an expression, it is regarded as if it were surrounded by
           parentheses" */
        r = expression(initializer, m);
        if (r != AnalysisResult::WellFormed)
            return r;
    }
    QualifiedType forwarding = reference_to(placeholder_type(false), true);
    SemanticIndex declared = {};
    ExpressionMeaning range;
    r = exposition_variable(n, at, m, forwarding, false, declared, range);
    if (r != AnalysisResult::WellFormed)
        return r;
    items.append(declared);
    /* begin-expr and end-expr */
    ExpressionMeaning first = range, last = range;
    const struct Type record = type_table[range.type.unqualified()];
    if (record.kind == Type::Kind::Array) {
        /* "if the for-range-initializer is an expression of array type R,
           begin-expr and end-expr are range and range + N, respectively,
           where N is the array bound.  If R is an array of unknown bound
           or an array of incomplete type, the program is ill-formed" */
        if (!record.bound_known || !size_of_type(record.operand))
            return ill_formed(n,
                              "if R is an array of unknown bound or an "
                              "array of incomplete type, the program "
                              "is ill-formed",
                              "stmt.ranged");
        ExpressionMeaning bound =
            integer_constant(size_fundamental_type(), record.bound, at);
        ExpressionMeaning base = range;
        r = builtin_binary(n, at, PreprocessingOpOrPunc::Plus, base, bound,
                           last);
    } else {
        uint32_t begin_name = tokens.files.identifiers.intern("begin", 5) + 1;
        uint32_t end_name = tokens.files.identifiers.intern("end", 3) + 1;
        bool member = false;
        if (record.kind == Type::Kind::ClassType) {
            /* /1.2: "if the for-range-initializer is an expression of class
               type C, the unqualified-ids begin and end are looked up in
               the scope of C as if by class member access lookup
               ([basic.lookup.classref]), and if both find at least one
               declaration, begin-expr and end-expr are range.begin() and
               range.end(), respectively;" */
            const sema::Class c = class_of(range.type);
            require_complete(c);
            if (entity_table[c].kind != Entity::Kind::ClassType ||
                !c.complete())
                return not_supported_because(
                    n, "stmt.ranged",
                    "a range of an incomplete or unanalysed class");
            bool ambiguous = false;
            const sema::Class cls = c;
            member = class_member_lookup(cls, begin_name, ambiguous) &&
                     class_member_lookup(cls, end_name, ambiguous);
            if (ambiguous)
                return not_supported_because(
                    n, "class.member.lookup",
                    "an ambiguous begin or end member");
        }
        /* /1.3: "otherwise, begin-expr and end-expr are begin(range) and
           end(range), respectively, where begin and end are looked up in
           the associated namespaces ([basic.lookup.argdep])." (range_call:
           of a type with none, int *, nothing is found) */
        r = range_call(n, at, range, begin_name, member, first);
        if (r == AnalysisResult::WellFormed)
            r = range_call(n, at, range, end_name, member, last);
    }
    if (r != AnalysisResult::WellFormed)
        return r;
    /* auto begin = begin-expr ; auto end = end-expr ; */
    ExpressionMeaning begin, end;
    r = exposition_variable(n, at, first, placeholder_type(false), false,
                            declared, begin);
    if (r != AnalysisResult::WellFormed)
        return r;
    items.append(declared);
    r = exposition_variable(n, at, last, placeholder_type(false), false,
                            declared, end);
    if (r != AnalysisResult::WellFormed)
        return r;
    items.append(declared);
    /* begin != end */
    ExpressionMeaning left = begin, right = end, condition;
    r = binary_of(n, at, PreprocessingOpOrPunc::ExclamationEqual,
                  SyntaxElement(), left, SyntaxElement(), right, condition);
    if (r == AnalysisResult::WellFormed)
        r = contextual_bool(n, condition);
    if (r != AnalysisResult::WellFormed)
        return r;
    /* ++begin */
    ExpressionMeaning step = begin;
    r = increment_of(n, at, SyntaxElement(), false, false, step);
    if (r != AnalysisResult::WellFormed)
        return r;
    /* for-range-declaration = * begin ; */
    ExpressionMeaning element = begin;
    r = indirection_of(n, at, SyntaxElement(), element);
    if (r != AnalysisResult::WellFormed)
        return r;
    SemanticIndex variable = {};
    r = for_range_declaration(range_declaration, element, variable);
    if (r != AnalysisResult::WellFormed)
        return r;
    SemanticIndex body = {};
    function_state.loops++;
    function_state.breakable++;
    result = substatement(last_element(n.elements()), statement_scope, body);
    function_state.loops--;
    function_state.breakable--;
    SemanticIndex pair[2] = {variable, body};
    SemanticIndex loop_body = statement_node(SemanticNode::Kind::Block, at);
    semantics.set_list(loop_body, {pair, 2});
    items.append(statement_node(SemanticNode::Kind::ForStatement, at, 0,
                                condition.node, step.node, loop_body));
    built = statement_node(SemanticNode::Kind::Block,
                           first_token(first_element(n.elements())));
    semantics.set_list(built, {items.data(), items.size()});
    return result;
}

/*
 * [stmt.ranged]/1: "for-range-declaration = * begin ;", the element
 * analysed as element; the declaration statement built.
 *
 *     for-range-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq declarator
 *         attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ identifier-list ]
 */
AnalysisResult SemanticAnalysis::for_range_declaration(
    SyntaxElement d, const ExpressionMeaning &element, SemanticIndex &built)
{
    SyntaxRef at = node_of(d);
    /* standard attributes without effect before it ([[maybe_unused]]) */
    uint32_t lead = 0;
    for (SyntaxElement part : at.elements()) {
        if (!part.is(SyntaxKind::AttributeSpecifierSeq,
                     SyntaxKind::AttributeSpecifier) ||
            !attributes_without_effect(part))
            break;
        lead++;
    }
    DeclarationTail declared(at, lead);
    /* the second form: a structured binding ([dcl.struct.bind]), after
       its attribute-specifier-seq too ([[maybe_unused]] auto [k, v]) */
    bool binding =
        at.size() > lead + 2 &&
        (declared.second.is(PreprocessingOpOrPunc::LeftBracket,
                            PreprocessingOpOrPunc::Ampersand,
                            PreprocessingOpOrPunc::AmpersandAmpersand));
    if ((at.size() != lead + 2 && !binding) ||
        !declared.first.is(SyntaxKind::DeclSpecifierSeq))
        /* an attribute-specifier-seq */
        return not_supported_because(
            at, "stmt.ranged",
            "an attribute or unexpected part in a for-range-declaration");
    Specified s;
    placeholder_allowed = true;
    ScopedValue<QualifiedType> deduced(declaration_deduced, QualifiedType());
    ScopedValue<bool> group(placeholder_group, false);
    VTRY(r, decl_specifier_seq(declared.first, s, false));
    /* [stmt.ranged]/2: "In the decl-specifier-seq of a for-range-declaration,
       each decl-specifier shall be either a type-specifier or constexpr.
       The decl-specifier-seq shall not define a class or enumeration." */
    if (s.typedef_ || s.static_ || s.extern_ || s.inline_ || s.virtual_ ||
        s.friend_ || s.explicit_)
        return ill_formed(at,
                          "in the decl-specifier-seq of a "
                          "for-range-declaration, each decl-specifier shall "
                          "be either a type-specifier or constexpr",
                          "stmt.ranged");
    {
        /* "The decl-specifier-seq shall not define a class or
           enumeration." */
        auto seq = declared.first;
        for (SyntaxElement c : seq.elements()) {
            if (c.is(SyntaxKind::ClassSpecifier, SyntaxKind::EnumSpecifier))
                return ill_formed(at,
                                  "the decl-specifier-seq shall not define a "
                                  "class or enumeration",
                                  "stmt.ranged");
        }
    }
    size_t first = block_variables.size();
    r = with_value(declarations_claimable, false, [&] {
        if (binding)
            return structured_binding_declaration(at, lead + 1, s, element);
        return declare_with_initializer(at, declared.second, SyntaxElement(),
                                        true, s, false, element);
    });
    if (r != AnalysisResult::WellFormed) {
        block_variables.resize(first);
        hold_names(at);
        return r;
    }
    built = declaration_statements(first, first_token(d));
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
