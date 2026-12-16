/*
 * default-argument.cpp: [dcl.fct.default] Default arguments.
 *
 * [dcl.fct.default]/1: "If an initializer-clause is specified in a
 * parameter-declaration this initializer-clause is used as a default
 * argument.  [Note 1: Default arguments will be used in calls where
 * trailing arguments are missing ([expr.call]).]"  /5: "The default
 * argument has the same semantic constraints as the initializer in a
 * declaration of a variable of the parameter type, using the
 * copy-initialization semantics ([dcl.init]).  The names in the default
 * argument are bound, and the semantic constraints are checked, at the
 * point where the default argument appears."  /9: "A default argument is
 * evaluated each time the function is called with no argument for the
 * corresponding parameter."
 *
 * So each is analysed once, where it appears, and its initialization is
 * the argument of every call that omits it (postfix-expression.cpp's call).
 * The default arguments of a function of namespace scope are analysed; a
 * member function's are a complete-class context ([class.mem]/6), analysed
 * when its class is complete (member_default_arguments); a block-scope
 * declaration's are its scope's alone (/4): not analysed.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

void SemanticAnalysis::block_defaults_open(EntityIndex f)
{
    for (const BlockDefaultSave &b : block_default_saves)
        if (b.scope == current_scope && b.function == f)
            return;
    BlockDefaultSave b;
    b.scope = current_scope;
    b.function = f;
    b.first = entity_table[f].details().first_default;
    b.count = entity_table[f].details().default_arguments;
    b.unknown = entity_table[f].unknown_defaults;
    block_default_saves.append(b);
    entity_table.set(entity_table[f], &EntityDetails::first_default, 0u);
    entity_table.set(entity_table[f], &EntityDetails::default_arguments, 0u);
    entity_table[f].unknown_defaults = false;
}

void SemanticAnalysis::block_defaults_restore(EntityIndex scope)
{
    while (!block_default_saves.empty() &&
           block_default_saves[block_default_saves.size() - 1].scope == scope) {
        const BlockDefaultSave b =
            block_default_saves[block_default_saves.size() - 1];
        block_default_saves.resize(block_default_saves.size() - 1);
        entity_table.set(entity_table[b.function],
                         &EntityDetails::first_default, b.first);
        entity_table.set(entity_table[b.function],
                         &EntityDetails::default_arguments, b.count);
        entity_table[b.function].unknown_defaults = b.unknown;
    }
}

AnalysisResult SemanticAnalysis::default_arguments(SyntaxRef n, EntityIndex f,
                                                   Entity::Kind kind,
                                                   bool specialization)
{
    bool in_block = kind == Entity::Kind::Function && f && !specialization &&
                    !analysing_member_defaults && at_block_scope() &&
                    current_scope == block_defaults_scope &&
                    is_namespace(entity_table[f].enclosing);
    if (in_block)
        block_defaults_open(f);
    /* /4: a declaration in another scope has its own set: its arguments
       analysed, the function's defaults then unknown */
    bool own_set = !in_block && kind == Entity::Kind::Function && f &&
                   !specialization &&
                   entity_table[f].enclosing != current_scope &&
                   is_namespace(current_scope) && !at_block_scope();
    /* (a redeclaration in that scope goes on with its set) */
    bool new_set = own_set;
    if (own_set) {
        size_t k = 0;
        while (k < default_argument_scopes.size() &&
               default_argument_scopes[k].function != f)
            k++;
        if (k == default_argument_scopes.size())
            default_argument_scopes.append(
                {.function = f, .scope = current_scope});
        else if (default_argument_scopes[k].scope == current_scope)
            new_set = false;
        else
            default_argument_scopes[k].scope = current_scope;
    }
    size_t earlier_defaults = 0;
    if (f && kind == Entity::Kind::Function)
        earlier_defaults = entity_table[f].details().default_arguments;
    if (!in_block && !own_set && kind == Entity::Kind::Function && f &&
        !specialization && !analysing_member_defaults &&
        entity_table[f].enclosing != current_scope)
        entity_table[f].unknown_defaults = true;
    bool any = false;
    for (const ParameterMeaning &p : function_parameters)
        if (p.default_argument)
            any = true;
    if (!any) {
        if (own_set)
            entity_table[f].unknown_defaults = true;
        return AnalysisResult::WellFormed;
    }
    /* [temp.spec]/6: a default argument is checked */
    FlagSet checked(explicit_declaration_names, false);
    /* [temp.inst]/4: a function template specialization a default
       argument names is not "referenced in a context that requires a
       function definition to exist" until the argument is used in a
       call (clang's choice: the rule is [temp.inst]/11's "required") */
    struct UnevaluatedScope {
        unsigned &depth;
        ~UnevaluatedScope()
        {
            depth--;
        }
    } in_default = {++unevaluated};
    /* /3: "A default argument shall be specified only in the
       parameter-declaration-clause of a function declaration or
       lambda-declarator or in a template-parameter" */
    if (kind != Entity::Kind::Function || !f)
        return ill_formed(n,
                          "a default argument shall be specified only in the "
                          "parameter-declaration-clause of a function "
                          "declaration",
                          "dcl.fct.default");
    /* (a copy of the entity: analysing an argument, a lambda-expression's
       for one, makes entities, which moves the table) */
    const Entity x = entity_table[f];
    bool member = false;
    if (analysing_member_defaults) {
        member = entity_table[x.enclosing].kind == Entity::Kind::ClassType;
        /* (or a friend's, which waits for the befriending class's }) */
        for (EntityIndex friend_function : friend_default_functions)
            if (friend_function == f)
                member = true;
    }
    /* ([temp.inst]/12: a specialization's are its template's, in the
       instantiation's scope wherever the call that names it is) */
    /* (another scope's set is analysed whatever calls are judged by) */
    if ((x.unknown_defaults && !own_set) ||
        (!specialization && ((!is_namespace(x.enclosing) && !member) ||
                             (at_block_scope() && !member && !in_block) ||
                             (function_state.active && !in_block))))
        return not_supported_because(
            n, "dcl.fct.default",
            "a default argument on this kind of function declaration");
    const struct Type &function = type_table[x.type.unqualified()];
    size_t count = function.parameter_count;
    if (function_parameters.size() != count)
        return not_supported_because(
            n, "dcl.fct.default",
            "parameters that do not match the function type's count");
    /* the default arguments the function has so far, and this
       declaration's */
    OwnedArray<SemanticIndex> nodes;
    nodes.resize(count);
    for (size_t i = 0; i < count; i++) {
        nodes[i] = {};
        /* (another scope's set starts empty) */
        if (x.details().first_default && !new_set)
            nodes[i] = default_argument_nodes[x.details().first_default + i];
    }
    for (size_t i = 0; i < count; i++) {
        const ParameterMeaning &p = function_parameters[i];
        if (!p.default_argument)
            continue;
        /* /4 (Note 2): "A default argument cannot be redefined by a later
           declaration (not even to the same value)" */
        if (nodes[i])
            return ill_formed(p.declaration,
                              "a default argument cannot be redefined by a "
                              "later declaration, not even to the same value",
                              "dcl.fct.default");
        /* /9: "Parameters of a function declared before a default argument
           are in scope and can hide namespace and class member names": not
           so here, so a default argument that may name one is not
           analysed */
        SyntaxRef clause = node_of(p.default_argument);
        TokenIndex first = clause.first_token();
        TokenIndex end = clause.end_token();
        if (p.default_argument.is_token()) {
            first = p.default_argument.token();
            end = first + 1;
        }
        /* /8: "The keyword this shall not be used in a default argument of
           a member function" */
        for (TokenIndex t = first; t < end && member; t++)
            if (tokens[t].kind == TokenKind::Keyword &&
                this->syntax_parser.keyword_of(tokens[t]) ==
                    StandardKeyword::This)
                return ill_formed(p.declaration,
                                  "the keyword this shall not be used in a "
                                  "default argument of a member function",
                                  "dcl.fct.default");
        /* /9: "A non-static member shall not appear in a default argument
           unless it appears as the id-expression of a class member access
           expression or unless it is used to form a pointer to member":
           a name that may be one is not analysed, except in an unevaluated
           operand ([expr.prim.id]/3: sizeof(m) is no use of the member) */
        auto unevaluated_operand = [&](TokenIndex k) {
            if (tokens[k].kind != TokenKind::Keyword)
                return false;
            StandardKeyword kw = this->syntax_parser.keyword_of(tokens[k]);
            return kw == StandardKeyword::Sizeof ||
                   kw == StandardKeyword::Alignof ||
                   kw == StandardKeyword::Decltype ||
                   kw == StandardKeyword::Noexcept;
        };
        /* [basic.lookup.qual]/1: the lookup of a name followed by ::
           considers only namespaces, types and templates whose
           specializations are types, so it names no non-static member and
           no parameter (base::T beside a member function base) */
        auto before_scope_operator = [&](TokenIndex k) {
            return k + 1 < end &&
                   is_operator(tokens[k + 1],
                               PreprocessingOpOrPunc::ColonColon);
        };
        /* (a lambda-expression may declare names of its own: the scan
           below is not made for one) */
        /* [expr.prim.lambda.capture]/3 example g4: [=]{ return 0; } in a
           default argument is OK, a capture-default whose body names
           nothing captures nothing */
        auto lambda_body_names_something = [&](TokenIndex from) {
            int depth = 0;
            for (TokenIndex k = from; k < end; k++) {
                if (is_operator(tokens[k], PreprocessingOpOrPunc::LeftBrace))
                    depth++;
                else if (is_operator(tokens[k],
                                     PreprocessingOpOrPunc::RightBrace)) {
                    if (--depth <= 0)
                        return false;
                } else if (depth > 0 && tokens[k].kind == TokenKind::Identifier)
                    return true;
            }
            return false;
        };
        bool declares_names = false;
        int braces = 0;
        for (TokenIndex t = first; t < end; t++) {
            if (is_operator(tokens[t], PreprocessingOpOrPunc::LeftBrace))
                braces++;
            else if (is_operator(tokens[t], PreprocessingOpOrPunc::RightBrace))
                braces--;
            if (!is_operator(tokens[t], PreprocessingOpOrPunc::LeftBracket))
                continue;
            declares_names = true;
            /* [expr.prim.lambda.capture]/3: a lambda-introducer [=] or
               [&] (no subscript's operand) outside any lambda's body: its
               innermost enclosing scope is the parameter scope, no block
               scope, so it has no capture-default */
            if (braces == 0 && t + 2 < end &&
                (is_operator(tokens[t + 1], PreprocessingOpOrPunc::Equal) ||
                 is_operator(tokens[t + 1],
                             PreprocessingOpOrPunc::Ampersand)) &&
                (is_operator(tokens[t + 2],
                             PreprocessingOpOrPunc::RightBracket) ||
                 is_operator(tokens[t + 2], PreprocessingOpOrPunc::Comma)) &&
                lambda_body_names_something(t + 2))
                return ill_formed_at_token(
                    t + 1,
                    "a lambda-expression shall not have a capture-default "
                    "unless its innermost enclosing scope is a block scope",
                    "expr.prim.lambda.capture");
        }
        /* the names a lambda-declarator's parameter-declaration-clause
           declares: the identifiers of the parenthesized group after a
           lambda-introducer's ] */
        auto lambda_parameter_name = [&](uint32_t name) {
            for (TokenIndex k = first; k + 1 < end; k++) {
                if (!is_operator(tokens[k],
                                 PreprocessingOpOrPunc::RightBracket) ||
                    !is_operator(tokens[k + 1],
                                 PreprocessingOpOrPunc::LeftParenthesis))
                    continue;
                int level = 0;
                for (TokenIndex j = k + 1; j < end; j++) {
                    if (is_operator(tokens[j],
                                    PreprocessingOpOrPunc::LeftParenthesis))
                        level++;
                    else if (is_operator(
                                 tokens[j],
                                 PreprocessingOpOrPunc::RightParenthesis)) {
                        if (--level == 0)
                            break;
                    } else if (tokens[j].kind == TokenKind::Identifier &&
                               tokens.identifier(j) == name && j + 1 < end &&
                               (is_operator(tokens[j + 1],
                                            PreprocessingOpOrPunc::Comma) ||
                                is_operator(
                                    tokens[j + 1],
                                    PreprocessingOpOrPunc::RightParenthesis)))
                        return true;
                }
            }
            return false;
        };
        int depth = 0;
        int unevaluated_depth = -1;
        bool names_parameter = false;
        for (TokenIndex t = first; t < end; t++) {
            /* a local class in a lambda's body: its member-specification
               declares names of its own, and what it uses is analysed
               with the lambda ([class.local]/1: no non-static member of an
               enclosing class is usable there) */
            if (declares_names && tokens[t].kind == TokenKind::Keyword &&
                (syntax_parser.keyword_of(tokens[t]) ==
                     StandardKeyword::Struct ||
                 syntax_parser.keyword_of(tokens[t]) ==
                     StandardKeyword::Class ||
                 syntax_parser.keyword_of(tokens[t]) ==
                     StandardKeyword::Union)) {
                TokenIndex body = t + 1;
                if (body < end && tokens[body].kind == TokenKind::Identifier)
                    body++;
                if (body < end &&
                    is_operator(tokens[body],
                                PreprocessingOpOrPunc::LeftBrace)) {
                    int level = 0;
                    for (t = body; t < end; t++) {
                        if (is_operator(tokens[t],
                                        PreprocessingOpOrPunc::LeftBrace))
                            level++;
                        else if (is_operator(
                                     tokens[t],
                                     PreprocessingOpOrPunc::RightBrace) &&
                                 --level == 0)
                            break;
                    }
                    continue;
                }
            }
            if (is_operator(tokens[t],
                            PreprocessingOpOrPunc::LeftParenthesis)) {
                if (unevaluated_depth < 0 && t > first &&
                    unevaluated_operand(t - 1))
                    unevaluated_depth = depth;
                depth++;
                continue;
            }
            if (is_operator(tokens[t],
                            PreprocessingOpOrPunc::RightParenthesis)) {
                depth--;
                if (depth == unevaluated_depth)
                    unevaluated_depth = -1;
                continue;
            }
            if (tokens[t].kind != TokenKind::Identifier ||
                before_scope_operator(t))
                continue;
            if (t > first &&
                (is_operator(tokens[t - 1],
                             PreprocessingOpOrPunc::ColonColon) ||
                 is_operator(tokens[t - 1], PreprocessingOpOrPunc::Dot) ||
                 is_operator(tokens[t - 1], PreprocessingOpOrPunc::Arrow)))
                continue;
            /* /9: "Parameters of a function declared before a default
               argument are in scope and can hide namespace and class member
               names": "A parameter shall not appear as a
               potentially-evaluated expression in a default argument"
               (the scope of a parameter's name begins after its
               declarator) */
            for (size_t q = 0; q <= i; q++) {
                const ParameterMeaning &prior = function_parameters[q];
                if (!prior.id ||
                    tokens.identifier(t) != tokens.identifier(prior.id))
                    continue;
                /* [expr.prim.lambda.closure]: a lambda's own parameter of
                   the same name hides the function's in its body (LLVM's
                   MachineCFGPrinter: [](raw_string_ostream &OS, const
                   MachineBasicBlock &Node) beside a parameter Node) */
                if (declares_names &&
                    lambda_parameter_name(tokens.identifier(t)))
                    break;
                if (declares_names)
                    return not_supported_because(
                        p.declaration, "dcl.fct.default",
                        "a default argument naming a parameter");
                if (unevaluated_depth >= 0) {
                    names_parameter = true;
                    break;
                }
                return ill_formed_at_token(t,
                                           "a parameter shall not appear as "
                                           "a potentially-evaluated "
                                           "expression in a default argument",
                                           "dcl.fct.default");
            }
            if (unevaluated_depth >= 0)
                continue;
            if (in_block) {
                /* /9 (a block-scope declaration in a member function:
                   this is used by the name of a non-static member) */
                LookupResult local =
                    lookup_unqualified(tokens.identifier(t), LookupFilter::Any);
                if (local.entity && !local.ambiguous && !local.unknown &&
                    entity_table[local.entity].nonstatic_member)
                    return ill_formed_at_token(
                        t,
                        "a non-static member shall not appear in a default "
                        "argument",
                        "dcl.fct.default");
                continue;
            }
            if (!member)
                continue;
            /* (the class: a friend's is not its enclosing scope) */
            LookupResult found = lookup_qualified(
                current_scope, tokens.identifier(t), LookupFilter::Any);
            if (found.unknown || found.ambiguous)
                return not_supported_because(
                    p.declaration, "dcl.fct.default",
                    "a default argument naming a non-static or unknown class "
                    "member");
            if (found.entity && entity_table[found.entity].nonstatic_member) {
                if (declares_names)
                    return not_supported_because(
                        p.declaration, "dcl.fct.default",
                        "a default argument naming a non-static or unknown "
                        "class member");
                return ill_formed_at_token(
                    t,
                    "a non-static member shall not appear in a default "
                    "argument unless it is the id-expression of a class "
                    "member access or forms a pointer to member",
                    "dcl.fct.default");
            }
        }
        /* /9: "Parameters of a function declared before a default argument
           are in scope": named in an unevaluated operand (CWG2082) */
        ScopedValue outer_scope(current_scope);
        if (names_parameter) {
            EntityIndex scope = open_scope({}, true);
            for (size_t q = 0; q < i; q++) {
                const ParameterMeaning &prior = function_parameters[q];
                if (!prior.id || prior.pack_name)
                    continue;
                uint32_t name = tokens.identifier(prior.id);
                EntityIndex e =
                    make_automatic_variable(scope, name, prior.type);
                entity_table.bind(scope, name, e);
            }
        }
        QualifiedType type =
            type_table.parameters(entity_table[f].type.unqualified())[i];
        InitializedValue value;
        /* [ext:clang_source_location] the call's place is the value of a
           builtin that names it */
        uint32_t site_nodes = call_site_nodes;
        struct CallSiteScope {
            unsigned &depth;
            ~CallSiteScope()
            {
                depth--;
            }
        } at_call = {++call_site_depth};
        ScopedValue<EntityIndex> entities_from(
            default_argument_entities_from,
            static_cast<EntityIndex>(entity_table.size() & 0xffffffffu));
        ScopedValue<uint32_t> position(
            default_argument_from_end,
            static_cast<uint32_t>(
                type_table[entity_table[f].type.unqualified()].parameter_count -
                i));
        ScopedValue<unsigned> recording(default_argument_unevaluated,
                                        unevaluated);
        ScopedValue<unsigned> recording_substitution(
            default_argument_substituting, substituting);
        size_t needs_before = default_argument_needed.size();
        AnalysisResult r = with_value(default_argument_function, f, [&] {
            /* (a function declarator analysed meanwhile, in a partial
               specialization the conversion matches, makes the parameters
               its own: the last declarator to finish is the function's) */
            OwnedArray<ParameterMeaning> declared;
            for (const ParameterMeaning &parameter : function_parameters)
                declared.append(parameter);
            AnalysisResult initialized = initialize_from(
                p.declaration, p.default_argument, type, InitForm::Copy, value);
            function_parameters.clear();
            for (const ParameterMeaning &parameter : declared)
                function_parameters.append(parameter);
            return initialized;
        });
        if (r != AnalysisResult::WellFormed)
            return r;
        /* an argument that made no node (__builtin_source_location(), whose
           object is not made yet) is not a default argument a call may
           use: unknown, not absent ([over.match.viable]/2) */
        if (!value.node) {
            entity_table[f].unknown_defaults = true;
            return AnalysisResult::WellFormed;
        }
        nodes[i] = wrap_call_site(value.node, first, site_nodes);
        if (default_argument_needed.size() != needs_before) {
            DefaultArgumentNeedRange needs;
            needs.node = nodes[i];
            needs.first = static_cast<uint32_t>(needs_before);
            needs.count = static_cast<uint32_t>(default_argument_needed.size() -
                                                needs_before);
            default_argument_need_ranges.append(needs);
        }
    }
    /* /4: "In a given function declaration, each parameter subsequent to a
       parameter with a default argument shall have a default argument
       supplied in this or a previous declaration, unless the parameter was
       expanded from a parameter pack": such a default argument is followed
       by parameters a call must give, and no call uses it */
    uint32_t trailing = 0;
    for (size_t i = 0; i < count; i++) {
        if (nodes[i]) {
            trailing++;
            continue;
        }
        if (trailing && function_parameters[i].pack_name) {
            trailing = 0;
            continue;
        }
        if (trailing)
            return ill_formed(function_parameters[i].declaration,
                              "each parameter subsequent to a parameter with "
                              "a default argument shall have a default "
                              "argument supplied in this or a previous "
                              "declaration",
                              "dcl.fct.default");
    }
    if (default_argument_nodes.empty())
        default_argument_nodes.append({});
    /* (another namespace's set of the same constants: a call passes the
       same values whichever it sees) */
    bool same_constants = own_set && new_set && earlier_defaults == trailing &&
                          entity_table[f].details().first_default;
    for (size_t i = 0; same_constants && i < count; i++) {
        const SemanticIndex earlier =
            default_argument_nodes[entity_table[f].details().first_default + i];
        if (!earlier && !nodes[i])
            continue;
        same_constants =
            earlier && nodes[i] &&
            semantics[earlier].kind == SemanticNode::Kind::Constant &&
            semantics[nodes[i]].kind == SemanticNode::Kind::Constant &&
            semantics[earlier].type == semantics[nodes[i]].type &&
            semantics[earlier].value == semantics[nodes[i]].value;
    }
    entity_table.set(entity_table[f], &EntityDetails::first_default,
                     default_argument_nodes.size());
    for (size_t i = 0; i < count; i++)
        default_argument_nodes.append(nodes[i]);
    entity_table.set(entity_table[f], &EntityDetails::default_arguments,
                     trailing);
    for (const InheritedDefaults &later : inherited_defaults)
        if (later.base == f) {
            entity_table.set(entity_table[later.inherited],
                             &EntityDetails::first_default,
                             entity_table[f].details().first_default);
            entity_table.set(entity_table[later.inherited],
                             &EntityDetails::default_arguments, trailing);
        }
    /* [impl.clang] another scope's set with as many default arguments as
       the earlier declarations': a call takes the latest declaration's
       (CWG 1, open) */
    if (new_set && earlier_defaults != trailing)
        entity_table[f].unknown_defaults = true;
    /* two namespaces' sets (extern "C"): which one a call sees depends on
       its scope, which the entity's one set does not say: not judged */
    /* ... and a set extended after another namespace's was given */
    if (!in_block && earlier_defaults != trailing)
        for (const auto &given : default_argument_scopes)
            if (given.function == f)
                entity_table[f].unknown_defaults = true;
    if (own_set && new_set && earlier_defaults && !same_constants)
        entity_table[f].unknown_defaults = true;
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::member_default_arguments(EntityIndex c)
{
    /* [temp.spec]/6: a default argument is checked */
    FlagSet checked(explicit_declaration_names, false);
    AnalysisResult result = AnalysisResult::WellFormed;
    /* [class.mem]/6: "A complete-class context of a nested class is also a
       complete-class context of any enclosing class": the default
       arguments of a class nested in a class being defined wait for the
       enclosing class's closing } */
    if (defining_class && defining_class != c &&
        entity_table[defining_class].kind == Entity::Kind::ClassType &&
        entity_table[c].enclosing == defining_class)
        return AnalysisResult::WellFormed;
    /* (an argument's analysis may complete a specialization, which defers
       its own and drains them here again: the entries are copied, claimed
       ones skipped, and the outermost drain removes them) */
    OwnedArray<ParameterMeaning> entry_parameters;
    for (const ParameterMeaning &parameter : function_parameters)
        entry_parameters.append(parameter);
    ScopedValue<unsigned> draining(default_drains, default_drains + 1);
    ScopedValue<bool> of_members(analysing_member_defaults,
                                 analysing_member_defaults);
    /* (by position: the list grows while it is drained) */
    size_t next = 0;
    while (next < pending_defaults.size()) {
        const size_t entry = next++;
        const PendingDefaultArguments p = pending_defaults[entry];
        if (p.claimed)
            continue;
        EntityIndex declared_in = entity_table[p.function].enclosing;
        if (p.complete_class)
            declared_in = p.complete_class;
        EntityIndex owner = declared_in;
        while (owner != c && owner &&
               entity_table[owner].kind == Entity::Kind::ClassType &&
               entity_table[owner].enclosing)
            owner = entity_table[owner].enclosing;
        if (owner != c)
            continue;
        pending_defaults[entry].claimed = true;
        owner = declared_in;
        function_parameters.clear();
        for (const auto &default_parameter :
             member_default_parameters.run(p.first, p.count))
            function_parameters.append(default_parameter);
        ScopedValue in_owner(current_scope, owner);
        analysing_member_defaults = true;
        AnalysisResult r{};
        if (entity_table[owner].instantiation) {
            /* [temp.inst]/3: a default argument of a member of an implicit
               instantiation is instantiated only when a call uses it, and
               one that is ill-formed for these arguments is no error of the
               class: analysed quietly, and one that fails is left unknown
               (a call that needs it is not supported) */
            size_t unsupported_before = unsupported.size();
            {
                DiagnosticsSuppressed hush(diagnostics);
                r = default_arguments(p.declaration, p.function,
                                      Entity::Kind::Function);
            }
            if (r != AnalysisResult::WellFormed) {
                unsupported.resize(unsupported_before);
                if (r == AnalysisResult::IllFormed)
                    entity_table[p.function].defaults_ill_formed = true;
                r = AnalysisResult::WellFormed;
                uint32_t written_from = 0;
                while (written_from < p.count &&
                       !function_parameters[written_from].default_argument)
                    written_from++;
                entity_table.set(entity_table[p.function],
                                 &EntityDetails::unknown_defaults_from,
                                 written_from);
                /* the defaults of the last parameters alone, fewer each
                   time, until they are analysed: those before stay
                   unknown */
                for (uint32_t cut = 1; cut < p.count; cut++) {
                    if (!function_parameters[cut - 1].default_argument)
                        continue;
                    for (uint32_t i = 0; i < cut; i++)
                        function_parameters[i].default_argument =
                            SyntaxElement();
                    entity_table[p.function].unknown_defaults = false;
                    entity_table.set(entity_table[p.function],
                                     &EntityDetails::first_default, 0u);
                    entity_table.set(entity_table[p.function],
                                     &EntityDetails::default_arguments, 0u);
                    AnalysisResult again = AnalysisResult::WellFormed;
                    size_t retry_before = unsupported.size();
                    {
                        DiagnosticsSuppressed hush(diagnostics);
                        again = default_arguments(p.declaration, p.function,
                                                  Entity::Kind::Function);
                    }
                    unsupported.resize(retry_before);
                    if (again == AnalysisResult::WellFormed) {
                        entity_table.set(
                            entity_table[p.function],
                            &EntityDetails::unknown_defaults_through, cut);
                        break;
                    }
                }
                entity_table[p.function].unknown_defaults = true;
            }
        } else {
            r = default_arguments(p.declaration, p.function,
                                  Entity::Kind::Function);
            if (r != AnalysisResult::WellFormed)
                entity_table[p.function].unknown_defaults = true;
        }
        analysing_member_defaults = false;
        result = worse(result, r);
    }
    function_parameters.clear();
    if (default_drains > 1) {
        for (const ParameterMeaning &parameter : entry_parameters)
            function_parameters.append(parameter);
        return result;
    }
    OwnedArray<PendingDefaultArguments> kept;
    for (const PendingDefaultArguments &p : pending_defaults)
        if (!p.claimed)
            kept.append(p);
    pending_defaults.clear();
    for (const PendingDefaultArguments &p : kept)
        pending_defaults.append(p);
    if (pending_defaults.empty())
        member_default_parameters.clear();
    return result;
}

void SemanticAnalysis::defer_default_arguments(
    EntityIndex f, SyntaxRef declaration,
    const OwnedArray<ParameterMeaning> &list, EntityIndex complete_class)
{
    PendingDefaultArguments p;
    p.complete_class = complete_class;
    p.function = f;
    p.declaration = declaration;
    p.first = member_default_parameters.size();
    p.count = list.size();
    for (const ParameterMeaning &q : list)
        member_default_parameters.append(q);
    pending_defaults.append(p);
}

/* a default argument's tokens "= literal" or "= - literal" up to the ","
   or ")" that ends the parameter-declaration ([dcl.fct]/3), around the
   token its initialization is reported at: what the mangler writes of a
   default argument T{} uses ([abi:expressions], clang mangles the argument
   as written) */
SemanticAnalysis::WrittenDefaultLiteral
SemanticAnalysis::default_argument_literal(EntityIndex f, uint32_t i) const
{
    WrittenDefaultLiteral w;
    uint32_t first = entity_table[f].details().first_default;
    if (!first)
        return w;
    SemanticIndex node = default_argument_nodes[first + i];
    if (!node)
        return w;
    uint32_t at = semantics[node].at.index();
    auto punctuator = [&](uint32_t t, PreprocessingOpOrPunc op) {
        return tokens[TokenIndex(t)].kind == TokenKind::OperatorOrPunctuator &&
               preprocessing_op_or_punc_primary(
                   tokens[TokenIndex(t)].op_or_punc) == op;
    };
    auto ends = [&](uint32_t t) {
        return punctuator(t, PreprocessingOpOrPunc::Comma) ||
               punctuator(t, PreprocessingOpOrPunc::RightParenthesis);
    };
    auto plain_literal = [&](uint32_t t) {
        LiteralKind k = tokens[TokenIndex(t)].literal;
        return k == LiteralKind::IntegerLiteral ||
               k == LiteralKind::CharacterLiteral ||
               k == LiteralKind::BooleanLiteral ||
               k == LiteralKind::PointerLiteral;
    };
    for (uint32_t start = at; start + 1 >= at && start >= 1; start--) {
        if (!punctuator(start - 1, PreprocessingOpOrPunc::Equal))
            continue;
        bool negated = punctuator(start, PreprocessingOpOrPunc::Minus);
        uint32_t literal = start;
        if (negated)
            literal = start + 1;
        if (!plain_literal(literal) || !ends(literal + 1) || at > literal)
            continue;
        const Token &k = tokens[TokenIndex(literal)];
        w.literal = k.literal;
        w.type = k.type;
        w.value = tokens.files.value_of(k).value;
        w.negated = negated;
        return w;
    }
    return w;
}

/* the default arguments of e's overloads a using-declaration in the
   current scope introduces, naming them in from: those they have now, or
   those from's own using-declaration saw */
void SemanticAnalysis::record_using_defaults(EntityIndex e, EntityIndex from,
                                             uint32_t name)
{
    bool through = entity_table.bound_by_using(from, name);
    for (EntityIndex o : overloads_of(e)) {
        uint32_t seen = entity_table[o].details().default_arguments;
        if (through)
            for (const UsingDefaultsView &v : using_default_views)
                if (v.function == o && v.scope == from)
                    seen = v.seen;
        using_default_views.append(
            {.function = o, .scope = current_scope, .seen = seen});
    }
}

/* the scope in which an unqualified or namespace-qualified callee's name
   is bound by a using-declaration, if it is (0: the global namespace), and
   what its lookup found */
bool SemanticAnalysis::callee_using_scope_of(SyntaxElement callee,
                                             EntityIndex &scope,
                                             EntityIndex &found) const
{
    if (callee.is_token() && callee.is_identifier()) {
        uint32_t name = tokens.identifier(callee.token());
        LookupResult r = lookup_unqualified(name, LookupFilter::Any);
        if (!r.entity || r.unknown || r.ambiguous)
            return false;
        scope = r.found_in;
        found = r.entity;
        return entity_table.bound_by_using(r.found_in, name);
    }
    if (!callee.is(SyntaxKind::QualifiedId) || callee.size() != 2 ||
        !last_element(callee.elements()).is_identifier())
        return false;
    SyntaxElement qual = first_element(callee.elements());
    if (!qual.is(SyntaxKind::NestedNameSpecifier) || qual.size() != 2 ||
        !first_element(qual.elements()).is_identifier())
        return false;
    LookupResult space = lookup_unqualified(
        tokens.identifier(first_element(qual.elements()).token()),
        LookupFilter::Any);
    if (!space.entity || !is_namespace(space.entity))
        return false;
    uint32_t name = tokens.identifier(last_element(callee.elements()).token());
    LookupResult r = lookup_qualified(space.entity, name, LookupFilter::Any);
    if (!r.entity || r.unknown || r.ambiguous)
        return false;
    scope = space.entity;
    found = r.entity;
    return entity_table.bound_by_using(space.entity, name);
}

/* whether f is among the functions the callee's own lookup found */
static bool among_found(const Entities &table, EntityIndex found, EntityIndex f)
{
    EntityIndex o = found;
    while (o && o != f)
        o = table[o].details().next_overload;
    return o == f;
}

uint32_t SemanticAnalysis::visible_default_arguments(EntityIndex f) const
{
    if (callee_through_using && among_found(entity_table, callee_found, f))
        for (const UsingDefaultsView &v : using_default_views)
            if (v.function == f && v.scope == callee_using_scope)
                return v.seen;
    return entity_table[f].details().default_arguments;
}

/*
 * [basic.lookup.argdep]/4: a using-declaration in an associated namespace
 * names the function as declared at its point ([impl.clang]
 * record_using_defaults); where several declarations of one function are
 * found, clang's argument-dependent lookup keeps the most recent one
 * (ADLResult::insert), the one that saw the most default arguments.  The
 * function's own namespace, when associated, gives all it has.
 */
bool SemanticAnalysis::argument_dependent_defaults(
    SyntaxRef call, EntityIndex f, const OwnedArray<ExpressionMeaning> &early,
    size_t &defaults) const
{
    PostfixOperationCall syntax = call.postfix_operation().call();
    if (!syntax)
        return false;
    SyntaxElement callee = syntax.callee();
    if (!callee.is_token() || !callee.is_identifier())
        return false;
    LookupResult r = lookup_unqualified(tokens.identifier(callee.token()),
                                        LookupFilter::Any);
    if (r.entity || r.unknown)
        return false;
    OwnedArray<QualifiedType> types;
    for (const ExpressionMeaning &e : early)
        types.append(e.type);
    OwnedArray<EntityIndex> classes, spaces;
    if (!associated_namespaces(types, classes, spaces))
        return false;
    uint32_t most = 0;
    bool seen_any = false;
    for (EntityIndex space : spaces) {
        if (space == entity_table[f].enclosing) {
            defaults = entity_table[f].details().default_arguments;
            return true;
        }
        for (const UsingDefaultsView &v : using_default_views)
            if (v.function == f && v.scope == space) {
                seen_any = true;
                most = std::max(most, v.seen);
            }
    }
    if (!seen_any)
        return false;
    defaults = most;
    return true;
}

bool SemanticAnalysis::defaults_unknown_here(EntityIndex f) const
{
    if (entity_table[f].unknown_defaults)
        return true;
    if (callee_found && among_found(entity_table, callee_found, f))
        return false;
    if (!entity_table[f].details().default_arguments)
        return false;
    /* (a view that saw fewer than the function has now) */
    bool fewer = false;
    for (const UsingDefaultsView &v : using_default_views)
        if (v.function == f &&
            v.seen != entity_table[f].details().default_arguments)
            fewer = true;
    return fewer;
}

} // namespace cplusplus
