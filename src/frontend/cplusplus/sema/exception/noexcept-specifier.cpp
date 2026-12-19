/*
 * noexcept-specifier.cpp: [except.spec] Exception specifications, as far as a
 * declarator needs them.
 *
 *     noexcept-specifier:
 *         noexcept ( constant-expression )
 *         noexcept
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus
{

/*
 * [except.spec]/2: "The exception specification is either defined
 * implicitly, or defined explicitly by using a noexcept-specifier as a
 * suffix of a function declarator.  In a noexcept-specifier, the
 * constant-expression, if supplied, shall be a contextually converted
 * constant expression of type bool ([expr.const]); that constant
 * expression is the exception specification of the function type in which
 * the noexcept-specifier appears.  A ( token that follows noexcept is part
 * of the noexcept-specifier and does not commence an initializer.  The
 * noexcept-specifier noexcept without a constant-expression is equivalent
 * to the noexcept-specifier noexcept(true)."  [except.spec]/3, C++17's
 * [except.spec]/2: "The noexcept-specifier throw() is equivalent to
 * noexcept(true)"; it is one here (parser::dynamic_exception_specification).
 * /5: noexcept(true) is a non-throwing exception specification, and with
 * -fno-exceptions nothing analysis generates depends on it but the type.
 */
AnalysisResult SemanticAnalysis::noexcept_specifier(NoexceptSpecifier n,
                                                    bool member,
                                                    bool &non_throwing)
{
    non_throwing = true;
    if (n.size() == 1 || n.size() == 3)
        /* noexcept, throw ( ) */
        return AnalysisResult::WellFormed;
    if (n.size() != 4)
        return not_supported_because(
            n, "except.spec", "a noexcept-specifier of unexpected shape");
    /* (a friend's declared in the class being defined too: clang
       analyses it with the class complete [impl.clang]) */
    bool in_class =
        member || (friend_declarator && defining_class &&
                   !entity_table[scope_of(defining_class)].details().size);
    if (in_class && noexcept_names_later_member(n))
        /* [class.mem]/6: a member function's noexcept-specifier is a
           complete-class context, analysed with the class complete: not
           deferred yet, so a name that a later member could declare is
           not decided */
        return not_supported_because(
            n, "except.spec",
            "a noexcept-specifier naming a later class member");
    bool constant = false, value = false;
    VTRY(r, bool_constant_expression(n, first_element(n.elements(2)), constant,
                                     value));
    if (!constant && !member)
        return ill_formed(n,
                          "in a noexcept-specifier, the constant-expression "
                          "shall be a contextually converted constant "
                          "expression of type bool",
                          "except.spec");
    if (!constant) {
        /* ([impl.clang] a member function is declared all the same, with
           no exception specification: a class that holds a virtual one is
           dynamic) */
        non_throwing = false;
        return recovered_error_at(n.first_token(),
                                  "in a noexcept-specifier, the "
                                  "constant-expression shall be a "
                                  "contextually converted constant "
                                  "expression of type bool",
                                  "except.spec");
    }
    non_throwing = value;
    return AnalysisResult::WellFormed;
}

/* whether the noexcept-specifier n of a member function names the class
   being defined, which is incomplete until its closing } */
bool SemanticAnalysis::noexcept_needs_complete_class(SyntaxRef n)
{
    if (!defining_class ||
        entity_table[scope_of(defining_class)].details().size)
        return false;
    /* (a parameter of the class's type: noexcept(Base(std::move(m), a)) of
       libstdc++'s match_results(match_results&&, const _Alloc&), whose
       conversion to its base needs the class's bases) */
    if (names_parameter_of_class(n, defining_class.value()))
        return true;
    for (TokenIndex t = n.first_token(); t < n.end_token(); t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        LookupResult found =
            lookup_unqualified(tokens.identifier(t), LookupFilter::Any);
        if (index_of(found.entity) == scope_of(defining_class))
            return true;
    }
    return false;
}

bool SemanticAnalysis::noexcept_needs_itself(TokenIndex first, TokenIndex end,
                                             uint32_t name) const
{
    auto is_name = [&](TokenIndex t) {
        return tokens[t].kind == TokenKind::Identifier &&
               tokens.identifier(t) == name;
    };
    auto is_op = [&](TokenIndex t, PreprocessingOpOrPunc op) {
        return tokens[t].kind == TokenKind::OperatorOrPunctuator &&
               preprocessing_op_or_punc_primary(tokens[t].op_or_punc) == op;
    };
    auto is_noexcept = [&](TokenIndex t) {
        return tokens[t].kind == TokenKind::Keyword &&
               syntax_parser.keyword_of(tokens[t]) == StandardKeyword::Noexcept;
    };
    for (TokenIndex t = first; t + 1 < end; t++) {
        if (!is_noexcept(t) ||
            !is_op(t + 1, PreprocessingOpOrPunc::LeftParenthesis))
            continue;
        /* within this noexcept's parentheses: another noexcept, then
           N<N> */
        int depth = 0;
        bool asks = false;
        for (TokenIndex u = t + 1; u < end; u++) {
            if (is_op(u, PreprocessingOpOrPunc::LeftParenthesis))
                depth++;
            if (is_op(u, PreprocessingOpOrPunc::RightParenthesis) && !--depth)
                break;
            if (is_noexcept(u))
                asks = true;
            if (asks && u + 3 < end && is_name(u) &&
                is_op(u + 1, PreprocessingOpOrPunc::Less) && is_name(u + 2) &&
                is_op(u + 3, PreprocessingOpOrPunc::Greater))
                return true;
        }
    }
    return false;
}

bool SemanticAnalysis::awaits_definition(QualifiedType t, unsigned depth) const
{
    if (depth > 8)
        return false;
    const struct Type &r = type_table[t.unqualified()];
    if (r.kind == Type::Kind::Pointer ||
        r.kind == Type::Kind::LvalueReference ||
        r.kind == Type::Kind::RvalueReference)
        return awaits_definition(r.operand, depth + 1);
    if (r.kind != Type::Kind::ClassType ||
        entity_table[r.entity].kind != Entity::Kind::ClassType ||
        entity_table[r.entity].details().size)
        return false;
    if (entity_table[r.entity].instantiation.number() == 0 || depth > 8)
        return true;
    const InstantiationRecord &x =
        instantiations[entity_table[r.entity].instantiation];
    /* (its member-specification is being analysed) */
    if (x.defining)
        return true;
    for (uint32_t i = 0; i < x.argument_count; i++) {
        const TemplateArgument &argument =
            template_arguments[x.first_argument + i];
        if (argument.kind == TemplateArgument::KindT::Type &&
            awaits_definition(argument.type, depth + 1))
            return true;
        if (argument.kind == TemplateArgument::KindT::Pack) {
            for (uint32_t j = 0; j < argument.count; j++) {
                const TemplateArgument &elem =
                    pack_arguments[argument.value + j];
                if (elem.kind == TemplateArgument::KindT::Type &&
                    awaits_definition(elem.type, depth + 1))
                    return true;
            }
        }
    }
    return false;
}

/*
 * [class.mem]/6: the noexcept-specifier of member functions of the class c
 * that name c, analysed with c complete: each function's type then says
 * whether it is non-throwing ([except.spec]/1).
 */
AnalysisResult SemanticAnalysis::member_noexcept_specifiers(sema::Class c)
{
    AnalysisResult result = AnalysisResult::WellFormed;
    OwnedArray<PendingNoexcept> mine;
    if (defining_class && defining_class != c &&
        entity_table[scope_of(defining_class)].kind ==
            Entity::Kind::ClassType &&
        c.enclosing() == scope_of(defining_class))
        return result;
    /* this class's entries leave the list first: analysing one may
       instantiate a class, whose own run would edit it under the loop */
    OwnedArray<PendingNoexcept> others;
    for (const PendingNoexcept &p : pending_noexcepts) {
        /* [temp.inst]/15, [temp.constr.decl]/3: a member whose trailing
           requires-clause is not evaluated yet has its specification
           instantiated with it (constraint_unsatisfied_now), after the
           class that named this one as a base is complete */
        if (entity_table[p.function].enclosing == c &&
            entity_table[p.function].constraint_pending)
            lazy_noexcepts.append(p);
        else if (entity_table[p.function].enclosing == c)
            mine.append(p);
        else
            others.append(p);
    }
    pending_noexcepts.clear();
    for (const PendingNoexcept &p : others)
        pending_noexcepts.append(p);
    /* [temp.inst]/15: a specialization's specification is instantiated when
       needed, and not while an argument class has no size yet (a vector of
       pair<int, J> inside J: its specifications complete the pair, whose
       traits ask J, being defined, for its size): left unknown */
    if (entity_table[c].instantiation.number() != 0) {
        const InstantiationRecord &x =
            instantiations[entity_table[c].instantiation];
        for (uint32_t i = 0; i < x.argument_count; i++) {
            const TemplateArgument &argument =
                template_arguments[x.first_argument + i];
            if (argument.kind == TemplateArgument::KindT::Type &&
                awaits_definition(argument.type))
                return result;
            if (argument.kind == TemplateArgument::KindT::Pack) {
                for (uint32_t j = 0; j < argument.count; j++) {
                    const TemplateArgument &elem =
                        pack_arguments[argument.value + j];
                    if (elem.kind == TemplateArgument::KindT::Type &&
                        awaits_definition(elem.type))
                        return result;
                }
            }
        }
    }
    for (const PendingNoexcept &p : mine) {
        function_parameters.clear();
        for (size_t i = 0; i < p.parameter_count; i++)
            function_parameters.append(
                pending_noexcept_parameters[p.first_parameter + i]);
        bool non_throwing = false;
        /* [impl.clang] the member swap of a class
           of namespace std, declared in a system header, names std::swap
           by the swap of its own specification (libstdc++'s
           noexcept(noexcept(swap(member, other.member)))), not itself */
        ScopedValue<Optional<sema::Class>> hack_class(swap_hack_class,
                                                      Optional<sema::Class>{});
        ScopedValue<uint32_t> hack_name(swap_hack_name, 0);
        if (named(p.function, "swap") &&
            !p.specifier.dynamic_exception_specification() &&
            in_system_header(p.specifier.first_token())) {
            const sema::Scope home = c.enclosing().outside_inline_namespaces();
            if (home.std_namespace()) {
                swap_hack_class = c;
                swap_hack_name = entity_table[p.function].name;
            }
        }
        /* [temp.inst]/15: a specialization's exception specification is
           instantiated where it is needed; one that fails here (CWG1330's
           noexcept(U::value) of B<int>) is no error of the class: it stays
           unknown, quietly */
        bool specialization = c.instantiated();
        size_t unsupported_before = unsupported.size();
        SubstitutionMark mark = mark_substitution();
        AnalysisResult r = AnalysisResult::WellFormed;
        /* a dynamic-exception-specification naming a later member type
           (C++14 [except.spec]/1) */
        if (p.specifier.dynamic_exception_specification()) {
            OwnedArray<uint32_t> types;
            {
                ScopedValue in_class(current_scope, c);
                r = dynamic_exception_types(p.specifier, true, types);
            }
            result = worse(result, r);
            if (r == AnalysisResult::WellFormed)
                entity_table[p.function].exceptions =
                    dynamic_exception_value(p.specifier, types);
            continue;
        }
        {
            ScopedValue in_class(current_scope, c);
            DiagnosticsSuppressedIf hush(diagnostics, specialization);
            /* the parameters the specifier names ([basic.scope.param]) */
            ScopedValue outer(current_scope);
            open_parameter_scope();
            /* [expr.prim.this]/2: this in a member's specifier */
            ScopedValue<QualifiedType> self(declarator_this, declarator_this);
            ScopedValue<Optional<sema::Class>> around(
                function_state.this_class, function_state.this_class);
            if (entity_table[p.function].nonstatic_member &&
                !function_state.active) {
                function_state.this_class = c;
                declarator_this = QualifiedType::make(
                    type_table.pointer_to(
                        QualifiedType::make(entity_table[c].type.unqualified(),
                                            p.cv & (cv_const | cv_volatile))),
                    cv_none);
            }
            r = noexcept_specifier(p.specifier, false, non_throwing);
        }
        if (specialization && r != AnalysisResult::WellFormed) {
            unsupported.resize(unsupported_before);
            (void)undo_substitution(mark);
            entity_table[p.function].exceptions.allows =
                ExceptionSpecification::Allowance::Unknown;
            continue;
        }
        result = worse(result, r);
        if (r != AnalysisResult::WellFormed)
            continue;
        Entity &f = entity_table[p.function];
        if (non_throwing)
            f.exceptions.allows = ExceptionSpecification::Allowance::None;
        else
            f.exceptions.allows = ExceptionSpecification::Allowance::All;
        /* [except.spec]/2: part of the type since C++17 only (as the
           declarator's own type, whose definition must match) */
        if (!non_throwing || !tokens.files.behavior.has(
                                 LanguageFeature::ExceptionSpecificationInType))
            continue;
        TypeIndex changed =
            type_table.function_non_throwing(f.type.unqualified(), true);
        entity_table[p.function].type =
            QualifiedType::make(changed, f.type.cv());
    }
    return result;
}

/*
 * [class.mem]/6: the noexcept-specifier of a member function is a
 * complete-class context: a name in it is found among all the members of
 * the class.  It is analysed where it is written, so it is decided only
 * when no identifier it uses is also written elsewhere in the class
 * (where a member of that name might be declared), unless the name is a
 * template parameter's or another scope's that [temp.local]/6 keeps
 * members from redeclaring.
 */
/* whether the identifier at t is followed by < or ::, a use of a name: a
   member that declares the name has it followed by something else (a
   primary template's declaration, an alias's =, a function's ( ...) */
bool SemanticAnalysis::names_template_or_scope(TokenIndex t) const
{
    /* a name after = (a default argument or initializer) is a use: no
       declaration has it there */
    if (t > defining_members_first &&
        tokens[t - 1].kind == TokenKind::OperatorOrPunctuator &&
        preprocessing_op_or_punc_primary(tokens[t - 1].op_or_punc) ==
            PreprocessingOpOrPunc::Equal)
        return true;
    /* [temp.local]/6: the name of a template-parameter in a member
       template's head (class _And = _And, typename T>) is no member */
    if (t > defining_members_first && t + 1 < defining_members_end &&
        tokens[t - 1].kind == TokenKind::Keyword &&
        (syntax_parser.keyword_of(tokens[t - 1]) == StandardKeyword::Class ||
         syntax_parser.keyword_of(tokens[t - 1]) ==
             StandardKeyword::Typename) &&
        tokens[t + 1].kind == TokenKind::OperatorOrPunctuator) {
        PreprocessingOpOrPunc next =
            preprocessing_op_or_punc_primary(tokens[t + 1].op_or_punc);
        if (next == PreprocessingOpOrPunc::Equal ||
            next == PreprocessingOpOrPunc::Comma ||
            next == PreprocessingOpOrPunc::Greater)
            return true;
    }
    if (t + 1 >= defining_members_end ||
        tokens[t + 1].kind != TokenKind::OperatorOrPunctuator)
        return false;
    PreprocessingOpOrPunc op =
        preprocessing_op_or_punc_primary(tokens[t + 1].op_or_punc);
    return op == PreprocessingOpOrPunc::Less ||
           op == PreprocessingOpOrPunc::ColonColon;
}

/* the slot of name in member_name_counts (0 when made) */
uint32_t &SemanticAnalysis::member_name_count(uint32_t name)
{
    MemberNameCounts &m = member_name_counts;
    if (2 * (m.used + 1) > m.names.size()) {
        OwnedArray<uint32_t> old_names, old_counts;
        for (size_t i = 0; i < m.names.size(); i++) {
            old_names.append(m.names[i]);
            old_counts.append(m.counts[i]);
        }
        size_t grown = 64;
        if (!m.names.empty())
            grown = 2 * m.names.size();
        m.names.resize(grown);
        m.counts.resize(grown);
        for (size_t i = 0; i < grown; i++) {
            m.names[i] = UINT32_MAX;
            m.counts[i] = 0;
        }
        m.used = 0;
        for (size_t i = 0; i < old_names.size(); i++)
            if (old_names[i] != UINT32_MAX)
                member_name_count(old_names[i]) = old_counts[i];
    }
    size_t mask = m.names.size() - 1;
    size_t i = (name * 0x9E3779B1u) & mask;
    while (m.names[i] != name && m.names[i] != UINT32_MAX)
        i = (i + 1) & mask;
    if (m.names[i] == UINT32_MAX) {
        m.names[i] = name;
        m.used++;
    }
    return m.counts[i];
}

/* how many identifiers of the members being defined are name and no use
   of it (names_template_or_scope) */
uint32_t SemanticAnalysis::member_names_declaring(uint32_t name)
{
    MemberNameCounts &m = member_name_counts;
    if (m.first != defining_members_first || m.end != defining_members_end) {
        m.first = defining_members_first;
        m.end = defining_members_end;
        for (size_t i = 0; i < m.names.size(); i++) {
            m.names[i] = UINT32_MAX;
            m.counts[i] = 0;
        }
        m.used = 0;
        for (TokenIndex u = defining_members_first; u < defining_members_end;
             u++)
            if (tokens[u].kind == TokenKind::Identifier &&
                !names_template_or_scope(u))
                member_name_count(tokens.identifier(u))++;
    }
    return member_name_count(name);
}

bool SemanticAnalysis::noexcept_names_later_member(SyntaxRef n)
{
    TokenIndex first = n.first_token(), end = n.end_token();
    for (TokenIndex t = first; t < end; t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        /* after ::, the name is looked up in that scope, not in ours
           ([basic.lookup.qual]/1) */
        if (t > first &&
            tokens[t - 1].kind == TokenKind::OperatorOrPunctuator &&
            preprocessing_op_or_punc_primary(tokens[t - 1].op_or_punc) ==
                PreprocessingOpOrPunc::ColonColon)
            continue;
        uint32_t name = tokens.identifier(t);
        /* (one outside the noexcept-specifier itself) */
        uint32_t declaring = member_names_declaring(name);
        if (!declaring)
            continue;
        TokenIndex from = first, to = end;
        if (from < defining_members_first)
            from = defining_members_first;
        if (to > defining_members_end)
            to = defining_members_end;
        for (TokenIndex u = from; declaring && u < to; u++)
            if (tokens[u].kind == TokenKind::Identifier &&
                tokens.identifier(u) == name && !names_template_or_scope(u))
                declaring--;
        if (!declaring)
            continue;
        LookupResult found = lookup_unqualified(name, LookupFilter::Any);
        if (found.found_in.namespace_scope())
            return true;
        if (found.found_in != scope_of(defining_class))
            continue;
        /* a class scope binds the arguments of a specialization: those
           have no declaration among the members, and ([temp.local]/6) no
           member can redeclare a template parameter's name */
        if (!found.entity) {
            /* (a bound pack is unknown to lookup, [temp.variadic]) */
            bool pack = found.unknown && !found.ambiguous &&
                        !found.unknown_entity &&
                        !strcmp(found.unknown_because, "temp.variadic");
            if (pack || (!found.unknown && !found.ambiguous))
                continue;
            return true;
        }
        DeclarationIndex d = entity_table[found.entity].first_declaration;
        /* a type alias declared before: no later member of the name
           can overload it ([class.mem]/6 sees the same alias) */
        Entity::Kind kind = entity_table[found.entity].kind;
        /* ... nor can a data member declared before */
        if (d &&
            (kind == Entity::Kind::TypedefName ||
             kind == Entity::Kind::Variable) &&
            entity_table.declaration(d).node.first_token() < first)
            continue;
        if (d &&
            entity_table.declaration(d).node.first_token() >=
                defining_members_first &&
            entity_table.declaration(d).node.first_token() <
                defining_members_end)
            return true;
    }
    return false;
}

/*
 * [basic.scope.param]/1: a scope of its own, made current, where the
 * parameters of function_parameters are bound (a pack's elements as one
 * bound pack): what a declarator names after its
 * parameter-declaration-clause (a noexcept-specifier, a
 * trailing-return-type) finds them.
 */
void SemanticAnalysis::open_parameter_scope()
{
    open_parameter_scope(function_parameters, function_empty_pack);
}

bool SemanticAnalysis::names_earlier_parameter(
    SyntaxRef n, const OwnedArray<ParameterMeaning> &list)
{
    for (TokenIndex t = n.first_token(); t < n.end_token(); t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        uint32_t name = tokens.identifier(t);
        for (const ParameterMeaning &p : list) {
            if (p.pack_name == name ||
                (p.id && tokens.identifier(p.id) == name))
                return true;
        }
    }
    return false;
}

/* whether the noexcept-specifier n of a friend function defined in the class c
   names a parameter of type c, c&, c* or one of those with cv ([class.mem]/6:
   a complete-class context, which c's layout is needed for until its
   closing }) */
bool SemanticAnalysis::names_parameter_of_class(SyntaxRef n, sema::Class c)
{
    for (TokenIndex t = n.first_token(); t < n.end_token(); t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        uint32_t name = tokens.identifier(t);
        for (const ParameterMeaning &p : function_parameters) {
            if (!p.id || tokens.identifier(p.id) != name)
                continue;
            TypeIndex k = p.type.unqualified();
            while (type_table[k].kind == Type::Kind::LvalueReference ||
                   type_table[k].kind == Type::Kind::RvalueReference ||
                   type_table[k].kind == Type::Kind::Pointer)
                k = type_table[k].operand.unqualified();
            if (type_table[k].kind == Type::Kind::ClassType &&
                type_table[k].entity == c)
                return true;
        }
    }
    return false;
}

void SemanticAnalysis::open_parameter_scope(
    const OwnedArray<ParameterMeaning> &list, uint32_t empty_pack)
{
    /* (a member function's declarator, the class being defined: the
       class's names and its template's parameters are found past it) */
    /* (a member class of a class template specialization is defined in the
       specialization's scope: its members' declarators begin there too) */
    if (defining_class && (current_scope.namespace_scope() ||
                           current_scope == scope_of(defining_class).parent()))
        current_scope = scope_of(defining_class);
    sema::Scope scope = open_scope({}, true);
    OwnedArray<sema::Declared> pack;
    uint32_t pack_name = 0;
    for (const ParameterMeaning &parameter : list) {
        uint32_t name = parameter.pack_name;
        if (!name && parameter.id)
            name = tokens.identifier(parameter.id);
        if (!name)
            continue;
        const sema::VariableDeclaration e = new_variable(name, scope);
        e.declare_type(parameter.type);
        e.declare_automatic();
        if (parameter.pack_name) {
            pack.append(e);
            pack_name = parameter.pack_name;
        } else if (!entity_table.find(scope, name)) {
            entity_table.bind(scope, name, e);
        }
    }
    if (!pack_name && empty_pack)
        make_bound_pack(scope, empty_pack, {});
    if (pack_name && !entity_table.find(scope, pack_name))
        make_bound_pack(scope, pack_name, {pack.data(), pack.size()});
}

/*
 * [basic.scope.param]/1: "A function parameter (including one appearing in
 * a lambda-declarator) or function-local predefined variable
 * ([dcl.fct.def]) introduces a name in a function parameter scope", whose
 * potential scope ends at the end of the function declarator when it is
 * not a definition's: the noexcept-specifier n names the parameters of
 * function_parameters, analysed in a scope of their own.
 */
AnalysisResult SemanticAnalysis::parameter_scope_noexcept(SyntaxRef n,
                                                          bool member,
                                                          bool &non_throwing,
                                                          bool &value_dependent)
{
    value_dependent = false;
    /* [class.mem]/6: a member function template's noexcept-specifier,
       is analysed per specialization (taken as value-dependent), whose class is
       complete by then ([temp.inst]/4) */
    if (member && n.size() == 4 && in_member_template_declarator == 1) {
        non_throwing = false;
        value_dependent = true;
        return AnalysisResult::WellFormed;
    }
    if (member && in_member_template_declarator == 2)
        member = false;
    if (n.size() != 4)
        return noexcept_specifier(n, member, non_throwing);
    ScopedValue outer(current_scope);
    /* a member's noexcept-specifier in a class defined outside its class
       template, whose current scope binds that definition's template
       parameters: the class's members are found */
    bool inside = false;
    for (sema::Scope k = current_scope; !k.is_global() && !inside;
         k = entity_table[k].enclosing)
        inside = k == scope_of(defining_class);
    if (member && defining_class && !inside &&
        !entity_table[scope_of(defining_class)].details().size)
        current_scope = scope_of(defining_class);
    open_parameter_scope();
    /* [expr.prim.this]/2: this "between the optional cv-qualifier-seq and
       the end of the function-definition", so also in a member's
       noexcept-specifier */
    ScopedValue<QualifiedType> self(declarator_this, declarator_this);
    ScopedValue<Optional<sema::Class>> around(function_state.this_class,
                                              function_state.this_class);
    Optional<sema::Class> member_of = {};
    if (member && !function_state.active && !function_explicit_object)
        member_of = declarator_member_class(current_declaration, {});
    if (member_of) {
        function_state.this_class = member_of;
        declarator_this = QualifiedType::make(
            type_table.pointer_to(QualifiedType::make(
                member_of.value().entity().type.unqualified(),
                function_cv & (cv_const | cv_volatile))),
            cv_none);
    }
    AnalysisResult r = AnalysisResult::WellFormed;
    bool friend_of_class =
        friend_declarator && defining_class &&
        !entity_table[scope_of(defining_class)].details().size &&
        !names_dependent_entity(n.first_token(), n.end_token()) &&
        names_parameter_of_class(n, defining_class.value());
    bool awaits_argument = false;
    if (member && defining_class &&
        entity_table[scope_of(defining_class)].instantiation.number() != 0) {
        const InstantiationRecord &x =
            instantiations[entity_table[scope_of(defining_class)]
                               .instantiation];
        for (uint32_t i = 0; i < x.argument_count; i++) {
            const TemplateArgument &argument =
                template_arguments[x.first_argument + i];
            if (argument.kind == TemplateArgument::KindT::Type &&
                awaits_definition(argument.type)) {
                awaits_argument = true;
                break;
            }
            if (argument.kind == TemplateArgument::KindT::Pack) {
                for (uint32_t j = 0; j < argument.count; j++) {
                    const TemplateArgument &elem =
                        pack_arguments[argument.value + j];
                    if (elem.kind == TemplateArgument::KindT::Type &&
                        awaits_definition(elem.type)) {
                        awaits_argument = true;
                        break;
                    }
                }
                if (awaits_argument)
                    break;
            }
        }
    }
    /* a specification that names nothing (noexcept(true)) needs no argument
       type, so it is not left unknown for one that is incomplete */
    if (awaits_argument) {
        bool names_something = false;
        for (TokenIndex t = n.first_token(); t < n.end_token(); t++)
            if (tokens[t].kind == TokenKind::Identifier)
                names_something = true;
        awaits_argument = names_something;
    }
    if (friend_of_class ||
        (member && !names_dependent_entity(n.first_token(), n.end_token()) &&
         (awaits_argument || noexcept_needs_complete_class(n) ||
          noexcept_names_later_member(n)))) {
        /* [class.mem]/6: the noexcept-specifier is a complete-class context
           and it names the class being defined (libc++'s
           noexcept(__is_nothrow_swappable_v<__tuple_leaf>)): analysed at
           the class's closing } (member_noexcept_specifiers), which gives
           the function its type; until then the specification is unknown */
        non_throwing = false;
        deferred_noexcept = n;
        deferred_first_parameter = pending_noexcept_parameters.size();
        deferred_parameter_count = function_parameters.size();
        for (const ParameterMeaning &p : function_parameters)
            pending_noexcept_parameters.append(p);
    } else if (names_dependent_entity(n.first_token(), n.end_token()))
    /* [temp.dep.constexpr]: value-dependent in the template's own
           declaration; each specialization's declaration is analysed with
           the arguments, and the template's own type says potentially
           throwing */
    {
        non_throwing = false;
        value_dependent = true;
    } else
        r = noexcept_specifier(n, member, non_throwing);
    return r;
}

/*
 * [except.spec]/1: the value of the dynamic-exception-specification n, whose
 * analysed types are types: throw ( ... ) allows every exception (the
 * ellipsis is a token of n's own), throw ( ) none, and otherwise the set of
 * the types, kept in exception_types sorted, each type once, so that two
 * specifications naming the same set ([except.spec]/4's "compatible") have
 * equal lists.
 */
ExceptionSpecification
SemanticAnalysis::dynamic_exception_value(SyntaxRef n,
                                          OwnedArray<uint32_t> &types)
{
    ExceptionSpecification value;
    value.written = true;
    value.allows = ExceptionSpecification::Allowance::None;
    /* throw ( ... ), Microsoft's: the ... right after the ( (one after a
       type-id is its pack expansion, [temp.variadic]/5) */
    bool after_parenthesis = false;
    for (auto c : n.elements()) {
        if (after_parenthesis && c.is(PreprocessingOpOrPunc::Ellipsis))
            value.allows = ExceptionSpecification::Allowance::All;
        after_parenthesis = c.is(PreprocessingOpOrPunc::LeftParenthesis);
    }
    if (value.allows == ExceptionSpecification::Allowance::None &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus17)
        value.unexpected_on_violation = true;
    if (value.allows == ExceptionSpecification::Allowance::All || types.empty())
        return value;
    uint32_t *list = types.data();
    size_t count = types.size();
    for (size_t i = 1; i < count; i++)
        for (size_t j = i; j > 0 && list[j - 1] > list[j]; j--) {
            uint32_t moved = list[j];
            list[j] = list[j - 1];
            list[j - 1] = moved;
        }
    value.allows = ExceptionSpecification::Allowance::Types;
    value.first_type = exception_types.size();
    size_t distinct = 0;
    for (size_t i = 0; i < count; i++)
        if (i == 0 || list[i] != list[i - 1]) {
            exception_types.append(list[i]);
            distinct++;
        }
    if (distinct > UINT16_MAX) {
        /* (more types than a specification records: not compared) */
        value.allows = ExceptionSpecification::Allowance::Unknown;
        return value;
    }
    value.type_count = static_cast<uint16_t>(distinct);
    return value;
}

TypeIndex
SemanticAnalysis::exception_type(const ExceptionSpecification &allowed,
                                 uint32_t i) const
{
    return type_index_in(exception_types[allowed.first_type + i]);
}

/*
 * [except.spec]/1: a function declared without an exception-specification
 * has its implicit one: /8 a destructor's and /12 a deallocation function's
 * are non-throwing (implicitly_non_throwing, which sees the declarator-id),
 * as is a function whose type says so (a typedef-name's noexcept function
 * type, [except.spec]/2) or [ext:gnu_attributes] one declared nothrow
 * (clang's: compatible with noexcept); /13 any other potentially-throwing.
 */
ExceptionSpecification
SemanticAnalysis::resolved_exceptions(ExceptionSpecification exceptions,
                                      QualifiedType type,
                                      GnuFlags gnu_flags) const
{
    if (exceptions.allows != ExceptionSpecification::Allowance::Implicit)
        return exceptions;
    const struct Type &f = type_table[type.unqualified()];
    exceptions.allows = ExceptionSpecification::Allowance::All;
    if ((f.kind == Type::Kind::Function && f.non_throwing) ||
        gnu_flags.has(GnuFlag::Nothrow))
        exceptions.allows = ExceptionSpecification::Allowance::None;
    return exceptions;
}

/* (a reference to T and cv T handled as T, as a handler matches them,
   [except.handle]/3) */
static QualifiedType exception_type_core(const Types &types, QualifiedType t)
{
    if (types[t.unqualified()].kind == Type::Kind::LvalueReference)
        t = types[t.unqualified()].operand;
    return QualifiedType::make(t.unqualified(), cv_none);
}

/* [except.spec]/5 of C++14: "a type T is allowed by an
   exception-specification if a handler of type T would match
   ([except.handle]) an exception of type ...": here T allowed when the
   list names T, a public unambiguous base class of T, or a pointer type
   T converts to by a qualification or derived-to-base conversion */
int SemanticAnalysis::exception_type_allowed(TypeIndex t,
                                             ExceptionSpecification list)
{
    QualifiedType x =
        exception_type_core(type_table, QualifiedType::make(t, cv_none));
    const struct Type &xt = type_table[x.unqualified()];
    if (xt.kind == Type::Kind::TemplateParameter ||
        xt.kind == Type::Kind::Dependent)
        return -1;
    int result = 0;
    for (uint32_t i = 0; i < list.type_count; i++) {
        QualifiedType u = exception_type_core(
            type_table, QualifiedType::make(exception_type(list, i), cv_none));
        if (u.unqualified() == x.unqualified())
            return 1;
        const struct Type &ut = type_table[u.unqualified()];
        if (ut.kind == Type::Kind::TemplateParameter ||
            ut.kind == Type::Kind::Dependent)
            result = -1;
        /* [except.handle]/3: std::nullptr_t matches a pointer or pointer to
           member handler; [conv.qual] of a pointer to member */
        bool member = ut.kind == Type::Kind::PointerToMember;
        if ((member || ut.kind == Type::Kind::Pointer) &&
            fundamental_of(x) == FundamentalType::StdNullptrT)
            return 1;
        if (member && xt.kind == Type::Kind::PointerToMember &&
            qualification_convertible(x, u))
            return 1;
        Optional<sema::Class> derived;
        Optional<sema::Class> base;
        if (ut.kind == Type::Kind::ClassType &&
            xt.kind == Type::Kind::ClassType) {
            derived = class_of(xt.entity);
            base = class_of(ut.entity);
        } else if (ut.kind == Type::Kind::Pointer &&
                   xt.kind == Type::Kind::Pointer) {
            /* [conv.qual], at every level */
            if (qualification_convertible(x, u))
                return 1;
            QualifiedType up = ut.operand;
            QualifiedType xp = xt.operand;
            /* [conv.qual]: the handler's pointee as qualified at least */
            if (xp.cv().without(up.cv()))
                continue;
            if (up.unqualified() == xp.unqualified())
                return 1;
            const struct Type &upt = type_table[up.unqualified()];
            const struct Type &xpt = type_table[xp.unqualified()];
            /* [conv.ptr]/2: to cv void* */
            if (upt.kind == Type::Kind::Fundamental &&
                upt.fundamental == FundamentalType::Void &&
                xpt.kind != Type::Kind::Function)
                return 1;
            if (upt.kind == Type::Kind::ClassType &&
                xpt.kind == Type::Kind::ClassType) {
                derived = class_of(xpt.entity);
                base = class_of(upt.entity);
            }
        }
        if (!derived || !base || derived == base)
            continue;
        if (!derived->defined())
            return -1;
        if (!derived_from(*derived, *base))
            continue;
        /* (through a virtual base: not judged) */
        sema::Class from = *derived, to = *base;
        if (!single_nonvirtual_path(from, to)) {
            OwnedArray<sema::Field> any;
            if (!nonvirtual_path(from, to, any))
                result = -1;
            continue;
        }
        OwnedArray<sema::Field> steps;
        if (!nonvirtual_path(from, to, steps)) {
            result = -1;
            continue;
        }
        bool public_ = true;
        for (sema::Field step : steps)
            if (entity_table[step].access != Access::Public)
                public_ = false;
        if (public_)
            return 1;
    }
    return result;
}

/* [except.spec]/5 of C++14 (removed by P0012R1 with the specification in
   the type): "a similar restriction applies to assignment to and
   initialization of pointers to functions, pointers to member functions,
   and references to functions: the target entity shall allow at least the
   exceptions allowed by the source value"; the source here is a function
   named, perhaps through & ([impl.clang] "target exception specification
   is not superset of source") */
AnalysisResult SemanticAnalysis::pointer_exceptions_superset(
    SyntaxRef at, ExceptionSpecification target, SemanticIndex node)
{
    if (!target.written || !tokens.files.behavior.exceptions ||
        tokens.files.behavior.has(
            LanguageFeature::ExceptionSpecificationInType))
        return AnalysisResult::WellFormed;
    Optional<sema::Declared> f = {};
    while (node && !f) {
        const SemanticNode &s = semantics[node];
        switch (s.kind) {
        case SemanticNode::Kind::Conversion:
        case SemanticNode::Kind::Address:
            node = s.children()[0];
            continue;
        case SemanticNode::Kind::Entity:
        case SemanticNode::Kind::MemberPointer:
            f = s.declared_or_none_a();
            continue;
        default:
            node = {};
        }
    }
    if (!f || f.value().entity().kind != Entity::Kind::Function)
        return AnalysisResult::WellFormed;
    int no_laxer = exceptions_no_laxer(f.value().entity().exceptions, target);
    if (no_laxer == 0)
        return ill_formed(at,
                          "target exception specification is not superset "
                          "of source",
                          "except.spec");
    if (no_laxer < 0)
        return not_supported_because(
            at, "except.spec",
            "a pointer to function whose source's exception specification "
            "is not known");
    return AnalysisResult::WellFormed;
}

int SemanticAnalysis::exceptions_no_laxer(ExceptionSpecification f,
                                          ExceptionSpecification overridden)
{
    using A = ExceptionSpecification::Allowance;
    if (overridden.allows == A::All || f.allows == A::None)
        return 1;
    if (overridden.allows == A::Unknown || f.allows == A::Unknown ||
        overridden.allows == A::Implicit || f.allows == A::Implicit)
        return -1;
    if (f.allows == A::All)
        return 0;
    if (f.allows != A::Types)
        return -1;
    int result = 1;
    for (uint32_t i = 0; i < f.type_count; i++) {
        int allowed = 0;
        if (overridden.allows == A::Types)
            allowed = exception_type_allowed(exception_type(f, i), overridden);
        if (allowed == 0)
            return 0;
        if (allowed < 0)
            result = -1;
    }
    return result;
}

/* [except.spec]/4's "compatible": both allow every exception, both none, or
   both the same set of types */
bool SemanticAnalysis::same_exceptions(ExceptionSpecification a,
                                       ExceptionSpecification b) const
{
    if (a.allows != b.allows)
        return false;
    if (a.allows != ExceptionSpecification::Allowance::Types)
        return true;
    if (a.type_count != b.type_count)
        return false;
    for (uint32_t i = 0; i < a.type_count; i++)
        if (exception_types[a.first_type + i] !=
            exception_types[b.first_type + i])
            return false;
    return true;
}

} // namespace cplusplus
