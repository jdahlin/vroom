/*
 * implicit-members.cpp: [class.copy.ctor], [class.copy.assign] the copy
 * and move constructors and assignment operators a class does not write
 * itself: implicitly declared as functions of the class, what its
 * defaulted ones are (deleted, trivial, constexpr, non-throwing), found by
 * overload resolution of each subobject's, and their definitions.  They
 * are declared when a class that is_plain() does not describe is first
 * copied, assigned or asked about; a plain one's copies are its bytes and
 * need none of it.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_basic;
import :rules_expression;
import :context;
import :rules_initialization;
import :rules_class;
import :rules_template;

extern "C++" {

namespace cplusplus::sema
{

static bool is_atomic_class(Type element)
{
    return element.as_atomic() && element.atomic_value().as_class();
}

static bool is_constructor(CopyMember kind)
{
    return kind == CopyMember::CopyConstructor ||
           kind == CopyMember::MoveConstructor;
}

static bool is_move(CopyMember kind)
{
    return kind == CopyMember::MoveConstructor ||
           kind == CopyMember::MoveAssignment;
}

static const char *spelled(CopyMember kind)
{
    switch (kind) {
    case CopyMember::CopyConstructor:
        return "copy constructor";
    case CopyMember::MoveConstructor:
        return "move constructor";
    case CopyMember::CopyAssignment:
        return "copy assignment operator";
    case CopyMember::MoveAssignment:
        return "move assignment operator";
    }
    return "";
}

static Name assignment_name()
{
    return Name::operator_of(PreprocessingOpOrPunc::Equal);
}

/* [class.copy.ctor]/1, /2: a non-template constructor whose first parameter
   is a reference to its class, the rest with default arguments (an ellipsis
   is no parameter): a copy constructor of an lvalue reference, a move
   constructor of an rvalue reference; [class.copy.assign]/1, /3: an operator= of one parameter, the
   class or a reference to it */
Optional<CopyMember> copy_member(Function f, Class c)
{
    bool constructor = f.is_constructor();
    ParameterList parameters = f.parameters();
    if (f.specialization() || parameters.empty() ||
        (!constructor &&
         (!(f.name() == assignment_name()) || parameters.size() != 1 ||
          parameters.variadic() || f.is_static_member())) ||
        parameters.required() > 1)
        return none_value;
    Type type = (*parameters.begin()).type;
    auto reference = type.as_reference();
    if (reference)
        type = reference->referred();
    auto named = type.as_class();
    if (!named || !(*named == c) || (constructor && !reference))
        return none_value;
    bool move = reference && !reference->is_lvalue();
    if (constructor && move)
        return CopyMember::MoveConstructor;
    if (constructor)
        return CopyMember::CopyConstructor;
    if (move)
        return CopyMember::MoveAssignment;
    return CopyMember::CopyAssignment;
}

/* the qualification of the object its reference parameter refers to */
static CvQualifiers source_qualifiers(Function f)
{
    Type type = (*f.parameters().begin()).type;
    type = type.without_reference();
    return type.qualifiers();
}

bool SpecialMemberRules::has_constructor_template(Context &context, Class c)
{
    bool found = false;
    Name name = Name::constructor_of(Declaration(c).name());
    for (Declaration d : context.lookup_in(c.members(), name))
        found = found || d.as_template();
    return found;
}

bool SpecialMemberRules::is_plain(Class c)
{
    HackShare hack_share(22);
    if (auto known = c.is_plain())
        return *known;
    bool plain = !c.declares_copy_constructor() && !c.declares_assignment() &&
                 !c.has_nontrivial_copy() && !c.destructor() &&
                 !c.is_dynamic() && !has_constructor_template(context, c) &&
                 !(c.is_closure() && c.closure()->has_lambda_capture());
    for (BaseClass base : c.bases())
        plain = plain && is_plain(base.base);
    for (Declaration d : c.members()) {
        if (!plain)
            break;
        /* (a member defaulted with an exception specification of its own that
           may throw is asked for it) */
        if (auto f = d.as_function(); f && f->is_defaulted()) {
            ParameterList parameters = f->parameters();
            plain = !parameters.noexcept_written() ||
                    (parameters.exception_state() == ExceptionState::Known &&
                     parameters.non_throwing());
        }
        auto member = d.as_data_member();
        if (!member)
            continue;
        Type element = member->element_type();
        auto inner = element.as_class();
        plain = !element.as_reference() && !element.is_const() &&
                !is_atomic_class(element) && (!inner || is_plain(*inner));
    }
    /* (its members' classes may be completed later in a class template's
       instantiation) */
    if (c.is_defined())
        context.set_plain(c, plain);
    return plain;
}

SpecialMemberRules::Selected
SpecialMemberRules::selected(Class of, Class inner, CopyMember kind,
                             CvQualifiers cv, CvQualifiers from, bool base)
{
    if (is_plain(inner) && !cv.volatile_ && !from.volatile_ &&
        (is_constructor(kind) || !cv.const_))
        return {.usable = true, .trivial = true, .constexpr_ = true};
    /* (overload resolution and access from a member of `of`) */
    EnteredScope member_of(context, of.members());
    Location at = Declaration(of).where();
    ValueCategory category = ValueCategory::Lvalue;
    if (is_move(kind))
        category = ValueCategory::Xvalue;
    Expression argument = new (context)
        DeclaredValue(at, Type::of_class(inner).qualified(from), category);
    Optional<Class> base_of;
    if (base)
        base_of = of;
    bool chose_none = false;
    auto tried = [&]() -> Analysed<Expression> {
        if (!is_constructor(kind)) {
            /* (resolved, not called: what the operator returns is
               completed when the implicit one is defined,
               [temp.inst]/2) */
            DecltypeOperand uncalled(context);
            return ExpressionRules(context).class_assignment(
                at,
                new (context)
                    DeclaredValue(at, Type::of_class(inner).qualified(cv),
                                  ValueCategory::Lvalue),
                argument, false, base_of);
        }
        InitializedEntity entity{.kind = InitializedEntity::Kind::Return,
                                 .written = {},
                                 .place = at,
                                 .copied_subobject = true};
        if (base)
            entity.kind = InitializedEntity::Kind::Base;
        ScratchFrame<Expression> arguments(context.scratch);
        arguments.append(argument);
        return InitializationRules(context, entity)
            .construct(SyntaxElement(), at, inner, arguments);
    };
    auto made = well_formed(context, tried, chose_none);
    if (!made)
        return {.refused = true};
    /* ([impl.clang]: a deleted or inaccessible one chosen is taken as
       trivial) */
    if (!*made)
        return {.trivial = !chose_none};
    Expression call = **made;
    bool trivial = call.kind() != ExpressionKind::Construct &&
                   call.kind() != ExpressionKind::MemberCall;
    auto throwing = ExpressionRules(context).initialization_throws(call);
    if (!throwing)
        return {.refused = true};
    return {.usable = true,
            .trivial = trivial,
            .throwing = *throwing,
            .constexpr_ = trivial || call.called().constexpr_kind() !=
                                         ConstexprKind::None};
}

/* the base classes whose subobjects a constructor ("potentially
   constructed", [special]/7) or an assignment operator of `of` copies, in
   the order it does */
static void copied_bases(Class of, bool constructor,
                         ScratchFrame<BaseClass> &bases)
{
    if (constructor && !of.is_abstract())
        for (BaseClass base : of.virtual_bases()) {
            base.virtual_ = true;
            bases.append(base);
        }
    for (BaseClass base : of.bases())
        if (!base.virtual_ || !constructor)
            bases.append(base);
}

/* ([class.mi]/7: the direct base `base` of `of` is a virtual base of it
   too: its class names two subobjects) */
static bool also_virtual(Class of, BaseClass base)
{
    return !base.virtual_ && of.virtual_base(base.base);
}

/* [class.copy.assign]/12: an array of a class, "each element is assigned" */
Analysed<Expression> SpecialMemberRules::elements_assigned(Location at,
                                                           Expression left,
                                                           Expression right,
                                                           uint32_t loops)
{
    ExpressionRules expressions(context);
    auto assigned = expressions.class_assignment(
        at, element_at_depth(context, left, loops, loops),
        element_at_depth(context, right, loops, loops), true);
    if (!assigned)
        return assigned;
    Expression body = *assigned;
    for (uint32_t level = loops; level-- > 0;)
        /* (its array is evaluated with the loops around it alone) */
        body = new (context) ElementwiseNode(
            element_at_depth(context, left, level, level), body);
    return body;
}

/* [class.copy.ctor]/10: "A defaulted copy/move constructor for a class X
   is defined as deleted ([dcl.fct.def.delete]) if X has" a potentially
   constructed subobject that has no usable corresponding constructor or
   destructor, a variant member with a non-trivial one or, copied, a member
   of rvalue reference type; [class.copy.assign]/7 asks the same of the
   assignment operators, and no const or reference member.  /11 and /9:
   trivial when each subobject's is, in a class with no virtual function
   and no virtual base */
struct CopiedSubobject {
    Subobject subobject;
    Class class_;
    CvQualifiers cv{};
    CvQualifiers from{};
};

Function::Defaulted
SpecialMemberRules::defaulted_copy(Class of, CopyMember kind, CvQualifiers from,
                                   Optional<DeletedBecause> *because)
{
    using Reason = DeletedBecause::Reason;
    Function::Defaulted found;
    bool constructor = is_constructor(kind);
    bool union_ = of.key() == ClassKey::Union;
    Optional<DeletedBecause> first;
    ScratchFrame<BaseClass> bases(context.scratch);
    copied_bases(of, constructor, bases);
    ScratchFrame<CopiedSubobject> copied(context.scratch);
    for (BaseClass base : bases)
        copied.append(
            {.subobject = {.base = base}, .class_ = base.base, .from = from});
    for (Declaration d : of.members()) {
        auto member = d.as_data_member();
        if (!member || first)
            continue;
        Subobject s{.member = member};
        if (auto reference = member->type().as_reference()) {
            if (!constructor)
                first =
                    DeletedBecause{.reason = Reason::Reference, .subobject = s};
            else if (!reference->is_lvalue() && !is_move(kind))
                first = DeletedBecause{.reason = Reason::RvalueReference,
                                       .subobject = s};
            continue;
        }
        Type element = member->element_type();
        CvQualifiers cv = element.qualifiers();
        CvQualifiers source = from;
        source.const_ = cv.const_ || (from.const_ && !member->is_mutable());
        source.volatile_ = from.volatile_ || cv.volatile_;
        /* [impl.clang]: an _Atomic class is initialized from no _Atomic
           object: the constructor is not deleted, its definition is
           ill-formed */
        if (constructor && is_atomic_class(element))
            found.atomic_copy = true;
        else if (auto inner = element.as_class())
            copied.append(
                {.subobject = s, .class_ = *inner, .cv = cv, .from = source});
        else if (cv.const_ && !constructor)
            first = DeletedBecause{.reason = Reason::Const, .subobject = s};
    }
    for (CopiedSubobject each : copied) {
        bool base = each.subobject.base.has_value();
        Selected one =
            selected(of, each.class_, kind, each.cv, each.from, base);
        found.refused = found.refused || one.refused;
        if (one.refused || first)
            continue;
        DeletedBecause why{.reason = Reason::Member,
                           .subobject = each.subobject,
                           .class_ = each.class_};
        if (union_ && one.usable && !one.trivial)
            why.reason = Reason::Variant;
        else if (one.usable)
            why.reason = Reason::Destructor;
        if (!one.usable || (union_ && !one.trivial) ||
            (constructor && !is_destructible(of, each.class_, base)))
            first = why;
        found.atomic_copy =
            found.atomic_copy || (constructor && one.trivial &&
                                  copies_atomic_class(each.class_, kind));
        found.trivial = found.trivial && one.trivial;
        found.throwing = found.throwing || one.throwing;
        found.constexpr_ = found.constexpr_ && one.constexpr_;
    }
    /* [expr.prim.lambda.closure]/13: "It has a deleted copy assignment
       operator if the lambda-expression has a lambda-capture" */
    bool unassigned =
        !constructor && of.is_closure() && of.closure()->has_lambda_capture();
    found.defined_deleted = first.has_value() || unassigned;
    if (of.is_dynamic())
        found.trivial = false;
    if (of.has_virtual_bases())
        found.constexpr_ = false;
    /* [class.copy.assign]/10: constexpr if "X is a literal type" (not said
       since C++23) */
    if (!constructor && !is_literal(Type::of_class(of)) &&
        !context.has(LanguageFeature::ConstexprWithoutConstantResult))
        found.constexpr_ = false;
    if (because)
        *because = first;
    return found;
}

/* the trivial constructor of `c` that makes an object of the kind `kind`
   (a class with no move constructor: its copy one) has an ill-formed
   definition */
bool SpecialMemberRules::copies_atomic_class(Class c, CopyMember kind)
{
    if (is_plain(c))
        return false;
    declare_copies(c);
    bool copied = false;
    for (Declaration d : c.members()) {
        auto f = d.as_function();
        auto found = Optional<CopyMember>();
        if (f)
            found = copy_member(*f, c);
        if (found == Optional<CopyMember>(kind) && !f->is_ignored())
            return f->copies_atomic_class();
        if (found == Optional<CopyMember>(CopyMember::CopyConstructor))
            copied = f->copies_atomic_class();
    }
    return copied;
}

/* [class.copy.ctor]/7: the form X::X(const X&) "if each potentially
   constructed subobject of a class type M (or array thereof) has a copy
   constructor whose first parameter is of type const M& or const volatile
   M&", else X::X(X&); [class.copy.assign]/2 says the same of its operator,
   or M's takes an M */
bool SpecialMemberRules::copies_from_const(Class of, CopyMember kind)
{
    /* ([special]/7: an abstract class's virtual bases are not potentially
       constructed, CWG1658) */
    ScratchFrame<BaseClass> bases(context.scratch);
    copied_bases(of, is_constructor(kind), bases);
    ScratchFrame<Class> classes(context.scratch);
    for (BaseClass base : bases)
        classes.append(base.base);
    for (Declaration d : of.members())
        if (auto member = d.as_data_member())
            if (auto inner = member->element_type().as_class())
                classes.append(*inner);
    bool all = true;
    for (Class inner : classes) {
        if (is_plain(inner))
            continue;
        declare_copies(inner);
        uint32_t taking_const = 0;
        uint32_t copies = 0;
        for (Declaration d : inner.members()) {
            auto f = d.as_function();
            if (!f || copy_member(*f, inner) != Optional<CopyMember>(kind))
                continue;
            copies++;
            auto reference = (*f->parameters().begin()).type.as_reference();
            taking_const += static_cast<uint32_t>(!reference ||
                                                  source_qualifiers(*f).const_);
        }
        all = all && (taking_const || !copies);
    }
    return all;
}

void SpecialMemberRules::declare_copy(Class of, CopyMember kind, bool deleted)
{
    CvQualifiers from;
    if (!is_move(kind))
        from.const_ = copies_from_const(of, kind);
    Function::Defaulted found = defaulted_copy(of, kind, from);
    found.defined_deleted = found.defined_deleted || deleted;
    /* [class.copy.ctor]/8.5 (Note 3), [over.match.funcs]/8: a deleted move
       member is not one overload resolution considers */
    if (is_move(kind) && found.defined_deleted && !found.refused)
        return;
    Location at = Declaration(of).where();
    Type object = Type::of_class(of);
    FunctionParameters parameters = context.parameters_start();
    context.add_parameter(
        parameters,
        {.type = context.reference_to(object.qualified(from), !is_move(kind)),
         .where = at,
         .name = none_value});
    Name name = assignment_name();
    Type returns = context.reference_to(object, true);
    if (is_constructor(kind)) {
        name = Name::constructor_of(Declaration(of).name());
        returns = Type::fundamental(FundamentalType::Void);
    }
    EnteredScope members(context, of.members());
    Function declared = context.declare_function(
        at, name, returns, parameters, false, ConstexprKind::None, false);
    declared.mark_implicit(context, is_constructor(kind));
    context.member_accessed(declared, MemberAccess::Public, false);
    declared.settle_defaulted(context, found);
}

/* [class.copy.ctor]/6: "If the class definition does not explicitly declare
   a copy constructor, a non-explicit one is declared implicitly.  If the
   class definition declares a move constructor or move assignment operator,
   the implicitly declared copy constructor is defined as deleted"; /8: a
   move constructor is, "as defaulted if and only if" no copy member, move
   assignment operator or destructor is user-declared; [class.copy.assign]/2,
   /4 of the operators */
void SpecialMemberRules::declare_copies(Class c)
{
    HackShare hack_share(23);
    if (!c.is_defined() || c.is_pattern() || !context.mark_copies_declared(c))
        return;
    std::array<bool, 4> declared{};
    OwnedArray<Function> defaulted;
    for (Declaration d : c.members()) {
        auto f = d.as_function();
        if (!f)
            continue;
        auto kind = copy_member(*f, c);
        if (!kind)
            continue;
        declared[static_cast<size_t>(*kind)] = true;
        if (f->is_defaulted())
            defaulted.append(*f);
    }
    for (Function f : defaulted) {
        CopyMember kind = *copy_member(f, c);
        Function::Defaulted found =
            defaulted_copy(c, kind, source_qualifiers(f));
        found.ignored = is_move(kind) && found.defined_deleted;
        f.settle_defaulted(context, found);
    }
    bool moves = declared[static_cast<size_t>(CopyMember::MoveConstructor)] ||
                 declared[static_cast<size_t>(CopyMember::MoveAssignment)];
    bool any = moves ||
               declared[static_cast<size_t>(CopyMember::CopyConstructor)] ||
               declared[static_cast<size_t>(CopyMember::CopyAssignment)] ||
               c.destructor();
    for (CopyMember kind :
         {CopyMember::CopyConstructor, CopyMember::MoveConstructor,
          CopyMember::CopyAssignment, CopyMember::MoveAssignment}) {
        if (declared[static_cast<size_t>(kind)] || (is_move(kind) && any))
            continue;
        /* ([impl.clang]: before C++11, whose move members are clang's
           extension there, they delete no copy member) */
        declare_copy(c, kind,
                     moves &&
                         context.has(LanguageFeature::ImplicitlyDeletedCopies));
    }
    /* [abi:non-trivial-parameters]: a non-trivial copy or move constructor
       or destructor, or no copy or move constructor that is not deleted */
    uint32_t usable = 0;
    bool nontrivial = c.has_nontrivial_destructor();
    bool assigned = false;
    for (Declaration d : c.members()) {
        auto f = d.as_function();
        auto kind = Optional<CopyMember>();
        if (f && !f->is_deleted() && !f->is_ineligible())
            kind = copy_member(*f, c);
        if (!kind)
            continue;
        bool provided = !f->is_defaulted() || !f->is_trivial();
        if (!f->is_constructor()) {
            assigned = assigned || provided;
            continue;
        }
        usable++;
        nontrivial = nontrivial || provided;
    }
    nontrivial = nontrivial || !usable;
    context.set_copied(c, nontrivial, assigned);
    if (context.microsoft_layout()) {
        MicrosoftCalls found = microsoft_calls(c);
        if (found.in_register) {
            context.set_class_calls(c, ClassCalls::Trivial);
            return;
        }
        nontrivial = !found.trivial;
        usable = static_cast<uint32_t>(found.copyable);
    }
    if (context.has_trivial_abi && nontrivial) {
        settle_trivial_abi(c, usable != 0);
        return;
    }
    ClassCalls calls = ClassCalls::Trivial;
    if (nontrivial)
        calls = ClassCalls::Nontrivial;
    context.set_class_calls(c, calls);
}

/* [impl.clang], Microsoft's x64 ABI: a class is passed by its bytes if a copy
   constructor that is not deleted is trivial, and the destructor is or the
   class is no wider than a register: a move constructor says nothing */
SpecialMemberRules::MicrosoftCalls SpecialMemberRules::microsoft_calls(Class c)
{
    MicrosoftCalls out;
    bool trivial_copy = false;
    for (Declaration d : c.members()) {
        auto f = d.as_function();
        if (!f || !f->is_constructor() || f->is_deleted() ||
            f->is_ineligible() ||
            copy_member(*f, c) !=
                Optional<CopyMember>(CopyMember::CopyConstructor))
            continue;
        out.copyable = true;
        trivial_copy = trivial_copy || (f->is_defaulted() && f->is_trivial());
    }
    auto destructor = c.destructor();
    bool destroys = c.has_nontrivial_destructor() ||
                    (destructor && destructor->is_deleted());
    out.trivial = trivial_copy && !destroys;
    auto layout = context.layout(Type::of_class(c));
    out.in_register =
        trivial_copy && layout && layout->size <= context.pointer_layout().size;
    return out;
}

/* the class passes by its bytes for trivial_abi, its own or that of a class
   it holds an object of */
static bool passes_by_attribute(Class c)
{
    if (c.is_nontrivial_for_calls().value_or(true))
        return false;
    bool found = Declaration(c).symbol_attributes().trivial_abi;
    for (BaseClass base : c.bases())
        found = found || passes_by_attribute(base.base);
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto of = member->element_type().as_class())
                found = found || passes_by_attribute(*of);
    return found;
}

/* what the subobjects of `c` say of how it is passed */
SpecialMemberRules::SubobjectCalls SpecialMemberRules::subobject_calls(Class c)
{
    SubobjectCalls out;
    for (BaseClass base : c.bases())
        out.add(*this, base.base);
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto of = member->element_type().as_class())
                out.add(*this, *of);
    return out;
}

void SpecialMemberRules::SubobjectCalls::add(SpecialMemberRules &rules,
                                             Class of)
{
    rules.prepare_calls(Type::of_class(of));
    auto nontrivial = of.is_nontrivial_for_calls();
    unknown = unknown || !nontrivial;
    trivial = trivial && !nontrivial.value_or(true);
    by_attribute = by_attribute || passes_by_attribute(of);
}

/* [impl.clang], [abi:non-trivial-parameters]: trivial_abi makes a class
   trivial for the purposes of calls, unless it is dynamic, holds an object
   of a class that is not, or has no copy or move constructor (`usable`)
   left: dropped then, with a warning.  A class that holds an object of such
   a class and provides no copy, move or destructor of its own is as its
   subobjects are */
void SpecialMemberRules::settle_trivial_abi(Class c, bool usable)
{
    HackShare hack_share(24);
    bool asked = Declaration(c).symbol_attributes().trivial_abi;
    SubobjectCalls subobjects = subobject_calls(c);
    bool may_be_trivial = usable && !c.is_dynamic();
    bool applies = may_be_trivial && subobjects.trivial;
    if (asked && applies) {
        context.set_class_calls(c, ClassCalls::Trivial);
        return;
    }
    auto destructor = c.provided_destructor();
    bool provided = destructor && !destructor->is_deleted();
    for (Declaration d : c.members())
        if (auto f = d.as_function(); f && f->is_constructor() &&
                                      !f->is_deleted() && !f->is_defaulted() &&
                                      copy_member(*f, c))
            provided = true;
    if (asked && !c.specialization() && !Declaration(c).instantiated_from())
        context.warning(c.where(), "ignored-attributes",
                        "'trivial_abi' cannot be applied to '{}'",
                        Type::of_class(c));
    ClassCalls calls = ClassCalls::Nontrivial;
    if (!provided && may_be_trivial) {
        /* (`asked`, [impl.clang]: the members it was given before the
           attribute was dropped are trivial for calls; it is passed by its
           bytes, its non-trivial subobjects having class MEMORY) */
        bool by_attribute = applies && subobjects.by_attribute;
        if (!by_attribute && context.microsoft_layout() &&
            (asked || subobjects.unknown))
            calls = ClassCalls::Unknown;
        else if (by_attribute || asked)
            calls = ClassCalls::Trivial;
    }
    context.set_class_calls(c, calls);
}

/* [impl.clang]: a function that destroys its parameters potentially invokes
   their destructors where it is defined */
Checked SpecialMemberRules::parameters_destroyed(Function f)
{
    if (!context.has_trivial_abi && !context.microsoft_layout())
        return done;
    for (Parameter parameter : f.parameters())
        if (context.destroyed_by_callee(parameter.type))
            if (Checked checked = AccessRules(context).destructor_accessible(
                    parameter.where, *parameter.type.as_class(),
                    AccessRules::Destroyed::Variable);
                !checked)
                return checked;
    return done;
}

void SpecialMemberRules::prepare_calls(Type type)
{
    auto c = type.as_class();
    if (!c)
        return;
    HackShare hack_share(10);
    if (!c->is_defined()) {
        context.settle_passing_later(*c);
        return;
    }
    if (!c->is_nontrivial_for_calls() ||
        ((context.has_trivial_abi || context.microsoft_layout()) &&
         c->has_nontrivial_destructor()))
        declare_copies(*c);
    /* (one passed by its bytes is passed as its subobjects are, whose own
       answers `c` may not have needed: [abi:calls]) */
    if (c->is_nontrivial_for_calls().value_or(true) ||
        !context.mark_subobject_calls_settled(*c))
        return;
    for (BaseClass base : c->bases())
        prepare_calls(Type::of_class(base.base));
    for (Declaration d : c->members())
        if (auto member = d.as_data_member())
            prepare_calls(member->element_type());
}

void SpecialMemberRules::prepare_calls(Function f)
{
    prepare_calls(f.return_type());
    for (Parameter parameter : f.parameters())
        prepare_calls(parameter.type);
}

/* [class.prop]/1: "each eligible copy constructor, move constructor, copy
   assignment operator, and move assignment operator is trivial", and the
   destructor; [ext:clang_type_traits] one written as deleted is trivial
   too, one defined as deleted when its subobjects' are, and none has to be
   left */
bool SpecialMemberRules::is_trivially_copyable(Class c)
{
    HackShare hack_share(25);
    bool copyable = c.is_trivially_copyable() || copies_bytes(c);
    if (copyable && c.is_defined())
        context.mark_trivially_copyable(c);
    return copyable;
}

bool SpecialMemberRules::copies_bytes(Class c)
{
    if (c.has_nontrivial_destructor())
        return false;
    if (is_plain(c))
        return true;
    declare_copies(c);
    bool trivial = !c.is_dynamic();
    for (Declaration d : c.members()) {
        auto f = d.as_function();
        if (f && (!f->is_deleted() || f->is_defaulted()) &&
            !f->is_ineligible() && copy_member(*f, c))
            trivial = trivial && f->is_defaulted() && f->is_trivial();
    }
    return trivial;
}

/* the glvalue `object` as an xvalue: what "static_cast<T&&>(x.m)" is
   ([class.copy.ctor]/14) */
static Expression moved(Context &context, Location at, Expression object)
{
    return new (context)
        GlvalueCast(at, object, object.type(), ValueCategory::Xvalue,
                    ConversionKind::Identity, WrittenCast::Implicit);
}

/* [class.copy.ctor]/14: "The implicitly-defined copy/move constructor for a
   non-union class X performs a memberwise copy/move of its bases and
   members": the mem-initializers it stands for */
Checked SpecialMemberRules::copied_subobjects(Function f, CopyMember kind,
                                              Location at, Expression from)
{
    /* (each part's errors are its own) */
    Failures failed;
    Class c = *f.object_class();
    OwnedArray<Declaration> initialized;
    OwnedArray<Expression> values;
    ScratchFrame<BaseClass> bases(context.scratch);
    copied_bases(c, true, bases);
    for (BaseClass base : bases) {
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Base,
                      .written = {},
                      .place = at});
        ScratchFrame<Expression> arguments(context.scratch);
        arguments.append(new (context) BaseSubobject(from, base.base,
                                                     also_virtual(c, base)));
        auto value =
            initialization.construct(SyntaxElement(), at, base.base, arguments);
        if (!value) {
            failed.add(value.failure());
            continue;
        }
        initialized.append(base.base);
        values.append(*value);
    }
    ExpressionRules expressions(context);
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Type type = member->type();
        Expression source =
            expressions.data_member_access(at, from, *member, false);
        if (is_atomic_class(type.element_type())) {
            failed.add(atomic_member_copied(at, *member, source));
            continue;
        }
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Return,
                      .written = {},
                      .place = at});
        if (type.as_array()) {
            Type element = type.element_type();
            auto inner = element.as_class();
            if (inner && !selected(c, *inner, kind, element.qualifiers(),
                                   source.type().qualifiers(), false)
                              .trivial) {
                auto value = initialization.array_copied(at, type, source);
                if (!value) {
                    failed.add(value.failure());
                    continue;
                }
                initialized.append(d);
                values.append(*value);
                continue;
            }
            /* (the elements' definition is needed, for its errors) */
            if (inner && copies_atomic_class(*inner, kind)) {
                ScratchFrame<Expression> one(context.scratch);
                one.append(new (context) DeclaredValue(
                    at, source.type().element_type(), source.category()));
                if (auto made = initialization.construct(SyntaxElement(), at,
                                                         *inner, one);
                    !made) {
                    failed.add(made.failure());
                    continue;
                }
            }
            initialized.append(d);
            values.append(new (context) ArrayValue(source));
            continue;
        }
        if (auto reference = type.as_reference();
            reference && !reference->is_lvalue())
            source = moved(context, at, source);
        if (!type.as_reference())
            type = type.unqualified();
        /* (/14: "direct-initialized": an explicit constructor too) */
        Analysed<Expression> value = Failed{Failure::Diagnosed};
        if (auto inner = type.as_class()) {
            ScratchFrame<Expression> one(context.scratch);
            one.append(source);
            value = initialization.construct(SyntaxElement(), at, *inner, one);
        } else {
            value = initialization.copy_initialize(type, source);
        }
        if (!value) {
            failed.add(value.failure());
            continue;
        }
        initialized.append(d);
        values.append(*value);
    }
    if (failed)
        return failed.failed();
    f.set_member_initializers(
        context,
        CheckedSpan<const Declaration>(initialized.data(), initialized.size()),
        CheckedSpan<const Expression>(values.data(), values.size()));
    return done;
}

/* [impl.clang]: an _Atomic class is initialized from no _Atomic object */
Failed SpecialMemberRules::atomic_member_copied(Location at, DataMember member,
                                                Expression source)
{
    const char *value = "an lvalue";
    if (source.category() != ValueCategory::Lvalue)
        value = "an rvalue";
    return context.ill_formed(at, "class.copy.ctor",
                              "cannot initialize a member subobject of type "
                              "'{}' with {} of type '{}'",
                              member.type(), value, source.type());
}

/* [class.copy.assign]/12: "The implicitly-defined copy/move assignment
   operator for a non-union class X performs memberwise copy/move
   assignment of its subobjects.  The direct base classes of X are assigned
   first, in the order of their declaration in the base-specifier-list, and
   then the immediate non-static data members of X are assigned, in the
   order in which they were declared in the class definition." */
Checked
SpecialMemberRules::assigned_subobjects(CopyMember kind, Location at,
                                        Expression from,
                                        ScratchFrame<Statement> &statements)
{
    /* (each part's errors are its own) */
    Failures failed;
    ExpressionRules expressions(context);
    auto this_ = expressions.this_expression(at);
    if (!this_)
        return this_.failure();
    Class c = *from.type().as_class();
    Expression object =
        new (context) Indirection(at, *this_, Type::of_class(c));
    /* [class.copy.ctor]/15, [class.copy.assign]/13: a union's "copies the
       object representation ([basic.types]) of X" */
    if (c.key() == ClassKey::Union) {
        Expression copied = new (context)
            AssignmentExpression(at, object, from, from, none_value);
        statements.append(new (context) ExpressionStatementNode(at, copied));
        if (!is_constructor(kind))
            statements.append(new (context) ReturnNode(at, object));
        return done;
    }
    for (BaseClass base : c.bases()) {
        bool direct = also_virtual(c, base);
        auto assigned = expressions.class_assignment(
            at, new (context) BaseSubobject(object, base.base, direct),
            new (context) BaseSubobject(from, base.base, direct), true, c);
        if (!assigned) {
            failed.add(assigned.failure());
            continue;
        }
        statements.append(new (context) ExpressionStatementNode(at, *assigned));
    }
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Expression left =
            expressions.data_member_access(at, object, *member, false);
        Expression right =
            expressions.data_member_access(at, from, *member, false);
        Analysed<Expression> assigned = left;
        if (member->type().as_array()) {
            Type element = member->element_type();
            auto inner = element.as_class();
            if (inner && !selected(c, *inner, kind, element.qualifiers(),
                                   right.type().qualifiers(), false)
                              .trivial) {
                assigned = elements_assigned(at, left, right,
                                             dimensions_of(member->type()));
            } else {
                assigned = Expression(new (context) AssignmentExpression(
                    at, left, right, right, none_value));
            }
        } else if (left.type().as_class()) {
            assigned = expressions.class_assignment(at, left, right, true);
        } else {
            assigned =
                expressions.assignment_values(at, none_value, left, right);
        }
        if (!assigned) {
            failed.add(assigned.failure());
            continue;
        }
        statements.append(new (context) ExpressionStatementNode(at, *assigned));
    }
    if (failed)
        return failed.failed();
    statements.append(new (context) ReturnNode(at, object));
    return done;
}

void SpecialMemberRules::constexpr_defaulted(Class c)
{
    if (c.is_pattern())
        return;
    for (Declaration d : c.members()) {
        auto f = d.as_function();
        /* (an implicit one is constexpr or not, [class.copy.assign]/10) */
        if (!f || !f->is_defaulted() || f->is_implicit() ||
            f->instantiated_from() ||
            f->constexpr_kind() == ConstexprKind::None)
            continue;
        const char *what = "default constructor";
        bool constant = true;
        if (auto kind = copy_member(*f, c)) {
            what = spelled(*kind);
            Function::Defaulted found =
                defaulted_copy(c, *kind, source_qualifiers(*f));
            constant =
                found.constexpr_ || found.refused || found.defined_deleted;
        } else if (f->is_constructor()) {
            constant = uninitialized_subobject(c, {}, true).has_value() ||
                       c.has_constexpr_default_constructor();
        } else if (f->name().is_destructor()) {
            what = "destructor";
            constant = c.has_constexpr_destructor();
        }
        if (!constant &&
            !context.has(LanguageFeature::ConstexprWithoutConstantResult))
            (void)not_constexpr(f->where(), what);
    }
}

Failed SpecialMemberRules::not_constexpr(Location at, const char *what)
{
    return context.ill_formed(at, "dcl.fct.def.default",
                              "defaulted definition of {} cannot be marked "
                              "constexpr before C++23",
                              what);
}

bool SpecialMemberRules::is_copy_member(Function f)
{
    auto of = f.object_class();
    return of && copy_member(f, *of);
}

Checked SpecialMemberRules::define_after_declaration(Function f, Location at)
{
    Class of = *f.object_class();
    CopyMember kind = *copy_member(f, of);
    CvQualifiers from = source_qualifiers(f);
    Function::Defaulted found = defaulted_copy(of, kind, from);
    if (found.refused)
        return context.refused_quietly();
    if (found.defined_deleted) {
        Failed failed = context.ill_formed(
            at, "dcl.fct.def.default",
            "defaulting this {} would delete it after its first declaration",
            spelled(kind));
        deleted_copy_because(of, kind, from);
        return failed;
    }
    if (f.constexpr_kind() != ConstexprKind::None && !found.constexpr_ &&
        !context.has(LanguageFeature::ConstexprWithoutConstantResult))
        return not_constexpr(at, spelled(kind));
    return define_memberwise(f, kind);
}

Checked SpecialMemberRules::define_defaulted(Function f)
{
    HackShare hack_share(12);
    auto of = f.object_class();
    if (!of || f.body() || (f.is_trivial() && !f.copies_atomic_class()) ||
        context.within.unevaluated)
        return done;
    auto kind = copy_member(f, *of);
    if (!kind)
        return done;
    return define_memberwise(f, *kind);
}

void SpecialMemberRules::note_first_required(Location at, Function f)
{
    Class c = *f.object_class();
    const char *how = "defaulted";
    if (f.is_implicit())
        how = "implicit";
    context.note(at, "in {} {} for '{}' first required here", how,
                 spelled(*copy_member(f, c)), Declaration(c));
}

/* (a call of a trivial assignment copies the bytes; a pointer to it needs
   the function) */
Checked SpecialMemberRules::define_addressed(Function f)
{
    auto of = f.object_class();
    if (!of || f.body() || !f.is_defaulted() || !f.is_trivial() ||
        context.within.unevaluated)
        return done;
    auto kind = copy_member(f, *of);
    if (!kind || is_constructor(*kind))
        return done;
    return define_memberwise(f, *kind);
}

Checked SpecialMemberRules::define_memberwise(Function f, CopyMember kind)
{
    /* [except.spec]/13.4: needed where the function is defined */
    if (Checked known = TemplateRules(context).exception_needed(f); !known)
        return known;
    Class of = *f.object_class();
    Location at = f.where();
    Parameter parameter = *f.parameters().begin();
    FunctionParameters declared = f.declared_parameters();
    FunctionParameters named = context.parameters_start();
    named.non_throwing = declared.non_throwing;
    named.noexcept_written = declared.noexcept_written;
    named.exception = declared.exception;
    named.object_cv = declared.object_cv;
    context.add_parameter(
        named,
        {.type = parameter.type, .where = at, .name = context.name_of("")});
    EnteredScope members(context, of.members());
    FunctionScope scope(context, f.return_type(), context.parameter_list(named),
                        f);
    Scope parameter_scope = context.scope();
    Expression from = new (context)
        VariableName(at, *(*parameter_scope.begin()).as_variable());
    if (is_move(kind))
        from = moved(context, at, from);
    ScratchFrame<Statement> statements(context.scratch);
    Checked made = done;
    if (is_constructor(kind) && of.key() != ClassKey::Union)
        made = copied_subobjects(f, kind, at, from);
    else
        made = assigned_subobjects(kind, at, from, statements);
    if (!made)
        return made;
    f.define(context, new (context) CompoundNode(at, statements), named,
             parameter_scope);
    return done;
}

Failed SpecialMemberRules::deleted_used(Location at, Function f)
{
    Class c = *f.object_class();
    CopyMember kind = *copy_member(f, c);
    Failed failed{};
    if (is_constructor(kind))
        failed = context.ill_formed(
            at, "class.copy.ctor", "call to implicitly-deleted {} of {}",
            spelled(kind), WrittenType(context, c).text());
    else
        failed = context.ill_formed(
            at, "class.copy.assign",
            "object of type '{}' cannot be assigned because its {} is "
            "implicitly deleted",
            Declaration(c), spelled(kind));
    deleted_copy_because(f);
    return failed;
}

void SpecialMemberRules::deleted_copy_because(Function f)
{
    Class c = *f.object_class();
    Declaration of(c);
    CopyMember kind = *copy_member(f, c);
    if (!f.is_implicit())
        context.note(f.where(), "explicitly defaulted function was implicitly "
                                "deleted here");
    /* (of an implicit one, a declared move member first) */
    if (f.is_implicit())
        for (Declaration d : c.members()) {
            auto other = d.as_function();
            auto declared = Optional<CopyMember>();
            if (other && !other->is_implicit())
                declared = copy_member(*other, c);
            if (!declared || !is_move(*declared))
                continue;
            context.note(other->where(),
                         "{} is implicitly deleted because '{}' has a "
                         "user-declared {}",
                         spelled(kind), of, spelled(*declared));
            return;
        }
    deleted_copy_because(c, kind, source_qualifiers(f));
}

/* the first subobject that deletes the copy member `kind` of `c` */
void SpecialMemberRules::deleted_copy_because(Class c, CopyMember kind,
                                              CvQualifiers from)
{
    using Reason = DeletedBecause::Reason;
    if (context.is_trapping())
        return;
    /* (an anonymous union: said of the class it is in) */
    Declaration of(variant_class(c));
    Optional<DeletedBecause> because;
    (void)defaulted_copy(c, kind, from, &because);
    if (!because)
        return;
    const Subobject &s = because->subobject;
    if (s.member && s.member->is_anonymous_union()) {
        deleted_copy_because(*s.member->anonymous_class(), kind, from);
        return;
    }
    if (because->reason == Reason::Reference ||
        because->reason == Reason::Const) {
        const char *is = "reference type";
        if (because->reason == Reason::Const)
            is = "const-qualified type";
        context.note(s.member->where(),
                     "{} of '{}' is implicitly deleted because field '{}' is "
                     "of {} '{}'",
                     spelled(kind), of, FieldName{*s.member}, is,
                     s.member->type());
        return;
    }
    if (because->reason == Reason::RvalueReference) {
        context.note(s.member->where(),
                     "copy constructor of '{}' is implicitly deleted because "
                     "field '{}' is of rvalue reference type '{}'",
                     of, FieldName{*s.member}, s.member->type());
        return;
    }
    /* (which of the subobject's is meant: the first of its kind) */
    Class inner = *because->class_;
    Optional<Function> chosen;
    const char *what = spelled(kind);
    if (because->reason == Reason::Destructor) {
        chosen = inner.destructor();
        what = "destructor";
    } else {
        for (Declaration d : inner.members())
            if (auto g = d.as_function();
                g && !chosen &&
                copy_member(*g, inner) == Optional<CopyMember>(kind))
                chosen = g;
        /* (a move member it does not have: the copy one) */
        for (Declaration d : inner.members())
            if (auto g = d.as_function(); g && !chosen && is_move(kind))
                if (auto other = copy_member(*g, inner);
                    other && is_constructor(*other) == is_constructor(kind))
                    chosen = g;
    }
    const char *has = "no";
    if (because->reason == Reason::Variant)
        has = "a non-trivial";
    else if (chosen && chosen->is_deleted())
        has = "a deleted";
    else if (chosen || because->reason == Reason::Destructor)
        has = "an inaccessible";
    if (s.base)
        context.note(s.base->where,
                     "{} of '{}' is implicitly deleted because base class "
                     "'{}' has {} {}",
                     spelled(kind), of, Declaration(inner), has, what);
    else if (because->reason == Reason::Variant)
        context.note(s.member->where(),
                     "{} of '{}' is implicitly deleted because variant field "
                     "'{}' has {} {}",
                     spelled(kind), of, FieldName{*s.member}, has, what);
    else
        context.note(s.member->where(),
                     "{} of '{}' is implicitly deleted because field '{}' has "
                     "{} {}",
                     spelled(kind), of, FieldName{*s.member}, has, what);
    if (!chosen || !chosen->is_deleted())
        return;
    if (chosen->is_defaulted() && copy_member(*chosen, inner))
        deleted_copy_because(*chosen);
    else
        context.note(chosen->where(),
                     "'{}' has been explicitly marked deleted here",
                     chosen->name());
}

} // namespace cplusplus::sema

} // extern "C++"
