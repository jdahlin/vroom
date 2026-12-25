/*
 * overload-resolution.cpp: [over.match] Overload resolution, with
 * [over.match.viable] Viable functions and [over.match.best] Best viable
 * function.
 *
 * [over.match]/2: "Overload resolution selects the function to call in seven
 * distinct contexts within the language"; /3: "First, a subset of the
 * candidate functions (those that have the proper number of arguments and
 * meet certain other conditions) is selected to form a set of viable
 * functions ([over.match.viable]).  Then the best viable function is
 * selected based on the implicit conversion sequences ([over.best.ics])
 * needed to match each argument to the corresponding parameter of each
 * viable function.  If a best viable function exists and is unique,
 * overload resolution succeeds and produces it as the result.  Otherwise
 * overload resolution fails and the invocation is ill-formed."
 *
 * The contexts analysed: a call of a named function ([over.call.func], in
 * postfix-expression.cpp's call) and the initialization of an object of class
 * type by constructor ([over.match.ctor], constructor.cpp's construct), and
 * the specializations of a name's function templates ([temp.over],
 * postfix-expression.cpp's template_call), which [over.match.best]/2.4 and 2.5
 * order; 2.6 and 2.7 never decide.
 *
 * A candidate whose conversion sequence analysis cannot tell (form::unknown)
 * is taken at its best, an Exact Match: when the best viable function of the
 * others is not better than that, what is chosen is not known.
 */
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* whether syntax tree n has a decltype-specifier anywhere */
static bool uses_decltype(SyntaxRef n)
{
    if (n.is(SyntaxKind::DecltypeSpecifier))
        return true;
    bool found = false;
    for (SyntaxElement e : n.elements()) {
        found = !e.is_token() && uses_decltype(e);
        if (found)
            break;
    }
    return found;
}

bool SemanticAnalysis::list_initializer_list(QualifiedType t) const
{
    const struct Type &x = type_table[t.unqualified()];
    return x.kind == Type::Kind::ClassType &&
           named(declared_of(x.entity), "initializer_list") &&
           declaring_scope(x.entity).std_namespace();
}

/* the X of the class t that is a std::initializer_list<X>; false when t is
   none */
bool SemanticAnalysis::initializer_list_element(QualifiedType t,
                                                QualifiedType &element) const
{
    if (!list_initializer_list(t))
        return false;
    const sema::Class c = class_of(t);
    if (!c.instantiated())
        return false;
    const InstantiationRecord &inst =
        instantiations[entity_table[c].instantiation];
    if (inst.argument_count < 1 ||
        template_arguments[inst.first_argument].kind !=
            TemplateArgument::KindT::Type)
        return false;
    element = template_arguments[inst.first_argument].type;
    return true;
}

/*
 * [over.ics.list]/5: "if the parameter type is std::initializer_list<X> and
 * all the elements of the initializer list can be implicitly converted to
 * X, the implicit conversion sequence is the worst conversion necessary to
 * convert an element of the list to X"; /8: for "array of N X" the same
 * for X.  An element that is not a braced-init-list or string-literal
 * never converts to an array X: brace elision belongs to the
 * initialization ([dcl.init.aggr]/15), not to the conversion sequence.
 */
/* whether the clause is, the whole of it, name{...} or name(...) */
bool SemanticAnalysis::is_cast_to(SyntaxElement clause, uint32_t name) const
{
    if (clause.is_token())
        return false;
    TokenIndex first = clause.first_token();
    TokenIndex end = tree[clause].end_token;
    if (end - first < 3 || tokens[first].kind != TokenKind::Identifier ||
        tokens.identifier(first) != name ||
        (!is_operator(tokens[first + 1], PreprocessingOpOrPunc::LeftBrace) &&
         !is_operator(tokens[first + 1],
                      PreprocessingOpOrPunc::LeftParenthesis)))
        return false;
    unsigned depth = 0;
    for (TokenIndex t = first + 1; t < end; t++) {
        if (is_operator(tokens[t], PreprocessingOpOrPunc::LeftBrace) ||
            is_operator(tokens[t], PreprocessingOpOrPunc::LeftParenthesis))
            depth++;
        if (is_operator(tokens[t], PreprocessingOpOrPunc::RightBrace) ||
            is_operator(tokens[t], PreprocessingOpOrPunc::RightParenthesis))
            depth--;
        if (!depth)
            return t + 1 == end;
    }
    return false;
}

/* [impl.clang] a candidate is not viable when a list mixing designated and
   positional clauses initializes a member of its aggregate twice */
bool SemanticAnalysis::overrides_element(SyntaxRef list, sema::Class c)
{
    OwnedArray<SyntaxElement> clauses;
    OwnedArray<uint32_t> packs;
    DesignationSet designations;
    if (!is_aggregate(c) || list_clauses(list, clauses, packs, designations) !=
                                AnalysisResult::WellFormed)
        return false;
    if (!designations.any)
        return false;
    OwnedArray<AggregateClassElement> elements;
    aggregate_class_elements(c, elements);
    OwnedArray<bool> initialized;
    initialized.resize(elements.size());
    for (bool &b : initialized)
        b = false;
    size_t at = 0;
    for (size_t i = 0; i < clauses.size(); i++) {
        const ClauseDesignation d = designations.of[i];
        if (d.count) {
            /* one ". identifier" of the class's own member */
            SyntaxElement designator = designations.pool[d.first];
            if (d.count != 1 || designator.is_token() || designator.size() != 2)
                return false;
            SyntaxElement name = last_element(designator.elements());
            if (!name.is_token() ||
                tokens[name.token()].kind != TokenKind::Identifier)
                return false;
            at = 0;
            while (at < elements.size() &&
                   (!elements[at].member ||
                    entity_table[elements[at].member.value()].name !=
                        tokens.identifier(name.token())))
                at++;
        }
        if (at >= elements.size())
            return false;
        /* brace elision: a clause without braces may initialize only a
           part of an aggregate element; left to the initialization */
        if (!d.count && !clauses[i].is(SyntaxKind::BracedInitList)) {
            if (!elements[at].member)
                return false;
            const struct Type &e =
                type_table[entity_table[elements[at].member.value()]
                               .type.unqualified()];
            /* (B{1} for a member of class B is that whole member) */
            bool whole = e.kind == Type::Kind::ClassType &&
                         is_cast_to(clauses[i], entity_table[e.entity].name);
            if (e.kind == Type::Kind::Array ||
                (e.kind == Type::Kind::ClassType && !whole))
                return false;
        }
        if (initialized[at])
            return true;
        initialized[at++] = true;
    }
    return false;
}

/* [over.ics.list]: whether an initializer list can convert to target */
bool SemanticAnalysis::list_sequence_possible(SyntaxRef list,
                                              QualifiedType target)
{
    const struct Type &t = type_table[target.unqualified()];
    QualifiedType element = target;
    if (t.kind == Type::Kind::ClassType) {
        if (!initializer_list_element(target, element))
            return !overrides_element(list, class_of(target));
    } else if (t.kind == Type::Kind::Array) {
        element = t.operand;
    } else {
        return true;
    }
    /* /5: each element of an initializer_list of a class converts to it
       by itself, where the initialization of the backing array could elide
       braces (set::insert({point, upper}) of a set of aggregates) */
    if (t.kind == Type::Kind::ClassType &&
        type_table[element.unqualified()].kind == Type::Kind::ClassType)
        return list_elements_convert(list, element);
    /* /5: nor does a string-literal convert to an arithmetic element of
       an initializer_list ({""} is not the backing array's initializer:
       std::string{""} calls the const char* constructor) */
    if (t.kind == Type::Kind::ClassType &&
        type_table[element.unqualified()].kind == Type::Kind::Fundamental) {
        OwnedArray<SyntaxElement> elements;
        OwnedArray<uint32_t> expansions;
        if (list_clauses(list, elements, expansions) !=
            AnalysisResult::WellFormed)
            return true;
        bool has_string = false;
        for (SyntaxElement item : elements)
            has_string =
                has_string ||
                (item.is_token() &&
                 tokens[item.token()].kind == TokenKind::Literal &&
                 tokens[item.token()].literal == LiteralKind::StringLiteral);
        return !has_string;
    }
    if (type_table[element.unqualified()].kind != Type::Kind::Array)
        return true;
    OwnedArray<SyntaxElement> clauses;
    OwnedArray<uint32_t> packs;
    if (list_clauses(list, clauses, packs) != AnalysisResult::WellFormed)
        return true;
    bool possible = true;
    for (SyntaxElement clause : clauses) {
        if (clause.is(SyntaxKind::BracedInitList)) {
            possible = possible && list_sequence_possible(clause, element);
            continue;
        }
        bool string =
            clause.is_token() &&
            tokens[clause.token()].kind == TokenKind::Literal &&
            tokens[clause.token()].literal == LiteralKind::StringLiteral;
        possible = possible && string;
    }
    return possible;
}

/* whether no element of list that is an expression has no implicit
   conversion to the class target ([over.ics.list]/5) */
/* a clause of a list, or the pattern of a pack expansion for its element
   pack ([temp.variadic]/7; no_expansion when it is none) */
AnalysisResult SemanticAnalysis::expansion_expression(SyntaxElement clause,
                                                      uint32_t pack,
                                                      ExpressionMeaning &e)
{
    bool expanded = pack != no_expansion;
    uint32_t element = 0;
    if (expanded)
        element = pack;
    ExpansionScope scope(*this, expanded, element);
    return expression(clause, e);
}

bool SemanticAnalysis::list_elements_convert(SyntaxRef list,
                                             QualifiedType target)
{
    OwnedArray<SyntaxElement> clauses;
    OwnedArray<uint32_t> packs;
    if (list_clauses(list, clauses, packs) != AnalysisResult::WellFormed)
        return true;
    for (size_t i = 0; i < clauses.size(); i++) {
        if (clauses[i].is(SyntaxKind::BracedInitList) ||
            clauses[i].is(SyntaxKind::DesignatedInitializerClause))
            continue;
        ConversionSequence s;
        s.kind = ConversionSequence::Form::Unknown;
        probe_substitution([&] {
            ExpressionMeaning e;
            if (expansion_expression(clauses[i], packs[i], e) ==
                    AnalysisResult::WellFormed &&
                e.node)
                s = implicit_conversion_sequence(
                    e, QualifiedType::make(target.unqualified(), cv_none),
                    true);
        });
        if (s.kind == ConversionSequence::Form::Bad)
            return false;
    }
    return true;
}

/* whether the braced-init-list list is a designated-initializer-list
   ([dcl.init.list]/1) */
static bool designated_list(SyntaxElement list)
{
    bool designated = false;
    for (SyntaxElement item : list.elements()) {
        designated = item.is(SyntaxKind::DesignatedInitializerList) ||
                     item.is(SyntaxKind::DesignatedInitializerClause);
        if (designated)
            break;
    }
    return designated;
}

/*
 * [over.ics.list]/2: "If the parameter type is a class X and the
 * initializer list has a single element of type cv U, where U is X or a
 * class derived from X, the implicit conversion sequence is the one
 * required to initialize the parameter from that element"; every other
 * list converts to X by a user-defined conversion sequence
 */
bool SemanticAnalysis::list_is_identity(SyntaxElement list, sema::Declared x)
{
    OwnedArray<SyntaxElement> clauses;
    OwnedArray<uint32_t> packs;
    if (designated_list(list) ||
        list_clauses(list, clauses, packs) != AnalysisResult::WellFormed ||
        clauses.size() != 1 || clauses[0].is(SyntaxKind::BracedInitList))
        return false;
    ExpressionMeaning e;
    AnalysisResult r = AnalysisResult::IllFormed;
    probe_substitution(
        [&] { r = expansion_expression(clauses[0], packs[0], e); });
    if (r != AnalysisResult::WellFormed || !e.node)
        return false;
    const struct Type &t = type_table[e.type.unqualified()];
    if (t.kind != Type::Kind::ClassType)
        return false;
    bool ambiguous = false;
    return t.entity == x ||
           base_step(class_or_none(e.type), class_of(x), ambiguous);
}

/*
 * [over.ics.list]/10: "if the parameter type is not a class: if the
 * initializer list has one element that is not itself an initializer
 * list, the implicit conversion sequence is the one required to convert
 * the element to the parameter type ... if the initializer list has no
 * elements, the implicit conversion sequence is the identity conversion";
 * unknown for a reference, and bad else
 */
SemanticAnalysis::ConversionSequence
SemanticAnalysis::list_scalar_sequence(SyntaxElement list, QualifiedType to)
{
    ConversionSequence s;
    Type::Kind kind = type_table[to.unqualified()].kind;
    OwnedArray<SyntaxElement> clauses;
    OwnedArray<uint32_t> packs;
    s.kind = ConversionSequence::Form::Unknown;
    if (kind == Type::Kind::LvalueReference ||
        kind == Type::Kind::RvalueReference)
        return s;
    if (designated_list(list)) {
        s.kind = ConversionSequence::Form::Bad;
        return s;
    }
    if (list_clauses(list, clauses, packs) != AnalysisResult::WellFormed)
        return s;
    if (clauses.empty()) {
        s.kind = ConversionSequence::Form::Standard;
        s.from_list = true;
        return s;
    }
    if (clauses.size() != 1 || clauses[0].is(SyntaxKind::BracedInitList)) {
        s.kind = ConversionSequence::Form::Bad;
        return s;
    }
    return list_element_sequence(clauses[0], packs[0], to);
}

/* [dcl.init.list]/3.9: "if T is a reference type ... and the initializer
   list has a single element of a type reference-related to T, the reference
   is initialized from that element" directly: an rvalue reference binds no
   lvalue ([dcl.init.ref]/5.4.4) */
bool SemanticAnalysis::list_element_is_lvalue_of(SyntaxElement list,
                                                 QualifiedType to)
{
    OwnedArray<SyntaxElement> clauses;
    OwnedArray<uint32_t> packs;
    if (list_clauses(list, clauses, packs) != AnalysisResult::WellFormed ||
        clauses.size() != 1 || clauses[0].is(SyntaxKind::BracedInitList))
        return false;
    ExpressionMeaning e;
    AnalysisResult r = AnalysisResult::IllFormed;
    probe_substitution(
        [&] { r = expansion_expression(clauses[0], packs[0], e); });
    return r == AnalysisResult::WellFormed && e.node &&
           e.category == ValueCategory::Lvalue &&
           e.type.unqualified() == to.unqualified();
}

/* the sequence of a list's single element, clause, to the type to */
SemanticAnalysis::ConversionSequence
SemanticAnalysis::list_element_sequence(SyntaxElement clause, uint32_t pack,
                                        QualifiedType to)
{
    ConversionSequence s;
    s.kind = ConversionSequence::Form::Unknown;
    probe_substitution([&] {
        ExpressionMeaning e;
        if (expansion_expression(clause, pack, e) ==
                AnalysisResult::WellFormed &&
            e.node)
            s = implicit_conversion_sequence(e, to, false);
    });
    s.from_list = true;
    return s;
}

/*
 * [over.ics.list]/5 and /6: the worst conversion necessary to convert an
 * element of clauses to element, the identity when there is none; bad when
 * one has no conversion, unknown when analysis cannot tell.  An element
 * that is itself a braced-init-list is followed only to a class.
 */
SemanticAnalysis::ConversionSequence SemanticAnalysis::list_elements_sequence(
    const OwnedArray<SyntaxElement> &clauses, const OwnedArray<uint32_t> &packs,
    QualifiedType element, bool user_defined,
    Optional<const ExpressionMeaning &> known)
{
    /* (the elements as template argument deduction analysed them: a copy,
       the analyses below add to braced_elements) */
    OwnedArray<ExpressionMeaning> analysed;
    if (known && known.value().braced_known)
        for (uint32_t i = 0; i < known.value().braced_count; i++)
            analysed.append(braced_elements[known.value().braced_first + i]);
    ConversionSequence unknown;
    unknown.kind = ConversionSequence::Form::Unknown;
    ConversionSequence bad;
    Type::Kind of = type_table[element.unqualified()].kind;
    bool of_class = of == Type::Kind::ClassType;
    bool scalar = of_class || of == Type::Kind::Pointer ||
                  of == Type::Kind::Enumeration ||
                  (of == Type::Kind::Fundamental &&
                   fundamental_of(element) != FundamentalType::Void);
    if (!scalar)
        return unknown;
    ConversionSequence worst;
    worst.kind = ConversionSequence::Form::Standard;
    for (size_t at = 0; at < clauses.size(); at++) {
        SyntaxElement clause = clauses[at];
        if (clause.is(SyntaxKind::DesignatedInitializerClause))
            return unknown;
        if (analysed.size() == clauses.size() && analysed[at].node &&
            !clause.is(SyntaxKind::BracedInitList)) {
            /* analysed once, outside any substitution (a lambda there
               makes its closure type once) */
            ConversionSequence s = implicit_conversion_sequence(
                analysed[at], element, user_defined);
            if (s.kind == ConversionSequence::Form::Unknown)
                return unknown;
            if (s.kind == ConversionSequence::Form::Bad)
                return bad;
            if (compare_conversions(s, worst) > 0)
                worst = s;
            continue;
        }
        SubstitutionMark mark = mark_substitution();
        if (clause.is(SyntaxKind::BracedInitList)) {
            if (!of_class || packs[at] != no_expansion)
                return unknown;
            /* [over.ics.list]: probe the element's list-initialization */
            InitializedValue value;
            QualifiedType to =
                QualifiedType::make(element.unqualified(), cv_none);
            substituting++;
            overload_probes++;
            AnalysisResult r = list_initialization(clause, to, false, value);
            overload_probes--;
            substituting--;
            bool rolled_back = undo_substitution(mark);
            if (r == AnalysisResult::IllFormed && rolled_back)
                return bad;
            if (r != AnalysisResult::WellFormed)
                return unknown;
            if (!list_sequence_possible(clause, element))
                return bad;
            ConversionSequence s;
            s.kind = ConversionSequence::Form::UserDefined;
            s.target = element;
            if (compare_conversions(s, worst) > 0)
                worst = s;
            continue;
        }
        ExpressionMeaning e;
        substituting++;
        AnalysisResult r = expansion_expression(clause, packs[at], e);
        ConversionSequence s;
        if (r == AnalysisResult::WellFormed && e.node)
            s = implicit_conversion_sequence(e, element, user_defined);
        substituting--;
        undo_substitution(mark);
        if (r != AnalysisResult::WellFormed || !e.node ||
            s.kind == ConversionSequence::Form::Unknown)
            return unknown;
        if (s.kind == ConversionSequence::Form::Bad)
            return bad;
        if (compare_conversions(s, worst) > 0)
            worst = s;
    }
    return worst;
}

/*
 * [over.ics.list]/6: "if the parameter type is 'array of N X' or 'array of
 * unknown bound of X', if there exists an implicit conversion sequence
 * from each element of the initializer list (and from {} in the former
 * case if N exceeds the number of elements in the initializer list) to X,
 * the implicit conversion sequence is the worst such implicit conversion
 * sequence"; none when the list has more than N elements
 * ([dcl.init.aggr]/9).  An element that is itself a braced-init-list, or
 * {} to a class X, is not followed (unknown).
 */
SemanticAnalysis::ConversionSequence
SemanticAnalysis::list_array_sequence(SyntaxElement list, QualifiedType array,
                                      bool user_defined,
                                      Optional<const ExpressionMeaning &> known)
{
    ConversionSequence unknown;
    unknown.kind = ConversionSequence::Form::Unknown;
    const struct Type t = type_table[array.unqualified()];
    if (t.variable_bound)
        return unknown;
    OwnedArray<SyntaxElement> clauses;
    OwnedArray<uint32_t> packs;
    if (list_clauses(list, clauses, packs) != AnalysisResult::WellFormed)
        return unknown;
    ConversionSequence bad;
    if (t.bound_known && clauses.size() > t.bound)
        return bad;
    /* [dcl.init.list]/3.10 (C++20, P0388): a reference to an array of
       unknown bound binds a temporary U x[] H, which an empty list cannot
       declare ([dcl.array]/1); before C++20 there is no such temporary
       ([impl.clang] "cannot convert initializer") */
    if (!t.bound_known && (clauses.empty() || tokens.files.behavior.edition <
                                                  StandardEdition::Cplusplus20))
        return bad;
    /* ([dcl.init.aggr]/9: a class element is not followed for {} past the
       list's elements, when N exceeds their number) */
    if (type_table[t.operand.unqualified()].kind == Type::Kind::ClassType &&
        t.bound_known && clauses.size() < t.bound)
        return unknown;
    ConversionSequence worst =
        list_elements_sequence(clauses, packs, t.operand, user_defined, known);
    if (worst.kind == ConversionSequence::Form::Unknown ||
        worst.kind == ConversionSequence::Form::Bad)
        return worst;
    worst.from_list = true;
    worst.to_array = true;
    worst.list_array = array;
    worst.list_elements = clauses.size();
    return worst;
}

/* [basic.lookup.argdep]/4 in a function that is not templated */
bool SemanticAnalysis::declared_after_source_order(sema::Function e) const
{
    DeclarationIndex d = entity_table[e].first_declaration;
    return d &&
           entity_table.declaration(d).node.first_token() >= source_order.end;
}

bool SemanticAnalysis::declared_past_horizon(sema::Function e,
                                             sema::Scope space) const
{
    DeclarationIndex d = entity_table[e].first_declaration;
    return entity_table[e].enclosing == space && d &&
           entity_table.declaration(d).node.first_token() > lookup_horizon;
}

void SemanticAnalysis::overload_set(Optional<sema::Function> e,
                                    OwnedArray<sema::Function> &out) const
{
    size_t first = out.size();
    for (sema::Declared overload : overloads_of(index_of(e))) {
        /* a class's copy of a base's function stands for it, and a copy of
           a copy (a class template's specialization of its pattern's) too:
           the function at the end of the chain, which is the one defined
           (V8's TracedReference<T>::Reset() chose a copy: a symbol nothing
           defined, called at address 0) */
        sema::Declared current = overload;
        while (entity_table[current].details().using_shadow_of)
            current =
                declared_of(entity_table[current].details().using_shadow_of);
        bool seen = false;
        for (sema::Function other : out)
            if (other == current)
                seen = true;
        /* [namespace.udecl]/15 (C++20 /14): "When a using-declarator brings
           declarations from a base class into a derived class, member
           functions ... in the derived class override and/or hide member
           functions ... with the same name, parameter-type-list,
           cv-qualification, and ref-qualifier (if any) in a base class
           (rather than conflicting)": the chain of a derived class's name
           ends with the base's functions its using-declaration introduced,
           after the class's own, and one of them with the signature of a
           function before it in the chain is hidden */
        const Entity &x = entity_table[current];
        if (x.kind == Entity::Kind::Function &&
            entity_table[x.enclosing].kind == Entity::Kind::ClassType)
            for (size_t i = first; i < out.size() && !seen; i++) {
                const Entity &y = entity_table[out[i]];
                if (y.enclosing != x.enclosing &&
                    y.kind == Entity::Kind::Function && y.same_qualifiers(x) &&
                    y.conversion_function == x.conversion_function &&
                    same_parameters(type_table, y.type.unqualified(),
                                    x.type.unqualified()))
                    seen = true;
            }
        if (!seen)
            out.append(function_of(current));
    }
}

namespace
{

using Sequence = SemanticAnalysis::ConversionSequence;

/* a candidate's state: [over.match.viable] */
enum class Viability : uint8_t { NotViable, Viable, Unknown };

} // namespace

AnalysisResult SemanticAnalysis::best_viable_function(
    SyntaxRef at, const OwnedArray<OverloadCandidate> &candidates,
    Optional<const ExpressionMeaning &> object,
    const OwnedArray<ExpressionMeaning> &arguments, size_t &chosen,
    Optional<bool &> none_viable, bool user_defined,
    Optional<const OwnedArray<SyntaxElement> &> written_arguments,
    Optional<sema::Class> list_class)
{
    /* (ranking asks whether classes are complete: no requirement) */
    return with_value(querying, querying + 1, [&] {
        return ranked_function(at, candidates, object, arguments, chosen,
                               none_viable, user_defined, written_arguments,
                               list_class);
    });
}

AnalysisResult SemanticAnalysis::ranked_function(
    SyntaxRef at, const OwnedArray<OverloadCandidate> &candidates,
    Optional<const ExpressionMeaning &> object,
    const OwnedArray<ExpressionMeaning> &arguments, size_t &chosen,
    Optional<bool &> none_viable, bool user_defined,
    Optional<const OwnedArray<SyntaxElement> &> written_arguments,
    Optional<sema::Class> list_class)
{
    size_t n = arguments.size();
    /* each candidate's conversion sequences: the implicit object
       parameter's (any object when there is none), then the arguments' */
    size_t width = n + 1;
    OwnedArray<Sequence> ics;
    OwnedArray<Viability> state;
    OwnedArray<bool> relies_on_unknown;
    for (const OverloadCandidate &c : candidates) {
        const struct Type f = type_table[c.type.unqualified()];
        size_t count = f.parameter_count;
        /* a member candidate's first argument is for its implicit object
           parameter ([over.match.oper]/3): its parameters are for the
           arguments after it */
        size_t first = 0;
        if (c.member)
            first = 1;
        size_t defaults = 0;
        if (c.function)
            defaults =
                visible_default_arguments(function_of(c.function.value()));
        /* default arguments that are not known: the candidate is taken to
           have them until an argument given rules it out */
        bool assumed =
            c.function &&
            defaults_unknown_here(function_of(c.function.value())) &&
            n < count + first &&
            !(entity_table[c.function].details().unknown_defaults_through &&
              n >= first + entity_table[c.function]
                               .details()
                               .unknown_defaults_through);
        /* (the parameters before the first declared with one have none) */
        if (assumed)
            defaults = count -
                       entity_table[c.function].details().unknown_defaults_from;
        Viability v = Viability::Viable;
        /* [over.match.viable]/2: "If there are m arguments in the list, all
           candidate functions having exactly m parameters are viable.  A
           candidate function having fewer than m parameters is viable only
           if it has an ellipsis in its parameter list.  ...  A candidate
           function having more than m parameters is viable only if all
           parameters following the mth have default arguments." */
        if (n < first || n - first + defaults < count ||
            (n - first > count && !f.variadic) ||
            (c.function &&
             constraint_unsatisfied_now(function_of(c.function.value()))))
            v = Viability::NotViable;
        if (at && at == address_of_set_call && c.function &&
            entity_table[c.function].nonstatic_member)
            v = Viability::NotViable;
        Sequence s;
        s.kind = Sequence::Form::Standard;
        s.any_object = true;
        if (object && c.function && v == Viability::Viable)
            s = object_sequence(object.value(),
                                function_of(c.function.value()));
        ics.append(s);
        size_t base = ics.size();
        ics.extend(n);
        for (size_t i = 0; i < n; i++) {
            /* [over.match.oper]/3.4: a synthesized candidate with the order
               of its two parameters reversed takes the arguments the other
               way round; the sequences are kept by argument */
            size_t k = i;
            if (c.reversed)
                k = n - 1 - i;
            const ExpressionMeaning &argument = arguments[k];
            Sequence a;
            if (v == Viability::NotViable) {
                a.kind = Sequence::Form::Bad;
            } else if (i < first) {
                /* [over.match.funcs]/5: the implied object argument */
                a = object_sequence(argument, function_of(c.function.value()));
            } else if (i - first < count) {
                /* [over.match.viable]/3: "for F to be a viable function,
                   there shall exist for each argument an implicit
                   conversion sequence ([over.best.ics]) that converts that
                   argument to the corresponding parameter of F." */
                QualifiedType target =
                    type_table.parameters(c.type.unqualified())[i - first];
                if (written_arguments && written_arguments.value()[k].is(
                                             SyntaxKind::BracedInitList)) {
                    QualifiedType list_target = target;
                    const struct Type tr = type_table[target.unqualified()];
                    /* (an array's cv-qualifiers are its elements',
                       [basic.type.qualifier]/3) */
                    QualifiedType referred = tr.operand;
                    referred = element_type(referred);
                    if (tr.kind == Type::Kind::RvalueReference ||
                        (tr.kind == Type::Kind::LvalueReference &&
                         referred.cv().has(cv_const)))
                        list_target = QualifiedType::make(
                            tr.operand.unqualified(), cv_none);
                    if (designated_list(written_arguments.value()[k]) &&
                        type_table[list_target.unqualified()].kind ==
                            Type::Kind::ClassType &&
                        entity_table[type_table[list_target.unqualified()]
                                         .entity]
                            .details()
                            .size &&
                        !is_aggregate(class_of(list_target))) {
                        /* [over.ics.list]/2 (C++20): "If the initializer
                           list is a designated-initializer-list, a
                           conversion is only possible if the parameter has
                           an aggregate type" */
                        a.kind = Sequence::Form::Bad;
                    } else if (list_class && i == first &&
                               type_table[list_target.unqualified()].kind ==
                                   Type::Kind::ClassType &&
                               type_table[list_target.unqualified()].entity ==
                                   index_of(list_class) &&
                               !list_is_identity(written_arguments.value()[k],
                                                 list_class.value())) {
                        /* [over.best.ics]/4: "user-defined conversion
                           sequences are not considered" for this
                           parameter, of a copy or move constructor */
                        a.kind = Sequence::Form::Bad;
                    } else if (type_table[list_target.unqualified()].kind ==
                               Type::Kind::ClassType) {
                        /* [over.ics.list]: probe class list initialization.
                           The selected parameter is copy-list-initialized
                           in call_with or construct. */
                        /* /5: to an initializer_list<X>, the worst
                           conversion of an element to X, "user-defined ...
                           even in the context of a call to an
                           initializer-list constructor".  Asked first: an
                           element with none (std::true_type to
                           std::false_type) makes no list_initialization */
                        Sequence elements;
                        elements.kind = Sequence::Form::Unknown;
                        QualifiedType element;
                        OwnedArray<SyntaxElement> clauses;
                        OwnedArray<uint32_t> packs;
                        if (initializer_list_element(list_target, element) &&
                            list_clauses(written_arguments.value()[k], clauses,
                                         packs) == AnalysisResult::WellFormed &&
                            !list_is_identity(
                                written_arguments.value()[k],
                                declared_of(
                                    type_table[list_target.unqualified()]
                                        .entity)))
                            elements = list_elements_sequence(
                                clauses, packs, element, true, argument);
                        SubstitutionMark mark = mark_substitution();
                        InitializedValue value;
                        AnalysisResult r = AnalysisResult::IllFormed;
                        bool rolled_back = true;
                        if (elements.kind != Sequence::Form::Bad) {
                            /* [over.best.ics]/1, [basic.def.odr]/4: forming
                               the sequence odr-uses no constructor (the
                               one a candidate not chosen would call is not
                               instantiated: its body may be ill-formed) */
                            substituting++;
                            overload_probes++;
                            unevaluated++;
                            r = list_initialization(
                                written_arguments.value()[k], list_target,
                                false, value);
                            unevaluated--;
                            overload_probes--;
                            substituting--;
                            rolled_back = undo_substitution(mark);
                        }
                        if (r == AnalysisResult::WellFormed &&
                            !list_sequence_possible(
                                written_arguments.value()[k], list_target)) {
                            a.kind = Sequence::Form::Bad;
                        } else if (r == AnalysisResult::WellFormed) {
                            bool to_reference =
                                tr.kind == Type::Kind::LvalueReference ||
                                tr.kind == Type::Kind::RvalueReference;
                            bool bound_to_element = false;
                            const sema::Class to_class = class_of(list_target);
                            if (list_is_identity(written_arguments.value()[k],
                                                 to_class)) {
                                /* [over.ics.list]/2: "the one required to
                                   initialize the parameter from that
                                   element" */
                                a = list_scalar_sequence(
                                    written_arguments.value()[k], list_target);
                                /* [dcl.init.list]/3: a reference to a type
                                   reference-related to the element's binds
                                   to the element itself, an rvalue reference
                                   to no lvalue ([over.ics.ref]/3) */
                                OwnedArray<SyntaxElement> sole;
                                OwnedArray<uint32_t> sole_pack;
                                if (to_reference &&
                                    list_clauses(written_arguments.value()[k],
                                                 sole, sole_pack) ==
                                        AnalysisResult::WellFormed) {
                                    a = list_element_sequence(
                                        sole[0], sole_pack[0], target);
                                    bound_to_element = true;
                                }
                            } else {
                                /* where the elements are not followed, and
                                   to another class (/7, /8), a user-defined
                                   one */
                                a = elements;
                                if (a.kind == Sequence::Form::Unknown) {
                                    a.kind = Sequence::Form::UserDefined;
                                    a.target = list_target;
                                    if (semantics[value.node].kind ==
                                        SemanticNode::Kind::Construct)
                                        a.function =
                                            semantics[value.node].entity_b();
                                }
                                a.from_list = true;
                                a.to_initializer_list =
                                    list_initializer_list(list_target);
                            }
                            if (to_reference && !bound_to_element) {
                                a.reference = true;
                                a.binds_rvalue = true;
                                a.rvalue_reference =
                                    tr.kind == Type::Kind::RvalueReference;
                            }
                        } else if (r != AnalysisResult::IllFormed ||
                                   !rolled_back) {
                            a.kind = Sequence::Form::Unknown;
                            a.user_defined_if_viable = true;
                        }
                    } else if (type_table[list_target.unqualified()].kind ==
                               Type::Kind::Array) {
                        a = list_array_sequence(written_arguments.value()[k],
                                                list_target, user_defined,
                                                argument);
                    } else if (argument.node) {
                        a = implicit_conversion_sequence(argument, target,
                                                         user_defined);
                    } else if (list_class ||
                               scalar_type(list_target.unqualified())) {
                        /* a scalar parameter's list: {} for an enumeration,
                           T{{0}} to T(int) */
                        a = list_scalar_sequence(written_arguments.value()[k],
                                                 list_target);
                        bool to_reference =
                            tr.kind == Type::Kind::LvalueReference ||
                            tr.kind == Type::Kind::RvalueReference;
                        bool element_lvalue = list_element_is_lvalue_of(
                            written_arguments.value()[k], list_target);
                        if (tr.kind == Type::Kind::RvalueReference &&
                            a.kind != Sequence::Form::Bad && element_lvalue)
                            a.kind = Sequence::Form::Bad;
                        /* [over.ics.rank]/3.2.3: a reference binding an
                           rvalue is better as an rvalue reference */
                        if (to_reference && a.kind != Sequence::Form::Bad &&
                            a.kind != Sequence::Form::Unknown &&
                            !element_lvalue) {
                            a.reference = true;
                            a.binds_rvalue = true;
                            a.rvalue_reference =
                                tr.kind == Type::Kind::RvalueReference;
                        }
                    }
                } else if (argument.overload_name) {
                    a = overload_set_sequence(argument, target, user_defined);
                } else if (c.builtin ==
                               OverloadCandidate::Builtin::ContextualBool &&
                           class_operand(argument)) {
                    /* [over.built]/23, [conv]/4: an explicit conversion
                       function too */
                    a = user_defined_conversion(argument, target, true);
                } else {
                    a = implicit_conversion_sequence(argument, target,
                                                     user_defined);
                }
            } else {
                /* [over.ics.ellipsis]/1: "An ellipsis conversion sequence
                   occurs when an argument in a function call is matched
                   with the ellipsis parameter specification of the function
                   called" */
                a.kind = Sequence::Form::Ellipsis;
            }
            /* [over.ics.rank]/3.1: any conversion of a braced-init-list
               argument is a list-initialization sequence ([over.ics.list]) */
            if (written_arguments && k < written_arguments.value().size() &&
                written_arguments.value()[k].is(SyntaxKind::BracedInitList))
                a.from_list = true;
            ics[base + k] = a;
        }
        for (size_t i = 0; i <= n && v != Viability::NotViable; i++) {
            const Sequence &a = ics[ics.size() - width + i];
            if (a.kind == Sequence::Form::Bad)
                v = Viability::NotViable;
            else if (a.kind == Sequence::Form::Unknown)
                v = Viability::Unknown;
        }
        if (v == Viability::Viable && c.function && !c.template_index &&
            entity_table[c.function].gnu_flags.has(GnuFlag::EnableIf)) {
            ConditionAnswer answer = enable_if_answer(
                at, function_of(c.function.value()), c.type, arguments);
            if (answer == ConditionAnswer::Fails)
                v = Viability::NotViable;
            else if (answer == ConditionAnswer::Unknown &&
                     (candidates.size() > 1 || arguments.size() < count))
                v = Viability::Unknown;
            /* (a lone candidate called with all its arguments, whose
               condition they cannot answer, is called as without it: an
               overload set supplies one; a default argument's value is not
               known yet) */
        }
        if (v == Viability::Viable && c.template_index &&
            function_templates[c.template_index].unanalysed_enable_if)
            v = Viability::Unknown;
        relies_on_unknown.append(assumed && v != Viability::NotViable);
        state.append(v);
    }
    auto conversion_specialization = [&](const OverloadCandidate &c) {
        if (c.second.kind != Sequence::Form::Standard)
            return InstantiationRef();
        return entity_table[c.function].instantiation;
    };
    /* an unknown sequence at its best */
    Sequence best_case;
    best_case.kind = Sequence::Form::Standard;
    /* the best a user-defined one can be ([over.ics.rank]/2: worse than any
       standard conversion sequence) */
    Sequence best_user_defined;
    best_user_defined.kind = Sequence::Form::UserDefined;
    auto at_best = [&](size_t candidate, size_t i) -> const Sequence & {
        const Sequence &s = ics[candidate * width + i];
        if (s.kind == Sequence::Form::Unknown) {
            if (s.user_defined_if_viable)
                return best_user_defined;
            return best_case;
        }
        return s;
    };
    /* [over.match.best]/2: "a viable function F1 is defined to be a better
       function than another viable function F2 if for all arguments i,
       ICSi(F1) is not a worse conversion sequence than ICSi(F2), and then
       (2.1) for some argument j, ICSj(F1) is a better conversion sequence
       than ICSj(F2)"; /1: "ICS1(F) is defined such that it is not a worse
       or better conversion sequence than ICS1(G) when F is a static member
       function" (compare_conversions) */
    bool order_unknown = false;
    /* [temp.func.order]/3: x alone is "originally a non-static member",
       so partial ordering inserts its object parameter */
    auto object_inserted = [&](const OverloadCandidate &x,
                               const OverloadCandidate &y) {
        return x.member && !y.member && x.function &&
               entity_table[x.function].nonstatic_member;
    };
    auto better = [&](size_t f1, size_t f2) {
        /* [impl.clang] a string literal converted to char* ([diff.lex]/3)
           makes a function worse than any that needs no such conversion */
        bool writing1 = false, writing2 = false;
        for (size_t i = 0; i < width; i++) {
            writing1 |= ics[f1 * width + i].string_literal_to_char_pointer;
            writing2 |= ics[f2 * width + i].string_literal_to_char_pointer;
        }
        bool cxx03 =
            !tokens.files.behavior.has(LanguageFeature::ListInitialization);
        /* [impl.clang] (but than a copy or move constructor fed by a
           user-defined conversion: clang does not take that one,
           pr28050) */
        auto converting_copy = [&](size_t f) {
            const Optional<sema::Function> k = candidates[f].function;
            /* (slot 0 is the object's: the source is the first argument) */
            if (!k || width < 2 ||
                at_best(f, 1).kind != Sequence::Form::UserDefined)
                return false;
            return entity_table[k.value()].special ==
                       Entity::SpecialMember::Constructor &&
                   copy_or_move_constructor(
                       entity_table[k.value()].enclosing.to_class(), k.value());
        };
        if (writing1 != writing2 && !cxx03 && !converting_copy(f1) &&
            !converting_copy(f2))
            return writing2;
        bool some = false;
        for (size_t i = 0; i < width; i++) {
            const Sequence &s1 = at_best(f1, i), &s2 = at_best(f2, i);
            int c = 0;
            /* CWG 83 (C++03 [over.ics.rank]/3): of two standard sequences
               otherwise alike, the one without the deprecated string
               literal to char* conversion is better */
            if (cxx03 && s1.kind == Sequence::Form::Standard &&
                s2.kind == Sequence::Form::Standard && s1.rank == s2.rank &&
                s1.string_literal_to_char_pointer !=
                    s2.string_literal_to_char_pointer) {
                c = -1;
                if (s1.string_literal_to_char_pointer)
                    c = 1;
            } else {
                c = compare_conversions(s1, s2);
            }
            if (c > 0)
                return false;
            if (c < 0)
                some = true;
        }
        if (some)
            return true;
        const OverloadCandidate &x = candidates[f1], &y = candidates[f2];
        /* (2.2) "the context is an initialization by user-defined conversion
           ... and the standard conversion sequence from the return type of
           F1 to the destination type ... is a better conversion sequence" */
        const bool converts = x.second.kind == Sequence::Form::Standard &&
                              y.second.kind == Sequence::Form::Standard;
        if (converts) {
            if (const int c = compare_conversions(x.second, y.second))
                return c < 0;
        }
        /* [impl.clang] (CWG2327): in a direct-initialization a constructor
           before a conversion function */
        if (user_defined && x.second.kind != y.second.kind)
            return y.second.kind == Sequence::Form::Standard;
        /* (a conversion function template's specialization: 2.4, 2.5) */
        const InstantiationRef made_x = conversion_specialization(x);
        const InstantiationRef made_y = conversion_specialization(y);
        if ((made_x || x.template_index) != (made_y || y.template_index) &&
            (made_x || made_y))
            return !made_x && !x.template_index;
        if (made_x && made_y)
            return conversion_template_order(
                       template_name_of(
                           index_of(instantiations[made_x].template_entity)),
                       template_name_of(index_of(
                           instantiations[made_y].template_entity))) > 0;
        /* (2.4) "F1 is not a function template specialization and F2 is a
           function template specialization"; (2.5) "F1 and F2 are
           function template specializations, and the function template
           for F1 is more specialized than the template for F2 according
           to the partial ordering rules described in [temp.func.order]" */
        if (!x.template_index && y.template_index)
            return true;
        /* [temp.func.order]/3 (CWG2445): with a synthesized candidate of
           reversed parameters, "the order of the function parameters in
           its template is reversed" for the ordering */
        /* two member templates, one reversed: the implicit object
           parameter of each stands against the other's parameter, which,
           depending on a template parameter, gives a unique type no class
           matches: neither is at least as specialized */
        auto takes_dependent = [&](const OverloadCandidate &c) {
            QualifiedType t =
                entity_table[function_templates[c.template_index].entity].type;
            return type_table[t.unqualified()].parameter_count == 1 &&
                   depends_on_template_parameter(
                       type_table.parameters(t.unqualified())[0]);
        };
        /* (2.4) "F1 is not a function template specialization and F2 is":
           a deduction-guide declared with no template-head
           (Foo(int) -> Foo<X>, no template parameter) is a non-template
           function, an implicit guide or a guide template is a template
           ([over.match.class.deduct]/1) */
        if (x.template_index && y.template_index) {
            const FunctionTemplate &gx = function_templates[x.template_index];
            const FunctionTemplate &gy = function_templates[y.template_index];
            if (gx.guide_of && gy.guide_of && !gx.implicit_guide &&
                gx.parameter_count == 0 && gy.parameter_count != 0)
                return true;
        }
        bool crossed = x.template_index && y.template_index && x.member &&
                       y.member && x.reversed != y.reversed &&
                       takes_dependent(x) && takes_dependent(y);
        if (x.template_index && y.template_index &&
            x.template_index != y.template_index && !crossed) {
            /* (an order analysis cannot tell is neither: the final check
               below makes the call unsupported) */
            bool unknown = false;
            /* (two member candidates' first argument is the object's,
               the same class's implicit object parameter, [temp.func.order]/3) */
            int order = function_template_order(
                x.template_index, y.template_index, n - (x.member && y.member),
                unknown, x.reversed, y.reversed, OrderingContext::Call,
                object_inserted(x, y), object_inserted(y, x));
            if (x.reversed != y.reversed && unknown) {
                order_unknown = true;
                return false;
            }
            if (!unknown && order != 0)
                return order > 0;
        }
        /* (2.10) "F1 is generated from a deduction-guide ([over.match.class.
           deduct]) and F2 is not": a deduction-guide a program declares is
           better than an implicit one of a constructor */
        if (x.template_index && y.template_index) {
            const FunctionTemplate &fx = function_templates[x.template_index];
            const FunctionTemplate &fy = function_templates[y.template_index];
            if (fx.guide_of && !fx.implicit_guide && fy.guide_of &&
                fy.implicit_guide)
                return true;
            /* (2.11) "F1 is generated from a non-template constructor and
               F2 is generated from a constructor template" */
            if (fx.implicit_guide && fy.implicit_guide &&
                !fx.guide_of_template && fy.guide_of_template)
                return true;
        }
        /* [ext:gnu_attributes] [impl.clang] a function with clang's
           enable_if (a true condition: libc++'s _LIBCPP_PREFERRED_OVERLOAD)
           is better than one without, where (2.4)-(2.11) have not ordered
           them: not a template's specialization than a non-template */
        bool template_against_non_template =
            x.template_index && !y.template_index;
        if (x.function && y.function && !template_against_non_template &&
            entity_table[x.function].gnu_flags.has(GnuFlag::EnableIf) &&
            !entity_table[y.function].gnu_flags.has(GnuFlag::EnableIf))
            return true;
        /* [ext:gnu_attributes] [impl.clang] glibc's _FORTIFY_SOURCE wrappers
           (open(const char *, int) overloadable beside the variadic open):
           clang takes the wrapper for its pass_object_size parameter; the
           wrapper only checks, and vcc calls the library function */
        if (x.function && y.function &&
            !entity_table[x.function].gnu_flags.has(GnuFlag::Overloadable) &&
            entity_table[y.function].gnu_flags.has(GnuFlag::Overloadable) &&
            signature(x.function.value()).variadic())
            return true;
        /* (2.6) "F1 is a constructor for a class D, F2 is a constructor
           for a base class B of D, and for all arguments the corresponding
           parameters of F1 and F2 have the same type": F2 is one D
           inherits ([namespace.udecl]/16) */
        /* (of two templates, those partial ordering leaves equal) */
        auto unordered_templates = [&] {
            if (!x.template_index || !y.template_index)
                return false;
            bool unknown = false;
            return function_template_order(x.template_index, y.template_index,
                                           n - (x.member && y.member), unknown,
                                           false, false, OrderingContext::Call,
                                           object_inserted(x, y),
                                           object_inserted(y, x)) == 0 &&
                   !unknown;
        };
        if (x.function && y.function &&
            entity_table[x.function].special ==
                Entity::SpecialMember::Constructor &&
            ((!x.template_index && !y.template_index) ||
             unordered_templates()) &&
            !entity_table[x.function].details().inherited_constructor &&
            /* (inherited: a declaration of D's, or a base's constructor
               template specialization) */
            ((entity_table[y.function].details().inherited_constructor &&
              entity_table[x.function].enclosing ==
                  entity_table[y.function].enclosing) ||
             (y.template_index &&
              derived_from(entity_table[x.function].enclosing.to_class(),
                           entity_table[y.function].enclosing.to_class())))) {
            CheckedSpan<const QualifiedType> p1 =
                signature(x.function.value()).parameters();
            CheckedSpan<const QualifiedType> p2 =
                signature(y.function.value()).parameters();
            size_t count1 = signature(x.function.value()).parameter_count();
            size_t count2 = signature(y.function.value()).parameter_count();
            bool same = true;
            for (size_t i = 0; i < n && same; i++)
                if (i >= count1 || i >= count2 ||
                    p1[i].unqualified() != p2[i].unqualified())
                    same = false;
            if (same)
                return true;
        }
        /* (2.7, n4861 /2.5) "F1 and F2 are non-template functions with the
           same parameter-type-lists ([over.match.funcs]/4), and F1 is more
           constrained than F2": a function with a trailing requires-clause
           against one with none, or one whose clause subsumes the other's
           ([temp.constr.order]) */
        if (x.function && y.function && !x.template_index &&
            !y.template_index && entity_table[x.function].trailing_requires &&
            (!entity_table[y.function].trailing_requires ||
             member_constraint_order(function_of(x.function.value()),
                                     function_of(y.function.value())) > 0) &&
            /* ([impl.clang]: the object parameter's qualifiers aside) */
            entity_table[x.function].nonstatic_member ==
                entity_table[y.function].nonstatic_member) {
            TypeIndex t1 = entity_table[x.function].type.unqualified();
            TypeIndex t2 = entity_table[y.function].type.unqualified();
            CheckedSpan<const QualifiedType> p1 = type_table.parameters(t1);
            CheckedSpan<const QualifiedType> p2 = type_table.parameters(t2);
            /* ([dcl.fct]/5: an ellipsis is part of the list: f() and
               f(...) differ) */
            bool same = type_table[t1].parameter_count ==
                            type_table[t2].parameter_count &&
                        type_table[t1].variadic == type_table[t2].variadic;
            for (uint32_t i = 0; same && i < type_table[t1].parameter_count;
                 i++)
                if (p1[i] != p2[i])
                    same = false;
            if (same)
                return true;
        }
        /* (2.8) "F2 is a rewritten candidate ([over.match.oper]) and F1 is
           not"; (2.9) "F1 and F2 are rewritten candidates, and F2 is a
           synthesized candidate with reversed order of parameters and F1
           is not" */
        const OverloadCandidate &a = candidates[f1], &b = candidates[f2];
        /* [impl.clang] a static operator(), whose object no conversion ranks,
           is better than a surrogate call function */
        if (b.builtin == OverloadCandidate::Builtin::Surrogate && a.function)
            return true;
        if (b.rewritten && !a.rewritten)
            return true;
        return a.rewritten && b.rewritten && b.reversed && !a.reversed;
    };
    size_t w = candidates.size();
    bool unknown = false;
    for (size_t i = 0; i < candidates.size(); i++) {
        if (state[i] == Viability::Unknown)
            unknown = true;
        if (state[i] != Viability::Viable)
            continue;
        if (w == candidates.size() || better(i, w))
            w = i;
    }
    if (w == candidates.size()) {
        if (unknown)
            return not_supported_because(
                at, "over.best.ics",
                "no viable function while a candidate's viability is unknown");
        if (none_viable) {
            none_viable.value() = true;
            return AnalysisResult::WellFormed;
        }
        OwnedBuffer rule;
        auto add = [&](const char *text) {
            common::buffer_append(rule.get(), text, strlen(text));
        };
        add("overload resolution fails when there is no viable function");
        for (const OverloadCandidate &c : candidates)
            if (c.function && entity_table[c.function].name) {
                add(" for '");
                spell_name(entity_table[c.function].name, rule);
                add("'");
                break;
            }
        add(", and the invocation is ill-formed");
        common::buffer_append(rule.get(), "", 1);
        AnalysisResult failed = ill_formed(at, rule.data(), "over.match");
        /* a candidate's note: the first argument it cannot take */
        for (size_t i = 0; i < candidates.size(); i++) {
            const OverloadCandidate &c = candidates[i];
            if (!c.function)
                continue;
            /* an implicit member has no declaration: its class's */
            TokenIndex declared =
                declaring_token(declared_of(c.function.value()));
            if (!declared && !entity_table[c.function].enclosing.is_global())
                declared = declaring_token(
                    declared_of(entity_table[c.function].enclosing));
            SourceLocation here = tokens.location(declared);
            if (constraint_unsatisfied_now(function_of(c.function.value()))) {
                diagnostics.issue(DiagnosticId::SemaCandidateConstraints, here);
                continue;
            }
            size_t count = type_table[c.type.unqualified()].parameter_count;
            size_t first = 0;
            if (c.member)
                first = 1;
            /* as the viability check: visible default arguments count */
            size_t defaults =
                visible_default_arguments(function_of(c.function.value()));
            bool too_many =
                n - first > count && !type_table[c.type.unqualified()].variadic;
            if (too_many || n - first + defaults < count) {
                diagnostics.issue(DiagnosticId::SemaCandidateArity, here)
                    << static_cast<int64_t>(count)
                    << static_cast<int64_t>(n - first);
                continue;
            }
            size_t bad = n;
            for (size_t k = first; k < n && k - first < count; k++)
                if (ics[i * width + 1 + k].kind == Sequence::Form::Bad) {
                    bad = k;
                    break;
                }
            if (bad == n) {
                diagnostics.issue(DiagnosticId::SemaCandidate, here);
                continue;
            }
            size_t k = bad;
            if (c.reversed)
                k = n - 1 - bad;
            OwnedBuffer from, to;
            spell_type_name(arguments[k].type, from);
            spell_type_name(
                type_table.parameters(c.type.unqualified())[bad - first], to);
            diagnostics.issue(DiagnosticId::SemaCandidateConversion, here)
                    .text(from.data(), from.size())
                    .text(to.data(), to.size())
                << static_cast<int64_t>(bad - first + 1);
        }
        return failed;
    }
    /* default arguments that are not known matter only where such a
       candidate is chosen, or is not worse than the one chosen */
    for (size_t i = 0; i < candidates.size(); i++)
        if (relies_on_unknown[i] && (i == w || !better(w, i))) {
            /* [temp.inst]/5: the chosen function's instantiate here, and one
               that failed for these arguments is an error */
            if (i == w && candidates[w].function &&
                entity_table[candidates[w].function].defaults_ill_formed)
                return ill_formed(at,
                                  "a call needs a default argument whose "
                                  "instantiation is ill-formed",
                                  "temp.inst");
            return not_supported_because(
                at, "dcl.fct.default",
                "a call relying on default arguments that are not known");
        }
    if (candidates[w].late)
        for (size_t i = 0; i < candidates.size(); i++)
            if (state[i] != Viability::NotViable && !candidates[i].late &&
                candidates[i].function != candidates[w].function)
                return not_supported_because(
                    at, "temp.dep.candidate",
                    "a function declared after the template that is better "
                    "than one declared before it");
    /* [temp.func.order]/6: two specializations of unconstrained function
       templates that partial ordering finds equally specialized
       ([temp.deduct.partial]/10) are indistinguishable, so
       [over.match.best]/2's "otherwise the call is ill-formed" applies (a
       tie an analysis cannot tell, or one that constraints may break, is
       not this) */
    auto unconstrained_tie = [&](size_t f1, size_t f2) {
        const OverloadCandidate &x = candidates[f1], &y = candidates[f2];
        if (!x.template_index || !y.template_index ||
            x.template_index == y.template_index)
            return false;
        bool order_unknown2 = false;
        int order = function_template_order(
            x.template_index, y.template_index, n - (x.member && y.member),
            order_unknown2, false, false, OrderingContext::Call,
            object_inserted(x, y), object_inserted(y, x));
        if (order_unknown2 || order != 0 || !x.function || !y.function)
            return false;
        /* the specializations take the same parameter types, so every
           argument's conversion sequence is the same: nothing else in
           [over.match.best]/2 can separate them */
        const sema::FunctionType tx = signature(x.function.value());
        const sema::FunctionType ty = signature(y.function.value());
        /* ([temp.func.order]/3.1: a parameter the call has no argument for
           takes no part, its default argument or pack element aside) */
        size_t given = n - (x.member && y.member);
        if (tx.parameter_count() != ty.parameter_count() &&
            (tx.parameter_count() < given || ty.parameter_count() < given ||
             tx.variadic() || ty.variadic()))
            return false;
        uint32_t compared = tx.parameter_count();
        common::keep_min(compared, ty.parameter_count());
        if (compared > given)
            compared = static_cast<uint32_t>(given);
        CheckedSpan<const QualifiedType> px =
            signature(x.function.value()).parameters();
        CheckedSpan<const QualifiedType> py =
            signature(y.function.value()).parameters();
        if (!substituting || order_unknown) {
            for (uint32_t k = 0; k < compared; k++)
                if (px[k] != py[k])
                    return false;
        }
        /* a function's own return type or parameter written with decltype
           may fail substitution ([temp.deduct]/8), which the candidate
           set here does not always see: the tie is then not claimed.
           Likewise a constructor a derived class inherits
           ([over.match.best]/2.6). */
        if (entity_table[x.function].special ==
                Entity::SpecialMember::Constructor &&
            entity_table[x.function].enclosing !=
                entity_table[y.function].enclosing)
            return false;
        std::array<const TemplateRef, 2> both = {x.template_index,
                                                 y.template_index};
        for (TemplateRef t : both) {
            SyntaxRef d = function_templates[t].declaration;
            if (template_head_constrained(d) || trailing_constraint(d) ||
                uses_decltype(d))
                return false;
        }
        return true;
    };
    /* [over.match.best]/2: "If there is exactly one viable function that is
       a better function than all other viable functions, then it is the
       one selected by overload resolution; otherwise the call is
       ill-formed." */
    for (size_t i = 0; i < candidates.size(); i++) {
        if (i == w || state[i] != Viability::Viable)
            continue;
        if (candidates[i].function &&
            candidates[i].function == candidates[w].function &&
            candidates[i].rewritten == candidates[w].rewritten &&
            candidates[i].reversed == candidates[w].reversed)
            continue;
        if (!better(w, i) &&
            (candidates[w].builtin != OverloadCandidate::Builtin::None ||
             candidates[i].builtin != OverloadCandidate::Builtin::None))
            return ill_formed(at,
                              "the operator is ambiguous: a built-in candidate "
                              "and another one are equally good",
                              "over.match.oper");
        /* a member that is no template against a non-member candidate:
           [over.match.best]/2 prefers neither unless its conversions are
           no worse, so crosswise ones are an ambiguity (clang's error too,
           reversed or not, as in libc++'s optional == against a class
           derived from optional with a member operator==, where it makes a
           constraint unsatisfied) */
        bool member_against_free = false;
        if (candidates[w].function && candidates[i].function) {
            auto member = [&](size_t k) {
                sema::Scope in = entity_table[candidates[k].function].enclosing;
                return entity_table[in].kind == Entity::Kind::ClassType;
            };
            member_against_free =
                member(w) != member(i) &&
                ((member(w) && !candidates[w].template_index) ||
                 (member(i) && !candidates[i].template_index));
        }
        if (!better(w, i) && !member_against_free &&
            (candidates[w].rewritten || candidates[i].rewritten)) {
            /* [impl.clang] an ambiguity a reversed candidate makes is
               resolved for the non-reversed one (-Wambiguous-reversed-operator) */
            if (!substituting &&
                candidates[w].reversed != candidates[i].reversed) {
                if (candidates[w].reversed)
                    w = i;
                continue;
            }
            return not_supported_because(
                at, "over.match.oper",
                "an ambiguity involving a rewritten operator candidate");
        }
        /* [over.match.best]/2: each better on some argument and worse on
           another is neither better than the other, whatever partial
           ordering says (2.5 only orders functions /2.1 leaves equal) */
        bool crosswise = false;
        {
            bool some_better = false, some_worse = false;
            for (size_t k = 0; k < width; k++) {
                int c = compare_conversions(at_best(w, k), at_best(i, k));
                if (c < 0)
                    some_better = true;
                if (c > 0)
                    some_worse = true;
            }
            crosswise = some_better && some_worse;
        }
        /* [over.match.best]/2, [temp.func.order]/6: every conversion
           alike and partial ordering known to order neither (no
           constraints before C++20 can break the tie): ambiguous, as
           g(T) beside g(T&) for a float lvalue */
        bool known_tie = false;
        if (!better(w, i) && !member_against_free && !crosswise &&
            candidates[w].template_index && candidates[i].template_index &&
            candidates[w].template_index != candidates[i].template_index &&
            !candidates[w].reversed && !candidates[i].reversed &&
            !candidates[w].rewritten && !candidates[i].rewritten &&
            !order_unknown &&
            tokens.files.behavior.edition < StandardEdition::Cplusplus20) {
            /* (each argument converted by indistinguishable standard
               sequences, to the same type where either binds a reference:
               an array's reference against its decayed pointer is ordered
               by what analysis does not follow yet; cwg1391's a(T, short)
               beside a(T *, char)) */
            bool alike = true;
            for (size_t k = 0; k < width; k++) {
                const Sequence &a = ics[w * width + k], &b = ics[i * width + k];
                bool same_target =
                    a.target.unqualified() == b.target.unqualified();
                if (a.kind != Sequence::Form::Standard ||
                    b.kind != Sequence::Form::Standard ||
                    (!same_target && (a.reference || b.reference)) ||
                    compare_conversions(a, b) != 0)
                    alike = false;
            }
            const OverloadCandidate &x = candidates[w], &y = candidates[i];
            /* (a constructor, or a template whose decltype or constraints
               may fail substitution unseen, is left as before) */
            for (size_t c : {w, i}) {
                const OverloadCandidate &o = candidates[c];
                SyntaxRef d = function_templates[o.template_index].declaration;
                if (!o.function ||
                    entity_table[o.function].special ==
                        Entity::SpecialMember::Constructor ||
                    template_head_constrained(d) || trailing_constraint(d) ||
                    uses_decltype(d))
                    alike = false;
            }
            bool tie_unknown = false;
            int order = function_template_order(
                x.template_index, y.template_index, n - (x.member && y.member),
                tie_unknown, false, false, OrderingContext::Call,
                object_inserted(x, y), object_inserted(y, x));
            known_tie = alike && !tie_unknown && order == 0;
        }
        if (known_tie)
            return ill_formed(at,
                              "the call is ambiguous: no viable function "
                              "is better than every other",
                              "over.match.best");
        if (!better(w, i) && !member_against_free && !crosswise &&
            (candidates[w].template_index || candidates[i].template_index) &&
            !unconstrained_tie(w, i))
            /* two specializations neither more specialized (or partial
               ordering analysis cannot tell): clang's ambiguity, not
               claimed */
            return ill_formed(at,
                              "the call is ambiguous: partial ordering does "
                              "not separate the specializations",
                              "temp.func.order");
        /* (two user-defined conversions by different functions are among
           them: [over.ics.rank]/3.3 ranks those by one function) */
        if (!better(w, i))
            return ill_formed(at,
                              "overload resolution fails when no viable "
                              "function is better than all other viable "
                              "functions, and the invocation is ill-formed",
                              "over.match.best");
    }
    for (size_t i = 0; i < candidates.size(); i++)
        if (state[i] == Viability::Unknown && !better(w, i))
            return not_supported_because(at, "over.best.ics",
                                         "a candidate of unknown viability "
                                         "that the best one does not beat");
    if (order_unknown)
        return not_supported_because(
            at, "temp.func.order",
            "a best function that depends on an unknown partial ordering");
    /* [conv.ptr]/3: a base class that is
       ambiguous makes the selected function's call ill-formed, though the
       conversion ranked as any other ([over.best.ics]/6) */
    for (size_t i = 0; i < width; i++)
        if (ics[w * width + i].ambiguous_base)
            return ill_formed(at,
                              "a function that converts to an ambiguous base "
                              "class is selected as the best viable function",
                              "conv.ptr");
    /* [over.best.ics]/10: "If a function that uses the ambiguous conversion
       sequence is selected as the best viable function, the call will be
       ill-formed" */
    for (size_t i = 0; i < width; i++)
        if (ics[w * width + i].ambiguous)
            return ill_formed(at,
                              "a function that uses an ambiguous conversion "
                              "sequence is selected as the best viable "
                              "function, and the call is ill-formed",
                              "over.best.ics");
    chosen = w;
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
