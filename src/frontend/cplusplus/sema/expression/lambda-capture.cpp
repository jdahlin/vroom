/*
 * lambda-capture.cpp: [expr.prim.lambda.capture] Captures: the
 * analysis of a lambda-introducer's captures (the grammar is
 * lambda-expression.cpp's) and of the names in a lambda's body that capture
 * an entity.
 *
 * Each entity captured is a non-static data member of the closure type
 * (/10, /12: one for a capture by reference too, [impl.clang] as clang has),
 * made when the capture is: the explicit ones in the order of the
 * lambda-capture, then the implicit ones in the order of their first use in the
 * body (clang's order).  In the body a name of a captured entity, and this,
 * designate the member through the function call operator's this (/11); the
 * closure object's members are initialized where the lambda-expression is (/15,
 * closure_object), where a capture of an enclosing lambda's entity captures it
 * in that lambda too (/14).
 *
 * A variable usable in constant expressions is captured only by an odr-use
 * ([basic.def.odr]/4): the names of such variables in a body are kept as
 * entity nodes until the body is analysed (pending_uses), and a read is
 * none.  A generic lambda's closure type is complete where the
 * lambda-expression is, its body being analysed once per specialization
 * of the call operator template: its implicit captures are the names the
 * body has (implicit_captures) and a specialization that needs another is
 * not analysed.  A capture pack ([xs...], [...ys = xs], /17) is one capture
 * per element of the pack.
 *
 * Not analysed: a function captured by copy, a reference to a function
 * captured, an entity of a function enclosing a local class whose member
 * function the lambda is in, a lambda in a default argument of a function
 * that is not a member, and a variable usable in constant expressions
 * odr-used in a generic lambda's body.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* the captures of a lambda-introducer (its lambda-capture, capture-list or
   capture passed through), in order, the capture-default first */
AnalysisResult
SemanticAnalysis::lambda_captures_of(SyntaxRef n,
                                     OwnedArray<SyntaxElement> &out)
{
    for (auto c : n.elements()) {
        if (c.is(PreprocessingOpOrPunc::Comma,
                 PreprocessingOpOrPunc::LeftBracket,
                 PreprocessingOpOrPunc::RightBracket))
            continue;
        if (c.is(SyntaxKind::LambdaCapture, SyntaxKind::CaptureList)) {
            VTRY(r, lambda_captures_of(c, out));
            continue;
        }
        out.append(c);
    }
    return AnalysisResult::WellFormed;
}

sema::Field SemanticAnalysis::make_data_member(sema::Class c, uint32_t name,
                                               QualifiedType type)
{
    /* (a class analysed since added its members after c's) */
    make_members_contiguous(c);
    const sema::VariableDeclaration e = new_variable(name, c);
    e.declare_type(type);
    e.declare_nonstatic_member();
    e.define();
    e.declare_field_number(entity_table[c].member_count);
    class_members.append(field_of(e));
    entity_table[c].member_count++;
    return field_of(e);
}

/*
 * [expr.prim.lambda.capture]/10: "The type of such a data member is the
 * referenced type if the entity is a reference to an object, an lvalue
 * reference to the referenced function type if the entity is a reference
 * to a function, or the type of the corresponding captured entity
 * otherwise."  By reference (/12), a reference to the object.
 */
AnalysisResult SemanticAnalysis::capture_type(SyntaxRef at, QualifiedType t,
                                              bool by_reference,
                                              QualifiedType &type)
{
    const struct Type r = type_table[t.unqualified()];
    QualifiedType object = t;
    if (r.kind == Type::Kind::LvalueReference ||
        r.kind == Type::Kind::RvalueReference)
        object = r.operand;
    const struct Type o = type_table[object.unqualified()];
    if (o.kind == Type::Kind::Function) {
        /* /10: by copy or by reference, an lvalue reference to the
           function */
        type = reference_to(object, false);
        return AnalysisResult::WellFormed;
    }
    /* an array captured by copy is copied element by element (/15) */
    if (o.kind == Type::Kind::Array && !by_reference &&
        (!o.bound_known || !size_of_type(object)))
        return not_supported_because(
            at, "expr.prim.lambda.capture",
            "an array of unknown bound or size captured by copy");
    if (by_reference) {
        type = reference_to(object, false);
        return AnalysisResult::WellFormed;
    }
    /* [expr.prim.lambda.capture]/10: a class never defined (and of no
       template) is not captured by copy */
    if (o.kind == Type::Kind::ClassType) {
        require_complete(declared_or_none(o.entity));
        const Entity &captured = entity_table[o.entity];
        if (captured.kind == Entity::Kind::ClassType && !captured.defined &&
            !templated_class(class_of(object)) &&
            !depends_on_template_parameter(captured.type))
            return ill_formed(at, "a capture by copy of an incomplete class",
                              "expr.prim.lambda.capture");
    }
    if (!size_of_type(object) && !no_bytes_type(object))
        return not_supported_because(
            at, "expr.prim.lambda.capture",
            "a capture by copy of a type with no known size");
    type = object;
    return AnalysisResult::WellFormed;
}

/*
 * The type of local entity e named where a lambda-expression is whose
 * enclosing lambdas are lambdas[0 .. count) (the innermost one's captures
 * end at end): e's own, or, if the nearest of them that does not capture
 * it by reference captures it by copy, that lambda's member, const unless
 * the lambda is mutable ([expr.prim.lambda.capture]/11: the name is
 * "transformed into an access to the corresponding unnamed data member of
 * the closure type"; [expr.prim.lambda.closure]/5: the function call
 * operator "is declared const if and only if the lambda-expression's
 * parameter-declaration-clause is not followed by mutable").  An
 * enclosing lambda with a capture-default = that does not capture it yet
 * will (/7).  A reference captured by reference then refers to that
 * member.
 */
QualifiedType SemanticAnalysis::enclosing_capture_type(sema::Declared e,
                                                       size_t count,
                                                       size_t end) const
{
    QualifiedType t = entity_table[e].type;
    auto owner = declared_of(e).enclosing_function();
    for (size_t k = count; k-- > 0;) {
        const LambdaContext &l = lambdas[k];
        /* [expr.prim.lambda.capture]/7: a variable declared in this
           lambda's own body is not captured by it (an inner [&] lambda's
           reference to it is to the local, not to a copy); nor one of a
           function nested in that body, a member function of a local
           class, whose block scope is no enclosing scope of this lambda's
           ([basic.scope.block]) */
        /* [expr.prim.lambda.capture]/6: an init-capture of this lambda
           names its member, const in a lambda that is not mutable (an
           inner [&] lambda's reference to it is to that const member) */
        size_t own_last = end;
        if (k + 1 < count)
            own_last = lambdas[k + 1].first_capture;
        bool init_captured = false;
        for (size_t i = l.first_capture; i < own_last; i++)
            if (lambda_captures[i].variable == e &&
                lambda_captures[i].init_capture &&
                !lambda_captures[i].by_reference)
                init_captured = true;
        if (init_captured) {
            if (!l.mutable_)
                return QualifiedType::make(t.unqualified(), t.cv() | cv_const);
            break;
        }
        bool declared_inside = false;
        for (sema::Scope s = scope_at(index_of(owner)); !s.is_global();
             s = s.parent())
            if (s == l.closure)
                declared_inside = true;
        if (declared_inside)
            break;
        size_t last = end;
        if (k + 1 < count)
            last = lambdas[k + 1].first_capture;
        Optional<const CaptureRecord &> found;
        for (size_t i = l.first_capture; i < last; i++)
            if (lambda_captures[i].variable == e &&
                !lambda_captures[i].init_capture)
                found = lambda_captures[i];
        bool by_reference = l.default_capture == CaptureDefault::Reference;
        if (found)
            by_reference = found.value().by_reference;
        else if (l.default_capture == CaptureDefault::None)
            break;
        if (!by_reference) {
            if (found)
                t = entity_table[found.value().member].type;
            else {
                Type::Kind kind = type_table[t.unqualified()].kind;
                if (kind == Type::Kind::LvalueReference ||
                    kind == Type::Kind::RvalueReference)
                    t = type_table[t.unqualified()].operand;
            }
            Qualifiers cv = t.cv();
            if (!l.mutable_)
                cv |= cv_const;
            return QualifiedType::make(t.unqualified(), cv);
        }
        if (l.enclosing_function == owner)
            break;
    }
    return t;
}

/*
 * [expr.prim.lambda.capture]/2: "If a lambda-capture includes a
 * capture-default that is &, no identifier in a simple-capture of that
 * lambda-capture shall be preceded by &.  If a lambda-capture includes a
 * capture-default that is =, each simple-capture of that lambda-capture
 * shall be of the form "& identifier ..._opt", "this", or "* this". ...
 * Ignoring appearances in initializers of init-captures, an identifier or
 * this shall not appear more than once in a lambda-capture."  /4: "The
 * identifier in a simple-capture is looked up using the usual rules for
 * unqualified name lookup ([basic.lookup.unqual]); each such lookup shall
 * find a local entity.  The simple-captures this and * this denote the
 * local entity *this."
 */
AnalysisResult SemanticAnalysis::lambda_introducer(LambdaIntroducer n,
                                                   LambdaContext &l)
{
    OwnedArray<SyntaxElement> captures;
    VTRY(r, lambda_captures_of(n, captures));
    for (size_t i = 0; i < captures.size(); i++) {
        SyntaxElement c = captures[i];
        CaptureRecord record;
        TokenIndex name = 0;
        if (c.is_token()) {
            const Token &t = tokens[c.token()];
            if (i == 0 && (c.is(PreprocessingOpOrPunc::Equal,
                                PreprocessingOpOrPunc::Ampersand))) {
                l.default_capture = CaptureDefault::Copy;
                if (c.is(PreprocessingOpOrPunc::Ampersand))
                    l.default_capture = CaptureDefault::Reference;
                /* [expr.prim.lambda.capture]/3: "A lambda-expression shall
                   not have a capture-default or simple-capture in its
                   lambda-introducer unless its innermost enclosing scope
                   is a block scope ([basic.scope.block]) or it appears
                   within a default member initializer" */
                if (!l.enclosing_function && !l.enclosing_class)
                    return ill_formed_at_token(
                        c.token(),
                        "a lambda-expression shall not have a "
                        "capture-default unless its innermost enclosing "
                        "scope is a block scope",
                        "expr.prim.lambda.capture");
                continue;
            }
            if (t.kind == TokenKind::Keyword &&
                syntax_parser.keyword_of(t) == StandardKeyword::This) {
                record.at = c.token();
            } else if (t.kind == TokenKind::Identifier) {
                name = c.token();
                /* "shall be of the form & identifier ..." with = */
                if (l.default_capture == CaptureDefault::Copy)
                    return ill_formed_at_token(name,
                                               "with the capture-default =, "
                                               "a simple-capture shall be of "
                                               "the form & identifier, this "
                                               "or * this",
                                               "expr.prim.lambda.capture");
            } else {
                return not_supported_because(
                    n, "expr.prim.lambda.capture",
                    "a simple-capture of an unhandled form");
            }
        } else if (c.is(SyntaxKind::InitCapture)) {
            VTRY_SET(r, init_capture(c, l, record));
            continue;
        } else if (c.is(SyntaxKind::SimpleCapture)) {
            if (c.size() == 2 &&
                first_element(c.elements()).is(PreprocessingOpOrPunc::Star)) {
                /* * this: *this captured by copy (/10) */
                record.at = first_element(c.elements(1)).token();
                record.star_this = true;
            } else if (c.size() == 2 &&
                       first_element(c.elements())
                           .is(PreprocessingOpOrPunc::Ampersand) &&
                       first_element(c.elements(1)).is_token() &&
                       first_element(c.elements(1)).is_identifier()) {
                name = first_element(c.elements(1)).token();
                record.by_reference = true;
                if (l.default_capture == CaptureDefault::Reference)
                    return ill_formed_at_token(name,
                                               "with the capture-default &, "
                                               "no identifier in a "
                                               "simple-capture shall be "
                                               "preceded by &",
                                               "expr.prim.lambda.capture");
            } else {
                /* a pack expansion (/17): the capture of each element */
                bool reference =
                    c.size() == 3 && first_element(c.elements())
                                         .is(PreprocessingOpOrPunc::Ampersand);
                size_t at = reference;
                if (c.size() != at + 2 ||
                    !first_element(c.elements(static_cast<uint32_t>(at)))
                         .is_token() ||
                    !first_element(c.elements(static_cast<uint32_t>(at)))
                         .is_identifier() ||
                    !first_element(c.elements(static_cast<uint32_t>(at + 1)))
                         .is(PreprocessingOpOrPunc::Ellipsis))
                    return not_supported_because(
                        c, "temp.variadic",
                        "a capture pack expansion that is not identifier...");
                VTRY(packed,
                     pack_capture(
                         n, l,
                         first_element(c.elements(static_cast<uint32_t>(at)))
                             .token(),
                         reference));
                continue;
            }
        } else {
            return not_supported_because(n, "expr.prim.lambda.capture",
                                         "a capture of an unhandled form");
        }
        if (!name) {
            /* this or * this */
            if (!l.enclosing_this.unqualified())
                /* [basic.def.odr]/9: "either the local entity is not *this,
                   or an enclosing class or non-lambda function parameter
                   scope exists" */
                return ill_formed_at_token(record.at,
                                           "*this is a local entity only in "
                                           "a non-static member function",
                                           "basic.def.odr");
            for (size_t k = l.first_capture; k < lambda_captures.size(); k++)
                if (!lambda_captures[k].variable &&
                    !lambda_captures[k].init_capture)
                    return ill_formed_at_token(record.at,
                                               "this shall not appear more "
                                               "than once in a "
                                               "lambda-capture",
                                               "expr.prim.lambda.capture");
            QualifiedType type = l.enclosing_this;
            if (record.star_this) {
                type = type_table[type.unqualified()].operand;
                if (!size_of_type(type) && !no_bytes_type(type))
                    return not_supported_because(
                        n, "expr.prim.lambda.capture",
                        "a *this capture of a class with no known size");
            } else {
                record.by_reference = true;
            }
            record.member = make_data_member(l.closure, 0, type);
            lambda_captures.append(record);
            continue;
        }
        LookupResult found =
            lookup_unqualified(tokens.identifier(name), LookupFilter::Any);
        Optional<sema::Declared> e = found.entity;
        if (found.ambiguous || found.unknown || !e ||
            entity_table[e].kind == Entity::Kind::None)
            return not_supported_because(
                n, "basic.lookup.unqual",
                "a capture of a name that lookup cannot resolve");
        VTRY_SET(r,
                 variable_capture(n, l, e.value(), name, record.by_reference));
    }
    return AnalysisResult::WellFormed;
}

/*
 * The explicit capture of local entity e, named at name, by reference or
 * by copy: the member of the closure type ([expr.prim.lambda.capture]/10,
 * /12).
 */
AnalysisResult SemanticAnalysis::variable_capture(SyntaxRef n, LambdaContext &l,
                                                  sema::Declared e,
                                                  TokenIndex name,
                                                  bool by_reference)
{
    /* [expr.prim.lambda.capture]/9: "A lambda-expression appearing in a
       default argument shall not implicitly or explicitly capture any local
       entity" */
    if (default_argument_function &&
        e.index().index() < default_argument_entities_from.first)
        return ill_formed_at_token(name,
                                   "a lambda-expression appearing in a "
                                   "default argument shall not capture any "
                                   "local entity",
                                   "expr.prim.lambda.capture");
    CaptureRecord record;
    record.by_reference = by_reference;
    const Entity x = entity_table[e];
    /* a structured binding is a local entity too (C++20,
       [basic.pre]/7) */
    bool binding = x.kind == Entity::Kind::StructuredBinding &&
                   x.details().binding_object &&
                   entity_table[x.details().binding_object].automatic;
    if (!binding && (!x.automatic_variable()))
        return ill_formed_at_token(name,
                                   "the identifier in a simple-capture "
                                   "shall find a local entity",
                                   "expr.prim.lambda.capture");
    for (size_t k = l.first_capture; k < lambda_captures.size(); k++)
        if (lambda_captures[k].variable == e &&
            !lambda_captures[k].init_capture)
            return ill_formed_at_token(name,
                                       "an identifier shall not appear "
                                       "more than once in a "
                                       "lambda-capture",
                                       "expr.prim.lambda.capture");
    /* a local entity of a function the lambda is not in: of a local
       class's member function's enclosing function */
    auto owner = declared_of(e).enclosing_function();
    bool reachable = local_reachable(owner);
    if (!reachable || (owner != function_state.function && !current_lambda()))
        return not_supported_because(
            n, "basic.def.odr",
            "a capture of a local that is not reachable from this lambda");
    /* [basic.def.odr]/9: the capture odr-uses e in the enclosing lambda's
       body ([expr.prim.lambda.capture]/8); e of a function outside it is
       odr-usable there only if that lambda captures it or has a
       capture-default.  Checked here, before this lambda's body: clang
       reports it on the capture whatever the body holds. */
    Optional<LambdaContext &> outer = current_lambda();
    if (outer && owner != function_state.function &&
        outer->default_capture == CaptureDefault::None &&
        !captured_by_name(variable_or_binding_of(e))) {
        AnalysisResult reported =
            ill_formed_at_token(name,
                                "a local entity odr-used in a declarative "
                                "region in which it is not odr-usable (a "
                                "lambda that does not capture it) makes "
                                "the program ill-formed",
                                "basic.def.odr");
        l.capture_ill_formed = reported != AnalysisResult::WellFormed;
        record.not_odr_usable = l.capture_ill_formed;
    }
    record.variable = e;
    record.at = name;
    QualifiedType type = x.type;
    QualifiedType captured = x.type;
    if (record.by_reference)
        captured = enclosing_capture_type(declared_of(e), lambdas.size(),
                                          l.first_capture);
    VTRY(r, capture_type(n, captured, record.by_reference, type));
    /* [impl.clang] a copy of an array of a class with an invalid member is
       an invalid capture: clang's closure has no field for it */
    const Type copied = type_table[type.unqualified()];
    if (!record.by_reference && copied.kind == Type::Kind::Array &&
        type_table[copied.operand.unqualified()].kind ==
            Type::Kind::ClassType &&
        entity_table[type_table[copied.operand.unqualified()].entity]
            .member_ill_formed)
        type = QualifiedType::make(type_table.array_of(copied.operand, 1),
                                   cv_none);
    record.member = make_data_member(l.closure, 0, type);
    entity_table[record.member].captures_object =
        record.by_reference && !reference_entity(variable_or_binding_of(e));
    lambda_captures.append(record);
    return AnalysisResult::WellFormed;
}

/*
 * [expr.prim.lambda.capture]/17 and [temp.variadic]: a simple-capture
 * with an ellipsis captures each element of the pack its identifier
 * names, as if each were listed.  The pack is the function parameter
 * pack of the instantiation being analysed; a body that expands it names
 * the elements, which are captured.
 */
AnalysisResult SemanticAnalysis::pack_capture(SyntaxRef n, LambdaContext &l,
                                              TokenIndex name,
                                              bool by_reference)
{
    Optional<sema::Pack> pack = find_pack(tokens.identifier(name));
    if (!pack)
        return not_supported_because(
            n, "temp.variadic",
            "a capture pack expansion of a name that is not a pack");
    auto first = static_cast<uint32_t>(entity_table[pack].value);
    for (auto &pack_element :
         pack_elements.run(first, entity_table[pack].member_count)) {
        VTRY(r, variable_capture(n, l, pack_element, name, by_reference));
    }
    return AnalysisResult::WellFormed;
}

/*
 * [expr.prim.lambda.capture]/6: "An init-capture without ellipsis behaves
 * as if it declares and explicitly captures a variable of the form "auto
 * init-capture ;" whose declarative region is the lambda-expression's
 * compound-statement"; its initializer is analysed here, in the context
 * of the lambda-expression, and the variable is bound in the body
 * (bind_init_captures).  The member is initialized as the variable would
 * be; a name of the variable designates the member (named_entity).
 */
/*
 * [expr.prim.lambda.capture]/6: an init-capture's initializer is in the
 * context of the lambda-expression, so a local it names is captured by
 * the enclosing lambda (captured_entity, while lambda l is not on the
 * stack yet).  Those captures were appended after l's own, from
 * own_end: they go before l's, which start after them.
 */
void SemanticAnalysis::enclosing_captures_before(LambdaContext &l,
                                                 size_t own_end)
{
    size_t moved = lambda_captures.size() - own_end;
    if (!moved)
        return;
    OwnedArray<CaptureRecord> enclosing;
    for (size_t k = own_end; k < lambda_captures.size(); k++)
        enclosing.append(lambda_captures[k]);
    for (size_t k = own_end; k-- > l.first_capture;)
        lambda_captures[k + moved] = lambda_captures[k];
    for (size_t k = 0; k < moved; k++)
        lambda_captures[l.first_capture + k] = enclosing[k];
    l.first_capture += static_cast<uint32_t>(moved);
}

AnalysisResult SemanticAnalysis::init_capture(InitCapture n, LambdaContext &l,
                                              CaptureRecord &record)
{
    uint32_t i = 0;
    bool by_reference =
        first_element(n.elements()).is(PreprocessingOpOrPunc::Ampersand);
    if (by_reference)
        i = 1;
    /* [expr.prim.lambda.capture]/17: an init-capture pack, ... identifier
       initializer */
    bool pack =
        n.size() > i &&
        first_element(n.elements(i)).is(PreprocessingOpOrPunc::Ellipsis);
    if (pack)
        i++;
    if (n.size() != i + 2 || !first_element(n.elements(i)).is_identifier())
        return not_supported_because(
            n, "temp.variadic", "an init-capture pack of an unhandled form");
    TokenIndex name = first_element(n.elements(i)).token();
    for (size_t k = l.first_capture; k < lambda_captures.size(); k++)
        if (lambda_captures[k].variable &&
            entity_table[lambda_captures[k].variable].name ==
                tokens.identifier(name))
            return ill_formed_at_token(name,
                                       "an identifier shall not appear more "
                                       "than once in a lambda-capture",
                                       "expr.prim.lambda.capture");
    /* /17: "the initializer shall contain an unexpanded pack": the
       elements of the packs it names, one capture each */
    uint32_t count = 1;
    if (pack) {
        SyntaxElement init = first_element(n.elements(i + 1));
        if (!expansion_count(init.first_token(), init.end_token(), count))
            return ill_formed_at_token(name,
                                       "the initializer of an init-capture "
                                       "pack shall name a parameter pack "
                                       "and no pack expansion",
                                       "expr.prim.lambda.capture");
    }
    for (uint32_t k = 0; k < count; k++) {
        auto v = make_automatic_variable(
            global_scope(), tokens.identifier(name), QualifiedType());
        entity_table.add_declaration(v, n);
        QualifiedType type = placeholder_type(false);
        if (by_reference)
            type = reference_to(type, false);
        entity_table[v].type = type;
        InitializedValue value;
        AnalysisResult r = AnalysisResult::WellFormed;
        size_t own_end = lambda_captures.size();
        {
            ScopedValue deduced(declaration_deduced, QualifiedType());
            ScopedValue variable(deducing_variable, as_variable(v));
            ExpansionScope scope(*this, pack, k);
            /* ([dcl.fct.default]/7: the initializer is in the default
               argument, not in the lambda's body) */
            ScopedValue<bool> in_default(
                init_capture_in_default,
                static_cast<bool>(default_argument_function));
            r = deduced_initializer(first_element(n.elements(i + 1)),
                                    variable_of(v), type, value);
        }
        enclosing_captures_before(l, own_end);
        if (r != AnalysisResult::WellFormed)
            return r;
        QualifiedType member = type;
        const struct Type t = type_table[type.unqualified()];
        if (t.kind == Type::Kind::Function ||
            (t.kind == Type::Kind::Array && !by_reference) ||
            (!by_reference && !size_of_type(type) && !no_bytes_type(type)))
            return not_supported_because(n, "expr.prim.lambda.capture",
                                         "an init-capture of a function, array "
                                         "or type with no known size");
        CaptureRecord each;
        each.variable = v;
        each.init_capture = true;
        each.by_reference = by_reference;
        each.at = name;
        each.initialization = value.node;
        each.member = make_data_member(l.closure, 0, member);
        if (pack)
            each.pack_name = tokens.identifier(name);
        entity_table.set(entity_table[v], &EntityDetails::capture_member,
                         each.member);
        lambda_captures.append(each);
    }
    /* (an empty pack has no member: its name is bound all the same) */
    if (pack && count == 0) {
        CaptureRecord none;
        none.init_capture = true;
        none.pack_name = tokens.identifier(name);
        none.at = name;
        lambda_captures.append(none);
    }
    record.at = 0;
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::bind_init_captures(sema::Scope scope)
{
    Optional<LambdaContext &> l = current_lambda();
    for (size_t i = l->first_capture; i < lambda_captures.size(); i++) {
        const CaptureRecord c = lambda_captures[i];
        if (!c.init_capture)
            continue;
        uint32_t name = c.pack_name;
        if (c.variable)
            name = entity_table[c.variable].name;
        if (entity_table.find(scope, name))
            /* (the example of /6: "parameter and local variable have the
               same name") */
            return ill_formed_at_token(c.at,
                                       "an init-capture's variable and a "
                                       "parameter of the lambda-declarator "
                                       "shall not have the same name",
                                       "expr.prim.lambda.capture");
        if (c.pack_name) {
            /* an init-capture pack's name is the pack of its variables */
            OwnedArray<sema::Declared> elements;
            size_t k = i;
            for (; k < lambda_captures.size() &&
                   lambda_captures[k].pack_name == c.pack_name;
                 k++)
                if (lambda_captures[k].variable) {
                    entity_table[lambda_captures[k].variable].enclosing = scope;
                    elements.append(declared_of(lambda_captures[k].variable));
                }
            make_bound_pack(scope, name, {elements.data(), elements.size()});
            i = k - 1;
            continue;
        }
        entity_table[c.variable].enclosing = scope;
        entity_table.bind(scope, name, c.variable);
    }
    return AnalysisResult::WellFormed;
}

/* whether entity e is a variable of reference type */
bool SemanticAnalysis::reference_entity(sema::VariableOrBinding e) const
{
    Type::Kind k = type_table[entity_table[e].type.unqualified()].kind;
    return k == Type::Kind::LvalueReference || k == Type::Kind::RvalueReference;
}

/*
 * [expr.prim.lambda.capture]/11: "Every id-expression within the
 * compound-statement of a lambda-expression that is an odr-use
 * ([basic.def.odr]) of an entity captured by copy is transformed into an
 * access to the corresponding unnamed data member of the closure type."
 * A reference captured by reference designates what it refers to (/13),
 * the member being a reference to that.
 */
AnalysisResult SemanticAnalysis::closure_member(TokenIndex t,
                                                sema::Field member,
                                                ExpressionMeaning &m)
{
    ExpressionMeaning object;
    VTRY(r, this_object(t, object, true));
    VTRY_SET(r, member_access(t, member, object));
    m = object;
    m.evaluation = Constness::NotConstant;
    /* (a capture by reference designates the entity it captured, whose
       address the evaluator may compare against a null pointer) */
    if (entity_table[member].captures_object)
        m.evaluation = Constness::Unknown;
    return AnalysisResult::WellFormed;
}

/*
 * A name in the body of the current lambda of a local entity of an
 * enclosing function.  [expr.prim.lambda.capture]/7: "If an expression
 * potentially references a local entity within a declarative region in
 * which it is odr-usable, and the expression would be potentially
 * evaluated if the effect of any enclosing typeid expressions were
 * ignored, the entity is said to be implicitly captured by each
 * intervening lambda-expression with an associated capture-default that
 * does not explicitly capture it."  [basic.def.odr]/9: "If a local entity
 * is odr-used in a declarative region in which it is not odr-usable, the
 * program is ill-formed."
 */
/* whether the current lambda has a capture of e already (an explicit
   capture, or an implicit one made by an earlier use) */
bool SemanticAnalysis::captured_by_name(sema::VariableOrBinding e)
{
    LambdaContext &l = *current_lambda();
    for (size_t i = l.first_capture; i < lambda_captures.size(); i++)
        if (lambda_captures[i].variable == e)
            return true;
    return false;
}

AnalysisResult SemanticAnalysis::captured_entity(TokenIndex t,
                                                 sema::VariableOrBinding e,
                                                 ExpressionMeaning &m,
                                                 bool &deferred, bool &plain)
{
    LambdaContext &l = *current_lambda();
    for (size_t i = l.first_capture; i < lambda_captures.size(); i++)
        if (lambda_captures[i].variable == e)
            return closure_member(t, field_of(lambda_captures[i].member), m);
    /* [basic.def.odr]/4: an unevaluated operand odr-uses nothing */
    if (unevaluated) {
        plain = true;
        return AnalysisResult::WellFormed;
    }
    auto owner = declared_of(e).enclosing_function();
    bool reachable = local_reachable(owner);
    if (!reachable)
        /* of a function enclosing a local class whose member function
           the lambda is in */
        return not_supported_because(
            current_declaration, "basic.def.odr",
            "a use of a local that is not reachable from this lambda");
    /* a variable usable in constant expressions is odr-used unless its
       value is read (/4): decided when the body is analysed
       (resolve_pending_uses) */
    const struct Type &variable_type =
        type_table[entity_table[e].type.unqualified()];
    if (entity_table[e].usable != Constness::NotConstant && !forced_odr_use) {
        if (entity_table[e].usable != Constness::Constant ||
            (variable_type.kind != Type::Kind::Fundamental &&
             variable_type.kind != Type::Kind::Enumeration)) {
            if (l.default_capture != CaptureDefault::None)
                return capture_variable(l, t, e, m);
            /* (a pointer's or class object's reads, and a variable whose
               value is not known, are not tracked: whether it is odr-used
               is not analysed) */
            return not_supported_because(current_declaration, "basic.def.odr",
                                         "a possible odr-use of a constant "
                                         "variable that is not tracked");
        }
        plain = true;
        deferred = true;
        return AnalysisResult::WellFormed;
    }
    return capture_variable(l, t, e, m);
}

/*
 * Whether a local entity of function owner is reachable from the function
 * analysed now: it is that function, or one a lambda on the stack is in, or
 * the function a generic lambda's closure was made in, which a
 * specialization's body (analysed from wherever it is called) has no
 * lambda on the stack for.
 */
bool SemanticAnalysis::local_reachable(
    Optional<sema::Function> owner_function) const
{
    const sema::Scope owner = scope_at(index_of(owner_function));
    sema::Scope f = scope_at(index_of(function_state.function));
    for (unsigned guard = 0; !f.is_global() && guard < 64; guard++) {
        if (f == owner)
            return true;
        for (size_t k = lambdas.size(); k-- > 0;)
            if (owner == index_of(lambdas[k].enclosing_function))
                return true;
        sema::Scope c = scope_at(entity_table[f].enclosing);
        while (!c.is_global() &&
               entity_table[c].kind != Entity::Kind::ClassType)
            c = entity_table[c].enclosing;
        sema::Scope outer;
        for (const GenericClosure &g : generic_closures)
            if (index_of(g.closure) == c)
                outer = scope_at(index_of(g.enclosing_function));
        f = outer;
    }
    return false;
}

/*
 * The implicit capture of local variable e, odr-used at t in the body of
 * the current lambda: a member of the closure type, and the access to it.
 * [basic.def.odr]/9 (the lambda has no capture-default that captures it):
 * ill-formed.
 */
AnalysisResult SemanticAnalysis::capture_variable(LambdaContext &l,
                                                  TokenIndex t,
                                                  sema::VariableOrBinding e,
                                                  ExpressionMeaning &m)
{
    /* a generic lambda's closure is complete: the names its body had
       when the lambda-expression was analysed are captured
       (implicit_captures) */
    /* [expr.prim.lambda.capture]/9: "A lambda-expression appearing in a
       default argument shall not implicitly or explicitly capture any local
       entity" */
    if (default_argument_function &&
        e.index().index() < default_argument_entities_from.first)
        return ill_formed_at_token(t,
                                   "a lambda-expression appearing in a "
                                   "default argument shall not capture any "
                                   "local entity",
                                   "expr.prim.lambda.capture");
    if (l.sealed && l.default_capture != CaptureDefault::None)
        return not_supported_because(
            current_declaration, "expr.prim.lambda.capture",
            "a new implicit capture after the lambda's captures were fixed");
    if (l.default_capture == CaptureDefault::None)
        return ill_formed_at_token(t,
                                   "a local entity odr-used in a declarative "
                                   "region in which it is not odr-usable (a "
                                   "lambda that does not capture it) makes "
                                   "the program ill-formed",
                                   "basic.def.odr");
    CaptureRecord record;
    record.variable = e;
    record.at = t;
    /* [expr.prim.lambda.capture]/10: "An entity is captured by copy if it
       is implicitly captured, the capture-default is =, and the captured
       entity is not *this" */
    record.by_reference = l.default_capture == CaptureDefault::Reference;
    QualifiedType type;
    QualifiedType captured = entity_table[e].type;
    if (record.by_reference)
        captured =
            enclosing_capture_type(e, lambdas.size() - 1, l.first_capture);
    /* [ext:clang_blocks] a block does not copy an array ("cannot refer to
       declaration with an array type inside block") */
    if (l.at.is(SyntaxKind::ClangBlockLiteral) &&
        type_table[captured.unqualified()].kind == Type::Kind::Array)
        return ill_formed_at_token(t,
                                   "a block cannot refer to a variable of "
                                   "array type",
                                   "ext.clang");
    VTRY(r, capture_type(current_declaration, captured, record.by_reference,
                         type));
    record.member = make_data_member(l.closure, 0, type);
    entity_table[record.member].captures_object =
        record.by_reference && !reference_entity(e);
    lambda_captures.append(record);
    return closure_member(t, field_of(record.member), m);
}

/*
 * The names of variables usable in constant expressions in the body just
 * analysed of lambda l (captured_entity): one whose value is read
 * ([basic.def.odr]/4) is no odr-use and names the variable; any other use
 * captures it, and its node becomes the access to the member.
 */
AnalysisResult SemanticAnalysis::resolve_pending_uses(LambdaContext &l)
{
    size_t depth = lambdas.size();
    size_t keep = 0;
    AnalysisResult result = AnalysisResult::WellFormed;
    /* by index: a capture appends to pending_uses */
    size_t scanned = 0;
    while (scanned < pending_uses.size()) {
        size_t current = scanned++;
        PendingUse u = pending_uses[current];
        if (u.lambda_depth != depth || u.not_odr_usable_in) {
            pending_uses[keep++] = u;
            continue;
        }
        if (u.read) {
            /* lowering folds the read (c_lowering::folded_read) */
            SemanticNode read = semantics[u.node];
            read.evaluation = Constness::Constant;
            semantics.resolve_use(u.node, read);
            continue;
        }
        if (result != AnalysisResult::WellFormed)
            continue;
        ExpressionMeaning access;
        Optional<sema::Declared> outer_this = function_state.this_entity;
        function_state.this_entity = u.this_entity;
        Optional<sema::Field> member;
        for (size_t k = l.first_capture; k < lambda_captures.size(); k++)
            if (lambda_captures[k].variable == u.variable)
                member = field_or_none(lambda_captures[k].member);
        AnalysisResult r = AnalysisResult::WellFormed;
        if (member)
            r = closure_member(u.at, *member, access);
        else
            r = capture_variable(l, u.at, variable_or_binding_of(u.variable),
                                 access);
        function_state.this_entity = outer_this;
        if (r != AnalysisResult::WellFormed)
            result = r;
        else
            semantics.resolve_use(u.node, semantics[access.node]);
    }
    pending_uses.resize(keep);
    return result;
}

/*
 * The names, in the body just analysed of function f (a member function of
 * a local class), of variables usable in constant expressions of an
 * enclosing function: one whose value is read is no odr-use
 * ([basic.def.odr]/4) and names the variable; any other use is an odr-use
 * where the variable is not odr-usable, [basic.def.odr]/9: "If a local
 * entity is odr-used in a declarative region in which it is not
 * odr-usable, the program is ill-formed."
 */
AnalysisResult SemanticAnalysis::resolve_not_odr_usable_uses(sema::Function f)
{
    size_t keep = 0;
    AnalysisResult result = AnalysisResult::WellFormed;
    size_t scanned = 0;
    while (scanned < pending_uses.size()) {
        size_t current = scanned++;
        PendingUse u = pending_uses[current];
        if (u.not_odr_usable_in != f) {
            pending_uses[keep++] = u;
            continue;
        }
        if (u.read) {
            /* lowering folds the read (c_lowering::folded_read) */
            SemanticNode read = semantics[u.node];
            read.evaluation = Constness::Constant;
            semantics.resolve_use(u.node, read);
            continue;
        }
        if (result == AnalysisResult::WellFormed)
            result = ill_formed_at_token(
                u.at,
                "if a local entity is odr-used in a declarative region in "
                "which it is not odr-usable, the program is ill-formed",
                "basic.def.odr");
    }
    pending_uses.resize(keep);
    return result;
}

/*
 * Whether the name of a variable usable in constant expressions at token
 * t of a generic lambda's body (in [first, end)) is an odr-use, as far as
 * its statement shows: [expr.prim.lambda.capture]/7 captures it when the
 * full-expression depends on a generic lambda parameter, and otherwise it
 * is an odr-use unless it is only read ([basic.def.odr]/4), which a
 * reference bound to it or its address is not.
 */
bool SemanticAnalysis::odr_use_in_statement(
    TokenIndex t, TokenIndex first, TokenIndex end,
    const OwnedArray<ParameterMeaning> &parameters) const
{
    auto boundary = [&](TokenIndex k) {
        return is_operator(tokens[k], PreprocessingOpOrPunc::Semicolon) ||
               is_operator(tokens[k], PreprocessingOpOrPunc::LeftBrace) ||
               is_operator(tokens[k], PreprocessingOpOrPunc::RightBrace);
    };
    TokenIndex from = t, to = t;
    while (from > first && !boundary(from - 1))
        from--;
    while (to + 1 < end && !boundary(to + 1))
        to++;
    bool before_equal = true;
    for (TokenIndex k = from; k <= to; k++) {
        if (is_operator(tokens[k], PreprocessingOpOrPunc::Equal))
            before_equal = false;
        /* a reference declared before the =, its address taken */
        if (k < t && before_equal &&
            is_operator(tokens[k], PreprocessingOpOrPunc::Ampersand) &&
            k + 1 < t)
            return true;
        if (k + 1 == t &&
            is_operator(tokens[k], PreprocessingOpOrPunc::Ampersand))
            return true;
        if (tokens[k].kind != TokenKind::Identifier)
            continue;
        for (const ParameterMeaning &p : parameters)
            if (p.id && tokens.identifier(p.id) == tokens.identifier(k))
                return true;
    }
    return false;
}

/*
 * Whether the overload set name e begins has a non-static member:
 * [expr.prim.lambda.capture]/7, a call with a dependent argument in a
 * generic lambda may choose it.  [impl.clang] any of them captures this,
 * whatever its parameters are.
 */
bool SemanticAnalysis::names_nonstatic_member(sema::Declared e) const
{
    bool member = false;
    for (sema::Declared overload : overloads_of(e))
        member = member || entity_table[overload].nonstatic_member;
    OwnedArray<TemplateRef> templates;
    function_template_overloads(member_templates_of(e), templates);
    for (TemplateRef t : templates)
        member = member ||
                 entity_table[function_templates[t].entity].nonstatic_member;
    return member;
}

/*
 * [expr.prim.lambda.capture]/7: the entities a generic lambda's body
 * implicitly captures, which its capture-default captures.  The body is
 * analysed once per specialization of the function call operator
 * template, but the closure type is complete where the lambda-expression
 * is; so the body's names decide here, [impl.clang] as clang does for a
 * template's: every name of a local entity of the enclosing function, outside
 * an unevaluated operand, that is not a parameter or an init-capture, and no
 * variable usable in constant expressions (whose reads are no odr-use), and
 * this when the body names it or a non-static member.  /7 captures a name "in a
 * potentially-evaluated expression where the enclosing full-expression depends
 * on a generic lambda parameter"; whether an expression does is not known
 * before a specialization, so a name is taken to.  A name that a declaration in
 * the body hides is captured too, which the closure type's size shows.
 */
AnalysisResult SemanticAnalysis::implicit_captures(
    SyntaxRef n, LambdaContext &l,
    const OwnedArray<ParameterMeaning> &parameters)
{
    if (l.default_capture == CaptureDefault::None)
        return AnalysisResult::WellFormed;
    SyntaxElement body = last_element(n.elements());
    TokenIndex first = body.first_token(), end = body.end_token();
    OwnedArray<uint32_t> own;
    for (const ParameterMeaning &p : parameters)
        if (p.id)
            own.append(tokens.identifier(p.id));
    for (size_t i = l.first_capture; i < lambda_captures.size(); i++)
        if (lambda_captures[i].init_capture && lambda_captures[i].variable)
            own.append(entity_table[lambda_captures[i].variable].name);
        else if (lambda_captures[i].pack_name)
            own.append(lambda_captures[i].pack_name);
    int depth = 0, unevaluated_depth = -1;
    for (TokenIndex t = first; t < end; t++) {
        if (is_operator(tokens[t], PreprocessingOpOrPunc::LeftParenthesis)) {
            if (unevaluated_depth < 0 && t > first &&
                tokens[t - 1].kind == TokenKind::Keyword) {
                StandardKeyword kw = syntax_parser.keyword_of(tokens[t - 1]);
                if (kw == StandardKeyword::Sizeof ||
                    kw == StandardKeyword::Alignof ||
                    kw == StandardKeyword::Decltype ||
                    kw == StandardKeyword::Noexcept)
                    unevaluated_depth = depth;
            }
            depth++;
            continue;
        }
        if (is_operator(tokens[t], PreprocessingOpOrPunc::RightParenthesis)) {
            depth--;
            if (depth == unevaluated_depth)
                unevaluated_depth = -1;
            continue;
        }
        if (unevaluated_depth >= 0)
            continue;
        bool names_this =
            tokens[t].kind == TokenKind::Keyword &&
            syntax_parser.keyword_of(tokens[t]) == StandardKeyword::This;
        CaptureRecord record;
        if (!names_this) {
            if (tokens[t].kind != TokenKind::Identifier)
                continue;
            if (t > first &&
                (is_operator(tokens[t - 1], PreprocessingOpOrPunc::Dot) ||
                 is_operator(tokens[t - 1], PreprocessingOpOrPunc::Arrow) ||
                 is_operator(tokens[t - 1], PreprocessingOpOrPunc::ColonColon)))
                continue;
            uint32_t name = tokens.identifier(t);
            bool skip = false;
            for (uint32_t k : own)
                skip = skip || k == name;
            if (skip)
                continue;
            LookupResult found = lookup_unqualified(name, LookupFilter::Any);
            const Optional<sema::Declared> e = found.entity;
            /* a non-static member function template, named alone or with
               template arguments (GetArg<Ops, ops.value>()): the class holds
               it as the name's unknown entity */
            bool member_template = false;
            if (!e && !found.ambiguous && found.unknown_entity)
                member_template = names_nonstatic_member(*found.unknown_entity);
            /* [temp.variadic]/5: a function parameter pack of the
               enclosing specialization (m(in...)): each element is
               captured, as a capture in... would ([expr.prim.lambda.capture]/17) */
            if (!member_template && !e && !found.ambiguous) {
                auto pack = find_pack(name);
                if (pack && !entity_table[pack].nonstatic_member) {
                    auto pack_first =
                        static_cast<uint32_t>(entity_table[pack].value);
                    for (uint32_t i = 0; i < entity_table[pack].member_count;
                         i++) {
                        const sema::Declared element =
                            pack_elements[pack_first + i];
                        const Entity &y = entity_table[element];
                        if (!y.automatic_variable())
                            continue;
                        bool held = false;
                        for (size_t k = l.first_capture;
                             k < lambda_captures.size(); k++)
                            held = held || (lambda_captures[k].variable ==
                                                element.index() &&
                                            !lambda_captures[k].init_capture);
                        if (held)
                            continue;
                        VTRY(r,
                             variable_capture(n, l, element, t,
                                              l.default_capture ==
                                                  CaptureDefault::Reference));
                    }
                    continue;
                }
            }
            if (!member_template && (found.ambiguous || found.unknown || !e))
                continue;
            if (member_template) {
                names_this = true;
            } else if (names_nonstatic_member(*e)) {
                names_this = true;
            } else {
                const sema::Declared named = *e;
                const Entity &x = entity_table[named];
                bool binding =
                    x.kind == Entity::Kind::StructuredBinding &&
                    x.details().binding_object &&
                    entity_table[x.details().binding_object].automatic;
                if (!binding && (!x.automatic_variable()))
                    continue;
                /* a variable whose type is not deduced yet is the one
                   this lambda initializes ([dcl.spec.auto]/10 makes any use
                   of it here ill-formed): the name is a local of the body
                   that hides it (V8's maglev-regalloc.cc, RegisterMerge*
                   merge in the lambda auto merge = ...), which the body's
                   analysis sees */
                if (type_table[x.type.unqualified()].kind ==
                    Type::Kind::Placeholder)
                    continue;
                bool captured = false;
                for (size_t k = l.first_capture; k < lambda_captures.size();
                     k++)
                    captured = captured ||
                               (lambda_captures[k].variable == named.index() &&
                                !lambda_captures[k].init_capture);
                if (captured)
                    continue;
                auto owner = named.enclosing_function();
                bool reachable = local_reachable(owner);
                if (!reachable)
                    continue;
                const struct Type kind = type_table[x.type.unqualified()];
                if (x.usable == Constness::Constant &&
                    (kind.kind == Type::Kind::Fundamental ||
                     kind.kind == Type::Kind::Enumeration) &&
                    !odr_use_in_statement(t, first, end, parameters))
                    continue;
                record.variable = named.index();
                record.at = t;
                record.by_reference =
                    l.default_capture == CaptureDefault::Reference;
                QualifiedType captured_type = x.type;
                if (record.by_reference)
                    captured_type = enclosing_capture_type(
                        named, lambdas.size(), l.first_capture);
                QualifiedType member_type;
                VTRY(r, capture_type(n, captured_type, record.by_reference,
                                     member_type));
                record.member = make_data_member(l.closure, 0, member_type);
                entity_table[record.member].captures_object =
                    record.by_reference &&
                    !reference_entity(variable_or_binding_of(named.index()));
                lambda_captures.append(record);
                continue;
            }
        }
        if (!names_this || !l.enclosing_this.unqualified())
            continue;
        bool captured = false;
        for (size_t k = l.first_capture; k < lambda_captures.size(); k++)
            captured = captured || (!lambda_captures[k].variable &&
                                    !lambda_captures[k].init_capture);
        if (captured)
            continue;
        record.at = t;
        record.by_reference = true;
        record.member = make_data_member(l.closure, 0, l.enclosing_this);
        lambda_captures.append(record);
    }
    return AnalysisResult::WellFormed;
}

/*
 * [expr.prim.lambda.closure]/12: in the compound-statement this is the
 * enclosing context's: the member capturing it (a pointer), or the address
 * of the member that is a copy of *this ([expr.prim.lambda.capture]/11:
 * "If *this is captured by copy, each expression that odr-uses *this is
 * transformed to instead refer to the corresponding unnamed data member of
 * the closure type").  Implicitly captured by a capture-default (/7).
 */
AnalysisResult SemanticAnalysis::captured_this(TokenIndex t,
                                               ExpressionMeaning &m)
{
    LambdaContext &l = *current_lambda();
    Optional<sema::Field> member;
    bool star = false;
    for (size_t i = l.first_capture; i < lambda_captures.size(); i++)
        if (!lambda_captures[i].variable && !lambda_captures[i].init_capture) {
            member = field_or_none(lambda_captures[i].member);
            star = lambda_captures[i].star_this;
        }
    if (!member) {
        if (!l.enclosing_this.unqualified())
            return ill_formed_at_token(t,
                                       "the expression this shall appear only "
                                       "in a member function or a default "
                                       "member initializer",
                                       "expr.prim.this");
        /* [expr.prim.lambda.capture]/7: a use of this that is no odr-use
           (an unevaluated operand, or the trial of a conversion sequence)
           captures nothing: only its type matters */
        if (unevaluated) {
            m = ExpressionMeaning();
            m.category = ValueCategory::Prvalue;
            m.type = l.enclosing_this;
            m.evaluation = Constness::NotConstant;
            m.node = expression_node(SemanticNode::Kind::Constant, m, t, 0);
            return AnalysisResult::WellFormed;
        }
        if (l.sealed)
            return not_supported_because(
                current_declaration, "expr.prim.lambda.capture",
                "a use of this in an unevaluated or already analysed lambda");
        if (l.default_capture == CaptureDefault::None)
            return ill_formed_at_token(t,
                                       "*this odr-used in a declarative region "
                                       "in which it is not odr-usable (a "
                                       "lambda that does not capture it) "
                                       "makes the program ill-formed",
                                       "basic.def.odr");
        CaptureRecord record;
        record.by_reference = true;
        record.at = t;
        record.member = make_data_member(l.closure, 0, l.enclosing_this);
        lambda_captures.append(record);
        member = field_or_none(record.member);
    }
    VTRY(r, closure_member(t, *member, m));
    if (!star) {
        QualifiedType variable = m.type;
        VTRY_SET(r, operand_value(current_declaration, m));
        keep_restrict_this(variable, m);
        return r;
    }
    m.type = QualifiedType::make(type_table.pointer_to(m.type), cv_none);
    m.category = ValueCategory::Prvalue;
    m.node = expression_node(SemanticNode::Kind::Address, m, t, m.node);
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::copy_array(SyntaxRef at, TokenIndex t,
                                            ExpressionMeaning array,
                                            QualifiedType type,
                                            SemanticIndex &node)
{
    const struct Type a = type_table[type.unqualified()];
    QualifiedType element = a.operand;
    VTRY(r, operand_value(at, array));
    OwnedArray<SemanticIndex> items;
    for (uint64_t i = 0; i < a.bound; i++) {
        ExpressionMeaning index = integer_constant(FundamentalType::Int, i, t);
        ExpressionMeaning object;
        object.type = element;
        object.category = ValueCategory::Lvalue;
        object.node = expression_node(SemanticNode::Kind::Subscript, object, t,
                                      array.node, index.node);
        if (type_table[element.unqualified()].kind == Type::Kind::Array) {
            SemanticIndex inner = {};
            VTRY_SET(r, copy_array(at, t, object, element, inner));
            items.append(inner);
            continue;
        }
        VTRY_VALUE(value,
                   initialize_with(at, object, element, InitForm::Direct));
        items.append(value.node);
    }
    ExpressionMeaning list;
    list.type = type;
    list.category = ValueCategory::Prvalue;
    list.evaluation = Constness::NotConstant;
    list.node = expression_node(SemanticNode::Kind::InitializerList, list, t);
    semantics.set_list(list.node, {items.data(), items.size()});
    node = list.node;
    return AnalysisResult::WellFormed;
}

/*
 * [expr.prim.lambda.capture]/15: "When the lambda-expression is evaluated,
 * the entities that are captured by copy are used to direct-initialize
 * each corresponding non-static data member of the resulting closure
 * object, and the non-static data members corresponding to the
 * init-captures are initialized as indicated by the corresponding
 * initializer (which may be copy- or direct-initialization). ... These
 * initializations are performed in the (unspecified) order in which the
 * non-static data members are declared."  The entities are named in the
 * context of the lambda-expression: an enclosing lambda's body captures
 * them in turn (/14).
 */
AnalysisResult
SemanticAnalysis::closure_object(LambdaContext &l,
                                 const OwnedArray<CaptureRecord> &captures,
                                 ExpressionMeaning &m)
{
    TokenIndex at = l.at.first_token();
    OwnedArray<SemanticIndex> elements;
    for (const CaptureRecord &c : captures) {
        if (c.init_capture) {
            if (c.member)
                elements.append(c.initialization);
            continue;
        }
        ExpressionMeaning e;
        AnalysisResult r = AnalysisResult::WellFormed;
        if (c.not_odr_usable) {
            /* reported by variable_capture: no member initialized */
            r = AnalysisResult::IllFormed;
        } else if (c.variable) {
            /* the capture odr-uses the entity (/15) */
            forced_odr_use = true;
            r = named_entity(c.at, declared_of(c.variable), e, false);
            forced_odr_use = false;
        } else if (c.star_this)
            r = this_object(c.at, e);
        else
            r = this_pointer(c.at, e);
        InitializedValue value;
        QualifiedType member_type = entity_table[c.member].type;
        if (r == AnalysisResult::WellFormed &&
            type_table[member_type.unqualified()].kind == Type::Kind::Array) {
            VTRY_SET(r, copy_array(l.at, c.at, e, member_type, value.node));
        } else if (r == AnalysisResult::WellFormed) {
            VTRY_SET(r, initialize_with(l.at, e, member_type, InitForm::Direct)
                            .into(value));
        }
        /* (none for a capture that was refused) */
        if (value.node)
            elements.append(value.node);
    }
    m = ExpressionMeaning();
    m.type = entity_table[l.closure].type;
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::NotConstant;
    m.node = expression_node(SemanticNode::Kind::InitializerList, m, at);
    semantics.set_list(m.node, {elements.data(), elements.size()});
    if (l.capture_ill_formed)
        return AnalysisResult::IllFormed;
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
