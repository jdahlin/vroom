/* exception-specification.cpp: [except.spec] (exception-specification.h) */
module;

module cplusplus;

import :internal;
import :context;
import :model;

extern "C++" {

namespace cplusplus::sema
{

/* what an evaluation does.  Each class's default construction and its
   destruction are looked into once, however many subobjects are of it: what
   it adds, it added the first time */
class Effects
{
  public:
    OperandEffects subobject_destruction(Class c);
    OperandEffects operand_effects(Expression e);
    OperandEffects temporary_effects(Expression e);
    OperandEffects call_effects(Function f);
    OperandEffects construction_effects(Class c);
    OperandEffects destructor_effects(Class c);
    OperandEffects destruction_effects(Class c);
    OperandEffects object_destruction(Type type);

  private:
    OperandEffects subobject_construction(Class c, Optional<Class> but);
    IndexSet<DeclarationIndex> constructed;
    IndexSet<DeclarationIndex> destroyed;
};

static bool may_throw(const OperandEffects &found)
{
    return found.throwing || found.unknown || found.uninstantiated;
}

bool potentially_throwing(Expression e)
{
    return may_throw(Effects().operand_effects(e));
}

/* [except.spec]/7: the implicit default constructor of `c` is
   potentially-throwing when a subobject's default construction or a
   default member initializer is (/8: an inherited constructor's, but for
   the base class `but`) */
OperandEffects Effects::subobject_construction(Class c, Optional<Class> but)
{
    OperandEffects found;
    for (BaseClass base : c.bases())
        if (!but || Declaration(*but) != Declaration(base.base))
            found.add(construction_effects(base.base));
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        /* ([temp.inst]/3: instantiated when it is needed) */
        if (member->initializer_instantiation() == Instantiation::Used)
            found.uninstantiated = member;
        else if (auto initializer = member->default_initializer())
            found.add(operand_effects(*initializer));
        else if (auto inner = member->element_type().as_class())
            found.add(construction_effects(*inner));
    }
    found.side_effects = false;
    return found;
}

/* [except.spec]/8: "The exception specification for an implicitly-declared
   destructor, or a destructor without a noexcept-specifier, is
   potentially-throwing if and only if any of the destructors for any of
   its potentially constructed subobjects is potentially-throwing or the
   destructor is virtual and the destructor of any virtual base class is
   potentially-throwing." */
OperandEffects Effects::subobject_destruction(Class c)
{
    OperandEffects found;
    for (BaseClass base : c.bases())
        found.add(destructor_effects(base.base));
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto inner = member->element_type().as_class())
                found.add(destructor_effects(*inner));
    return found;
}

/* what a call of `f` does; GNU's nothrow says it of the call, not of its
   type */
OperandEffects Effects::call_effects(Function f)
{
    OperandEffects found;
    ParameterList parameters = f.parameters();
    if (parameters.exception_state() != ExceptionState::Known) {
        found.unknown = f;
        return found;
    }
    if (f.symbol_attributes().nothrow)
        return found;
    /* (an instance has its template's; an explicit specialization its own) */
    Optional<Declaration> pattern = f.instantiated_from();
    if (auto special = f.specialization();
        special && f.explicitly() != Explicitly::Specialized)
        pattern = special->of().pattern();
    if (pattern && pattern->symbol_attributes().nothrow)
        return found;
    auto c = f.object_class();
    if (auto from = f.inherited_from()) {
        found = call_effects(*from);
        found.add(subobject_construction(*c, from->object_class()));
        return found;
    }
    found.throwing = !parameters.non_throwing();
    if (!found.throwing || parameters.noexcept_written() || !c)
        return found;
    /* (a defaulted copy or move member's is in its declaration) */
    if (f.name().is_destructor())
        return subobject_destruction(*c);
    if (f.is_defaulted() && f.is_constructor() && parameters.empty())
        return subobject_construction(*c, none_value);
    return found;
}

static bool callable_without_arguments(Function f)
{
    bool callable = true;
    for (Parameter parameter : f.parameters())
        callable = callable && (parameter.has_default ||
                                parameter.type.as_pack_expansion());
    return callable;
}

OperandEffects Effects::construction_effects(Class c)
{
    if (!constructed.insert(c.index()))
        return {};
    if (auto declared = c.default_constructor())
        return call_effects(*declared);
    if (auto selected = c.selected_default_constructor())
        return call_effects(*selected);
    /* [class.default.ctor]/1: a constructor template's specialization, not
       chosen yet: what its pattern says when that depends on nothing */
    Optional<Function> pattern;
    for (Declaration d : c.members())
        if (auto of = d.as_template())
            if (auto from = of->pattern())
                if (auto f = from->as_function();
                    f && f->is_constructor() && callable_without_arguments(*f))
                    pattern = f;
    if (pattern) {
        OperandEffects found;
        ParameterList parameters = pattern->parameters();
        found.throwing =
            !exception_state_usable(parameters.exception_state()) ||
            !parameters.non_throwing();
        return found;
    }
    return subobject_construction(c, none_value);
}

OperandEffects Effects::destructor_effects(Class c)
{
    if (c.has_nothrow_destruction() || !destroyed.insert(c.index()))
        return {};
    if (auto declared = c.destructor())
        return call_effects(*declared);
    return subobject_destruction(c);
}

/* ([impl.clang]: a trivial destructor is not called, whatever its exception
   specification) */
OperandEffects Effects::destruction_effects(Class c)
{
    if (!c.has_nontrivial_destructor())
        return {};
    return destructor_effects(c);
}

bool default_construction_throws(Class c)
{
    return may_throw(Effects().construction_effects(c));
}

bool destruction_throws(Class c)
{
    return may_throw(Effects().destruction_effects(c));
}

bool destructor_implied_non_throwing(Class c)
{
    return !may_throw(Effects().subobject_destruction(c));
}

bool non_throwing(Function f)
{
    return !may_throw(Effects().call_effects(f));
}

/* of a statement expression's statements, those of its expressions (a
   variable without an initializer: its implicit constructor does not
   throw) and its variables' destructors */
OperandEffects Effects::object_destruction(Type type)
{
    type = type.element_type();
    if (auto c = type.as_class())
        return destruction_effects(*c);
    return {};
}

/* [class.temporary]/4: destroyed at the end of the full-expression */
OperandEffects Effects::temporary_effects(Expression e)
{
    OperandEffects found = operand_effects(e);
    if (e.is_prvalue())
        found.add(object_destruction(e.type()));
    return found;
}

struct StatementEffects {
    Effects &effects;
    OperandEffects found;
    void add(Optional<Expression> e)
    {
        if (e)
            found.add(effects.operand_effects(*e));
    }
    void operator()(Statement s)
    {
        switch (s.kind()) {
        case StatementKind::Declaration:
            for (Variable v : s.variables()) {
                add(v.initializer());
                if (v.storage_duration() == StorageDuration::Automatic)
                    found.add(effects.object_destruction(v.type()));
            }
            break;
        case StatementKind::Try: {
            /* [except.handle]/3: nothing of its block leaves a try-block
               with a handler `...` */
            bool all = false;
            for (Statement handler : s.handlers())
                all = all || !handler.caught_type();
            if (!all)
                break;
            for (Statement handler : s.handlers())
                (*this)(handler);
            return;
        }
        case StatementKind::Assembly:
            for (AssemblyPart part : s.assembly().parts())
                add(part.operand);
            break;
        default:
            break;
        }
        each_in_header(s, *this);
        each_substatement(s, *this);
    }
};

OperandEffects Effects::operand_effects(Expression e)
{
    OperandEffects found;
    switch (e.kind()) {
    /* (a noexcept-expression's own operand is unevaluated: a leaf) */
    case ExpressionKind::Literal:
    case ExpressionKind::StringLiteral:
    case ExpressionKind::Name:
    case ExpressionKind::This:
    case ExpressionKind::Assigned:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::Noexcept:
    case ExpressionKind::Enumerator:
    case ExpressionKind::MemberAddress:
    case ExpressionKind::SizeOf:
    case ExpressionKind::VariableSize:
    case ExpressionKind::OffsetOf:
    case ExpressionKind::LabelAddress:
    case ExpressionKind::BlockLiteral:
    /* (a dependent operand is decided at instantiation: the
       noexcept-expression is value-dependent then) */
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Lambda:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::Property:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::OverloadSet:
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
        return found;
    /* (clang's: the probed operand's, though it is not run) */
    case ExpressionKind::Constant:
    case ExpressionKind::ConstantProbe:
        return operand_effects(e.operand());
    /* [ext:clang_vla]: as clang, a cast to a variably modified type may
       throw; a sizeof of one (below) does not */
    case ExpressionKind::VariableBound:
        found = operand_effects(e.operand());
        /* (a literal: a value-dependent bound that became constant) */
        if (e.operand().kind() != ExpressionKind::Literal)
            found.throwing = true;
        return found;
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::Construct:
        found = call_effects(e.called());
        found.calls = true;
        if (e.kind() == ExpressionKind::MemberCall)
            found.add(operand_effects(e.object_pointer()));
        for (Expression argument : e.arguments())
            found.add(temporary_effects(argument));
        return found;
    /* [dcl.init]/8.2: the implicit default constructor's */
    case ExpressionKind::ValueInitialize:
        if (auto c = e.type().as_class())
            found = construction_effects(*c);
        found.calls = true;
        return found;
    case ExpressionKind::StatementExpression: {
        StatementEffects statements{.effects = *this, .found = {}};
        statements(e.body());
        statements.found.calls = true;
        return statements.found;
    }
    /* [dcl.init.aggr]: its elements' */
    case ExpressionKind::Aggregate:
    case ExpressionKind::BracedList:
    case ExpressionKind::VectorOperation:
        for (Expression element : e.arguments())
            found.add(operand_effects(element));
        return found;
    /* [except.spec]/13: a call through a pointer to a function whose type
       is not non-throwing is potentially-throwing */
    case ExpressionKind::IndirectCall:
        found = operand_effects(e.callee());
        found.throwing = found.throwing || !e.callee_type().is_noexcept();
        found.calls = true;
        for (Expression argument : e.arguments())
            found.add(temporary_effects(argument));
        return found;
    /* (static_cast<void> of a class prvalue makes a temporary too) */
    case ExpressionKind::Conversion:
    case ExpressionKind::Materialize:
        return temporary_effects(e.operand());
    case ExpressionKind::LvalueToRvalue:
        found = operand_effects(e.operand());
        /* ([intro.execution]/7: reading a volatile glvalue is a side effect) */
        found.calls = found.calls || e.operand().type().is_volatile();
        return found;
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Unary:
    case ExpressionKind::Designated:
    case ExpressionKind::BitCast:
        return operand_effects(e.operand());
    case ExpressionKind::Member:
        return operand_effects(e.object());
    case ExpressionKind::ArrayElement:
    case ExpressionKind::Forwarded:
        return operand_effects(e.operand());
    case ExpressionKind::Elementwise:
        return operand_effects(e.right());
    case ExpressionKind::Comma:
        /* [impl.clang]: what a size is measured after has no effect */
        if (e.measures_after_bounds())
            return found;
        found = temporary_effects(e.left());
        found.add(operand_effects(e.right()));
        return found;
    case ExpressionKind::Binary:
    case ExpressionKind::Logical:
    case ExpressionKind::MemberPointerAccess:
    case ExpressionKind::VectorElement:
        found = temporary_effects(e.left());
        found.add(operand_effects(e.right()));
        return found;
    case ExpressionKind::Conditional:
        found = operand_effects(e.condition());
        found.add(operand_effects(e.if_true()));
        found.add(operand_effects(e.if_false()));
        return found;
    /* [expr.new]/23, /24: the allocation function's call, the object's
       initialization; [expr.new]/9: an array's length not known to be
       valid throws std::bad_array_new_length */
    case ExpressionKind::New: {
        NewForm form = e.new_form();
        if (form.dependent)
            return found;
        found.calls = true;
        if (!form.reserved)
            found.add(call_effects(e.allocation_function()));
        for (Expression operand : e.operands())
            found.add(operand_effects(operand));
        return found;
    }
    /* [expr.delete]/7, /9: the destructor's call; a deallocation function
       does not throw */
    case ExpressionKind::Delete: {
        found = operand_effects(e.operand());
        found.calls = true;
        auto pointer = e.operand().type().as_pointer();
        if (e.delete_form().dependent || !pointer)
            return found;
        /* [expr.delete]/7: a destroying operator delete alone is called,
           unless the dynamic type's destructor decides */
        DeleteForm form = e.delete_form();
        if (!form.virtual_)
            found.add(call_effects(e.deallocation_function()));
        if (form.usual.destroying && !form.virtual_)
            return found;
        Type object = pointer->pointee().element_type();
        if (auto c = object.as_class(); c && object.is_complete())
            found.add(destruction_effects(*c));
        return found;
    }
    case ExpressionKind::Destroy:
        found = operand_effects(e.operand());
        found.calls = true;
        if (auto c = e.destroyed_type().as_class())
            found.add(destruction_effects(*c));
        return found;
    /* [except.spec]/6.2 */
    case ExpressionKind::Throw:
        found.throwing = true;
        found.calls = true;
        return found;
    /* [except.spec]/6.4: "a typeid expression applied to a (possibly
       parenthesized) built-in unary * operator applied to a pointer to a
       polymorphic class type" */
    case ExpressionKind::TypeId:
        if (auto object = e.identified_object();
            object && e.identifies_dynamic_type()) {
            found = operand_effects(*object);
            found.throwing =
                found.throwing || object->kind() == ExpressionKind::Indirection;
        }
        return found;
    /* [except.spec]/6.3: a dynamic_cast to a reference type */
    case ExpressionKind::DynamicCast:
        found = operand_effects(e.operand());
        found.throwing = found.throwing || !e.is_prvalue();
        return found;
    case ExpressionKind::Caught:
        return found;
    /* [expr.await]/5: each of its calls */
    case ExpressionKind::Await:
        for (Expression part : e.arguments())
            found.add(temporary_effects(part));
        found.calls = true;
        return found;
    case ExpressionKind::PostIncrement:
        found = operand_effects(e.operand());
        found.side_effects = true;
        return found;
    case ExpressionKind::Assignment:
        /* (a class's is a call of its trivial operator=) */
        if (e.type().as_class())
            found.calls = true;
        else
            found.side_effects = true;
        found.add(operand_effects(e.assigned_object()));
        found.add(operand_effects(e.assigned_operand()));
        return found;
    }
    return found;
}

OperandEffects operand_effects(Expression e)
{
    return Effects().operand_effects(e);
}

OperandEffects temporary_effects(Expression e)
{
    return Effects().temporary_effects(e);
}

OperandEffects destructor_effects(Class c)
{
    return Effects().destructor_effects(c);
}

} // namespace cplusplus::sema

} // extern "C++"
