/*
 * check-control.cpp: the types of blocks, branches and loops
 * (reference.statements, .expressions.if, .match, .loop).
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* ---- the type of several expressions ---- */

/* the fn pointer that a function's name or a closure is coerced to, or null */
Type *Checker::pointer_to(Type *callable)
{
    callable = TypeTable::known(callable);
    if (callable->is(Type::Kind::Closure) && !callable->is_coroutine())
        return types.function(callable->closure->parameters,
                              callable->closure->result, {});
    if (!callable->is(Type::Kind::Definition))
        return nullptr;
    SignatureTypes signature = program.signature_of(callable);
    Convention convention = callable->function->convention();
    if (callable->function->features & ~features)
        convention.is_unsafe = true;
    return types.function(signature.parameters, signature.result, convention);
}

/* `&&str`, then `&str`: the earlier ones become what e, the later, is */
bool Checker::join_references(Join &j, Expression *e)
{
    Type *later = TypeTable::known(e->type);
    if (j.references.empty() || !later->is(Type::Kind::Reference))
        return false;
    for (Expression *earlier : j.references)
        if (!coerce(earlier, later))
            return false;
    j.type = later;
    return true;
}

/* e is one of j's: a value of j's type, or it does not end */
void Checker::join(Join &j, Expression *e, Type *expected)
{
    if (j.is_demanded) {
        demand(e, j.type);
        return;
    }
    if (j.type)
        expected = j.type;
    check(e, expected);
    /* (reference.type-coercions.least-upper-bound) */
    Type *pointer = pointer_to(e->type);
    if (pointer && !j.callables.empty() &&
        TypeTable::known(e->type) != j.type) {
        /* (an unsafe fn, if one of them is) */
        Convention convention = pointer->convention;
        for (const Expression *callable : j.callables)
            if (const Type *of = pointer_to(callable->type))
                convention.is_unsafe =
                    convention.is_unsafe || of->convention.is_unsafe;
        pointer =
            types.function(pointer->arguments, pointer->element, convention);
        for (Expression *callable : j.callables)
            if (!coerce(callable, pointer))
                mismatch(callable->at, pointer, callable->type);
        j.type = pointer;
        j.callables.clear();
    }
    /* (a function's name, then a pointer to one) */
    if (!j.callables.empty() &&
        TypeTable::known(e->type)->is(Type::Kind::Function)) {
        for (Expression *callable : j.callables)
            if (!coerce(callable, e->type))
                mismatch(callable->at, e->type, callable->type);
        j.type = TypeTable::known(e->type);
        j.callables.clear();
    }
    /* (a *mut T, then a *const T: both are a *const T) */
    const Type *later = TypeTable::known(e->type);
    if (j.type && j.type->is(Type::Kind::Pointer) && j.type->is_mutable &&
        later->is(Type::Kind::Pointer) && !later->is_mutable)
        j.type = types.pointer(j.type->element, false);
    /* (a &T, then a *const T) */
    if (j.type && j.type->is(Type::Kind::Reference) &&
        later->is(Type::Kind::Pointer) && !j.references.empty()) {
        for (Expression *reference : j.references)
            if (!coerce(reference, e->type))
                mismatch(reference->at, e->type, reference->type);
        j.type = TypeTable::known(e->type);
        j.references.clear();
    }
    if (TypeTable::known(e->type)->is(Type::Kind::Never))
        j.endless.push_back(e);
    else if (!j.type)
        j.type = TypeTable::known(e->type);
    else if (!coerce(e, j.type) && !join_references(j, e))
        mismatch(e->at, j.type, e->type);
    if (later->is(Type::Kind::Reference))
        j.references.push_back(e);
    if (pointer && j.type == TypeTable::known(e->type))
        j.callables.push_back(e);
}

Type *Checker::joined(Join &j)
{
    if (!j.type)
        return types.never;
    for (Expression *e : j.endless)
        adjust(e, Adjustment::Diverges, j.type);
    return j.type;
}

/* ---- blocks ---- */

/* demanded: the value is coerced to expected, where it is made */
Type *Checker::check_block(Block *b, Type *expected, bool demanded)
{
    if (b->refused)
        unit.unsupported(b->at, b->refused);
    size_t outer = scope.size();
    Module *around = environment.block;
    environment.block = b->scope;
    if (b->scope && b->scope->is_block && b->scope->first) {
        auto *place = unit.pool.make<Local>();
        place->block = b->scope;
        scope.push_back(place);
    }
    bool before = ended;
    ended = false;
    const Constness was_from = called_from;
    for (Statement &s : b->statements) {
        check_statement(s);
        /* (a constant runs nothing behind it, so what is called there need not
           be const: rustc asks what is left of the flow) */
        if (ended)
            called_from = Constness::Never;
    }
    Type *t = types.unit_type;
    if (b->tail && demanded) {
        demand(b->tail, expected);
        t = used_type(b->tail);
    } else if (b->tail) {
        t = check(b->tail, expected);
    } else if (ended) {
        t = types.never;
    }
    ended = ended || before;
    called_from = was_from;
    scope.resize(outer);
    environment.block = around;
    return t;
}

/* whether p says nothing of the type it is matched with */
static bool fits_any(const Pattern &p)
{
    if (p.kind == Pattern::Kind::Wildcard)
        return true;
    if (p.kind == Pattern::Kind::Binding)
        return !p.element || fits_any(*p.element);
    bool fits = p.kind == Pattern::Kind::Or;
    for (const Pattern *alternative : p.alternatives)
        fits = fits && fits_any(*alternative);
    return fits;
}

void Checker::check_statement(Statement &s)
{
    if (s.defines) {
        auto *place = unit.pool.make<Local>();
        place->macro = s.defines;
        scope.push_back(place);
        return;
    }
    if (!s.pattern) {
        if (s.has_semicolon && unit.has_levels && !environment.module->in_core)
            discarded.push_back(s.value);
        if (s.has_semicolon)
            check(s.value, nullptr);
        else
            demand(s.value, types.unit_type);
        return;
    }
    Type *t = nullptr;
    const uint32_t failures = unit.failures();
    if (s.value && !environment.module->in_core)
        lets.push_back(&s);
    if (!s.value) {
        t = types.unknown();
        if (s.annotation)
            t = written_type(*s.annotation);
        destructured.push_back({.pattern = s.pattern});
        pattern_scope = scope.size();
        is_in_let = true;
        check_whole_pattern(s.pattern, t);
        is_in_let = false;
        for (size_t i = pattern_scope; i < scope.size(); i++)
            scope[i]->is_late = true;
        return;
    }
    if (s.annotation) {
        t = written_type(*s.annotation);
        demand(s.value, t);
    } else {
        t = check(s.value, nullptr);
    }
    const bool diverges =
        TypeTable::known(s.value->type)->is(Type::Kind::Never);
    if (diverges && !s.annotation) {
        /* what else is said of the variable, and of `let (a, b) = return;`
           the pattern */
        t = types.unknown();
        adjust(s.value, Adjustment::Diverges, t);
    } else if (diverges && fits_any(*s.pattern)) {
        /* `let _: _ = return;`: nothing else says of what type */
        if (TypeTable::known(t)->is(Type::Kind::Unknown))
            static_cast<void>(types.unify(t, types.never));
    }
    if (s.otherwise) {
        bool before = ended;
        Type *other = check_block(s.otherwise, nullptr, false);
        /* (`Err(1)?` gives whatever is asked for) */
        if (TypeTable::known(other)->is(Type::Kind::Unknown))
            static_cast<void>(types.unify(other, types.never));
        if (!TypeTable::known(other)->is(Type::Kind::Never))
            unit.error(s.otherwise->at, "E0308",
                       "`else` clause of `let...else` does not diverge");
        ended = before;
    }
    destructured.push_back({.pattern = s.pattern,
                            .value = s.value,
                            .may_fail = s.otherwise != nullptr});
    pattern_scope = scope.size();
    is_in_let = !s.otherwise;
    check_matched(s.value, s.pattern, t);
    is_in_let = false;
    for (size_t i = pattern_scope; i < scope.size(); i++)
        scope[i]->is_doubtful = unit.failures() != failures;
}

/* ---- if, match ---- */

/* `match return { 1 => a }`: a value of any type */
Type *Checker::matched_type(Expression *e)
{
    if (!TypeTable::known(e->type)->is(Type::Kind::Never) ||
        e->adjustment != Adjustment::None || is_place(e))
        return e->type;
    Type *any = types.unknown();
    adjust(e, Adjustment::Diverges, any);
    return any;
}

/* `a && let p = b && c`: what the patterns name stays in scope */
void Checker::check_condition(Expression *e)
{
    if (e->is_parenthesized || (e->kind != Expression::Kind::Let &&
                                e->kind != Expression::Kind::LogicalAnd)) {
        demand(e, types.boolean);
        return;
    }
    if (depth > deepest_nesting || port::stack_guard_low()) {
        unit.unsupported(e->at, "a condition of this many parts");
        return;
    }
    expressions.push_back(e);
    e->adjustment = Adjustment::None;
    e->adjusted = nullptr;
    e->type = types.boolean;
    if (e->kind == Expression::Kind::LogicalAnd) {
        depth++;
        check_condition(e->left);
        bool before = ended;
        check_condition(e->right);
        ended = before;
        depth--;
        return;
    }
    check(e->left, nullptr);
    pattern_scope = scope.size();
    check_matched(e->left, e->pattern, matched_type(e->left));
}

/* branches whose type is asked for but not known yet say it themselves, all of
   them (`infer(if a { f } else { g })`) */
Type *Checker::said_by_branches(Expression *e, Type *wanted, Join &j)
{
    if (!j.type)
        return types.never;
    Type *made = joined(j);
    if (!types.unify(wanted, made))
        mismatch(e->at, wanted, made);
    return wanted;
}

static bool is_unsaid(Type *t)
{
    t = TypeTable::known(t);
    return t->is(Type::Kind::Unknown) && t->unknown == Type::Unknown::Any;
}

/* what an assert!() became */
static bool is_of_assertion(const Unit &unit, Location at)
{
    if (!at.expansion)
        return false;
    const MacroRules *of = unit.expansions[at.expansion].macro;
    if (!of || !of->name)
        return false;
    std::string_view name(unit.text_of(of->name),
                          static_cast<size_t>(unit.length_of(of->name)));
    if (name.starts_with("debug_"))
        name.remove_prefix(strlen("debug_"));
    return name == "assert" || name == "assert_eq" || name == "assert_ne";
}

/* an `if` that has no `else`, whose value would be ().  wanted: what is asked
   of it, if anything is (reference.expressions.if.type) */
Type *Checker::check_without_else(Location at, Expression *value, Type *wanted)
{
    const uint32_t failures = unit.failures();
    bool is_unit = false;
    if (wanted && !is_unsaid(wanted)) {
        demand(value, wanted);
        is_unit = types.unify(wanted, types.unit_type);
    } else {
        check(value, wanted);
        is_unit = coerce(value, types.unit_type);
    }
    if (is_unit)
        return types.unit_type;
    if (unit.failures() != failures)
        return types.unknown();
    if (is_of_assertion(unit, at))
        unit.error(at, "E0308", "mismatched types: an assertion is no value");
    else
        unit.error(at, "E0317", "`if` may be missing an `else` clause");
    return types.unknown();
}

Type *Checker::check_if(Expression *e, Type *expected, bool demanded)
{
    const bool says_type = demanded && is_unsaid(expected);
    size_t outer = scope.size();
    check_condition(e->left);
    bool before = ended;
    if (!e->right) {
        /* (without an else its value is ()) */
        Type *wanted = nullptr;
        if (demanded)
            wanted = expected;
        Type *value = check_without_else(e->at, e->third, wanted);
        scope.resize(outer);
        ended = before;
        return value;
    }
    Join j;
    j.is_demanded = demanded && !says_type;
    if (j.is_demanded)
        j.type = expected;
    Choice choice{.condition = e->left, .then = expressions.size()};
    join(j, e->third, expected);
    choice.otherwise = expressions.size();
    scope.resize(outer);
    bool first_ends = ended;
    ended = before;
    join(j, e->right, expected);
    choice.end = expressions.size();
    choices.push_back(choice);
    bool ends = first_ends && ended;
    ended = before || ends;
    if (demanded && ends && !says_type)
        return expected;
    if (says_type)
        return said_by_branches(e, expected, j);
    return joined(j);
}

Type *Checker::check_match(Expression *e, Type *expected, bool demanded)
{
    check(e->left, nullptr);
    Type *matched = e->left->type;
    if (!e->arms.empty())
        matched = matched_type(e->left);
    bool before = ended, ends = true;
    const bool says_type = demanded && is_unsaid(expected);
    Join j;
    j.is_demanded = demanded && !says_type;
    if (j.is_demanded)
        j.type = expected;
    const bool lacks_else =
        e->is_if && e->arms[1].body->kind == Expression::Kind::Tuple;
    /* (every arm's pattern may say what is matched, which the guards and the
       values ask) */
    const size_t outer = scope.size();
    OwnedArray<Local *> named;
    OwnedArray<size_t> ends_at;
    pattern_scope = outer;
    for (Arm &arm : e->arms) {
        ended = before;
        check_matched(e->left, arm.pattern, matched);
        for (size_t i = outer; i < scope.size(); i++)
            named.push_back(scope[i]);
        ends_at.push_back(named.size());
        scope.resize(outer);
        if (lacks_else)
            break;
    }
    size_t next = 0;
    for (uint32_t n = 0; n < e->arms.count; n++) {
        Arm &arm = e->arms[n];
        ended = before;
        for (; next < ends_at[n]; next++)
            scope.push_back(named[next]);
        pattern_scope = outer;
        if (arm.guard)
            check_condition(arm.guard);
        ended = before;
        if (lacks_else) {
            Type *wanted = nullptr;
            if (demanded)
                wanted = expected;
            Type *value = check_without_else(e->at, arm.body, wanted);
            check(e->arms[1].body, nullptr);
            check_whole_pattern(e->arms[1].pattern, matched);
            scope.resize(outer);
            ended = before;
            return value;
        }
        join(j, arm.body, expected);
        ends = ends && ended;
        scope.resize(outer);
    }
    ended = before || ends;
    /* (without arms it is of a type without values) */
    if (e->arms.empty())
        return types.never;
    if (says_type)
        return said_by_branches(e, expected, j);
    return joined(j);
}

/* ---- loops ---- */

Type *Checker::check_loop(Expression *e, Type *expected, bool demanded)
{
    size_t outer = scope.size();
    Join j;
    OpenLoop open{.loop = e, .outer = loops};
    e->broken = false;
    const bool was_ended = ended;
    loops = &open;
    if (e->kind == Expression::Kind::While) {
        open.is_in_condition = true;
        check_condition(e->left);
        open.is_in_condition = false;
    } else {
        j.is_demanded = demanded;
        if (e->takes_returns)
            j.type = result;
        else if (demanded)
            j.type = expected;
        else if (e->is_try_block)
            j.type = types.unknown(); /* (a `?` in it may say it) */
        open.join = &j;
    }
    bool before = ended;
    Type *body = check_block(e->block, types.unit_type, true);
    if (!TypeTable::known(body)->is(Type::Kind::Never) &&
        !types.unify(body, types.unit_type))
        mismatch(e->block->at, types.unit_type, body);
    ended = before;
    loops = open.outer;
    scope.resize(outer);
    if (e->kind == Expression::Kind::While) {
        /* (while { break 'a } { } goes on behind it) */
        if (e->broken)
            ended = was_ended;
        return types.unit_type;
    }
    if (!e->broken)
        return types.never;
    return joined(j);
}

/* what a for's pattern is matched against, by what it goes through */
Type *Checker::for_element(Expression *e)
{
    Expression *over = e->left;
    e->source = LoopSource::Range;
    e->peeled = 0;
    if (over->kind == Expression::Kind::Range && over->left &&
        (over->right || !over->is_inclusive)) {
        expressions.push_back(over);
        over->type = types.unit_type;
        over->adjustment = Adjustment::None;
        over->adjusted = nullptr;
        Type *element = check(over->left, nullptr);
        if (over->right) {
            check(over->right, element);
            if (!types.unify(element, over->right->type))
                mismatch(over->right->at, element, over->right->type);
        }
        return element;
    }
    Type *t = settled(check(over, nullptr));
    if (t->is(Type::Kind::Array)) {
        e->source = LoopSource::Elements;
        return t->element;
    }
    if (t->is(Type::Kind::Reference)) {
        Type *of = settled(t->element);
        if (of->is(Type::Kind::Array) || of->is(Type::Kind::Slice)) {
            e->source = LoopSource::References;
            return types.reference(of->element, t->is_mutable);
        }
    }
    e->source = LoopSource::Iterator;
    /* (`let mut last = None;` before the loops says it later) */
    const bool is_open = program.into_iterator_trait && t->is_open();
    if (is_open || (program.into_iterator_trait &&
                    !program.satisfies(t, *program.iterator_trait) &&
                    program.satisfies(t, *program.into_iterator_trait))) {
        e->add_more(unit.pool).helpers[0] =
            instance(program.method_of(*program.into_iterator_trait, 0, t));
        t = settled(program.signature_of(e->more().helpers[0]).result);
    }
    const Trait &iterator = *program.iterator_trait;
    if (!is_open &&
        (t->is(Type::Kind::Unknown) || !program.satisfies(t, iterator))) {
        Spelled spelled(types, t);
        unit.error(over->at, "E0277", "`%s` is not an iterator",
                   spelled.c_str());
        return types.unknown();
    }
    e->callee = instance(program.method_of(iterator, 0, t));
    /* (next's result is an Option of the element) */
    Type *option = settled(program.signature_of(e->callee).result);
    return option->arguments[0];
}

Type *Checker::check_for(Expression *e)
{
    size_t outer = scope.size();
    Type *element = for_element(e);
    pattern_scope = outer;
    check_whole_pattern(e->pattern, element);
    destructured.push_back({.pattern = e->pattern});
    OpenLoop open{.loop = e, .outer = loops};
    e->broken = false;
    loops = &open;
    bool before = ended;
    Type *body = check_block(e->block, types.unit_type, true);
    if (!TypeTable::known(body)->is(Type::Kind::Never) &&
        !types.unify(body, types.unit_type))
        mismatch(e->block->at, types.unit_type, body);
    ended = before;
    loops = open.outer;
    scope.resize(outer);
    return types.unit_type;
}

/* whether a jump's label is the loop's, as find_local() says of variables */
bool Checker::is_label(const Expression &jump, const Expression &loop) const
{
    if (jump.name != loop.name)
        return false;
    uint32_t expansion = unit.site(jump.name_at.expansion);
    const uint32_t wanted = unit.site(loop.name_at.expansion);
    while (expansion != wanted && expansion) {
        const Expansion &e = unit.expansions[expansion];
        const Module *m = e.macro->scope;
        while (m && m != loop.block->scope)
            m = m->parent;
        if (!m)
            return false;
        expansion = unit.site(e.outside);
    }
    return expansion == wanted;
}

/* return, break, continue */
Type *Checker::check_jump(Expression *e)
{
    if (e->kind == Expression::Kind::Return) {
        const OpenLoop *body = loops;
        while (body && !body->loop->takes_returns)
            body = body->outer;
        e->loop = nullptr;
        if (body) {
            e->loop = body->loop;
            body->loop->broken = true;
        }
        if (!result && e->is_tail)
            unit.error(e->at, "E0572",
                       "become statement outside of function body");
        else if (!result)
            unit.error(e->at, "E0572",
                       "return statement outside of a function");
        else if (e->is_tail)
            check_become(e);
        else if (e->left)
            demand(e->left, result);
        else if (!types.unify(types.unit_type, result))
            unit.error(e->at, "E0069",
                       "`return;` in a function whose return type is not `()`");
        return types.never;
    }
    OpenLoop *target = loops;
    while (e->name && target && !is_label(*e, *target->loop))
        target = target->outer;
    while (!e->name && target &&
           (target->loop->is_try_block != e->is_try_block ||
            (target->loop->takes_returns && !e->is_try_block)))
        target = target->outer;
    if (!e->name && target && target->is_in_condition) {
        unit.error(e->at, "E0590",
                   "`break` or `continue` with no label in the condition of a "
                   "`while` loop");
        if (e->left)
            check(e->left, nullptr);
        return types.never;
    }
    if (!target) {
        const char *code = "E0268";
        if (closure)
            code = "E0267";
        const OpenLoop *around = loops_around;
        while (e->name && around && !is_label(*e, *around->loop))
            around = around->outer;
        if (e->name && around)
            unit.error(e->at, "E0767", "use of unreachable label `%.*s`",
                       unit.length_of(e->name), unit.text_of(e->name));
        if (e->name && !around)
            unit.error(e->at, "E0426", "use of undeclared label `%.*s`",
                       unit.length_of(e->name), unit.text_of(e->name));
        else
            unit.error(e->at, code, "`break` or `continue` outside of a loop");
        if (e->left)
            check(e->left, nullptr);
        return types.never;
    }
    e->loop = target->loop;
    if (!e->name && e->loop->is_labeled_block && !e->is_try_block)
        unit.error(e->at, "E0695",
                   "unlabeled `break` or `continue` inside of a labeled block");
    else if (e->kind == Expression::Kind::Continue && e->loop->is_labeled_block)
        unit.error(e->at, "E0696", "`continue` pointing to a labeled block");
    if (e->kind == Expression::Kind::Continue)
        return types.never;
    target->loop->broken = true;
    if (!target->join) {
        if (e->left) {
            unit.error(e->at, "E0571",
                       "`break` with value from a `while` or `for` loop");
            check(e->left, nullptr);
        }
    } else if (e->left) {
        join(*target->join, e->left, nullptr);
    } else if (!target->join->type) {
        target->join->type = types.unit_type;
    } else if (!types.unify(types.unit_type, target->join->type)) {
        mismatch(e->at, target->join->type, types.unit_type);
    }
    return types.never;
}

} // namespace rust

} // extern "C++"
