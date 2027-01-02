/*
 * thread-safety.cpp: -Wthread-safety, see thread-safety.h.
 *
 * A body's statements are walked in the order they run, with the locks held
 * at that point.  Where paths meet, the locks are those all of them hold, and
 * one that only some hold is reported.  A lock is named by the declarations
 * that lead to it (s.mu: the variable s, the member mu); an expression that
 * is no such path, a function with a goto, a constructor and a destructor
 * are not analysed, the last two as in clang.
 */
module;

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

module cplusplus;

import :internal;
import :rules_statement;
import :syntax;
import :rules_expression;
import :context;

extern "C++" {

namespace cplusplus::sema
{

namespace
{

/* the declarations that lead to a lock: a variable (none: *this), then
   members.  A pointer and what it points to are one lock, as in clang */
struct LockPath {
    /* a member is known by its name: an attribute in a template names the
       template's member, or one that is not declared yet, and an expression
       the instantiated class's */
    struct Step {
        Optional<DeclarationIndex> declaration;
        Optional<Name> member;

        friend bool operator==(const Step &a, const Step &b)
        {
            return a.member == b.member &&
                   (a.member || a.declaration == b.declaration);
        }
    };
    static constexpr uint32_t most = 8;
    std::array<Step, most> steps{};
    uint32_t count = 0;
    /* (a bit a step: written with ->; not compared) */
    uint32_t arrows = 0;

    bool add(Step step, bool arrow = false)
    {
        if (count == most)
            return false;
        arrows |= uint32_t{arrow} << count;
        steps[count++] = step;
        return true;
    }
    friend bool operator==(const LockPath &a, const LockPath &b)
    {
        return a.count == b.count && a.steps == b.steps;
    }
};

struct HeldLock {
    LockPath path;
    Location at;
    /* the scoped lockable variable that releases it */
    Optional<DeclarationIndex> owner;
    bool shared = false;
    /* acquired again by a scoped lockable variable: each that manages it
       releases it */
    bool acquired_again = false;
    /* assert_capability: nothing here acquired it */
    bool asserted = false;
};

/* the locks held at a point; unreachable: no path leads there */
struct LockSet {
    OwnedArray<HeldLock> held;
    bool reachable = true;

    LockSet copy() const
    {
        LockSet made;
        made.reachable = reachable;
        for (const HeldLock &lock : held)
            made.held.append(lock);
        return made;
    }
    Optional<uint32_t> find(const LockPath &path) const
    {
        for (uint32_t i = 0; i < held.size(); i++)
            if (held[i].path == path)
                return i;
        return none_value;
    }
    void remove(uint32_t i)
    {
        held[i] = held[held.size() - 1];
        held.truncate(held.size() - 1);
    }
};

/* where paths meet, and so where a lock only one of them holds is seen */
enum class Meeting : uint8_t { Join, Loop, End };

enum class Access : uint8_t { Read, Write };

/* whose attributes are read: the arguments of a call, or the function
   analysed itself */
struct Binding {
    /* the function as it was written, whose attributes name its parameters */
    Optional<Function> written;
    Optional<Expression> call;
    Optional<Function> self;
};

class ThreadSafetyAnalysis
{
  public:
    ThreadSafetyAnalysis(Context &context, Function f)
        : context(context), function(f), next(f.where()), closing(f.where())
    {
    }
    void run();

    /* (each_substatement's and each_in_header's visitor) */
    void operator()(Statement s)
    {
        statement(s);
    }
    void add(Optional<Expression> e)
    {
        if (e)
            expression(*e);
    }

  private:
    using Role = LockAttribute::Role;

    /* ---- attributes ---- */
    CheckedSpan<const LockAttribute> attributes_of(Declaration d) const
    {
        return context.lock_attributes_of(d);
    }
    static Function as_written(Function f);
    static Class as_written(Class c);
    CheckedSpan<const LockAttribute::Named> named_locks(Declaration of,
                                                        uint32_t i);
    Optional<uint32_t> attribute(Declaration d, Role role) const;
    bool is_scoped(Type type) const;

    /* ---- paths ---- */
    Optional<LockPath> path(Expression e, const Binding &binding,
                            uint32_t pack_index);
    Optional<LockPath> parameter_path(Variable named, const Binding &binding,
                                      uint32_t pack_index);
    Optional<LockPath> object_path(const Binding &binding);
    bool ends_in_array(const LockPath &path) const;
    template <typename Visit>
    void each_lock(Declaration written, uint32_t i, const Binding &binding,
                   Visit visit);
    void shown(const LockPath &path, DiagnosticText &out) const;
    void kind(const LockPath &path, DiagnosticText &out) const;
    /* what the messages call a lock: mutex 'm' */
    struct Words {
        DiagnosticText kind, name;
        Words(const ThreadSafetyAnalysis &of, const LockPath &path)
        {
            of.kind(path, kind);
            of.shown(path, name);
        }
    };

    /* ---- what the locks held change by ---- */
    void acquire(const LockPath &path, Location at, bool shared,
                 Optional<DeclarationIndex> owner);
    void release(const LockPath &path, Location at, bool shared, bool generic);
    void require(const LockPath &path, Location at, bool shared,
                 const char *doing, const DiagnosticText &what);
    void join(LockSet &into, const LockSet &from, Location at, Meeting meeting);
    void merge(LockSet &into, LockSet &from, Location at);
    void left_behind(const HeldLock &lock, Location at, Meeting meeting);
    void drop_owned(uint32_t from);
    void release_owned(DeclarationIndex owner);
    bool owns(DeclarationIndex owner, const HeldLock &lock) const;

    /* ---- the walk ---- */
    void statement(Statement s);
    void compound(Statement s);
    void selection(Statement s);
    void loop(Statement s);
    void switched(Statement s);
    void guarded(Statement s);
    void declared(Variable v);
    void leave(uint32_t scopes, LockSet &to, Location at, Meeting meeting);
    void expression(Expression e);
    void called(Expression e);
    void branch(Expression condition, LockSet &if_false);
    bool tried(Expression e, LockSet &on_success, LockSet &on_failure);
    void access(Expression e, Access how);
    void access_pointee(Expression pointer, Access how);
    void check_guard(Declaration d, Optional<Expression> object, Access how,
                     Role role, Location at);

    Context &context;
    Function function;
    LockSet locks;
    /* the locks at the returns */
    LockSet at_return;
    /* the innermost loop's or switch's: of its break statements, and of a
       loop's continue statements; and the variables declared outside */
    struct Jumps {
        LockSet breaks, continues;
        uint32_t scoped = 0;
        /* where they lead */
        Location after, begins;
    };
    Optional<Jumps &> breaking, continuing;
    /* the switch's: the locks where its cases begin */
    Optional<LockSet &> cases;
    /* the scoped lockable variables alive, and all the locks each was made
       with (to lock again) */
    OwnedArray<DeclarationIndex> scoped;
    struct Managed {
        DeclarationIndex owner;
        LockPath path;
        bool shared = false;
    };
    OwnedArray<Managed> managed;
    Optional<DeclarationIndex> constructing;
    /* where the statement after this one begins: what is seen there is
       reported there */
    Location next;
    Location closing;
};

/* a label or goto leads anywhere */
bool jumps_anywhere(Statement s)
{
    struct Inner {
        bool found = false;
        void operator()(Statement inner)
        {
            found = found || jumps_anywhere(inner);
        }
    };
    if (s.kind() == StatementKind::Label || s.kind() == StatementKind::Goto ||
        s.kind() == StatementKind::ComputedGoto)
        return true;
    Inner inner;
    each_substatement(s, inner);
    return inner.found;
}

/* ---- attributes ---- */

/* what the function is an instantiation of, at the end of that */
Function ThreadSafetyAnalysis::as_written(Function f)
{
    while (true) {
        Optional<Declaration> from = f.instantiated_from();
        if (auto made = f.specialization(); made && !from)
            from = made->of().pattern();
        if (!from || !from->as_function() || *from == Declaration(f))
            return f;
        f = *from->as_function();
    }
}

Class ThreadSafetyAnalysis::as_written(Class c)
{
    while (auto pattern = c.instantiation_pattern()) {
        if (*pattern == c)
            break;
        c = *pattern;
    }
    return c;
}

Optional<uint32_t> ThreadSafetyAnalysis::attribute(Declaration d,
                                                   Role role) const
{
    CheckedSpan<const LockAttribute> of = attributes_of(d);
    for (uint32_t i = 0; i < of.size(); i++)
        if (of[i].role == role)
            return i;
    return none_value;
}

bool ThreadSafetyAnalysis::is_scoped(Type type) const
{
    auto c = type.as_class();
    return c && attribute(as_written(*c), Role::ScopedCapability);
}

/* the expressions the attribute names locks by, looked up where it was
   written: once */
CheckedSpan<const LockAttribute::Named>
ThreadSafetyAnalysis::named_locks(Declaration of, uint32_t i)
{
    LockAttribute a = attributes_of(of)[i];
    if (a.looked_up)
        return context.locks_named(a);
    ScratchFrame<SyntaxElement> items(context.scratch);
    if (a.arguments)
        syntax::attribute_argument_items(a.arguments, &items);
    uint32_t first = 0;
    if (a.role == Role::TryAcquire && !items.empty()) {
        a.succeeds_on_false =
            context.spells(items[0], "false") || context.spells(items[0], "0");
        first = 1;
    }
    ScratchFrame<LockAttribute::Named> found(context.scratch);
    if (a.role != Role::Capability && a.role != Role::ScopedCapability) {
        Deeper unevaluated(context.within.unevaluated);
        ExpressionRules expressions(context);
        Scope around = of.scope();
        Optional<Type> object;
        if (auto f = of.as_function()) {
            if (auto parameters = f->parameters().declarator_scope())
                around = *parameters;
            if (auto c = f->object_class(); c && !f->is_static_member())
                object = Type::of_class(*c);
        } else if (auto member = of.as_data_member()) {
            object = Type::of_class(*member->scope().owner()->as_class());
        }
        DeclaratorScope in(context, around, object);
        for (uint32_t k = first; k < items.size(); k++) {
            if (items[k].is(PreprocessingOpOrPunc::Ellipsis))
                continue;
            auto named = expressions.expression(items[k]);
            bool pack = k + 1 < items.size() &&
                        items[k + 1].is(PreprocessingOpOrPunc::Ellipsis);
            if (named)
                found.append({.lock = named->index(), .pack = pack});
        }
    }
    a.looked_up = true;
    /* (they were there, though none is known) */
    a.names_none = items.size() <= first;
    context.set_locks_named(of, i, a, found);
    return context.locks_named(attributes_of(of)[i]);
}

/* ---- paths ---- */

Optional<LockPath> ThreadSafetyAnalysis::object_path(const Binding &binding)
{
    if (binding.call) {
        Expression call = *binding.call;
        if (call.kind() != ExpressionKind::MemberCall)
            return none_value;
        return path(call.object_pointer(), {}, 0);
    }
    LockPath made;
    made.add({});
    return made;
}

/* `named`, a parameter of the function whose attributes are read: the
   argument it has, or as the definition has it */
Optional<LockPath> ThreadSafetyAnalysis::parameter_path(Variable named,
                                                        const Binding &binding,
                                                        uint32_t pack_index)
{
    uint32_t position = 0;
    bool found = false;
    for (Parameter p : binding.written->parameters()) {
        found = p.name && *p.name == named.name();
        if (found)
            break;
        position++;
    }
    if (!found)
        return none_value;
    position += pack_index;
    if (binding.call) {
        Expression call = *binding.call;

        uint32_t i = 0;
        for (Expression argument : call.arguments())
            if (i++ == position)
                return path(argument, {}, 0);
        return none_value;
    }
    auto scope = binding.self->parameter_scope();
    Optional<Name> defined;
    uint32_t i = 0;
    for (Parameter p : binding.self->definition_parameters())
        if (i++ == position)
            defined = p.name;
    if (!scope || !defined)
        return none_value;
    Optional<DeclarationIndex> variable;
    for (Declaration d : context.declared_in(*scope, *defined))
        if (d.as_variable())
            variable = d.index();
    if (!variable)
        return none_value;
    LockPath made;
    made.add({.declaration = variable, .member = none_value});
    return made;
}

/* (clang writes the members of an array's first element with a dot) */
bool ThreadSafetyAnalysis::ends_in_array(const LockPath &path) const
{
    auto last = path.steps[path.count - 1].declaration;
    if (!last)
        return false;
    Declaration d = context.declaration(*last);
    if (auto member = d.as_data_member())
        return member->type().as_array().has_value();
    if (auto v = d.as_variable())
        return v->type().as_array().has_value();
    return false;
}

Optional<LockPath> ThreadSafetyAnalysis::path(Expression e,
                                              const Binding &binding,
                                              uint32_t pack_index)
{
    switch (e.kind()) {
    case ExpressionKind::Name: {
        auto v = e.named().as_variable();
        if (!v)
            return none_value;
        if (binding.written &&
            v->scope().kind() == ScopeKind::FunctionParameters)
            return parameter_path(*v, binding, pack_index);
        LockPath made;
        made.add({.declaration = v->index(), .member = none_value});
        return made;
    }
    case ExpressionKind::This:
        return object_path(binding);
    case ExpressionKind::Member: {
        auto made = path(e.object(), binding, pack_index);
        if (!made)
            return none_value;
        LockPath longer = *made;
        const LockPath::Step step{.declaration = e.accessed_member().index(),
                                  .member = e.accessed_member().name()};
        if (!longer.add(step, e.through_arrow() && !ends_in_array(*made)))
            return none_value;
        return longer;
    }
    case ExpressionKind::DependentMember: {
        auto made = path(e.dependent_object(), binding, pack_index);
        if (!made)
            return none_value;
        LockPath longer = *made;
        const LockPath::Step step{.declaration = none_value,
                                  .member = e.unresolved_name()};
        if (!longer.add(step, e.is_dependent_arrow() && !ends_in_array(*made)))
            return none_value;
        return longer;
    }
    case ExpressionKind::Conversion:
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::BitCast:
        return path(e.operand(), binding, pack_index);
    case ExpressionKind::Dependent:
        if (e.dependent_form() == DependentForm::AddressOf ||
            e.dependent_form() == DependentForm::Indirection)
            return path(e.operand(0), binding, pack_index);
        return none_value;
    default:
        return none_value;
    }
}

/* each lock the i-th attribute of `written` names: `visit` is given its
   path */
template <typename Visit>
void ThreadSafetyAnalysis::each_lock(Declaration written, uint32_t i,
                                     const Binding &binding, Visit visit)
{
    CheckedSpan<const LockAttribute::Named> locks_ = named_locks(written, i);
    if (attributes_of(written)[i].names_none) {
        if (auto object = object_path(binding))
            visit(*object);
        return;
    }
    for (LockAttribute::Named named : locks_) {
        uint32_t copies = 1;
        /* [temp.variadic]: the parameters the pack has in the
           instantiation called */
        if (named.pack && binding.call) {
            Expression call = *binding.call;
            uint32_t given = call.called().parameters().size() + 1;
            uint32_t before = binding.written->parameters().size();
            copies = given - std::min(given, before);
        }
        for (uint32_t k = 0; k < copies; k++)
            if (auto lock = path(context.expression(named.lock), binding, k))
                visit(*lock);
    }
}

void ThreadSafetyAnalysis::shown(const LockPath &path,
                                 DiagnosticText &out) const
{
    if (path.count == 1 && !path.steps[0].declaration)
        out.append("this");
    bool first = true;
    for (uint32_t i = 0; i < path.count; i++) {
        LockPath::Step step = path.steps[i];
        if (!step.declaration && !step.member)
            continue;
        if (!first && (path.arrows >> i & 1))
            out.append("->");
        else if (!first)
            out.append(".");
        if (step.member)
            context.format(out, "{}", *step.member);
        else
            context.format(out, "{}",
                           context.declaration(*step.declaration).name());
        first = false;
    }
}

/* what its class says the lock is: "mutex" */
void ThreadSafetyAnalysis::kind(const LockPath &path, DiagnosticText &out) const
{
    Optional<Type> type;
    if (auto last = path.steps[path.count - 1].declaration) {
        Declaration d = context.declaration(*last);
        if (auto v = d.as_variable())
            type = v->type();
        else if (auto member = d.as_data_member())
            type = member->type();
    }
    if (type)
        if (auto reference = type->as_reference())
            type = reference->referred();
    if (type)
        if (auto pointer = type->as_pointer())
            type = pointer->pointee();
    if (type)
        if (auto c = type->as_class())
            for (const LockAttribute &a : attributes_of(as_written(*c)))
                if (a.role == Role::Capability && a.kind) {
                    context.format(out, "{}", *a.kind);
                    return;
                }
    out.append("mutex");
}

/* ---- what the locks held change by ---- */

constexpr const char *group = "thread-safety-analysis";

void ThreadSafetyAnalysis::acquire(const LockPath &path, Location at,
                                   bool shared,
                                   Optional<DeclarationIndex> owner)
{
    if (auto i = locks.find(path)) {
        if (locks.held[*i].asserted)
            return;
        Words words(*this, path);
        context.optional_warning(at, group,
                                 "acquiring {} '{}' that is already held",
                                 words.kind.text(), words.name.text());
        context.note(locks.held[*i].at, "{} acquired here", words.kind.text());
        locks.held[*i].acquired_again = locks.held[*i].acquired_again || owner;
        return;
    }
    locks.held.append(
        {.path = path, .at = at, .owner = owner, .shared = shared});
}

void ThreadSafetyAnalysis::release(const LockPath &path, Location at,
                                   bool shared, bool generic)
{
    auto i = locks.find(path);
    Words words(*this, path);
    if (!i) {
        context.optional_warning(at, group,
                                 "releasing {} '{}' that was not held",
                                 words.kind.text(), words.name.text());
        return;
    }
    HeldLock was = locks.held[*i];
    if (!generic && was.shared != shared && !was.asserted) {
        const char *used = "exclusive";
        const char *expected = "shared";
        if (shared)
            std::swap(used, expected);
        context.optional_warning(at, group,
                                 "releasing {} '{}' using {} access, "
                                 "expected {} access",
                                 words.kind.text(), words.name.text(), used,
                                 expected);
        context.note(was.at, "{} acquired here", words.kind.text());
    }
    locks.remove(*i);
}

/* "`doing` '`what`' requires holding mutex 'm' exclusively" */
void ThreadSafetyAnalysis::require(const LockPath &path, Location at,
                                   bool shared, const char *doing,
                                   const DiagnosticText &what)
{
    if (auto i = locks.find(path); i && (shared || !locks.held[*i].shared))
        return;
    Words words(*this, path);
    const char *how = " exclusively";
    if (shared)
        how = "";
    context.optional_warning(at, group, "{} '{}' requires holding {} '{}'{}",
                             doing, what.text(), words.kind.text(),
                             words.name.text(), how);
}

void ThreadSafetyAnalysis::left_behind(const HeldLock &lock, Location at,
                                       Meeting meeting)
{
    if (lock.owner || lock.asserted)
        return;
    Words words(*this, lock.path);
    const char *pattern = "{} '{}' is not held on every path through here";
    if (meeting == Meeting::Loop)
        pattern = "expecting {} '{}' to be held at start of each loop";
    else if (meeting == Meeting::End)
        pattern = "{} '{}' is still held at the end of function";
    context.optional_warning(at, group, pattern, words.kind.text(),
                             words.name.text());
    context.note(lock.at, "{} acquired here", words.kind.text());
}

/* the path that holds `from` meets the one that holds `into`, which keeps
   what both do */
void ThreadSafetyAnalysis::join(LockSet &into, const LockSet &from, Location at,
                                Meeting meeting)
{
    if (!from.reachable)
        return;
    if (!into.reachable) {
        into = from.copy();
        return;
    }
    for (uint32_t i = 0; i < into.held.size();) {
        if (from.find(into.held[i].path)) {
            i++;
            continue;
        }
        left_behind(into.held[i], at, meeting);
        into.remove(i);
    }
    for (const HeldLock &lock : from.held)
        if (!into.find(lock.path))
            left_behind(lock, at, meeting);
}

void ThreadSafetyAnalysis::merge(LockSet &into, LockSet &from, Location at)
{
    join(into, from, at, Meeting::Join);
}

/* whether the scoped lockable variable `owner` releases `lock` */
bool ThreadSafetyAnalysis::owns(DeclarationIndex owner,
                                const HeldLock &lock) const
{
    if (lock.owner == Optional<DeclarationIndex>(owner))
        return true;
    if (!lock.acquired_again)
        return false;
    for (const Managed &m : managed)
        if (m.owner == owner && m.path == lock.path)
            return true;
    return false;
}

void ThreadSafetyAnalysis::release_owned(DeclarationIndex owner)
{
    for (uint32_t i = 0; i < locks.held.size();)
        if (owns(owner, locks.held[i]))
            locks.remove(i);
        else
            i++;
}

/* the scoped lockable variables from the `from`th on are destroyed */
void ThreadSafetyAnalysis::drop_owned(uint32_t from)
{
    for (uint32_t k = from; k < scoped.size(); k++)
        release_owned(scoped[k]);
}

/* ---- statements ---- */

void ThreadSafetyAnalysis::compound(Statement s)
{
    uint32_t outside = scoped.size();
    Restore<Location> after(next);
    Location end = next;
    Statement::Statements all = s.statements();
    for (auto at = all.begin(); at != all.end();) {
        Statement one = *at;
        ++at;
        next = end;
        if (at != all.end())
            next = (*at).where();
        statement(one);
    }
    drop_owned(outside);
    scoped.truncate(outside);
}

void ThreadSafetyAnalysis::declared(Variable v)
{
    auto initializer = v.initializer();
    if (!is_scoped(v.type())) {
        add(initializer);
        return;
    }
    scoped.append(v.index());
    Restore<Optional<DeclarationIndex>> made(constructing, v.index());
    add(initializer);
}

/* control leaves for `to`, past the ends of the scopes that declare the
   `scopes`th scoped variable and those after it */
void ThreadSafetyAnalysis::leave(uint32_t scopes, LockSet &to, Location at,
                                 Meeting meeting)
{
    drop_owned(scopes);
    join(to, locks, at, meeting);
    locks.reachable = false;
}

void ThreadSafetyAnalysis::selection(Statement s)
{
    if (auto init = s.init_statement())
        statement(*init);
    LockSet otherwise;
    if (s.is_consteval_if())
        otherwise = locks.copy();
    else
        branch(s.condition(), otherwise);
    statement(s.then_statement());
    std::swap(locks, otherwise);
    if (auto other = s.else_statement())
        statement(*other);
    std::swap(locks, otherwise);
    merge(locks, otherwise, next);
}

void ThreadSafetyAnalysis::loop(Statement s)
{
    uint32_t outside = scoped.size();
    /* (a range-based for's own init-statement is a statement before it) */
    if (s.kind() == StatementKind::RangeFor)
        expression(s.range());
    else if (auto init = s.init_statement())
        statement(*init);
    LockSet start = locks.copy();
    Location begins = s.where();
    Optional<Expression> condition;
    if (s.kind() != StatementKind::RangeFor)
        condition = s.loop_condition();
    if (condition)
        begins = condition->where();
    Jumps jumps{.breaks = {},
                .continues = {},
                .scoped = scoped.size(),
                .after = next,
                .begins = begins};
    jumps.breaks.reachable = jumps.continues.reachable = false;
    Restore<Optional<Jumps &>> breaks(breaking, jumps);
    Restore<Optional<Jumps &>> continues(continuing, jumps);
    Location outer = next;
    Restore<Location> after(next);
    LockSet done;
    done.reachable = false;
    if (s.kind() != StatementKind::Do) {
        if (auto declared = s.condition_declaration())
            statement(*declared);
        if (condition)
            branch(*condition, done);
        else if (s.kind() == StatementKind::RangeFor)
            done = locks.copy();
    }
    next = begins;
    statement(s.body());
    merge(locks, jumps.continues, begins);
    if (s.kind() == StatementKind::Do && condition)
        branch(*condition, done);
    else if (s.kind() != StatementKind::RangeFor)
        add(s.increment());
    join(start, locks, begins, Meeting::Loop);
    locks = std::move(done);
    merge(locks, jumps.breaks, outer);
    drop_owned(outside);
    scoped.truncate(outside);
}

void ThreadSafetyAnalysis::switched(Statement s)
{
    if (auto init = s.init_statement())
        statement(*init);
    if (auto declared = s.condition_declaration())
        statement(*declared);
    add(s.loop_condition());
    struct Default {
        bool found = false;
        void operator()(Statement label)
        {
            found = found || label.is_default();
        }
    };
    Default otherwise;
    each_case(s.body(), otherwise);
    LockSet start = locks.copy();
    Jumps jumps{.breaks = {},
                .continues = {},
                .scoped = scoped.size(),
                .after = next,
                .begins = next};
    jumps.breaks.reachable = false;
    Restore<Optional<Jumps &>> breaks(breaking, jumps);
    Restore<Optional<LockSet &>> labels(cases, start);
    /* (what no label leads to does not run) */
    locks.reachable = false;
    statement(s.body());
    merge(locks, jumps.breaks, next);
    if (!otherwise.found)
        merge(locks, start, next);
}

/* [except.pre]: a handler may begin wherever its try block throws: with the
   locks from before it, as in clang */
void ThreadSafetyAnalysis::guarded(Statement s)
{
    LockSet before = locks.copy();
    statement(s.body());
    for (Statement handler : s.handlers()) {
        LockSet after = std::exchange(locks, before.copy());
        statement(handler.body());
        merge(locks, after, next);
    }
}

void ThreadSafetyAnalysis::statement(Statement s)
{
    switch (s.kind()) {
    case StatementKind::Compound:
        compound(s);
        return;
    case StatementKind::Declaration:
        for (Variable v : s.variables())
            declared(v);
        return;
    case StatementKind::If:
        selection(s);
        return;
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For:
    case StatementKind::RangeFor:
        loop(s);
        return;
    case StatementKind::Switch:
        switched(s);
        return;
    case StatementKind::Case:
        if (cases)
            merge(locks, *cases, s.where());
        statement(s.labeled());
        return;
    case StatementKind::Try:
        guarded(s);
        return;
    case StatementKind::Return:
        add(s.operand());
        leave(0, at_return, closing, Meeting::Join);
        return;
    case StatementKind::Break:
        if (breaking)
            leave(breaking->scoped, breaking->breaks, breaking->after,
                  Meeting::Join);
        return;
    case StatementKind::Continue:
        if (continuing)
            leave(continuing->scoped, continuing->continues, continuing->begins,
                  Meeting::Join);
        return;
    default:
        each_in_header(s, *this);
        each_substatement(s, *this);
        return;
    }
}

/* ---- expressions ---- */

/* the variable or member `d`, of `object`, is read or written: the lock an
   attribute says guards it (or, by `role`, what it points to) is held */
void ThreadSafetyAnalysis::check_guard(Declaration d,
                                       Optional<Expression> object, Access how,
                                       Role role, Location at)
{
    Declaration written = d.made_from();
    for (uint32_t i = 0; i < attributes_of(written).size(); i++) {
        if (attributes_of(written)[i].role != role)
            continue;
        DiagnosticText what;
        context.format(what, "{}", d.name());
        const char *doing = "reading variable";
        if (role == Role::PointeeGuardedBy && how == Access::Write)
            doing = "writing the value pointed to by";
        else if (role == Role::PointeeGuardedBy)
            doing = "reading the value pointed to by";
        else if (how == Access::Write)
            doing = "writing variable";
        for (LockAttribute::Named named : named_locks(written, i)) {
            Expression lock = context.expression(named.lock);
            auto guard = path(lock, {}, 0);
            /* (of the object whose member it is: this->mu of s is s.mu) */
            if (guard && object && !guard->steps[0].declaration) {
                auto base = path(*object, {}, 0);
                bool fits = static_cast<bool>(base);
                LockPath of_object;
                if (base)
                    of_object = *base;
                for (uint32_t k = 1; fits && k < guard->count; k++)
                    fits =
                        of_object.add(guard->steps[k], guard->arrows >> k & 1);
                guard = none_value;
                if (fits)
                    guard = of_object;
            }
            if (guard)
                require(*guard, at, how == Access::Read, doing, what);
        }
    }
}

/* the object `e`, a glvalue, designates is read or written */
void ThreadSafetyAnalysis::access(Expression e, Access how)
{
    switch (e.kind()) {
    case ExpressionKind::Name:
        if (e.named().as_variable())
            check_guard(e.named(), none_value, how, Role::GuardedBy, e.where());
        return;
    case ExpressionKind::Member:
        check_guard(e.accessed_member(), e.object(), how, Role::GuardedBy,
                    e.where());
        access(e.object(), how);
        return;
    case ExpressionKind::Indirection:
        access_pointee(e.operand(), how);
        return;
    case ExpressionKind::Conversion:
        access(e.operand(), how);
        return;
    case ExpressionKind::VectorElement:
        access(e.left(), how);
        return;
    default:
        return;
    }
}

void ThreadSafetyAnalysis::access_pointee(Expression pointer, Access how)
{
    switch (pointer.kind()) {
    case ExpressionKind::LvalueToRvalue: {
        Expression from = pointer.operand();
        if (from.kind() == ExpressionKind::Name && from.named().as_variable())
            check_guard(from.named(), none_value, how, Role::PointeeGuardedBy,
                        from.where());
        else if (from.kind() == ExpressionKind::Member)
            check_guard(from.accessed_member(), from.object(), how,
                        Role::PointeeGuardedBy, from.where());
        return;
    }
    /* [conv.array]: the array's element */
    case ExpressionKind::Conversion:
        if (pointer.operand().is_prvalue())
            access_pointee(pointer.operand(), how);
        else
            access(pointer.operand(), how);
        return;
    case ExpressionKind::AddressOf:
        access(pointer.operand(), how);
        return;
    case ExpressionKind::Binary:
        access_pointee(pointer.left(), how);
        return;
    default:
        return;
    }
}

/* what the attributes of the function `e` calls say of its call */
void ThreadSafetyAnalysis::called(Expression e)
{
    Function f = e.called();
    Function written = as_written(f);
    CheckedSpan<const LockAttribute> of = attributes_of(written);
    if (of.empty())
        return;
    Location at = e.where();
    DiagnosticText name;
    context.format(name, "{}", f.name());
    Binding binding{.written = written, .call = e};
    auto owner = constructing;
    /* (a temporary scoped lockable's locks end with it) */
    bool constructor = e.kind() == ExpressionKind::Construct;
    /* a scoped lockable variable's member function without an argument is
       about the locks the variable has */
    Optional<DeclarationIndex> relocked;
    if (e.kind() == ExpressionKind::MemberCall && f.object_class() &&
        is_scoped(Type::of_class(*f.object_class())))
        if (auto object = object_path(binding); object && object->count == 1)
            relocked = object->steps[0].declaration;
    ScratchFrame<LockPath> found(context.scratch);
    /* (what a call releases, before what it acquires) */
    static constexpr auto order =
        std::to_array<Role>({Role::Requires, Role::Excludes, Role::Release,
                             Role::Acquire, Role::Assert});
    for (Role role : order)
        for (uint32_t i = 0; i < of.size(); i++) {
            LockAttribute a = attributes_of(written)[i];
            if (a.role != role)
                continue;
            bool own = relocked && named_locks(written, i).empty();
            if (own && role == Role::Release) {
                release_owned(*relocked);
                continue;
            }
            if (own && role == Role::Acquire) {
                for (const Managed &m : managed)
                    if (Optional<DeclarationIndex>(m.owner) == relocked)
                        acquire(m.path, at, m.shared, relocked);
                continue;
            }
            found.truncate(0);
            struct Collect {
                ScratchFrame<LockPath> &found;
                void operator()(const LockPath &path) const
                {
                    found.append(path);
                }
            };
            each_lock(written, i, binding, Collect{found});
            for (LockPath lock : found) {
                switch (role) {
                case Role::Requires:
                    require(lock, at, a.shared, "calling function", name);
                    /* (an adopting constructor's) */
                    if (auto k = locks.find(lock); k && constructor && owner)
                        locks.held[*k].owner = owner;
                    break;
                case Role::Excludes:
                    if (locks.find(lock)) {
                        Words words(*this, lock);
                        context.optional_warning(
                            at, group,
                            "cannot call function '{}' while {} '{}' is held",
                            name.text(), words.kind.text(), words.name.text());
                    }
                    break;
                case Role::Release:
                    release(lock, at, a.shared, a.generic);
                    break;
                case Role::Acquire:
                    if (constructor && !owner)
                        break;
                    if (constructor)
                        managed.append({.owner = *owner,
                                        .path = lock,
                                        .shared = a.shared});
                    acquire(lock, at, a.shared, owner);
                    break;
                default:
                    if (!locks.find(lock))
                        locks.held.append({.path = lock,
                                           .at = at,
                                           .owner = none_value,
                                           .shared = a.shared,
                                           .asserted = true});
                    break;
                }
            }
        }
}

/* `e` is a call that tries to acquire locks, or a variable that has what
   one returned: they are held by `on_success` or `on_failure` as it says */
bool ThreadSafetyAnalysis::tried(Expression e, LockSet &on_success,
                                 LockSet &on_failure)
{
    if (e.kind() == ExpressionKind::LvalueToRvalue &&
        e.operand().kind() == ExpressionKind::Name)
        if (auto v = e.operand().named().as_variable();
            v && v->scope().kind() == ScopeKind::Block && v->initializer())
            return tried(*v->initializer(), on_success, on_failure);
    if (e.kind() == ExpressionKind::Conversion)
        return tried(e.operand(), on_success, on_failure);
    if (e.kind() != ExpressionKind::Call &&
        e.kind() != ExpressionKind::MemberCall)
        return false;
    Function written = as_written(e.called());
    Binding binding{.written = written, .call = e};
    struct Hold {
        LockSet &set;
        Location at;
        bool shared;
        void operator()(const LockPath &path) const
        {
            if (!set.find(path))
                set.held.append({.path = path,
                                 .at = at,
                                 .owner = none_value,
                                 .shared = shared});
        }
    };
    bool any = false;
    for (uint32_t i = 0; i < attributes_of(written).size(); i++) {
        if (attributes_of(written)[i].role != Role::TryAcquire)
            continue;
        (void)named_locks(written, i);
        LockAttribute a = attributes_of(written)[i];
        Hold hold{.set = on_success, .at = e.where(), .shared = a.shared};
        if (a.succeeds_on_false)
            each_lock(
                written, i, binding,
                Hold{.set = on_failure, .at = e.where(), .shared = a.shared});
        else
            each_lock(written, i, binding, hold);
        any = true;
    }
    return any;
}

/* `condition` is evaluated: `locks` is then what is held where it is true,
   `if_false` where it is not */
void ThreadSafetyAnalysis::branch(Expression condition, LockSet &if_false)
{
    if (condition.kind() == ExpressionKind::Unary &&
        condition.unary_operator() == UnaryOperator::Not) {
        branch(condition.operand(), if_false);
        std::swap(locks, if_false);
        return;
    }
    if (condition.kind() == ExpressionKind::Logical) {
        bool conjunction = condition.is_logical_and();
        LockSet left_false;
        branch(condition.left(), left_false);
        if (!conjunction)
            std::swap(locks, left_false);
        branch(condition.right(), if_false);
        if (conjunction)
            merge(if_false, left_false, next);
        else
            merge(locks, left_false, next);
        return;
    }
    expression(condition);
    if_false = locks.copy();
    (void)tried(condition, locks, if_false);
}

void ThreadSafetyAnalysis::expression(Expression e)
{
    switch (e.kind()) {
    /* [expr.context]/1: unevaluated operands; an immediate invocation; the
       body of another function */
    case ExpressionKind::Noexcept:
    case ExpressionKind::SizeOf:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::ConstantProbe:
    case ExpressionKind::OffsetOf:
    case ExpressionKind::Constant:
    case ExpressionKind::Requires:
    case ExpressionKind::Assigned:
        return;
    case ExpressionKind::LvalueToRvalue:
        expression(e.operand());
        access(e.operand(), Access::Read);
        return;
    case ExpressionKind::Assignment:
        expression(e.assigned_value());
        expression(e.assigned_object());
        access(e.assigned_object(), Access::Write);
        return;
    case ExpressionKind::Logical:
    case ExpressionKind::Conditional: {
        LockSet other;
        if (e.kind() == ExpressionKind::Logical) {
            branch(e, other);
        } else {
            branch(e.condition(), other);
            expression(e.if_true());
            std::swap(locks, other);
            expression(e.if_false());
        }
        /* (what a condition tried is not asked here) */
        for (uint32_t i = 0; i < locks.held.size();)
            if (other.find(locks.held[i].path))
                i++;
            else
                locks.remove(i);
        return;
    }
    case ExpressionKind::StatementExpression:
        statement(e.body());
        return;
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::Construct: {
        for (Expression argument : e.arguments())
            expression(argument);
        /* (as clang: any member function reads its object) */
        if (e.kind() == ExpressionKind::MemberCall)
            access_pointee(e.object_pointer(), Access::Read);
        called(e);
        return;
    }
    default:
        for (Expression operand : e.operands())
            expression(operand);
        return;
    }
}

/* ---- the function ---- */

void ThreadSafetyAnalysis::run()
{
    Statement body = *function.body();
    Function written = as_written(function);
    if (function.is_constructor() || function.name().is_destructor() ||
        attribute(written, Role::Unchecked) ||
        attribute(written, Role::TryAcquire) || jumps_anywhere(body))
        return;
    next = closing = body.block_end();
    at_return.reachable = false;
    /* what it says of its own locks: those it is called with, and those it
       returns with */
    LockSet expected;
    struct Own {
        LockSet &from, &to;
        Location at;
        bool shared = false, before = false, after = false;
        void operator()(const LockPath &path) const
        {
            HeldLock lock{
                .path = path, .at = at, .owner = none_value, .shared = shared};
            if (before && !from.find(path))
                from.held.append(lock);
            if (after && !to.find(path))
                to.held.append(lock);
        }
    };
    Binding binding{.written = written, .call = none_value, .self = function};
    for (uint32_t i = 0; i < attributes_of(written).size(); i++) {
        LockAttribute a = attributes_of(written)[i];
        /* (as clang: such a function is the lock, "used to hide the underlying
           lock implementation") */
        if ((a.role == Role::Acquire || a.role == Role::Release) &&
            named_locks(written, i).empty() &&
            attributes_of(written)[i].names_none)
            return;
        bool before = a.role == Role::Requires || a.role == Role::Release;
        bool after = a.role == Role::Requires || a.role == Role::Acquire;
        if (before || after)
            each_lock(written, i, binding,
                      Own{.from = locks,
                          .to = expected,
                          .at = function.where(),
                          .shared = a.shared,
                          .before = before,
                          .after = after});
    }
    statement(body);
    join(at_return, locks, closing, Meeting::Join);
    if (!at_return.reachable)
        return;
    for (const HeldLock &lock : at_return.held)
        if (!expected.find(lock.path))
            left_behind(lock, closing, Meeting::End);
    for (const HeldLock &lock : expected.held)
        if (!at_return.find(lock.path)) {
            Words words(*this, lock.path);
            context.optional_warning(
                closing, group,
                "expecting {} '{}' to be held at the end of function",
                words.kind.text(), words.name.text());
            context.note(lock.at, "{} acquired here", words.kind.text());
        }
}

} // namespace

void ThreadSafetyRules::declared(const syntax::SyntaxAttribute &a,
                                 const SourceReader::AttributeToken &token,
                                 AttributeEffects &effects)
{
    using Role = LockAttribute::Role;
    struct Spelled {
        std::string_view name;
        Role role;
        bool shared = false;
        bool generic = false;
    };
    static constexpr auto spellings = std::to_array<Spelled>({
        {.name = "capability", .role = Role::Capability},
        {.name = "lockable", .role = Role::Capability},
        {.name = "scoped_lockable", .role = Role::ScopedCapability},
        {.name = "acquire_capability", .role = Role::Acquire},
        {.name = "exclusive_lock_function", .role = Role::Acquire},
        {.name = "acquire_shared_capability",
         .role = Role::Acquire,
         .shared = true},
        {.name = "shared_lock_function", .role = Role::Acquire, .shared = true},
        {.name = "release_capability", .role = Role::Release},
        {.name = "release_shared_capability",
         .role = Role::Release,
         .shared = true},
        {.name = "release_generic_capability",
         .role = Role::Release,
         .generic = true},
        {.name = "unlock_function", .role = Role::Release, .generic = true},
        {.name = "try_acquire_capability", .role = Role::TryAcquire},
        {.name = "exclusive_trylock_function", .role = Role::TryAcquire},
        {.name = "try_acquire_shared_capability",
         .role = Role::TryAcquire,
         .shared = true},
        {.name = "shared_trylock_function",
         .role = Role::TryAcquire,
         .shared = true},
        {.name = "requires_capability", .role = Role::Requires},
        {.name = "exclusive_locks_required", .role = Role::Requires},
        {.name = "requires_shared_capability",
         .role = Role::Requires,
         .shared = true},
        {.name = "shared_locks_required",
         .role = Role::Requires,
         .shared = true},
        {.name = "locks_excluded", .role = Role::Excludes},
        {.name = "assert_capability", .role = Role::Assert},
        {.name = "assert_exclusive_lock", .role = Role::Assert},
        {.name = "assert_shared_capability",
         .role = Role::Assert,
         .shared = true},
        {.name = "assert_shared_lock", .role = Role::Assert, .shared = true},
        {.name = "guarded_by", .role = Role::GuardedBy},
        {.name = "pt_guarded_by", .role = Role::PointeeGuardedBy},
        {.name = "no_thread_safety_analysis", .role = Role::Unchecked},
    });
    if (!context.checks_thread_safety())
        return;
    for (const Spelled &spelled : spellings) {
        if (!token.names(spelled.name))
            continue;
        LockAttribute made{.role = spelled.role,
                           .shared = spelled.shared,
                           .generic = spelled.generic};
        if (a.arguments && spelled.role == Role::Capability)
            made.kind = context.string_name(
                syntax::attribute_only_argument(a.arguments));
        else if (a.arguments)
            made.arguments = context.kept_syntax(a.arguments);
        effects.symbol.locks.merge(context.keep_lock_attribute(made));
        return;
    }
}

void ThreadSafetyRules::body(Function f)
{
    /* (a template's: each instantiation's; a system header's warns of
       nothing) */
    if (!context.checks_thread_safety() || !f.body() || f.is_templated() ||
        context.in_system_header(f.where()) || context.is_trapping())
        return;
    ThreadSafetyAnalysis(context, f).run();
}

} // namespace cplusplus::sema
} // extern "C++"
