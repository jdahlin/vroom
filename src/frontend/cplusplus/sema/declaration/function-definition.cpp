/*
 * function-definition.cpp: [dcl.fct.def.general] Function definitions: the
 * function-body.  The function-definition itself is parsed with the
 * simple-declaration it shares its beginning with (simple-declaration.cpp).
 *
 *     function-body:
 *         ctor-initializer_opt compound-statement
 *         function-try-block
 *         = default ;
 *         = delete ;
 *
 * [basic.scope.param]/1: the parameters' potential scope goes on through
 * the compound-statement ("If the nearest enclosing function declarator is
 * not the declarator of a function definition, the potential scope ends at
 * the end of that function declarator"), the ctor-initializer's included
 * ([class.base.init]), and into a function-try-block's handlers.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "common/span.h"

namespace cplusplus
{
namespace
{

/*
 * [dcl.fct.def.general]/1: the function-body of a function definition
 * whose declarator analysis has given its entity (last_declared) and its
 * parameters (function_parameters).  [basic.scope.param]/1: the parameters
 * have function parameter scope, which ends at the end of the outermost
 * block; [basic.funscope]/1: "Labels have function scope and may be used
 * anywhere in the function in which they are declared."
 */

/* what a constexpr function's body encloses that the rules of its edition
   ask about: a return statement, and the first iteration statement, which
   C++11 does not allow (0: none) */
struct ConstexprBody {
    bool returns = false;
    TokenIndex not_in_cplusplus_11 = 0;
    /* [ext:gnu_labels_as_values] a computed goto (0: none) */
    TokenIndex computed_goto = 0;
    /* the declaration statements of automatic variables */
    OwnedArray<SemanticIndex> variables;
};

void walk_constexpr_body(const SemanticTree &tree, SemanticIndex n,
                         ConstexprBody &found)
{
    if (!n)
        return;
    const SemanticNode &x = tree[n];
    switch (x.kind) {
    case SemanticNode::Kind::Block:
    case SemanticNode::Kind::Declarations: {
        uint32_t first = 0, count = 0;
        if (x.kind == SemanticNode::Kind::Block) {
            auto block = x.as<SemanticNode::Kind::Block>();
            first = block.statements_first();
            count = block.statements_count();
        } else {
            auto list = x.as<SemanticNode::Kind::Declarations>();
            first = list.declarations_first();
            count = list.declarations_count();
        }
        NodeList items = tree.nodes(first);
        for (uint32_t i = 0; i < count; i++)
            walk_constexpr_body(tree, items[i], found);
        return;
    }
    case SemanticNode::Kind::ReturnStatement:
        found.returns = true;
        return;
    case SemanticNode::Kind::DeclarationStatement:
        found.variables.append(n);
        return;
    case SemanticNode::Kind::GotoStatement:
    case SemanticNode::Kind::IndirectGotoStatement:
        /* (a goto with op 1 was written as a computed one) */
        if (x.kind == SemanticNode::Kind::GotoStatement &&
            !x.as<SemanticNode::Kind::GotoStatement>().written_computed())
            break;
        if (!found.computed_goto)
            found.computed_goto = x.at;
        return;
    /* (clang allows the other statements as extensions, expression
       statements too; an evaluation that modifies an object is what C++11
       cannot run, its "never produces a constant expression") */
    case SemanticNode::Kind::WhileStatement:
    case SemanticNode::Kind::DoStatement:
    case SemanticNode::Kind::ForStatement:
        if (!found.not_in_cplusplus_11)
            found.not_in_cplusplus_11 = x.at;
        break;
    default:
        break;
    }
    switch (x.kind) {
    case SemanticNode::Kind::IfStatement: {
        auto chosen = x.as<SemanticNode::Kind::IfStatement>();
        walk_constexpr_body(tree, chosen.substatement(), found);
        walk_constexpr_body(tree, chosen.otherwise(), found);
        return;
    }
    case SemanticNode::Kind::WhileStatement:
        walk_constexpr_body(
            tree, x.as<SemanticNode::Kind::WhileStatement>().substatement(),
            found);
        return;
    case SemanticNode::Kind::SwitchStatement:
        walk_constexpr_body(
            tree, x.as<SemanticNode::Kind::SwitchStatement>().substatement(),
            found);
        return;
    case SemanticNode::Kind::DoStatement:
    case SemanticNode::Kind::CaseLabel:
    case SemanticNode::Kind::DefaultLabel:
    case SemanticNode::Kind::IdentifierLabel:
        walk_constexpr_body(tree, x.children()[0], found);
        return;
    case SemanticNode::Kind::ForStatement:
        walk_constexpr_body(
            tree, x.as<SemanticNode::Kind::ForStatement>().substatement(),
            found);
        return;
    default:
        return;
    }
}
} // namespace

/* [temp.inst]/4: an instantiated function nobody is known to use needs
   nothing yet: what its body needs waits for its own use (the caller
   restores needs_deferred_by) */
void SemanticAnalysis::defer_needs_of_instantiated_body(sema::Function f)
{
    /* (a body analysed while another's needs wait, an instantiation that
       body asked for: its needs are its own function's, which may be
       needed without the other, emitted_functions_needed) */
    bool defer = defer_next_body_needs || needs_deferred_by;
    defer_next_body_needs = false;
    if (!defer || !f.index())
        return;
    if (!entity_table[f].member_definition_needed && !entity_table[f].virtual_)
        needs_deferred_by = f;
    else
        needs_deferred_by = {};
}

/*
 * [ext:gnu_attributes] "target (string)" on a function: its features for this
 * function alone.  They are the strings of the pragmas in effect where the
 * definition starts ([ext:clang_pragma_attribute]), then those of the target
 * attributes before the body; the lowering gives them to the symbol.
 */
void SemanticAnalysis::record_target_features(SyntaxRef definition,
                                              sema::Function f, TokenIndex body)
{
    TokenIndex first = definition.first_token();
    uint32_t pragma = tokens.target_pragma_at(first);
    /* (an attribute is written after [[ or __attribute__: without either,
       which is most functions, no spelling is read) */
    bool attributes = false;
    for (TokenIndex i = first; i < body && !attributes; i++) {
        const Token &k = tokens[i];
        if (k.kind == TokenKind::OperatorOrPunctuator)
            attributes =
                k.op_or_punc == PreprocessingOpOrPunc::LeftBracket &&
                i + 1 < body &&
                tokens[i + 1].kind == TokenKind::OperatorOrPunctuator &&
                tokens[i + 1].op_or_punc == PreprocessingOpOrPunc::LeftBracket;
        else if (k.kind == TokenKind::Keyword)
            attributes = syntax_parser.extension_keyword_of(k) ==
                         ExtensionKeyword::Attribute;
    }
    if (!pragma && !attributes)
        return;
    OwnedBuffer features;
    if (pragma) {
        const char *s = tokens.files.target_strings.data() + pragma - 1;
        common::buffer_append(features.get(), s, strlen(s));
    }
    /* (a token compared without its spelling: an identifier by its
       number, the punctuators by kind) */
    uint32_t gnu = tokens.files.identifiers.intern("gnu", 3) + 1;
    uint32_t gnu_ = tokens.files.identifiers.intern("__gnu__", 7) + 1;
    uint32_t target = tokens.files.identifiers.intern("target", 6) + 1;
    uint32_t target_ = tokens.files.identifiers.intern("__target__", 10) + 1;
    auto word = [&](TokenIndex i, uint32_t a, uint32_t b) {
        if (tokens[i].kind != TokenKind::Identifier)
            return false;
        uint32_t id = tokens.identifier(i);
        return id == a || id == b;
    };
    auto punctuator = [&](TokenIndex i, PreprocessingOpOrPunc op) {
        return tokens[i].kind == TokenKind::OperatorOrPunctuator &&
               tokens[i].op_or_punc == op;
    };
    auto append_target = [&](TokenIndex i) {
        OwnedBuffer spelling;
        tokens.spelling(i, spelling.get());
        if (spelling.size() < 2 || spelling.data()[0] != '"')
            return;
        if (features.size())
            common::buffer_append(features.get(), ",", 1);
        common::buffer_append(features.get(), spelling.data() + 1,
                              spelling.size() - 2);
    };
    /* the parentheses open since an __attribute__ */
    int depth = 0;
    bool in_attribute = false;
    for (TokenIndex i = first; i < body; i++) {
        /* [[gnu::target("...")]] */
        if (!in_attribute && i + 4 < body && word(i, gnu, gnu_) &&
            punctuator(i + 1, PreprocessingOpOrPunc::ColonColon) &&
            word(i + 2, target, target_) &&
            punctuator(i + 3, PreprocessingOpOrPunc::LeftParenthesis)) {
            append_target(i + 4);
            continue;
        }
        if (!in_attribute) {
            in_attribute = syntax_parser.extension_keyword_of(tokens[i]) ==
                           ExtensionKeyword::Attribute;
            continue;
        }
        if (punctuator(i, PreprocessingOpOrPunc::LeftParenthesis)) {
            depth++;
        } else if (punctuator(i, PreprocessingOpOrPunc::RightParenthesis)) {
            depth--;
            if (!depth)
                in_attribute = false;
        } else if (depth == 2 && i + 2 < body && word(i, target, target_) &&
                   punctuator(i + 1, PreprocessingOpOrPunc::LeftParenthesis)) {
            append_target(i + 2);
        }
    }
    if (!features.size())
        return;
    common::buffer_append(features.get(), "", 1);
    entity_table.set(entity_table[f], &EntityDetails::target_features,
                     static_cast<uint32_t>(target_strings.size() + 1));
    common::buffer_append(target_strings.get(), features.data(),
                          features.size());
}

/* the function being defined, last_declared, holds the reason a refused
   body gives: a constant expression that calls it is refused for that */
AnalysisResult SemanticAnalysis::analyse_any_function_body(SyntaxRef definition,
                                                           FunctionBody body)
{
    return analyse_function_body(definition, body.any_compound_statement(),
                                 body.any_ctor_initializer(),
                                 body.try_handlers());
}

AnalysisResult SemanticAnalysis::analyse_function_body(SyntaxRef definition,
                                                       SyntaxElement compound,
                                                       SyntaxElement ctor_init,
                                                       SyntaxElement handlers)
{
    Optional<sema::Declared> f = last_declared;
    /* the body's own declarations (a local alias, a variable) are not the
       function: its definition's caller asks which function it defined */
    ScopedValue defined(last_declared);
    if (skip_unneeded_member_body) {
        skip_unneeded_member_body = false;
        if (f && !entity_table[f.value()].member_definition_needed &&
            !entity_table[f.value()].virtual_ &&
            explicitly_instantiated(f.value()) !=
                EntityDetails::InstantiationKind::Definition) {
            entity_table[f.value()].defined = false;
            skipped_member_body = as_function(f.value());
            return AnalysisResult::WellFormed;
        }
    }
    if (f)
        record_target_features(definition, function_of(f.value()),
                               first_token(compound));
    size_t before = unsupported.size();
    ScopedValue<Optional<sema::Function>> deferring(needs_deferred_by,
                                                    needs_deferred_by);
    defer_needs_of_instantiated_body(function_of(f.value()));
    AnalysisResult result =
        analyse_function_body_of(definition, compound, ctor_init, handlers);
    if (f) {
        AnalysisResult uses =
            resolve_not_odr_usable_uses(function_of(f.value()));
        if (result == AnalysisResult::WellFormed)
            result = uses;
    }
    if (result == AnalysisResult::IllFormed && f &&
        !entity_table[f.value()].immediate &&
        entity_table[f.value()].kind == Entity::Kind::Function &&
        !entity_table[f.value()].placeholder_return &&
        tokens.files.behavior.has(
            LanguageFeature::ConstexprWithoutConstantResult))
        entity_table[f.value()].constexpr_ = false;
    /* [impl.clang] an error in a function's body leaves the function
       declared (clang marks the body's statements invalid, not the
       function): the definition is judged ill-formed at its end, and its
       class and its later uses are analysed (recovered).  Not a lambda's
       (an expression's part) nor one whose return type the body deduces */
    if (result == AnalysisResult::IllFormed && analysing &&
        !instantiation_depth && f &&
        tree[definition].kind == SyntaxKind::FunctionDefinition &&
        !entity_table[f.value()].placeholder_return) {
        record_recovered_error();
        result = AnalysisResult::WellFormed;
    }
    if (result == AnalysisResult::Unsupported && unsupported.size() > before &&
        f && !entity_table[f.value()].details().held_because[0])
        entity_table.set(entity_table[f.value()], &EntityDetails::held_because,
                         unsupported[before].subclause);
    return result;
}

AnalysisResult SemanticAnalysis::analyse_function_body_of(
    SyntaxRef definition, SyntaxElement compound, SyntaxElement ctor_init,
    SyntaxElement handlers)
{
    sema::Declared f = last_declared.value();
    /* [class.mem]/6, [class.base.init]/2: a member's body names the class's
       members and bases, which a class whose definition was not analysed
       (its entity is none) does not have: the body's names would be
       reported as ill-formed uses (a mem-initializer-id, a private member)
       for what is only the class not analysed */
    if (entity_table[f].nonstatic_member &&
        entity_table[entity_table[f].enclosing].kind == Entity::Kind::None)
        return not_supported_because(
            definition, "class.mem",
            "the body of a member of a class whose definition was not "
            "analysed");
    QualifiedType returns = signature(f).result();
    function_state.active = true;
    function_state.returns = returns;
    function_state.returns_argument_dependent = argument_named;
    begin_return_deduction(returns);
    function_state.loops = 0;
    function_state.breakable = 0;
    function_state.labels.clear();
    function_state.local_labels.clear();
    function_state.jump_region = 0;
    function_state.jump_handler = 0;
    function_state.gotos.clear();
    function_state.indirect_gotos.clear();
    function_state.label_addresses.clear();
    function_state.initialized.clear();
    function_state.destroyed.clear();
    function_state.switches.clear();
    function_state.case_values.clear();
    function_state.coroutine = false;
    function_state.returned = false;
    function_state.variable_length = false;
    function_state.promise = {};
    function_state.handle = {};
    AnalysisResult result = AnalysisResult::WellFormed;
    collect_labels(compound);
    if (handlers)
        collect_labels(handlers);
    /* [stmt.label]/1: "Labels shall not be redeclared within a function." */
    for (size_t i = 0; i < function_state.labels.size(); i++)
        for (size_t k = 0; k < i; k++)
            if (function_state.labels[k].name ==
                    function_state.labels[i].name &&
                result != AnalysisResult::IllFormed)
                result = ill_formed_at_token(
                    function_state.labels[i].point.at,
                    "labels shall not be redeclared within a function",
                    "stmt.label");
    sema::Scope outer_scope = current_scope;
    /* [basic.lookup.unqual]/4: the body's names are looked up from the
       scope the definition is in (a C function's first declaration may be
       in another namespace, [dcl.link]/6) */
    if (entity_table[f].c_language_linkage && !instantiation_depth &&
        outer_scope != entity_table[f].enclosing &&
        outer_scope.namespace_scope()) {
        c_linkage_definition_scopes.append(f);
        c_linkage_definition_scopes.append(outer_scope);
    }
    /* (a definition instantiated while a constant expression of another
       declaration is evaluated leaves that declaration's claims placeable) */
    ScopedValue outer_claim_scope(claim_scope);
    ScopedValue outer_claim_place(claim_place);
    sema::Scope parameters = open_scope({}, true);
    /* the scope the parameters are declared in is the function's
       (entity::enclosing), and its blocks' local names are the function's
       ([abi:mangling-scope]) */
    entity_table[parameters].enclosing = scope_at(f);
    OwnedArray<uint32_t> parameter_entities;
    function_state.function = function_or_none(f);
    function_state.this_entity = {};
    if (entity_table[f].nonstatic_member) {
        /* [class.this]/1: "The type of this in a member function whose
           type has a cv-qualifier-seq cv and whose class is X is "pointer
           to cv X"."  An unnamed variable lowering makes the first
           parameter */
        const sema::Scope c = scope_at(entity_table[f].enclosing);
        QualifiedType object =
            QualifiedType::make(entity_table[c].type.unqualified(),
                                object_cv(entity_table[f].member_cv));
        /* ([ext:gnu_restrict] a __restrict member function's this is a
           restrict pointer, X *__restrict) */
        sema::Variable t = make_automatic_variable(
            parameters, 0,
            QualifiedType::make(type_table.pointer_to(object),
                                entity_table[f].member_cv & cv_restrict));
        entity_table[t].argument_bound =
            entity_table[c].kind == Entity::Kind::ClassType &&
            entity_table[c].instantiation;
        parameter_entities.append(t.index().index());
        function_state.this_entity = t;
    }
    /* [temp.variadic]/2: a function parameter pack's elements, whose
       name is the pack's */
    OwnedArray<sema::Declared> pack;
    uint32_t pack_name = 0;
    function_state.parameter_types.clear();
    for (const ParameterMeaning &parameter : function_parameters) {
        parameter_entities.append(0);
        function_state.parameter_types.append(parameter.type);
        if (parameter.pack_name) {
            /* (a second pack of the list: the first one's elements are
               bound under its own name) */
            if (pack_name && pack_name != parameter.pack_name &&
                !entity_table.find(parameters, pack_name)) {
                make_bound_pack(parameters, pack_name,
                                {pack.data(), pack.size()});
                pack.clear();
            }
            sema::Variable e = make_automatic_variable(
                parameters, parameter.pack_name, parameter.type);
            entity_table[e].argument_bound = true;
            entity_table.add_declaration(e, definition);
            parameter_entities.back() = e.index().index();
            pack.append(e);
            pack_name = parameter.pack_name;
            continue;
        }
        if (!parameter.id && !defaulted_comparison)
            continue;
        uint32_t name = 0;
        if (parameter.id)
            name = tokens.identifier(parameter.id);
        if (name && entity_table.find(parameters, name)) {
            /* [basic.def.odr]/1: each parameter of a function definition
               is a definition ([basic.def]/2) */
            result =
                worse(result, ill_formed_at_token(parameter.id,
                                                  "no translation unit shall "
                                                  "contain more than one "
                                                  "definition of any variable",
                                                  "basic.def.odr"));
            continue;
        }
        sema::Variable e =
            make_automatic_variable(parameters, name, parameter.type);
        entity_table[e].argument_bound =
            parameter.argument_dependent && argument_bound_type(parameter.type);
        entity_table.add_declaration(e, definition);
        /* (a defaulted comparison's unnamed parameters too: its body
           compares them, defaulted_equality) */
        if (name)
            entity_table.bind(parameters, name, e);
        parameter_entities.back() = e.index().index();
    }
    if (current_lambda()) /* [expr.prim.lambda.capture]/6 */
        result = worse(result, bind_init_captures(parameters));
    if (pack_name && !entity_table.find(parameters, pack_name))
        make_bound_pack(parameters, pack_name, {pack.data(), pack.size()});
    /* (a pack of no parameters beside one of some: sizeof...(us) of
       `Ts &&...ts, Us &&...us` with Us empty) */
    if (function_empty_pack &&
        !entity_table.find(parameters, function_empty_pack))
        make_bound_pack(parameters, function_empty_pack, {});
    /* [class.base.init]/2: "Lookup for an unqualified name in a
       mem-initializer-id ignores the constructor's function parameter
       scope" (the name is looked up in the class); the expressions are in
       the function parameter scope */
    current_scope = parameters;
    SemanticIndex members = {};
    /* [class.base.init]/9: a constructor without a ctor-initializer
       default-initializes its bases and members as well */
    if (ctor_init ||
        entity_table[f].special == Entity::SpecialMember::Constructor)
        result = worse(result, ctor_initializer(ctor_init, members));
    else if (entity_table[f].special == Entity::SpecialMember::Destructor &&
             !(compound.is(SyntaxKind::CompoundStatement) &&
               compound.size() == 2 &&
               destructor_vtable_store_unneeded(
                   entity_table[f].enclosing.to_class())))
        /* [class.cdtor]/4: in the destructor, a virtual call finds this
           class's final overriders: its virtual table pointer stored on
           entry ([abi:vtable-ctor]) */
        members = vtable_pointer_store(entity_table[f].enclosing.to_class(),
                                       first_token(compound));
    open_scope(declared_or_none(parameters), false);
    SemanticIndex block = {};
    if (defaulted_comparison)
        result = worse(result, defaulted_equality(first_token(compound),
                                                  parameter_entities, block));
    else if (!handlers)
        result = worse(result, block_items(compound, block));
    else {
        /* [except.pre]/2: "A goto, break, return, or continue statement can be used to transfer control
           out of a try block or handler" only: the compound-statement a region of its own, as a
           try-block's */
        jump_region_parents.append(function_state.jump_region);
        ScopedValue<uint32_t> region(function_state.jump_region,
                                     jump_region_parents.size());
        result = worse(result, block_items(compound, block));
    }
    /* [except.handle]/11: "The scope and lifetime of the parameters of a function or constructor extend
       into the handlers of a function-try-block" */
    SemanticIndex handled = {};
    if (handlers) {
        current_scope = parameters;
        ScopedValue<bool> in_handler(function_state.constructor_handler,
                                     entity_table[f].special ==
                                         Entity::SpecialMember::Constructor);
        result = worse(result, function_handlers(handlers, handled));
        /* C++11's [dcl.constexpr]/3 and /4 (until C++20): the function-body of a constexpr function or
           constructor shall not be a function-try-block; clang's extension */
        if (entity_table[f].constexpr_ &&
            tokens.files.behavior.edition < StandardEdition::Cplusplus20)
            result =
                worse(result, recoverable_extension_used(
                                  DiagnosticId::SemaConstexprFunctionTryBlock,
                                  first_token(handlers)));
    }
    result = finish_return_deduction(definition, result, returns);
    SemanticIndex destructions = {};
    if (entity_table[f].special == Entity::SpecialMember::Destructor) {
        /* [class.dtor]/16: "A destructor ... is potentially invoked" for
           each potentially constructed subobject ([class.dtor]/13): an
           inaccessible or deleted destructor makes the definition
           ill-formed ([class.access], [dcl.fct.def.delete]/2); clang
           reports it at the class */
        OwnedArray<sema::Class> subobjects;
        const sema::Class owner = entity_table[f].enclosing.to_class();
        if (!owner.is_union())
            subobject_classes(owner, subobjects, false);
        for (sema::Class sub : subobjects)
            if (entity_table[sub].kind == Entity::Kind::ClassType &&
                (destructor_deleted(sub) ||
                 subobject_destructor_inaccessible(owner, sub))) {
                result = worse(
                    result, ill_formed_at_token(
                                entity_table[owner].details().class_key,
                                "the destructor of a potentially constructed "
                                "subobject is potentially invoked by the "
                                "destructor and it is deleted or inaccessible",
                                "class.dtor"));
                break;
            }
        destructions = subobject_destructions(owner, first_token(compound));
        /* [class.dtor]/12: at the definition of a virtual destructor the
           deallocation function is determined as if for delete this in a
           non-virtual destructor of its class ([expr.delete]/10,
           [class.free]): an ambiguous lookup, none usual, or a deleted
           one makes the definition ill-formed (an implicit destructor's
           is the class's, virtual-function.cpp) */
        if (entity_table[f].virtual_ && !entity_table[f].deleted &&
            !owner.instantiated()) {
            Optional<sema::Declared> chosen;
            bool sized = false;
            Optional<sema::Declared> chosen_out = chosen;
            AnalysisResult dr = usual_deallocation(
                definition, owner,
                {Deallocation::ClassComplete, Deallocation::AtDefinition},
                chosen_out, sized);
            chosen = chosen_out;
            if (dr != AnalysisResult::WellFormed)
                result = worse(result, dr);
            else if (chosen && entity_table[chosen].deleted)
                result = worse(
                    result,
                    ill_formed(definition,
                               "a deleted function shall not be odr-used: "
                               "the deallocation function of a virtual "
                               "destructor",
                               "dcl.fct.def.delete"));
            else if (chosen && !accessible(chosen.value(), owner) &&
                     entity_table[chosen].enclosing != owner)
                result =
                    worse(result, not_supported_because(
                                      definition, "class.dtor",
                                      "a virtual destructor whose deallocation "
                                      "function may be inaccessible"));
        }
    }
    /* [dcl.fct.def.coroutine]/5: a coroutine's parameter copies and the
       promise's constructor arguments name every parameter, an unnamed
       one too */
    if (entity_table[f].coroutine && result == AnalysisResult::WellFormed) {
        TypeIndex ft = entity_table[f].type.unqualified();
        size_t declared = type_table[ft].parameter_count;
        size_t implicit = parameter_entities.size() - declared;
        for (size_t i = 0; i < declared; i++)
            if (!parameter_entities[implicit + i]) {
                /* (a copy: the table may move) */
                QualifiedType t = type_table.parameters(ft)[i];
                EntityIndex e = make_automatic_variable(parameters, 0, t);
                parameter_entities[implicit + i] = e.index();
            }
    }
    if (entity_table[f].coroutine && result == AnalysisResult::WellFormed)
        result = worse(result, coroutine_parts(definition, f,
                                               {parameter_entities.data(),
                                                parameter_entities.size()}));
    /* the function's semantic tree: its outermost block and parameters */
    SemanticIndex body =
        statement_node(SemanticNode::Kind::FunctionBody, first_token(compound),
                       block, members, destructions, handled);
    if (!parameter_entities.empty()) {
        semantics.set_list(body,
                           {&parameter_entities[0], parameter_entities.size()});
    }
    entity_table[f].definition = body;
    /* [dcl.fct.def.general]/2: "The type of a parameter or the return
       type for a function definition shall not be a (possibly
       cv-qualified) class type that is incomplete": a specialization
       passed or returned by value is instantiated, even when the body
       never uses it, since the calling convention needs its layout (after
       the body: an instantiation replaces the analysis's state of this
       definition) */
    {
        TypeIndex ft = entity_table[f].type.unqualified();
        OwnedArray<QualifiedType> by_value;
        by_value.append(returns);
        CheckedSpan<const QualifiedType> declared = type_table.parameters(ft);
        for (uint32_t i = 0; i < type_table[ft].parameter_count; i++)
            by_value.append(declared[i]);
        for (QualifiedType t : by_value)
            if (type_table[t.unqualified()].kind == Type::Kind::ClassType)
                require_complete(t);
        /* [impl.clang] the parameters the function destroys (an unnamed
           one too), now that their classes are complete */
        for (uint32_t i = 0; i < type_table[ft].parameter_count; i++) {
            /* (a copy: the instantiations above may move the table) */
            QualifiedType t = type_table.parameters(ft)[i];
            if (!depends_on_template_parameter(t) && destroyed_by_callee(t))
                require_destructor_definition(t);
        }
    }
    /* a body analysed in part has a tree the evaluator cannot run */
    if (result != AnalysisResult::WellFormed) {
        body = semantics.with(body, [&](SemanticNode &changed) {
            changed.evaluation = Constness::NotConstant;
        });
        entity_table[f].definition = body;
    }
    /* [dcl.constexpr]/7: "If the instantiated template specialization of
       a constexpr function template ... would fail to satisfy the
       requirements for a constexpr function, that specialization is still
       a constexpr function, even though a call to such a function cannot
       appear in a constant expression."  (n4861: "constexpr function
       template or member function of a class template": a member of a
       class template's specialization, a class of it too) */
    bool specialization = entity_table[f].instantiation != 0;
    /* a member function of a class template's specialization is
       instantiated with it ([temp.inst]/3): [impl.clang] clang does not check /6's
       "no argument values" on it either */
    bool instantiated_member = false;
    for (sema::Scope c = declaring_scope(f); c.class_scope(); c = c.parent())
        if (entity_table[c].instantiation)
            instantiated_member = true;
    if (instantiated_member)
        specialization = true;
    if (result == AnalysisResult::WellFormed && entity_table[f].constexpr_ &&
        specialization) {
        const ImplementationDefinedBehavior &b = tokens.files.behavior;
        bool literal = true;
        if (!b.has(LanguageFeature::ConstexprWithoutConstantResult)) {
            if (literal_type(returns) == Constness::NotConstant)
                literal = false;
            TypeIndex ft = entity_table[f].type.unqualified();
            CheckedSpan<const QualifiedType> parameters3 =
                type_table.parameters(ft);
            for (uint32_t i = 0; i < type_table[ft].parameter_count; i++)
                if (literal_type(parameters3[i]) == Constness::NotConstant)
                    literal = false;
        }
        if (!literal) {
            body = semantics.with(body, [&](SemanticNode &changed) {
                changed.evaluation = Constness::NotConstant;
            });
            entity_table[f].definition = body;
        }
    }
    if (result == AnalysisResult::WellFormed && entity_table[f].constexpr_ &&
        !specialization &&
        entity_table[f].special == Entity::SpecialMember::None) {
        const ImplementationDefinedBehavior &b = tokens.files.behavior;
        ConstexprBody found;
        walk_constexpr_body(semantics, block, found);
        bool returns_void = fundamental_of(returns) == FundamentalType::Void;
        /* clang: "statement not allowed in constexpr function" for GNU's
           computed goto in every edition (a goto is allowed from C++23) */
        if (found.computed_goto)
            result =
                worse(result, ill_formed_at_token(
                                  found.computed_goto,
                                  "the body of a constexpr function shall not "
                                  "contain a computed goto statement",
                                  "ext.gnu"));
        /* C++11's [dcl.constexpr]/3: the function-body "shall be ... a
           compound-statement that contains only" null statements,
           static_assert-declarations, typedefs, using-declarations and
           -directives "and exactly one return statement", the return type
           a literal type (void is not one there); clang allows the
           other statements as extensions */
        if (!b.has(LanguageFeature::RelaxedConstexpr)) {
            if (found.not_in_cplusplus_11)
                result = worse(
                    result,
                    ill_formed_at_token(
                        found.not_in_cplusplus_11,
                        "before C++14 the body of a constexpr function shall "
                        "contain no iteration statement",
                        "dcl.constexpr"));
            if (returns_void)
                result = worse(
                    result,
                    ill_formed_at_token(
                        first_token(compound),
                        "before C++14 the return type of a constexpr function "
                        "shall be a literal type, which void is not",
                        "dcl.constexpr"));
        }
        /* [dcl.constexpr]/3 until C++23: "its return type (if any) shall
           be a literal type; each of its parameter types shall be a
           literal type"; and (/3.5.3) its body shall not contain "a
           definition of a variable of non-literal type" (P2448R2,
           P2242R3) */
        if (!b.has(LanguageFeature::ConstexprWithoutConstantResult)) {
            if (literal_type(returns) == Constness::NotConstant)
                result = worse(result, ill_formed_at_token(
                                           first_token(compound),
                                           "until C++23 the return type of a "
                                           "constexpr function shall be a "
                                           "literal type",
                                           "dcl.constexpr"));
            TypeIndex ft = entity_table[f].type.unqualified();
            CheckedSpan<const QualifiedType> parameters2 =
                type_table.parameters(ft);
            for (uint32_t i = 0; i < type_table[ft].parameter_count; i++)
                if (literal_type(parameters2[i]) == Constness::NotConstant)
                    result = worse(
                        result,
                        ill_formed_at_token(first_token(compound),
                                            "until C++23 each parameter type "
                                            "of a constexpr function shall "
                                            "be a literal type",
                                            "dcl.constexpr"));
        }
        TokenIndex non_literal = non_literal_variable(block);
        if (non_literal &&
            !b.has(LanguageFeature::NonLiteralConstexprVariables))
            result = worse(
                result, ill_formed_at_token(
                            non_literal,
                            "until C++23 the body of a constexpr function "
                            "shall not define a variable of non-literal type",
                            "dcl.constexpr"));
        /* [dcl.constexpr]/6: "if no argument values exist such that an
           invocation of the function ... could be an evaluated
           subexpression of a core constant expression ..., the program is
           ill-formed, no diagnostic required": a function that returns a
           value and has no return statement flows off its end
           ([stmt.return]/2), which clang diagnoses until C++23 */
        if (!b.has(LanguageFeature::ConstexprWithoutConstantResult) &&
            !returns_void && !found.returns && !entity_table[f].deleted)
            result =
                worse(result,
                      ill_formed_at_token(first_token(compound),
                                          "a constexpr function that returns a "
                                          "value shall have a return statement "
                                          "(no invocation of it is a constant "
                                          "expression)",
                                          "dcl.constexpr"));
        /* the same rule for every argument value: the body evaluated with
           the parameters unknown fails before it reads one (clang's
           "constexpr function never produces a constant expression"; not
           in a system header, where libstdc++ declares constexpr functions
           on builtins [impl.clang] clang does not fold) */
        else if (!b.has(LanguageFeature::ConstexprWithoutConstantResult) &&
                 !in_system_header(first_token(compound)) &&
                 !defaulted_comparison && !instantiated_member &&
                 potential_constant(body) == Constness::NotConstant)
            result = worse(
                result, extension_used(DiagnosticId::SemaConstexprNeverConstant,
                                       first_token(compound)));
    }
    DefinitionRecord record;
    record.declaration = current_declaration;
    record.entity = f;
    definitions.append(record);
    for (const GotoRecord &g : function_state.gotos) {
        Optional<const LabelRecord &> target;
        for (const LabelRecord &l : function_state.labels)
            if (l.name == g.name && !target)
                target = l;
        /* [stmt.goto]/1: "The identifier shall be a label located in the
           current function." */
        if (!target) {
            result = worse(result, ill_formed(g.node,
                                              "the identifier shall be a label "
                                              "located in the current function",
                                              "stmt.goto"));
            continue;
        }
        if (!target.value().analysed) {
            result =
                worse(result, not_supported_because(
                                  g.node, "stmt.dcl",
                                  "a goto to a label that was not analysed"));
            continue;
        }
        /* [except.handle]/2: "A goto or switch statement shall not be used
           to transfer control into a try block or into a handler." */
        bool enters = false;
        if (uint32_t into = target.value().point.region) {
            enters = true;
            for (uint32_t r = g.point.region; r && enters;
                 r = jump_region_parents[r - 1])
                if (r == into)
                    enters = false;
        }
        if (enters) {
            result = worse(
                result, ill_formed(g.node,
                                   "a goto or switch statement shall not be "
                                   "used to transfer control into a try block "
                                   "or into a handler",
                                   "except.handle"));
            continue;
        }
        /* (the lowering to C ends a handler's exception after destroying
           what is around the try block: goto *&&label stays in its handler,
           as every computed goto) */
        if (uint32_t handler = g.computed_in_handler) {
            uint32_t r = target.value().point.region;
            while (r && r != handler)
                r = jump_region_parents[r - 1];
            if (!r) {
                result = worse(
                    result,
                    ill_formed(g.node,
                               "a computed goto shall not leave or enter a "
                               "try block or a handler",
                               "ext.gnu"));
                continue;
            }
        }
        /* [ext:microsoft_goto] Microsoft's modes make a jump past a variable's
           initialization (-fms-compatibility, not -fms-extensions alone) a warning
           (-Wmicrosoft-goto: "jump from this goto statement to its label is a
           Microsoft extension"), which clang accepts unless -Werror makes it one */
        if (!jump_bypasses(g.point, target.value().point))
            continue;
        if (tokens.files.behavior.microsoft_compatibility) {
            result = worse(result, recoverable_extension_used(
                                       DiagnosticId::SemaMicrosoftGoto,
                                       first_token(g.node)));
            continue;
        }
        result =
            worse(result, ill_formed(g.node,
                                     "it is possible to transfer into a "
                                     "block, but not in a way that bypasses "
                                     "declarations with initialization",
                                     "stmt.dcl"));
    }
    result = worse(result, check_indirect_gotos());
    if (function_state.coroutine)
        result = worse(result, coroutine_finish(definition));
    if (!function_state.label_addresses.empty())
        label_address_functions.append(function_state.function.value());
    current_scope = outer_scope;
    function_state.active = false;
    function_state.function = none_value;
    function_state.this_entity = {};
    return result;
}

/* [dcl.constexpr]/3.5.3 until C++23: the first definition of a variable
   of non-literal type in a function body's outermost block (0: none) */
TokenIndex SemanticAnalysis::non_literal_variable(SemanticIndex block)
{
    ConstexprBody found;
    walk_constexpr_body(semantics, block, found);
    for (SemanticIndex v : found.variables) {
        const sema::Declared e_handle = semantics[v].declared_a();
        const Entity &e = e_handle.entity();
        if (e.automatic && literal_type(e.type) == Constness::NotConstant)
            return semantics[v].at;
    }
    return {};
}

/* [impl.clang] a definition destroys the parameters passed to it as C's
   struct (destroyed_by_callee): their destructors are used here */
void SemanticAnalysis::require_parameter_destructors(const uint32_t *parameters,
                                                     size_t count)
{
    for (auto parameter : common::vspan(parameters, count)) {
        if (!parameter)
            continue;
        QualifiedType t = entity_table[declared_of_field(parameter)].type;
        if (!depends_on_template_parameter(t) && destroyed_by_callee(t))
            require_destructor_definition(t);
    }
}

/* the definition of a function analysis makes itself
   (synthesized_function): analysed as a function of its own */
void SemanticAnalysis::begin_synthesized(SynthesizedFunction &s,
                                         sema::Function f,
                                         QualifiedType returns,
                                         QualifiedType this_type)
{
    function_state = FunctionContext();
    function_state.active = true;
    function_state.function = function_or_none(f);
    function_state.returns = returns;
    s.function = function_of(f);
    s.outer_scope = current_scope;
    s.scope = open_scope({}, true);
    entity_table[s.scope].enclosing = scope_at(f);
    s.parameters.clear();
    if (this_type.unqualified())
        function_state.this_entity = synthesized_variable(s, this_type, true);
}

sema::Variable SemanticAnalysis::make_automatic_variable(sema::Scope scope,
                                                         uint32_t name,
                                                         QualifiedType type)
{
    const sema::VariableDeclaration v = new_variable(name, scope);
    v.declare_type(type);
    v.define();
    v.declare_automatic();
    return variable_of(v);
}

sema::Variable SemanticAnalysis::synthesized_variable(SynthesizedFunction &s,
                                                      QualifiedType t,
                                                      bool parameter)
{
    sema::Variable v = make_automatic_variable(scope_at(s.scope), 0, t);
    if (parameter)
        s.parameters.append(v.index().index());
    return variable_of(v);
}

void SemanticAnalysis::finish_synthesized(SynthesizedFunction &s,
                                          SyntaxRef declaration, TokenIndex at,
                                          SemanticIndex block,
                                          SemanticIndex members,
                                          SemanticIndex destructions)
{
    SemanticIndex body = statement_node(SemanticNode::Kind::FunctionBody, at,
                                        block, members, destructions);
    semantics.set_list(body, {s.parameters.data(), s.parameters.size()});
    entity_table[s.function].definition = body;
    require_parameter_destructors(s.parameters.data(), s.parameters.size());
    DefinitionRecord record;
    record.declaration = declaration;
    record.entity = s.function;
    definitions.append(record);
    current_scope = scope_at(s.outer_scope);
    function_state = FunctionContext();
}

} // namespace cplusplus
