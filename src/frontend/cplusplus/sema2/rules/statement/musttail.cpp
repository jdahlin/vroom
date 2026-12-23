/*
 * musttail.cpp: [ext:clang_musttail] "clang::musttail" of a return
 * statement: the call it returns is made by a jump, the caller's frame gone.
 * "The function signatures must be compatible: the same return type, number
 * and types of parameters; non-trivially-destructible variables may not be
 * in scope" (Clang Language Extensions, musttail); the messages are clang's.
 * What only the code made can tell (arguments on the stack, temporaries) is
 * lowering's to refuse: never an ordinary call.
 */
#include "../../context/statement-nodes.h"
#include "statements.h"
#include "../overload/overloaded-address.h"

namespace cplusplus::sema2
{

namespace
{

/* the returned expression without what converts its value */
Expression returned_call(Expression e)
{
    while (e.kind() == ExpressionKind::Conversion ||
           e.kind() == ExpressionKind::LvalueToRvalue ||
           e.kind() == ExpressionKind::Materialize)
        e = e.operand();
    return e;
}

bool destroyed_nontrivially(Type type)
{
    while (auto array = type.as_array())
        type = array->element();
    auto class_ = type.as_class();
    return class_ && class_->has_nontrivial_destructor();
}

/* what a tail call's two functions are, of one signature */
struct Side {
    FunctionType type;
    /* a non-static member function's class */
    Optional<Class> object;
    bool of_static = false;
    /* none of a call through a pointer */
    Optional<Function> function;
};

struct TailCall {
    Context &context;
    Location at;

    Failed refused(const Side &callee, const char *message)
    {
        Failed failed = context.ill_formed(
            at, "ext:clang_musttail",
            "cannot perform a tail call to function{} because its signature "
            "is incompatible with the calling function",
            named(callee));
        context.note(where_of(callee), "{}", message);
        attributed();
        return failed;
    }
    const char *named(const Side &callee)
    {
        if (!callee.function)
            return "";
        context.format(text, " '{}'", callee.function->name());
        return text.text();
    }
    Location where_of(const Side &callee) const
    {
        if (callee.function)
            return callee.function->where();
        return at;
    }
    void attributed()
    {
        context.note(at, "tail call required by 'clang::musttail' attribute "
                         "here");
    }
    Failed because(const char *message)
    {
        return context.ill_formed(at, "ext:clang_musttail", "{}", message);
    }

    DiagnosticText text{};
};

uint32_t count_of(FunctionType::ParameterTypes types)
{
    uint32_t count = 0;
    for ([[maybe_unused]] Type type : types)
        count++;
    return count;
}

/* "1st", "2nd", "3rd", "4th" ... */
const char *ordinal_suffix(uint32_t n)
{
    constexpr std::array<const char *, 4> suffixes = {"th", "st", "nd", "rd"};
    if (n % 10 > 3 || (n % 100 >= 11 && n % 100 <= 13))
        return suffixes[0];
    return suffixes[n % 10];
}

/* "non-static member", "static member", "non-member" */
Checked same_kind_of_function(TailCall &tail, const Side &caller,
                              const Side &callee)
{
    Context &context = tail.context;
    bool from_object = caller.object.has_value();
    bool to_object = callee.object.has_value();
    if (from_object == to_object)
        return done;
    if (!callee.function)
        return tail.because("cannot perform a tail call through a pointer "
                            "to a function of another kind");
    Name name = callee.function->name();
    if (from_object) {
        if (callee.of_static)
            return context.ill_formed(
                tail.at, "ext:clang_musttail",
                "non-static member function cannot perform a tail call to "
                "static member function '{}'",
                name);
        return context.ill_formed(tail.at, "ext:clang_musttail",
                                  "non-static member function cannot perform "
                                  "a tail call to non-member function '{}'",
                                  name);
    }
    if (caller.of_static)
        return context.ill_formed(tail.at, "ext:clang_musttail",
                                  "static member function cannot perform a "
                                  "tail call to non-static member function "
                                  "'{}'",
                                  name);
    return context.ill_formed(tail.at, "ext:clang_musttail",
                              "non-member function cannot perform a tail call "
                              "to non-static member function '{}'",
                              name);
}

Checked compatible_signatures(TailCall &tail, const Side &caller,
                              const Side &callee)
{
    Context &context = tail.context;
    if (caller.type.qualifiers().variadic || callee.type.qualifiers().variadic)
        return tail.because("'clang::musttail' attribute may not be used with "
                            "variadic functions");
    if (Checked checked = same_kind_of_function(tail, caller, callee); !checked)
        return checked;
    DiagnosticText message;
    if (caller.object && !(*caller.object == *callee.object)) {
        context.format(message,
                       "target function is a member of different class "
                       "(expected '{}' but has '{}')",
                       Type::of_class(*caller.object),
                       Type::of_class(*callee.object));
        return tail.refused(callee, message.text());
    }
    Type from = caller.type.return_type().unqualified();
    Type to = callee.type.return_type().unqualified();
    if (!(from == to)) {
        context.format(message,
                       "target function has different return type ('{}' "
                       "expected but has '{}')",
                       from, to);
        return tail.refused(callee, message.text());
    }
    auto ours = caller.type.parameter_types();
    auto theirs = callee.type.parameter_types();
    uint32_t wanted_count = count_of(ours);
    uint32_t given_count = count_of(theirs);
    if (wanted_count != given_count) {
        context.format(message,
                       "target function has different number of parameters "
                       "(expected {} but has {})",
                       wanted_count, given_count);
        return tail.refused(callee, message.text());
    }
    uint32_t i = 0;
    auto mine = ours.begin();
    for (Type parameter : theirs) {
        i++;
        Type expected = (*mine).unqualified();
        ++mine;
        if (expected == parameter.unqualified())
            continue;
        context.format(message,
                       "target function has type mismatch at {}{} parameter "
                       "(expected '{}' but has '{}')",
                       i, ordinal_suffix(i), expected, parameter.unqualified());
        return tail.refused(callee, message.text());
    }
    CallingConvention wanted = caller.type.qualifiers().convention;
    CallingConvention given = callee.type.qualifiers().convention;
    if (wanted != given) {
        Failed failed = context.ill_formed(
            tail.at, "ext:clang_musttail",
            "cannot perform a tail call to function{} because it uses an "
            "incompatible calling convention",
            tail.named(callee));
        const char *has = convention_attribute(given);
        const char *expected = convention_attribute(wanted);
        if (!*has)
            has = "cdecl";
        if (!*expected)
            expected = "cdecl";
        context.note(tail.where_of(callee),
                     "target function has calling convention {} (expected {})",
                     has, expected);
        tail.attributed();
        return failed;
    }
    return done;
}

/* "tail call requires that the return value, all parameters, and any
   temporaries created by the expression are trivially destructible"
   (temporaries: lowering's) */
Checked trivially_destroyed(TailCall &tail, const Side &caller,
                            const Side &callee)
{
    bool nontrivial = destroyed_nontrivially(caller.type.return_type());
    for (Type parameter : caller.type.parameter_types())
        nontrivial = nontrivial || destroyed_nontrivially(parameter);
    for (Type parameter : callee.type.parameter_types())
        nontrivial = nontrivial || destroyed_nontrivially(parameter);
    if (!nontrivial)
        return done;
    return tail.because("tail call requires that the return value, all "
                        "parameters, and any temporaries created by the "
                        "expression are trivially destructible");
}

} // namespace

/* what a jump out of the scopes around the return statement leaves undone */
Checked StatementRules::nothing_left(Location at)
{
    struct Left {
        Location at;
        const char *what;
    };
    ScratchFrame<Left> left(context.scratch);
    for (Optional<Scope> s = context.scope();
         s && s->kind() == ScopeKind::Block; s = s->enclosing()) {
        for (Declaration d : *s) {
            auto v = d.as_variable();
            if (!v || v->storage_duration() != StorageDuration::Automatic)
                continue;
            if (v->symbol_attributes().cleanup)
                left.append({.at = v->where(),
                             .what = "jump exits scope of variable with "
                                     "__attribute__((cleanup))"});
            if (!v->type().is_dependent() && destroyed_nontrivially(v->type()))
                left.append({.at = v->where(),
                             .what = "jump exits scope of variable with "
                                     "non-trivial destructor"});
        }
        if (s->entry() == ScopeEntry::Try)
            left.append({.at = at, .what = "jump exits try block"});
    }
    if (left.empty())
        return done;
    Failed failed = context.ill_formed(
        at, "ext:clang_musttail",
        "cannot perform a tail call from this return statement");
    for (Left l : left)
        context.note(l.at, "{}", l.what);
    return failed;
}

/* the return statement `made`, its call a tail call */
Analysed<Statement> StatementRules::tail_return(Statement made)
{
    Location at = made.where();
    TailCall tail{.context = context, .at = at};
    const char *no_call = "'clang::musttail' attribute requires that the "
                          "return value is the result of a function call";
    if (!made.operand())
        return tail.because(no_call);
    if (Checked checked = nothing_left(at); !checked)
        return checked.failure();
    Statement marked =
        new (context) ReturnNode(at, made.operand(), /*tail=*/true);
    auto f = context.enclosing_function();
    /* (the instantiation checks) */
    if (!f || f->is_templated() || made.operand()->is_type_dependent() ||
        made.operand()->is_value_dependent())
        return marked;
    Expression call = returned_call(*made.operand());
    if (!call.is_call())
        return tail.because(no_call);
    auto own = context.type_of(*f).as_function_type();
    Side caller{.type = *own,
                .object = f->object_class(),
                .of_static = f->is_static_member(),
                .function = f};
    Side callee{.type = *own, .object = none_value, .function = none_value};
    if (call.kind() == ExpressionKind::IndirectCall) {
        callee.type = call.callee_type();
        Expression through = call.callee();
        if (through.kind() == ExpressionKind::MemberPointerAccess)
            callee.object = through.right()
                                .type()
                                .as_member_pointer()
                                ->class_type()
                                .as_class();
    } else {
        Function called = call.called();
        callee.type = *context.type_of(called).as_function_type();
        callee.object = called.object_class();
        callee.of_static = called.is_static_member();
        callee.function = called;
        if (called.is_noreturn())
            return context.not_yet(at, "ext:clang_musttail",
                                   "a tail call to a noreturn function");
    }
    if (Checked checked = compatible_signatures(tail, caller, callee); !checked)
        return checked.failure();
    /* (a conversion of the call's value would need the frame) */
    if (!(call.type().unqualified() == made.operand()->type().unqualified()))
        return tail.because(no_call);
    if (Checked checked = trivially_destroyed(tail, caller, callee); !checked)
        return checked.failure();
    return marked;
}

} // namespace cplusplus::sema2
