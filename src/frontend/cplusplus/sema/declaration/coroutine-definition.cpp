/*
 * coroutine-definition.cpp: [dcl.fct.def.coroutine] Coroutine definitions,
 * with the expressions and the statement that make a function one:
 * [expr.await] co_await, [expr.yield] co_yield and [stmt.return.coroutine]
 * co_return.
 *
 * What is analysed is what judges a declaration: the promise type and its
 * errors, the promise's members each of them calls and the awaiter's three,
 * which give a co_await its type.  The body /5 replaces the function's with
 * is not built: an await-expression's meaning is its await-resume call, and
 * lowering refuses a coroutine (Entity::coroutine).  Not analysed (refused):
 * operator co_await, an operand that is a braced-init-list, a promise
 * constructor taking the parameters, a coroutine in a template.
 */
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus
{

namespace
{

uint32_t name_of(TokenStream &tokens, const char *text)
{
    return tokens.files.identifiers.intern(
               text, static_cast<uint32_t>(strlen(text))) +
           1;
}

} // namespace

/* the class type of m's type (through a reference), if it is one */
Optional<sema::Class> SemanticAnalysis::class_of_operand(QualifiedType t)
{
    const struct Type &k = type_table[t.unqualified()];
    if (k.kind != Type::Kind::ClassType)
        return {};
    return class_or_none(k.entity);
}

/*
 * object.name(arguments): the member named name of the object's class
 * called ([basic.lookup.classref], [over.match.call]); found is false when
 * the class has no member of that name (the caller says what that breaks).
 */
AnalysisResult SemanticAnalysis::coroutine_member_call(
    SyntaxRef n, TokenIndex at, const ExpressionMeaning &object,
    const char *name, OwnedArray<ExpressionMeaning> &early, bool &found,
    ExpressionMeaning &m)
{
    found = false;
    Optional<sema::Class> c = class_of_operand(object.type);
    if (!c)
        return AnalysisResult::WellFormed;
    require_complete(declared_or_none(c->index()));
    if (!c->complete())
        return AnalysisResult::WellFormed;
    bool ambiguous = false;
    Optional<sema::Declared> member =
        class_member_lookup(c.value(), name_of(tokens, name), ambiguous);
    if (ambiguous)
        return not_supported_because(n, "class.member.lookup",
                                     "an ambiguous member of a promise or "
                                     "awaiter type");
    if (!member)
        return AnalysisResult::WellFormed;
    found = true;
    OwnedArray<SyntaxElement> arguments;
    for (size_t k = 0; k < early.size(); k++)
        arguments.append(SyntaxElement());
    if (member_function_template_of(member))
        return member_template_call(n, member.value(), object, arguments, early,
                                    none_value, {}, m);
    if (entity_table[member].kind != Entity::Kind::Function)
        return not_supported_because(
            n, "dcl.fct.def.coroutine",
            "a promise or awaiter member that is no function");
    /* [over.match.funcs]/4: a static member function, the object
       evaluated and discarded */
    {
        Optional<sema::Function> only = function_or_none(index_of(member));
        OwnedArray<sema::Function> statics;
        overload_set(only, statics);
        if (statics.size() == 1 && !entity_table[only].nonstatic_member &&
            !entity_table[only].explicit_object)
            return static_member_call(n, only.value(), object, arguments, early,
                                      m);
    }
    ExpressionMeaning f = object;
    overloaded_callee = at;
    AnalysisResult r = member_access(at, member.value(), f);
    overloaded_callee = {};
    VTRY(accessed, r);
    if (!f.node ||
        semantics[f.node].kind != SemanticNode::Kind::BoundMemberFunction)
        return not_supported_because(
            n, "dcl.fct.def.coroutine",
            "a promise or awaiter member that gives no bound call");
    SemanticIndex bound = semantics[f.node]
                              .as<SemanticNode::Kind::BoundMemberFunction>()
                              .object();
    Optional<sema::Function> chosen =
        function_or_none(semantics[f.node].entity_b());
    OwnedArray<sema::Function> set;
    overload_set(chosen, set);
    if (set.size() > 1) {
        VTRY(resolved, resolve_call(n, arguments, early, set, bound, f));
        chosen = function_or_none(semantics[f.node].entity_b());
    }
    return call_with(n, f, f.type, bound, chosen, arguments, early, m);
}

/* a member call the coroutine needs: a missing member makes it ill-formed */
AnalysisResult SemanticAnalysis::required_member_call(
    SyntaxRef n, TokenIndex at, const ExpressionMeaning &object,
    const char *name, OwnedArray<ExpressionMeaning> &early, const char *rule,
    const char *subclause, ExpressionMeaning &m)
{
    bool found = false;
    VTRY(r, coroutine_member_call(n, at, object, name, early, found, m));
    if (!found)
        return ill_formed(n, rule, subclause);
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.fct.def.coroutine]/1: the function whose body encloses the first
 * co_await, co_yield or co_return at n is a coroutine: its promise type
 * (/3), the promise object and the coroutine handle (/5, [expr.await]/3),
 * and what /5-/7 call on the promise.
 */
AnalysisResult SemanticAnalysis::coroutine_start(SyntaxRef n, TokenIndex at)
{
    if (function_state.coroutine)
        return AnalysisResult::WellFormed;
    Optional<sema::Function> f = function_state.function;
    /* [expr.await]/2: "within the compound-statement of a function-body" */
    if (!function_state.active || !f)
        return ill_formed(n,
                          "an await-expression shall appear only within the "
                          "compound-statement of a function-body",
                          "expr.await");
    const Entity &x = entity_table[f];
    if (x.name == name_of(tokens, "main") && !x.nonstatic_member &&
        scope_at(x.enclosing).is_global())
        return ill_formed(n, "the function main shall not be a coroutine",
                          "basic.start.main");
    if (x.special == Entity::SpecialMember::Constructor)
        return ill_formed(n, "a constructor shall not be a coroutine",
                          "class.ctor");
    if (x.special == Entity::SpecialMember::Destructor)
        return ill_formed(n, "a destructor shall not be a coroutine",
                          "class.dtor");
    if (f->constexpr_function() || x.immediate)
        return ill_formed(n,
                          "the definition of a constexpr function shall not "
                          "be a coroutine",
                          "dcl.constexpr");
    if (function_state.deducing || function_state.deduced)
        return ill_formed(n,
                          "a function declared with a return type that uses "
                          "a placeholder type shall not be a coroutine",
                          "dcl.spec.auto");
    if (type_table[x.type.unqualified()].variadic)
        return ill_formed(n,
                          "the parameter-declaration-clause of the coroutine "
                          "shall not terminate with an ellipsis",
                          "dcl.fct.def.coroutine");
    if (function_state.returned)
        return ill_formed(n, "a coroutine shall not enclose a return statement",
                          "stmt.return.coroutine");
    /* /3: std::coroutine_traits<R, P1, ..., Pn>::promise_type, P1 the
       implicit object parameter's type for a non-static member function */
    OwnedArray<TemplateArgument> arguments;
    TemplateArgument returned;
    returned.type = function_state.returns;
    arguments.append(returned);
    if (x.nonstatic_member) {
        TemplateArgument object;
        QualifiedType self = QualifiedType::make(
            entity_table[x.enclosing].type.unqualified(), x.member_cv);
        if (x.member_ref == RefQualifier::Rvalue)
            object.type = QualifiedType::make(
                type_table.rvalue_reference_to(self), cv_none);
        else
            object.type = QualifiedType::make(
                type_table.lvalue_reference_to(self), cv_none);
        arguments.append(object);
    }
    for (QualifiedType p : function_state.parameter_types) {
        TemplateArgument a;
        a.type = p;
        arguments.append(a);
    }
    /* in an instantiation the promise type is the template arguments' */
    if (entity_table[f].instantiation)
        argument_named = true;
    for (const TemplateArgument &a : arguments)
        if (depends_on_template_parameter(a.type))
            return not_supported_because(n, "dcl.fct.def.coroutine",
                                         "a coroutine in a template");
    TemplateRef traits = 0;
    VTRY(t, std_class_template(n, "coroutine_traits", traits));
    if (!traits)
        return ill_formed(
            n,
            "the promise type is "
            "std::coroutine_traits<R, P1, ..., Pn>::promise_type: "
            "std::coroutine_traits is not declared",
            "dcl.fct.def.coroutine");
    /* (the arguments past the template's leading non-pack parameters as
       its pack: template<class R, class... Args> or template<class...>) */
    const FunctionTemplate ft = function_templates[traits];
    OwnedArray<TemplateArgument> written;
    uint32_t leading = 0;
    while (leading < ft.parameter_count &&
           !template_parameter_is_pack(ft.first_parameter + leading))
        leading++;
    if (leading > arguments.size() ||
        (leading == ft.parameter_count && leading != arguments.size()))
        return ill_formed(
            n,
            "the promise type is "
            "std::coroutine_traits<R, P1, ..., Pn>::promise_type: "
            "it takes no such arguments",
            "dcl.fct.def.coroutine");
    for (uint32_t k = 0; k < leading; k++)
        written.append(arguments[k]);
    if (leading < ft.parameter_count)
        written.append(make_pack(
            {arguments.data() + leading, arguments.size() - leading}));
    Optional<sema::Declared> specialization;
    VTRY(made, instantiate_class(n, traits, written.data(),
                                 static_cast<uint32_t>(written.size()),
                                 specialization));
    require_complete(specialization);
    Optional<sema::Class> traits_class;
    if (specialization &&
        entity_table[specialization].kind == Entity::Kind::ClassType)
        traits_class = class_of(index_of(specialization));
    Optional<sema::Declared> promise_name;
    if (traits_class && traits_class->complete()) {
        bool ambiguous = false;
        promise_name = class_member_lookup(
            traits_class.value(), name_of(tokens, "promise_type"), ambiguous);
        /* (two bases declaring different promise_types: the lookup is
           ill-formed) */
        if (ambiguous)
            promise_name = {};
    }
    if (!promise_name ||
        (entity_table[promise_name].kind != Entity::Kind::TypedefName &&
         entity_table[promise_name].kind != Entity::Kind::ClassType))
        return ill_formed(
            n,
            "the promise type is "
            "std::coroutine_traits<R, P1, ..., Pn>::promise_type, "
            "which names no type",
            "dcl.fct.def.coroutine");
    QualifiedType promise = entity_table[promise_name].type;
    if (depends_on_template_parameter(promise))
        return not_supported_because(n, "dcl.fct.def.coroutine",
                                     "a dependent promise type");
    Optional<sema::Class> promise_class = class_of_operand(promise);
    if (!promise_class)
        return ill_formed(n, "the promise type shall be a class type",
                          "dcl.fct.def.coroutine");
    require_complete(declared_or_none(promise_class->index()));
    if (!promise_class->complete())
        return ill_formed(n, "the promise type shall be a complete type",
                          "dcl.fct.def.coroutine");
    /* /10: "If any declarations are found" of
       get_return_object_on_allocation_failure, it is called as a static
       member function */
    bool on_failure = false;
    {
        bool several = false;
        const uint32_t failure =
            name_of(tokens, "get_return_object_on_allocation_failure");
        const Optional<sema::Declared> found =
            class_member_lookup(promise_class.value(), failure, several);
        if (several ||
            (found &&
             (entity_table[found.value()].kind != Entity::Kind::Function ||
              entity_table[found.value()].nonstatic_member)))
            return not_supported_because(
                n, "dcl.fct.def.coroutine",
                "a get_return_object_on_allocation_failure that is no static "
                "member function");
        if (found) {
            on_failure = true;
            OwnedArray<ExpressionMeaning> none;
            bool present = false, ok = false;
            SemanticIndex call = {};
            VTRY(failed, promise_static_call(n, promise_class.value(), failure,
                                             none, false, present, ok, call));
            if (!ok)
                return AnalysisResult::IllFormed;
        }
    }
    /* [expr.await]/3: h, a std::coroutine_handle<P> */
    TemplateRef handle_template = 0;
    VTRY(h, std_class_template(n, "coroutine_handle", handle_template));
    if (!handle_template)
        return ill_formed(n,
                          "h is an object of type std::coroutine_handle<P>: "
                          "std::coroutine_handle is not declared",
                          "expr.await");
    TemplateArgument p;
    p.type = QualifiedType::make(promise.unqualified(), cv_none);
    Optional<sema::Declared> handle;
    VTRY(handled, instantiate_class(n, handle_template, &p, 1, handle));
    require_complete(handle);
    if (!handle || entity_table[handle].kind != Entity::Kind::ClassType)
        return not_supported_because(n, "expr.await",
                                     "a std::coroutine_handle<P> that is no "
                                     "class");
    /* [impl.clang] the handle is made by coroutine_handle<P>::from_address
       ("std::coroutine_handle must have a member named 'from_address'") */
    {
        bool several = false;
        if (!class_member_lookup(class_of(index_of(handle)),
                                 name_of(tokens, "from_address"), several))
            return ill_formed(n,
                              "std::coroutine_handle must have a member "
                              "named from_address",
                              "impl.clang");
    }
    /* /13: "a copy is created for each coroutine parameter": of type cv T
       (no reference), direct-initialized from an xvalue of the parameter
       (stand-in variables of the parameters' types) */
    OwnedArray<ExpressionMeaning> lvalues;
    for (QualifiedType pt : function_state.parameter_types) {
        ExpressionMeaning parameter;
        VTRY(named_parameter,
             named_entity(at, make_automatic_variable(current_scope, 0, pt),
                          parameter, false));
        lvalues.append(parameter);
        if (!class_of_operand(pt))
            continue;
        ExpressionMeaning moved = parameter;
        moved.category = ValueCategory::Xvalue;
        InitializedValue copy;
        VTRY(copied, class_initialization(n, moved, pt, true, copy));
    }
    /* /4: p1 is *this for a non-static member function (an explicit object
       parameter is the first parameter already) */
    if (x.nonstatic_member) {
        /* (a stand-in of the object's type: in a lambda's body this is
           not the closure object) */
        ExpressionMeaning self;
        VTRY(object_named,
             named_entity(at,
                          make_automatic_variable(
                              current_scope, 0,
                              QualifiedType::make(
                                  entity_table[x.enclosing].type.unqualified(),
                                  x.member_cv)),
                          self, false));
        OwnedArray<ExpressionMeaning> with_object;
        with_object.append(self);
        for (const ExpressionMeaning &each : lvalues)
            with_object.append(each);
        lvalues.clear();
        for (const ExpressionMeaning &each : with_object)
            lvalues.append(each);
    }
    /* /5: the promise constructed from the lvalues p1 ... pn when a
       constructor is viable for them, else value-initialized (an
       aggregate's: no constructor takes them) */
    {
        ExpressionMeaning constructed;
        bool by_parameters = false;
        if (!lvalues.empty() && !is_aggregate(promise_class.value())) {
            DiagnosticsSuppressed hush(diagnostics);
            by_parameters = class_direct_initialization(
                                n, promise_class.value(), lvalues,
                                constructed) == AnalysisResult::WellFormed;
        }
        OwnedArray<ExpressionMeaning> none;
        if (!by_parameters) {
            VTRY(value_initialized,
                 class_direct_initialization(n, promise_class.value(), none,
                                             constructed));
        }
    }
    VTRY(allocated, coroutine_allocation(n, at, promise_class.value(), lvalues,
                                         on_failure));
    function_state.coroutine = true;
    entity_table[f].coroutine = true;
    function_state.promise = make_automatic_variable(
        current_scope, 0, QualifiedType::make(promise.unqualified(), cv_none));
    function_state.handle = make_automatic_variable(
        current_scope, 0,
        QualifiedType::make(entity_table[handle].type.unqualified(), cv_none));
    ExpressionMeaning object;
    VTRY(named, promise_object(at, object));
    /* /6: "If both are found, the program is ill-formed" */
    bool ambiguous = false;
    if (class_member_lookup(promise_class.value(),
                            name_of(tokens, "return_void"), ambiguous) &&
        class_member_lookup(promise_class.value(),
                            name_of(tokens, "return_value"), ambiguous))
        return ill_formed(n,
                          "return_void and return_value are looked up in the "
                          "scope of the promise type: if both are found, the "
                          "program is ill-formed",
                          "dcl.fct.def.coroutine");
    /* /7: promise.get_return_object() */
    OwnedArray<ExpressionMeaning> none;
    ExpressionMeaning result;
    VTRY(got, required_member_call(n, at, object, "get_return_object", none,
                                   "the expression promise.get_return_object() "
                                   "initializes the result of a call to a "
                                   "coroutine",
                                   "dcl.fct.def.coroutine", result));
    /* /5: co_await promise.initial_suspend(), co_await
       promise.final_suspend() */
    for (const char *point : std::array{"initial_suspend", "final_suspend"}) {
        ExpressionMeaning suspend, awaited;
        VTRY(suspended, required_member_call(n, at, object, point, none,
                                             "a coroutine's body awaits "
                                             "promise.initial_suspend() and "
                                             "promise.final_suspend()",
                                             "dcl.fct.def.coroutine", suspend));
        VTRY(a, await_of(n, at, suspend, false, awaited, point[0] == 'f'));
    }
    /* /5: promise.unhandled_exception() in the handler (with exceptions) */
    if (tokens.files.behavior.exceptions) {
        ExpressionMeaning handled_call;
        VTRY(u, required_member_call(n, at, object, "unhandled_exception", none,
                                     "a coroutine's body calls "
                                     "promise.unhandled_exception() in its "
                                     "handler",
                                     "dcl.fct.def.coroutine", handled_call));
    }
    return AnalysisResult::WellFormed;
}

/*
 * the promise class c's own member function name called with the
 * arguments (found false: c has none of that name; ok false: the call is
 * ill-formed, reported unless quiet)
 */
AnalysisResult
SemanticAnalysis::promise_static_call(SyntaxRef n, sema::Class c, uint32_t name,
                                      OwnedArray<ExpressionMeaning> &arguments,
                                      bool quiet, bool &found, bool &ok,
                                      SemanticIndex &made)
{
    found = false;
    ok = false;
    made = {};
    bool several = false;
    const Optional<sema::Declared> member_found =
        class_member_lookup(c, name, several);
    if (several)
        return not_supported_because(n, "dcl.fct.def.coroutine",
                                     "an ambiguous allocation function of a "
                                     "promise type");
    if (!member_found)
        return AnalysisResult::WellFormed;
    const sema::Declared member = member_found.value();
    found = true;
    if (member_function_template_of(member) ||
        entity_table[member].kind != Entity::Kind::Function)
        return not_supported_because(n, "dcl.fct.def.coroutine",
                                     "a promise type's allocation function "
                                     "template");
    OwnedArray<sema::Function> set;
    overload_set(function_of(member), set);
    OwnedArray<SyntaxElement> syntax;
    for (size_t k = 0; k < arguments.size(); k++)
        syntax.append(SyntaxElement());
    ExpressionMeaning callee, call;
    AnalysisResult r = AnalysisResult::WellFormed;
    if (quiet) {
        DiagnosticsSuppressed hush(diagnostics);
        r = resolve_call(n, syntax, arguments, set, {}, callee);
        if (r == AnalysisResult::WellFormed)
            r = call_with(n, callee, callee.type, {}, {}, syntax, arguments,
                          call);
    } else {
        r = resolve_call(n, syntax, arguments, set, {}, callee);
        if (r == AnalysisResult::WellFormed)
            r = call_with(n, callee, callee.type, {}, {}, syntax, arguments,
                          call);
    }
    if (r == AnalysisResult::Unsupported)
        return r;
    ok = r == AnalysisResult::WellFormed;
    if (ok)
        made = call.node;
    return AnalysisResult::WellFormed;
}

/*
 * [dcl.fct.def.coroutine]/9: the promise's own operator new, called with
 * the size and the lvalues p1 ... pn, else with the size alone; /12: its
 * own operator delete, with the pointer and the size, else the pointer
 * alone.  (A global allocation function always serves.)
 */
AnalysisResult SemanticAnalysis::coroutine_allocation(
    SyntaxRef n, TokenIndex at, sema::Class c,
    const OwnedArray<ExpressionMeaning> &parameters, bool on_failure)
{
    SemanticIndex made = {};
    ExpressionMeaning size = integer_constant(size_fundamental_type(), 1, at);
    OwnedArray<ExpressionMeaning> arguments;
    arguments.append(size);
    for (const ExpressionMeaning &p : parameters)
        arguments.append(p);
    bool found = false, ok = false;
    const uint32_t allocate = allocation_function_name(AllocationFunction::New);
    VTRY(with_parameters,
         promise_static_call(n, c, allocate, arguments, true, found, ok, made));
    if (found && !ok) {
        OwnedArray<ExpressionMeaning> alone;
        alone.append(size);
        VTRY(sized,
             promise_static_call(n, c, allocate, alone, true, found, ok, made));
        if (!ok)
            return ill_formed(n,
                              "the allocation function looked up in the "
                              "promise type is not usable with the "
                              "coroutine's parameters or the size alone",
                              "dcl.fct.def.coroutine");
    }
    /* /10: with get_return_object_on_allocation_failure the allocation
       function is assumed to return nullptr on failure: the promise's
       non-throwing ([impl.clang] reports that at the operator new), or
       ::operator new(size_t, nothrow_t) */
    if (on_failure && found) {
        Optional<bool> throwing = call_may_throw(made);
        if (!throwing || throwing.value())
            return not_supported_because(
                n, "dcl.fct.def.coroutine",
                "a promise's operator new that may throw beside "
                "get_return_object_on_allocation_failure");
    }
    if (on_failure && !found && !nothrow_allocation_declared())
        return ill_formed(n,
                          "the allocation function is "
                          "::operator new(size_t, nothrow_t), which is not "
                          "declared",
                          "dcl.fct.def.coroutine");
    ExpressionMeaning pointer;
    pointer.type = QualifiedType::make(
        type_table.pointer_to(QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), cv_none)),
        cv_none);
    pointer.category = ValueCategory::Prvalue;
    pointer.evaluation = Constness::NotConstant;
    pointer.node = expression_node(SemanticNode::Kind::Allocated, pointer, at);
    const uint32_t release =
        allocation_function_name(AllocationFunction::Delete);
    OwnedArray<ExpressionMeaning> sized;
    sized.append(pointer);
    sized.append(size);
    VTRY(sized_release,
         promise_static_call(n, c, release, sized, true, found, ok, made));
    if (found && !ok) {
        OwnedArray<ExpressionMeaning> alone;
        alone.append(pointer);
        VTRY(released,
             promise_static_call(n, c, release, alone, true, found, ok, made));
        if (!ok)
            return ill_formed(n,
                              "the deallocation function looked up in the "
                              "promise type is no usual deallocation "
                              "function",
                              "dcl.fct.def.coroutine");
    }
    return AnalysisResult::WellFormed;
}

/* whether a global operator new(size_t, const std::nothrow_t &) is
   declared */
bool SemanticAnalysis::nothrow_allocation_declared()
{
    LookupResult found = lookup_qualified(
        global_scope(), allocation_function_name(AllocationFunction::New),
        LookupFilter::Any);
    OwnedArray<sema::Function> set;
    overload_set(function_or_none(index_of(found.entity)), set);
    for (sema::Function o : set) {
        CheckedSpan<const QualifiedType> parameters =
            type_table.parameters(entity_table[o].type.unqualified());
        if (parameters.size() != 2)
            continue;
        QualifiedType t = parameters[1];
        const struct Type &r = type_table[t.unqualified()];
        if (r.kind == Type::Kind::LvalueReference ||
            r.kind == Type::Kind::RvalueReference)
            t = r.operand;
        Optional<sema::Class> k = class_of_operand(t);
        if (k && named(declared_of(k->index()), "nothrow_t"))
            return true;
    }
    return false;
}

/* the checks of a coroutine's whole body, once it is analysed */
AnalysisResult SemanticAnalysis::coroutine_finish(SyntaxRef definition)
{
    /* [impl.clang] "the GNU address of label extension is not allowed in
       coroutines" */
    if (!function_state.label_addresses.empty())
        return ill_formed(definition,
                          "the GNU address of label extension is not allowed "
                          "in coroutines",
                          "ext.gnu_labels_as_values");
    /* [impl.clang] "variable length arrays in a coroutine are not
       supported" */
    if (function_state.variable_length)
        return ill_formed(definition,
                          "variable length arrays in a coroutine are not "
                          "supported",
                          "ext.clang_vla");
    return AnalysisResult::WellFormed;
}

/* [expr.await]/3: p, an lvalue naming the promise object */
AnalysisResult SemanticAnalysis::promise_object(TokenIndex at,
                                                ExpressionMeaning &m)
{
    m = ExpressionMeaning();
    return named_entity(at, function_state.promise.value(), m, false);
}

/*
 * [expr.await]/3-4: co_await of a (an operand analysed, or the operand a
 * yield-expression or a suspend point gives with transform false): the
 * awaiter's await_ready, await_suspend(h) and await_resume; m is the
 * await-resume call, whose type and value category the await-expression
 * has.
 */
AnalysisResult SemanticAnalysis::await_of(SyntaxRef n, TokenIndex at,
                                          ExpressionMeaning a, bool transform,
                                          ExpressionMeaning &m,
                                          bool final_point)
{
    ExpressionMeaning promise;
    VTRY(p, promise_object(at, promise));
    if (transform) {
        /* "the unqualified-id await_transform is looked up within the
           scope of P ..., and if this lookup finds at least one
           declaration, then a is p.await_transform(cast-expression)" */
        OwnedArray<ExpressionMeaning> operand;
        operand.append(a);
        bool found = false;
        ExpressionMeaning transformed;
        VTRY(t, coroutine_member_call(n, at, promise, "await_transform",
                                      operand, found, transformed));
        if (found)
            a = transformed;
    }
    /* o: "determined by enumerating the applicable operator co_await
       functions for an argument a ([over.match.oper]), and choosing the
       best one through overload resolution"; no viable one: a */
    /* (the operand as given: its call is checked for throwing too) */
    const SemanticIndex operand_call = a.node;
    {
        OwnedArray<SyntaxElement> syntax;
        syntax.append(SyntaxElement());
        OwnedArray<ExpressionMeaning> operands;
        operands.append(a);
        bool handled = false;
        ExpressionMeaning o;
        VTRY(chosen, overloaded_operator(n, at, co_await_operator, false,
                                         syntax, operands, handled, o));
        if (handled)
            a = o;
    }
    if (!class_of_operand(a.type))
        return ill_formed(n,
                          "the awaiter e.await_ready(), e.await_suspend(h) and "
                          "e.await_resume() are member calls: e shall have a "
                          "class type",
                          "expr.await");
    OwnedArray<ExpressionMeaning> none;
    ExpressionMeaning ready;
    VTRY(r1, required_member_call(n, at, a, "await_ready", none,
                                  "await-ready is the expression "
                                  "e.await_ready()",
                                  "expr.await", ready));
    /* (contextual_bool may replace the node by a conversion call) */
    const SemanticIndex ready_call = ready.node;
    VTRY(r2, contextual_bool(n, ready));
    OwnedArray<ExpressionMeaning> handle;
    /* (h is a prvalue in clang's: an xvalue binds where it does) */
    ExpressionMeaning h;
    VTRY(handle_named,
         named_entity(at, function_state.handle.value(), h, false));
    h.category = ValueCategory::Xvalue;
    handle.append(h);
    ExpressionMeaning suspend;
    VTRY(r3, required_member_call(n, at, a, "await_suspend", handle,
                                  "await-suspend is the expression "
                                  "e.await_suspend(h)",
                                  "expr.await", suspend));
    /* "which shall be a prvalue of type void, bool, or
       std::coroutine_handle<Z> for some type Z" */
    FundamentalType kind = fundamental_of(suspend.type);
    Optional<sema::Class> returned = class_of_operand(suspend.type);
    /* (a specialization of the std::coroutine_handle template: the one
       startup made the handle h from) */
    Optional<sema::Class> own_handle =
        class_of_operand(entity_table[function_state.handle].type);
    bool handle_result =
        returned && own_handle &&
        index_of(specialized_template(returned->index())) &&
        index_of(specialized_template(returned->index())) ==
            index_of(specialized_template(own_handle->index()));
    if (suspend.category != ValueCategory::Prvalue ||
        (kind != FundamentalType::Void && kind != FundamentalType::Bool &&
         !handle_result))
        return ill_formed(n,
                          "await-suspend shall be a prvalue of type void, "
                          "bool, or std::coroutine_handle<Z> for some type Z",
                          "expr.await");
    VTRY(r4, required_member_call(n, at, a, "await_resume", none,
                                  "await-resume is the expression "
                                  "e.await_resume()",
                                  "expr.await", m));
    /* [dcl.fct.def.coroutine]/15: "The expression co_await
       promise.final_suspend() shall not be potentially-throwing": its
       calls, and a prvalue awaiter's destructor ([except.spec]/6) */
    if (!final_point)
        return AnalysisResult::WellFormed;
    bool throwing = false;
    for (SemanticIndex call : std::array{operand_call, a.node, ready_call,
                                         ready.node, suspend.node, m.node}) {
        Optional<bool> t = call_may_throw(call);
        if (!t)
            return not_supported_because(
                n, "dcl.fct.def.coroutine",
                "a final suspend point whose calls are not plain calls");
        throwing = throwing || t.value();
    }
    if (a.category == ValueCategory::Prvalue) {
        Optional<sema::Class> awaiter = class_of_operand(a.type);
        Optional<sema::Function> destructor;
        if (awaiter)
            destructor = destructor_of(awaiter.value());
        if (destructor &&
            entity_table[destructor].exceptions.allows !=
                ExceptionSpecification::Allowance::None &&
            !type_table[entity_table[destructor].type.unqualified()]
                 .non_throwing)
            throwing = true;
    }
    if (throwing)
        return ill_formed(n,
                          "the expression co_await promise.final_suspend() "
                          "shall not be potentially-throwing",
                          "dcl.fct.def.coroutine");
    return AnalysisResult::WellFormed;
}

/* [except.spec]/6: whether the function call node may throw: its callee's
   exception specification (none: not a call of a named function) */
Optional<bool> SemanticAnalysis::call_may_throw(SemanticIndex node) const
{
    while (node && semantics[node].kind == SemanticNode::Kind::Conversion)
        node = semantics[node].as<SemanticNode::Kind::Conversion>().operand();
    if (!node || semantics[node].kind != SemanticNode::Kind::Call)
        return {};
    SemanticIndex callee =
        semantics[node].as<SemanticNode::Kind::Call>().callee();
    while (semantics[callee].kind == SemanticNode::Kind::Conversion)
        callee =
            semantics[callee].as<SemanticNode::Kind::Conversion>().operand();
    Optional<sema::Declared> f;
    if (semantics[callee].kind == SemanticNode::Kind::Entity)
        f = declared_or_none(semantics[callee].entity_a());
    else if (semantics[callee].kind == SemanticNode::Kind::BoundMemberFunction)
        f = declared_or_none(semantics[callee].entity_b());
    if (!f || entity_table[f.value()].kind != Entity::Kind::Function)
        return {};
    const Entity &x = entity_table[f.value()];
    return x.exceptions.allows != ExceptionSpecification::Allowance::None &&
           !type_table[x.type.unqualified()].non_throwing;
}

/* [expr.await]: co_await cast-expression */
AnalysisResult SemanticAnalysis::await_expression(SyntaxElement e,
                                                  ExpressionMeaning &m)
{
    TokenIndex at = e.first_token();
    if (unevaluated && !function_state.discarded)
        return ill_formed(current_declaration,
                          "an await-expression shall appear only in a "
                          "potentially-evaluated expression",
                          "expr.await");
    if (function_state.jump_handler)
        return ill_formed(current_declaration,
                          "an await-expression shall appear only outside of a "
                          "handler",
                          "expr.await");
    VTRY(started, coroutine_start(current_declaration, at));
    ExpressionMeaning operand;
    VTRY(r, expression(first_element(e.elements(1)), operand));
    return await_of(current_declaration, at, operand, true, m, false);
}

/* [expr.yield]/1: co_yield e is co_await p.yield_value(e) */
AnalysisResult SemanticAnalysis::yield_expression(SyntaxElement e,
                                                  ExpressionMeaning &m)
{
    TokenIndex at = e.first_token();
    if (unevaluated && !function_state.discarded)
        return ill_formed(current_declaration,
                          "a yield-expression shall appear only in a "
                          "potentially-evaluated expression",
                          "expr.yield");
    /* [expr.yield]/1: "only within a suspension context" */
    if (function_state.jump_handler)
        return ill_formed(current_declaration,
                          "a yield-expression shall appear only within a "
                          "suspension context",
                          "expr.yield");
    VTRY(started, coroutine_start(current_declaration, at));
    SyntaxElement operand_syntax = first_element(e.elements(1));
    if (operand_syntax.is(SyntaxKind::BracedInitList))
        return not_supported_because(current_declaration, "expr.yield",
                                     "a co_yield of a braced-init-list");
    ExpressionMeaning operand;
    VTRY(r, expression(operand_syntax, operand));
    ExpressionMeaning promise, yielded;
    VTRY(p, promise_object(at, promise));
    OwnedArray<ExpressionMeaning> arguments;
    arguments.append(operand);
    VTRY(y, required_member_call(current_declaration, at, promise,
                                 "yield_value", arguments,
                                 "the yield-expression is equivalent to "
                                 "co_await p.yield_value(e)",
                                 "expr.yield", yielded));
    return await_of(current_declaration, at, yielded, false, m, false);
}

/*
 * [stmt.return.coroutine]/2: co_return with an operand of non-void type is
 * p.return_value(operand); otherwise the operand (if any) is evaluated and
 * p.return_void() called.  built: that call as an expression statement.
 */
AnalysisResult SemanticAnalysis::coroutine_return(SyntaxRef n,
                                                  SemanticIndex &built)
{
    TokenIndex at = n.first_token();
    VTRY(started, coroutine_start(n, at));
    ExpressionMeaning promise, call;
    VTRY(p, promise_object(at, promise));
    OwnedArray<ExpressionMeaning> arguments;
    const char *member = "return_void";
    if (n.size() == 3) {
        SyntaxElement operand_syntax = first_element(n.elements(1));
        if (operand_syntax.is(SyntaxKind::BracedInitList))
            return not_supported_because(n, "stmt.return.coroutine",
                                         "a co_return of a braced-init-list");
        ExpressionMeaning operand;
        /* an operand that named a template argument (type-dependent in the
           template) and is void: clang calls return_value for some
           (ctx.f(v)) and return_void for others (f(p, t)) */
        bool named_before = argument_named;
        argument_named = false;
        AnalysisResult r = expression(operand_syntax, operand);
        bool dependent = argument_named &&
                         entity_table[function_state.function].instantiation;
        argument_named = argument_named || named_before;
        VTRY(analysed, r);
        bool void_operand =
            fundamental_of(operand.type) == FundamentalType::Void;
        if (dependent && void_operand)
            return not_supported_because(
                n, "stmt.return.coroutine",
                "a co_return of a dependent operand that is void");
        /* [class.copy.elision]/3: "an implicitly movable entity" named
           by the operand is an xvalue (clang's in C++20 too: P2266R3,
           no second resolution as an lvalue) */
        if (operand.category == ValueCategory::Lvalue &&
            implicitly_movable(operand_syntax))
            operand.category = ValueCategory::Xvalue;
        if (!void_operand) {
            member = "return_value";
            arguments.append(operand);
        }
    }
    VTRY(c, required_member_call(n, at, promise, member, arguments,
                                 "a co_return statement calls "
                                 "p.return_value(operand) or p.return_void()",
                                 "stmt.return.coroutine", call));
    built =
        statement_node(SemanticNode::Kind::ExpressionStatement, at, call.node);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
