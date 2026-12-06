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

void semantic_analysis::block_defaults_open(entity_index f)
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
    entity_table.set(entity_table[f], &entity_details::first_default, 0u);
    entity_table.set(entity_table[f], &entity_details::default_arguments, 0u);
    entity_table[f].unknown_defaults = false;
}

void semantic_analysis::block_defaults_restore(entity_index scope)
{
    while (!block_default_saves.empty() &&
           block_default_saves[block_default_saves.size() - 1].scope == scope) {
        const BlockDefaultSave b =
            block_default_saves[block_default_saves.size() - 1];
        block_default_saves.resize(block_default_saves.size() - 1);
        entity_table.set(entity_table[b.function],
                         &entity_details::first_default, b.first);
        entity_table.set(entity_table[b.function],
                         &entity_details::default_arguments, b.count);
        entity_table[b.function].unknown_defaults = b.unknown;
    }
}

analysis_result semantic_analysis::default_arguments(SyntaxRef n,
                                                     entity_index f,
                                                     entity::Kind kind,
                                                     bool specialization)
{
    bool in_block = kind == entity::Kind::function && f && !specialization &&
                    !analysing_member_defaults && at_block_scope() &&
                    current_scope == block_defaults_scope &&
                    is_namespace(entity_table[f].enclosing);
    if (in_block)
        block_defaults_open(f);
    else if (kind == entity::Kind::function && f && !specialization &&
             entity_table[f].enclosing != current_scope)
        /* /4: a declaration in another scope has its own set */
        entity_table[f].unknown_defaults = true;
    bool any = false;
    for (const parameter_meaning &p : function_parameters)
        if (p.default_argument)
            any = true;
    if (!any)
        return analysis_result::well_formed;
    /* a default argument added after a using-declaration named the
       function (so by a redeclaration): the standard's using-declaration
       sees it, clang's does not [impl.clang] */
    if (kind == entity::Kind::function && f && !specialization &&
        entity_table[f].named_by_using)
        return not_supported_because(
            n, "namespace.udecl",
            "a default argument added after a using-declaration of the "
            "function");
    /* [temp.spec]/6: a default argument is checked */
    flag_set checked(explicit_declaration_names, false);
    /* [temp.inst]/4: a function template specialization a default
       argument names is not "referenced in a context that requires a
       function definition to exist" until the argument is used in a
       call (clang's choice: the rule is [temp.inst]/11's "required") */
    struct unevaluated_scope {
        unsigned &depth;
        ~unevaluated_scope()
        {
            depth--;
        }
    } in_default = {++unevaluated};
    /* /3: "A default argument shall be specified only in the
       parameter-declaration-clause of a function declaration or
       lambda-declarator or in a template-parameter" */
    if (kind != entity::Kind::function || !f)
        return ill_formed(n,
                          "a default argument shall be specified only in the "
                          "parameter-declaration-clause of a function "
                          "declaration",
                          "dcl.fct.default");
    /* (a copy of the entity: analysing an argument, a lambda-expression's
       for one, makes entities, which moves the table) */
    const entity x = entity_table[f];
    bool member = analysing_member_defaults &&
                  entity_table[x.enclosing].kind == entity::Kind::class_type;
    /* ([temp.inst]/12: a specialization's are its template's, in the
       instantiation's scope wherever the call that names it is) */
    if (x.unknown_defaults ||
        (!specialization && ((!is_namespace(x.enclosing) && !member) ||
                             (at_block_scope() && !member && !in_block) ||
                             (function_state.active && !in_block))))
        return not_supported_because(
            n, "dcl.fct.default",
            "a default argument on this kind of function declaration");
    const struct type &function = type_table[x.type.unqualified()];
    size_t count = function.parameter_count;
    if (function_parameters.size() != count)
        return not_supported_because(
            n, "dcl.fct.default",
            "parameters that do not match the function type's count");
    /* the default arguments the function has so far, and this
       declaration's */
    owned_array<uint32_t> nodes;
    nodes.resize(count);
    for (size_t i = 0; i < count; i++) {
        nodes[i] = 0;
        if (x.details().first_default)
            nodes[i] = default_argument_nodes[x.details().first_default + i];
    }
    for (size_t i = 0; i < count; i++) {
        const parameter_meaning &p = function_parameters[i];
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
        token_index first = clause.first_token();
        token_index end = clause.end_token();
        if (p.default_argument.is_token()) {
            first = p.default_argument.token();
            end = first + 1;
        }
        /* /8: "The keyword this shall not be used in a default argument of
           a member function" */
        for (token_index t = first; t < end && member; t++)
            if (tokens[t].kind == token_kind::keyword &&
                this->syntax_parser.keyword_of(tokens[t]) ==
                    standard_keyword::this_)
                return ill_formed(p.declaration,
                                  "the keyword this shall not be used in a "
                                  "default argument of a member function",
                                  "dcl.fct.default");
        /* /9: "A non-static member shall not appear in a default argument
           unless it appears as the id-expression of a class member access
           expression or unless it is used to form a pointer to member":
           a name that may be one is not analysed, except in an unevaluated
           operand ([expr.prim.id]/3: sizeof(m) is no use of the member) */
        auto unevaluated_operand = [&](token_index k) {
            if (tokens[k].kind != token_kind::keyword)
                return false;
            standard_keyword kw = this->syntax_parser.keyword_of(tokens[k]);
            return kw == standard_keyword::sizeof_ ||
                   kw == standard_keyword::alignof_ ||
                   kw == standard_keyword::decltype_ ||
                   kw == standard_keyword::noexcept_;
        };
        /* [basic.lookup.qual]/1: the lookup of a name followed by ::
           considers only namespaces, types and templates whose
           specializations are types, so it names no non-static member and
           no parameter (base::T beside a member function base) */
        auto before_scope_operator = [&](token_index k) {
            return k + 1 < end &&
                   is_operator(tokens[k + 1],
                               preprocessing_op_or_punc::COLON_COLON);
        };
        /* (a lambda-expression may declare names of its own: the scan
           below is not made for one) */
        bool declares_names = false;
        for (token_index t = first; t < end; t++)
            if (is_operator(tokens[t], preprocessing_op_or_punc::LEFT_BRACKET))
                declares_names = true;
        /* the names a lambda-declarator's parameter-declaration-clause
           declares: the identifiers of the parenthesized group after a
           lambda-introducer's ] */
        auto lambda_parameter_name = [&](uint32_t name) {
            for (token_index k = first; k + 1 < end; k++) {
                if (!is_operator(tokens[k],
                                 preprocessing_op_or_punc::RIGHT_BRACKET) ||
                    !is_operator(tokens[k + 1],
                                 preprocessing_op_or_punc::LEFT_PARENTHESIS))
                    continue;
                int level = 0;
                for (token_index j = k + 1; j < end; j++) {
                    if (is_operator(tokens[j],
                                    preprocessing_op_or_punc::LEFT_PARENTHESIS))
                        level++;
                    else if (is_operator(
                                 tokens[j],
                                 preprocessing_op_or_punc::RIGHT_PARENTHESIS)) {
                        if (--level == 0)
                            break;
                    } else if (tokens[j].kind == token_kind::identifier &&
                               tokens.identifier(j) == name && j + 1 < end &&
                               (is_operator(tokens[j + 1],
                                            preprocessing_op_or_punc::COMMA) ||
                                is_operator(tokens[j + 1],
                                            preprocessing_op_or_punc::
                                                RIGHT_PARENTHESIS)))
                        return true;
                }
            }
            return false;
        };
        int depth = 0;
        int unevaluated_depth = -1;
        for (token_index t = first; t < end; t++) {
            if (is_operator(tokens[t],
                            preprocessing_op_or_punc::LEFT_PARENTHESIS)) {
                if (unevaluated_depth < 0 && t > first &&
                    unevaluated_operand(t - 1))
                    unevaluated_depth = depth;
                depth++;
                continue;
            }
            if (is_operator(tokens[t],
                            preprocessing_op_or_punc::RIGHT_PARENTHESIS)) {
                depth--;
                if (depth == unevaluated_depth)
                    unevaluated_depth = -1;
                continue;
            }
            if (tokens[t].kind != token_kind::identifier ||
                before_scope_operator(t))
                continue;
            if (t > first &&
                (is_operator(tokens[t - 1],
                             preprocessing_op_or_punc::COLON_COLON) ||
                 is_operator(tokens[t - 1], preprocessing_op_or_punc::DOT) ||
                 is_operator(tokens[t - 1], preprocessing_op_or_punc::ARROW)))
                continue;
            /* /9: "Parameters of a function declared before a default
               argument are in scope and can hide namespace and class member
               names": "A parameter shall not appear as a
               potentially-evaluated expression in a default argument"
               (the scope of a parameter's name begins after its
               declarator) */
            for (size_t q = 0; q <= i; q++) {
                const parameter_meaning &prior = function_parameters[q];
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
                if (unevaluated_depth >= 0)
                    break;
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
                lookup_result local = lookup_unqualified(tokens.identifier(t),
                                                         lookup_filter::any);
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
            lookup_result found = lookup_qualified(
                x.enclosing, tokens.identifier(t), lookup_filter::any);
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
        qualified_type type =
            type_table.parameters(entity_table[f].type.unqualified())[i];
        initialized_value value;
        /* [ext:clang_source_location] the call's place is the value of a
           builtin that names it */
        uint32_t site_nodes = call_site_nodes;
        struct call_site_scope {
            unsigned &depth;
            ~call_site_scope()
            {
                depth--;
            }
        } at_call = {++call_site_depth};
        scoped_value<entity_index> entities_from(
            default_argument_entities_from,
            static_cast<entity_index>(entity_table.size() & 0xffffffffu));
        scoped_value<uint32_t> position(
            default_argument_from_end,
            static_cast<uint32_t>(
                type_table[entity_table[f].type.unqualified()].parameter_count -
                i));
        scoped_value<unsigned> recording(default_argument_unevaluated,
                                         unevaluated);
        scoped_value<unsigned> recording_substitution(
            default_argument_substituting, substituting);
        size_t needs_before = default_argument_needed.size();
        analysis_result r = with_value(default_argument_function, f, [&] {
            /* (a function declarator analysed meanwhile, in a partial
               specialization the conversion matches, makes the parameters
               its own: the last declarator to finish is the function's) */
            owned_array<parameter_meaning> declared;
            for (const parameter_meaning &parameter : function_parameters)
                declared.append(parameter);
            analysis_result initialized = initialize_from(
                p.declaration, p.default_argument, type, InitForm::copy, value);
            function_parameters.clear();
            for (const parameter_meaning &parameter : declared)
                function_parameters.append(parameter);
            return initialized;
        });
        if (r != analysis_result::well_formed)
            return r;
        /* an argument that made no node (__builtin_source_location(), whose
           object is not made yet) is not a default argument a call may
           use: unknown, not absent ([over.match.viable]/2) */
        if (!value.node) {
            entity_table[f].unknown_defaults = true;
            return analysis_result::well_formed;
        }
        nodes[i] = wrap_call_site(value.node, first, site_nodes);
        if (default_argument_needed.size() != needs_before) {
            default_argument_need_range needs;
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
        default_argument_nodes.append(0);
    entity_table.set(entity_table[f], &entity_details::first_default,
                     static_cast<uint32_t>(default_argument_nodes.size()));
    for (size_t i = 0; i < count; i++)
        default_argument_nodes.append(nodes[i]);
    entity_table.set(entity_table[f], &entity_details::default_arguments,
                     trailing);
    for (const InheritedDefaults &later : inherited_defaults)
        if (later.base == f) {
            entity_table.set(entity_table[later.inherited],
                             &entity_details::first_default,
                             entity_table[f].details().first_default);
            entity_table.set(entity_table[later.inherited],
                             &entity_details::default_arguments, trailing);
        }
    return analysis_result::well_formed;
}

analysis_result semantic_analysis::member_default_arguments(entity_index c)
{
    /* [temp.spec]/6: a default argument is checked */
    flag_set checked(explicit_declaration_names, false);
    analysis_result result = analysis_result::well_formed;
    owned_array<pending_default_arguments> kept;
    /* [class.mem]/6: "A complete-class context of a nested class is also a
       complete-class context of any enclosing class": the default
       arguments of a class nested in a class being defined wait for the
       enclosing class's closing } */
    if (defining_class && defining_class != c &&
        entity_table[defining_class].kind == entity::Kind::class_type &&
        entity_table[c].enclosing == defining_class)
        return analysis_result::well_formed;
    for (const pending_default_arguments &p : pending_defaults) {
        entity_index owner = entity_table[p.function].enclosing;
        while (owner != c && owner &&
               entity_table[owner].kind == entity::Kind::class_type &&
               entity_table[owner].enclosing)
            owner = entity_table[owner].enclosing;
        if (owner != c) {
            kept.append(p);
            continue;
        }
        owner = entity_table[p.function].enclosing;
        function_parameters.clear();
        for (uint32_t i = 0; i < p.count; i++)
            function_parameters.append(member_default_parameters[p.first + i]);
        scoped_value in_owner(current_scope, owner);
        analysing_member_defaults = true;
        analysis_result r;
        if (entity_table[owner].instantiation) {
            /* [temp.inst]/3: a default argument of a member of an implicit
               instantiation is instantiated only when a call uses it, and
               one that is ill-formed for these arguments is no error of the
               class: analysed quietly, and one that fails is left unknown
               (a call that needs it is not supported) */
            size_t unsupported_before = unsupported.size();
            {
                diagnostics_suppressed hush(diagnostics);
                r = default_arguments(p.declaration, p.function,
                                      entity::Kind::function);
            }
            if (r != analysis_result::well_formed) {
                unsupported.resize(unsupported_before);
                if (r == analysis_result::ill_formed)
                    entity_table[p.function].defaults_ill_formed = true;
                r = analysis_result::well_formed;
                uint32_t written_from = 0;
                while (written_from < p.count &&
                       !function_parameters[written_from].default_argument)
                    written_from++;
                entity_table.set(entity_table[p.function],
                                 &entity_details::unknown_defaults_from,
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
                                     &entity_details::first_default, 0u);
                    entity_table.set(entity_table[p.function],
                                     &entity_details::default_arguments, 0u);
                    analysis_result again = analysis_result::well_formed;
                    size_t retry_before = unsupported.size();
                    {
                        diagnostics_suppressed hush(diagnostics);
                        again = default_arguments(p.declaration, p.function,
                                                  entity::Kind::function);
                    }
                    unsupported.resize(retry_before);
                    if (again == analysis_result::well_formed) {
                        entity_table.set(
                            entity_table[p.function],
                            &entity_details::unknown_defaults_through, cut);
                        break;
                    }
                }
                entity_table[p.function].unknown_defaults = true;
            }
        } else {
            r = default_arguments(p.declaration, p.function,
                                  entity::Kind::function);
            if (r != analysis_result::well_formed)
                entity_table[p.function].unknown_defaults = true;
        }
        analysing_member_defaults = false;
        result = worse(result, r);
    }
    pending_defaults.clear();
    for (const pending_default_arguments &p : kept)
        pending_defaults.append(p);
    if (pending_defaults.empty())
        member_default_parameters.clear();
    function_parameters.clear();
    return result;
}

void semantic_analysis::defer_default_arguments(
    entity_index f, SyntaxRef declaration,
    const owned_array<parameter_meaning> &list)
{
    pending_default_arguments p;
    p.function = f;
    p.declaration = declaration;
    p.first = static_cast<uint32_t>(member_default_parameters.size());
    p.count = static_cast<uint32_t>(list.size());
    for (const parameter_meaning &q : list)
        member_default_parameters.append(q);
    pending_defaults.append(p);
}

/* a default argument's tokens "= literal" or "= - literal" up to the ","
   or ")" that ends the parameter-declaration ([dcl.fct]/3), around the
   token its initialization is reported at: what the mangler writes of a
   default argument T{} uses ([abi:expressions], clang mangles the argument
   as written) */
semantic_analysis::WrittenDefaultLiteral
semantic_analysis::default_argument_literal(entity_index f, uint32_t i) const
{
    WrittenDefaultLiteral w;
    uint32_t first = entity_table[f].details().first_default;
    if (!first)
        return w;
    uint32_t node = default_argument_nodes[first + i];
    if (!node)
        return w;
    uint32_t at = semantics[node].at.index();
    auto punctuator = [&](uint32_t t, preprocessing_op_or_punc op) {
        return tokens[token_index(t)].kind ==
                   token_kind::operator_or_punctuator &&
               preprocessing_op_or_punc_primary(
                   tokens[token_index(t)].op_or_punc) == op;
    };
    auto ends = [&](uint32_t t) {
        return punctuator(t, preprocessing_op_or_punc::COMMA) ||
               punctuator(t, preprocessing_op_or_punc::RIGHT_PARENTHESIS);
    };
    auto plain_literal = [&](uint32_t t) {
        literal_kind k = tokens[token_index(t)].literal;
        return k == literal_kind::integer_literal ||
               k == literal_kind::character_literal ||
               k == literal_kind::boolean_literal ||
               k == literal_kind::pointer_literal;
    };
    for (uint32_t start = at; start + 1 >= at && start >= 1; start--) {
        if (!punctuator(start - 1, preprocessing_op_or_punc::EQUAL))
            continue;
        bool negated = punctuator(start, preprocessing_op_or_punc::MINUS);
        uint32_t literal = start;
        if (negated)
            literal = start + 1;
        if (!plain_literal(literal) || !ends(literal + 1) || at > literal)
            continue;
        const token &k = tokens[token_index(literal)];
        w.literal = k.literal;
        w.type = k.type;
        w.value = tokens.files.value_of(k).value;
        w.negated = negated;
        return w;
    }
    return w;
}

} // namespace cplusplus
