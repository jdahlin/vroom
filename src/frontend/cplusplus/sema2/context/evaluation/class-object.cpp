/*
 * class-object.cpp: objects of class type: their initialization by
 * aggregates, copies, constructors and calls ([dcl.init]), and their
 * destruction ([class.dtor]) (evaluator.h).
 */
#include "evaluator.h"
#include "layout.h"
#include "../restore.h"

namespace cplusplus::sema2
{

static EvaluationResult unsupported_class(Location at, const char *what)
{
    return {.status = EvaluationStatus::Unsupported,
            .unsupported_at = at,
            .subclause = "expr.const",
            .what = what};
}

static bool failed(const EvaluationResult &result)
{
    return result.status != EvaluationStatus::Value;
}

void Evaluator::set_value(uint32_t slot, uint64_t value)
{
    Binding binding = (*bindings)[slot];
    binding.initialized = true;
    binding.value = value;
    bindings->set(slot, binding);
}

/* the values of `count` slots, and which have one */
void Evaluator::copy_slots(uint32_t to, uint32_t from, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        Binding binding = (*bindings)[to + i];
        Binding source = (*bindings)[from + i];
        binding.initialized = source.initialized;
        binding.value = source.value;
        bindings->set(to + i, binding);
    }
}

void Evaluator::end_lifetime(uint32_t slot, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        Binding binding = (*bindings)[slot + i];
        binding.initialized = false;
        bindings->set(slot + i, binding);
    }
}

void Evaluator::mark_union(uint32_t slot, Class c)
{
    if (c.key() != ClassKey::Union)
        return;
    auto count = class_slot_count(c);
    for (uint32_t i = 0; count && i < *count; i++) {
        Binding binding = (*bindings)[slot + i];
        binding.union_member = true;
        bindings->set(slot + i, binding);
    }
}

/* [class.union]/5: the other members' lifetimes end */
void Evaluator::activate(uint32_t object, Class c, Declaration member)
{
    for (Declaration d : c.members()) {
        auto other = d.as_data_member();
        if (!other || Declaration(*other) == member)
            continue;
        auto at = member_slot(c, d);
        auto count = slot_count(other->type());
        if (at && count)
            end_lifetime(object + *at, *count);
    }
}

EvaluationResult Evaluator::object(Type type, Expression init, bool destroyed)
{
    auto count = slot_count(type);
    auto c = type.as_class();
    if (!count || (destroyed && c && c->has_nontrivial_destructor()))
        return unsupported_class(init.where(),
                                 "a constexpr object of this class");
    return with_objects([&] {
        uint32_t slot = bindings->size();
        push_object(*count, {}, false);
        EvaluationResult result = initialize(slot, type, init);
        bindings->truncate(slot);
        return result;
    });
}

bool Evaluator::object_values(Type type, Expression init,
                              OwnedArray<uint64_t> &out)
{
    auto count = slot_count(type);
    auto c = type.as_class();
    if (!count || !c || c->has_nontrivial_destructor())
        return false;
    return with_objects([&] {
        uint32_t slot = bindings->size();
        push_object(*count, {}, false);
        bool known = !failed(initialize(slot, type, init));
        for (uint32_t i = 0; known && i < *count; i++) {
            Binding binding = (*bindings)[slot + i];
            /* (an empty class's slot has none) */
            if (!binding.initialized && *count > 1)
                known = false;
            out.append(binding.value);
        }
        bindings->truncate(slot);
        return known;
    });
}

EvaluationResult Evaluator::initialize(uint32_t slot, Type type,
                                       Expression init)
{
    auto c = type.as_class();
    if (!c) {
        EvaluationResult value = evaluate(init);
        if (!failed(value))
            set_value(slot, value.value);
        return value;
    }
    switch (init.kind()) {
    case ExpressionKind::Aggregate:
        return aggregate(slot, *c, init);
    /* [class.copy.ctor]/14: a trivial copy */
    case ExpressionKind::LvalueToRvalue: {
        Located source = locate(init.operand());
        if (!source.slot)
            return source.failure;
        auto count = class_slot_count(*c);
        if (!count)
            break;
        copy_slots(slot, *source.slot, *count);
        return {};
    }
    case ExpressionKind::Construct:
        return construct(slot, init);
    /* [dcl.init]/8: zero-initialized, then default-initialized */
    case ExpressionKind::ValueInitialize: {
        auto count = class_slot_count(*c);
        if (!count)
            break;
        for (uint32_t i = 0; i < *count; i++)
            set_value(slot + i, 0);
        return default_initialize(slot, *c, init);
    }
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall: {
        Restore<Optional<uint64_t>> result(result_object, designator(slot));
        return evaluate(init);
    }
    case ExpressionKind::Comma: {
        EvaluationResult left = discard(init.left());
        if (failed(left))
            return left;
        return initialize(slot, type, init.right());
    }
    case ExpressionKind::Conditional: {
        EvaluationResult condition = evaluate(init.condition());
        if (failed(condition))
            return condition;
        if (condition.value)
            return initialize(slot, type, init.if_true());
        return initialize(slot, type, init.if_false());
    }
    default:
        break;
    }
    return unsupported_class(init.where(),
                             "this initialization of a class object");
}

/* [dcl.init.aggr]: each member of an aggregate from its element (of a
   union, one member from the first) */
EvaluationResult Evaluator::aggregate(uint32_t slot, Class c, Expression init)
{
    bool union_ = c.key() == ClassKey::Union;
    mark_union(slot, c);
    /* (a default member initializer's `this` is the aggregate's,
       [class.mem]/9) */
    uint64_t object = designator(slot);
    Expression::Arguments elements = init.arguments();
    auto element = elements.begin();
    /* [dcl.init.aggr]/2.2: "the direct base classes in declaration order,
       followed by the direct non-static data members" */
    for (BaseClass base : c.bases()) {
        if (element == elements.end())
            break;
        auto at = base_slot(c, base.base);
        if (!at)
            return unsupported_class(init.where(), "a base of this class");
        EvaluationResult result =
            initialize(slot + *at, Type::of_class(base.base), *element);
        if (failed(result))
            return result;
        ++element;
    }
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member || (member->bit_width() && member->name() == Name(0)))
            continue;
        if (element == elements.end())
            break;
        if (union_ && init.declaration() && !(*init.declaration() == d))
            continue;
        Restore<Optional<uint64_t>> outer(this_value);
        auto by_default = member->default_initializer();
        if (by_default && *by_default == *element)
            this_value = object;
        auto at = member_slot(c, d);
        if (!at)
            return unsupported_class(init.where(), "a member of this class");
        EvaluationResult result =
            initialize(slot + *at, member->type(), *element);
        if (failed(result))
            return result;
        if (union_)
            break;
        ++element;
    }
    return {};
}

/* [dcl.init]/7: by the default constructor, or each subobject
   default-initialized (a scalar is left without a value) */
EvaluationResult Evaluator::default_initialize(uint32_t slot, Class c,
                                               Expression at)
{
    if (auto constructor = c.default_constructor();
        constructor && !c.default_constructor_is_implicit()) {
        auto body = constructor->body();
        if (!body || constructor->constexpr_kind() == ConstexprKind::None)
            return unsupported_class(at.where(), "this default constructor");
        Restore<Optional<uint64_t>> self(constructing, designator(slot));
        return invoke(at, *constructor, *body, false);
    }
    for (BaseClass base : c.bases()) {
        auto offset = base_slot(c, base.base);
        if (!offset)
            return unsupported_class(at.where(), "a base of this class");
        EvaluationResult result =
            default_initialize(slot + *offset, base.base, at);
        if (failed(result))
            return result;
    }
    bool union_ = c.key() == ClassKey::Union;
    mark_union(slot, c);
    uint64_t object = designator(slot);
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        auto offset = member_slot(c, d);
        if (!offset)
            return unsupported_class(at.where(), "a member of this class");
        EvaluationResult result;
        if (auto initializer = member->default_initializer()) {
            Restore<Optional<uint64_t>> self(this_value, object);
            result = initialize(slot + *offset, member->type(), *initializer);
            /* [class.union]/2: the one member with one is active */
            if (union_ && !failed(result)) {
                activate(slot, c, d);
                return result;
            }
        } else if (auto inner = member->type().as_class(); inner && !union_) {
            result = default_initialize(slot + *offset, *inner, at);
        }
        if (failed(result))
            return result;
    }
    return {};
}

/* [class.base.init]/13: the bases, then the members, in order, each from
   its mem-initializer, else its default member initializer */
EvaluationResult Evaluator::member_initializers(Function f, Class c,
                                                uint32_t slot, Expression at)
{
    /* /6: a delegating constructor's target initializes the object */
    if (auto delegated = f.member_initializer(c))
        return initialize(slot, delegated->type(), *delegated);
    for (BaseClass base : c.bases()) {
        auto offset = base_slot(c, base.base);
        if (!offset)
            return unsupported_class(at.where(), "a base of this class");
        EvaluationResult result;
        if (auto initializer = f.member_initializer(base.base))
            result =
                initialize(slot + *offset, initializer->type(), *initializer);
        else
            result = default_initialize(slot + *offset, base.base, at);
        if (failed(result))
            return result;
    }
    bool union_ = c.key() == ClassKey::Union;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        auto offset = member_slot(c, d);
        if (!offset)
            return unsupported_class(at.where(), "a member of this class");
        auto initializer = f.member_initializer(d);
        if (!initializer && !union_)
            initializer = member->default_initializer();
        EvaluationResult result;
        if (initializer)
            result = initialize(slot + *offset, member->type(), *initializer);
        else if (auto inner = member->type().as_class(); inner && !union_)
            result = default_initialize(slot + *offset, *inner, at);
        if (failed(result))
            return result;
    }
    return {};
}

/* [class.ctor]: the object in `slot` made by the constructor `init`
   calls */
EvaluationResult Evaluator::construct(uint32_t slot, Expression init)
{
    Function f = init.called();
    if (f.constexpr_kind() == ConstexprKind::None)
        return {.status = EvaluationStatus::NotConstant,
                .violation = Violation::NonConstexprCall,
                .at = init};
    auto body = f.body();
    /* /5.3: an undefined constexpr constructor */
    if (!body && !f.is_defaulted() && !f.specialization() &&
        !f.instantiated_from())
        return {.status = EvaluationStatus::NotConstant,
                .violation = Violation::UndefinedFunction,
                .at = init};
    if (!body || f.parameters().variadic())
        return unsupported_class(init.where(), "this constructor");
    if (depth == depth_limit)
        return {.status = EvaluationStatus::NotConstant,
                .violation = Violation::DepthExceeded,
                .at = init};
    Restore<Optional<uint64_t>> self(constructing, designator(slot));
    return invoke(init, f, *body, true);
}

/* [class.dtor]/9: the destructor's body, then the members and bases in
   the reverse order of their construction */
EvaluationResult Evaluator::destroy(uint32_t slot, Class c)
{
    if (auto destructor = c.provided_destructor()) {
        auto body = destructor->body();
        if (!body || destructor->constexpr_kind() == ConstexprKind::None)
            return unsupported_class(destructor->where(),
                                     "the evaluation of this destructor");
        Restore<uint32_t> frame(frame_base, bindings->size());
        Restore<Optional<uint64_t>> self(this_value, designator(slot));
        Restore<Optional<uint64_t>> result(result_object, none_value);
        Restore<uint32_t> deeper(depth, depth + 1);
        Restore<bool> referring(returns_reference, false);
        Restore<Optional<Statement>> label(seeking, none_value);
        Restore<Optional<Assignment>> assignment(assigning, none_value);
        Flow flow = execute(*body);
        if (flow.jump == Jump::Done && failed(flow.result))
            return flow.result;
    }
    /* (a member's or a base's destructor is not run yet) */
    bool subobjects = false;
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto inner = member->type().as_class())
                subobjects = subobjects || inner->has_nontrivial_destructor();
    for (BaseClass base : c.bases())
        subobjects = subobjects || base.base.has_nontrivial_destructor();
    if (subobjects)
        return unsupported_class(Declaration(c).where(),
                                 "the destruction of this class");
    return {};
}

/* [stmt.jump]/2: the objects a scope declared end with it, in reverse */
Evaluator::Flow Evaluator::leave(uint32_t mark, Flow flow)
{
    bool complete = flow.jump != Jump::Done || !failed(flow.result);
    for (uint32_t i = bindings->size(); complete && i-- > mark;) {
        Binding binding = (*bindings)[i];
        if (!binding.destroyed_class)
            continue;
        EvaluationResult result = destroy(i, *binding.destroyed_class);
        if (failed(result)) {
            flow = failed_flow(result);
            break;
        }
    }
    bindings->truncate(mark);
    return flow;
}

} // namespace cplusplus::sema2
