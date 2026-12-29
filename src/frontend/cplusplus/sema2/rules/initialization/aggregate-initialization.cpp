/*
 * aggregate-initialization.cpp: [dcl.init.aggr] an array's or an aggregate
 * class's elements from the clauses of a braced-init-list, in braces of
 * their own or elided (/16), and [dcl.init.string].  Ported from
 * sema/declaration/initializer.cpp's aggregate_elements,
 * aggregate_class_elements and designated_elements.
 */
#include "../expression/source-location.h"
#include "initialization.h"
#include "../expression/expressions.h"
#include "../../context/expression-nodes.h"
#include "../class/access.h"
#include "../overload/implicit-conversion-sequence.h"
#include "../template/templates.h"
#include "../overload/user-conversion.h"

namespace cplusplus::sema2
{

/* an array element's position past which [ext:gnu_designated_initializers]
   `[ index ] =` is refused: each element before it is one expression */
static constexpr uint32_t designated_limit = 65536;

/* [dcl.init.aggr]/2: the elements of a class: its direct base classes,
   then its non-static data members, in declaration order; not its unnamed
   bit-fields ([class.bit]/2: no members) */
void InitializationRules::class_elements(Class c,
                                         ScratchFrame<Declaration> *out)
{
    for (BaseClass base : c.bases())
        out->append(Declaration(base.base));
    for (Declaration d : c.members())
        if (auto member = d.as_data_member();
            member && !(member->bit_width() && member->name() == Name(0)))
            out->append(d);
}

bool InitializationRules::fills_flexible(Type member, Expression value)
{
    if (!member.is_array_of_unknown_bound())
        return false;
    auto made = value.type().as_array();
    return made && made->has_bound() && made->bound() != 0;
}

Type InitializationRules::element_type(Declaration element)
{
    if (auto member = element.as_data_member())
        return member->type();
    return Type::of_class(*element.as_class());
}

/* [dcl.init.string]/1: "An array of ordinary character type
   ([basic.fundamental]), char8_t array, char16_t array, char32_t array,
   or wchar_t array can be initialized by an ordinary string literal,
   UTF-8 string literal, UTF-16 string literal, UTF-32 string literal, or
   wide string literal, respectively"; P2513R4, a defect report against
   C++20: an array of char or unsigned char by a UTF-8 string literal too */
bool InitializationRules::initializes_from_string(Type destination,
                                                  Expression initializer)
{
    auto array = destination.as_array();
    if (!array || initializer.kind() != ExpressionKind::StringLiteral)
        return false;
    Type element = array->element();
    Type unit = initializer.type().as_array()->element();
    if (!element.is_integral() || element.is_enumeration())
        return false;
    FundamentalType from = unit.unqualified().fundamental_type();
    FundamentalType to = element.unqualified().fundamental_type();
    if (from == FundamentalType::Char8T &&
        (to == FundamentalType::Char || to == FundamentalType::UnsignedChar))
        return true;
    if (from != FundamentalType::Char)
        return from == to;
    return to == FundamentalType::Char || to == FundamentalType::SignedChar ||
           to == FundamentalType::UnsignedChar;
}

/* /1: "successive characters of the value of the string-literal
   initialize the elements of the array"; /2: "There shall not be more
   initializers than there are array elements"; /3: "If there are fewer
   initializers than there are array elements, each element not explicitly
   initialized shall be zero-initialized" */
Analysed<Expression> InitializationRules::string_initialize(Type destination,
                                                            Expression literal)
{
    ArrayType array = *destination.as_array();
    uint64_t units = literal.type().as_array()->bound();
    if (!array.has_bound())
        destination = context.array_of(array.element(), units);
    else if (units > array.bound())
        return context.ill_formed(literal.where(), "dcl.init.string",
                                  "initializer-string for char array is too "
                                  "long, array size is {} but initializer has "
                                  "size {} (including the null terminating "
                                  "character)",
                                  common::Int128{array.bound()},
                                  common::Int128{units});
    return new (context) ArrayCopy(literal, destination);
}

/* /16: "Braces can be elided in an initializer-list as follows.  If the
   initializer-list begins with a left brace, then the succeeding
   comma-separated list of initializer-clauses initializes the elements of
   a subaggregate; ... If, however, the initializer-list for a subaggregate
   does not begin with a left brace, then only enough initializer-clauses
   from the list are taken to initialize the elements of the subaggregate;
   any remaining initializer-clauses are left to initialize the next
   element of the aggregate of which the current subaggregate is an
   element."; /4.2: "Otherwise, the element is copy-initialized from the
   corresponding initializer-clause" */
Analysed<Expression>
InitializationRules::aggregate_element(Type type, ListCursor &cursor,
                                       Optional<DesignatedElement> named)
{
    Expression clause = cursor.clause();
    bool designated = clause.kind() == ExpressionKind::Designated;
    auto c = type.as_class();
    /* (a designator of the anonymous union's member) */
    if (c && designated && c->anonymous_object() &&
        designates(*c->anonymous_object()->as_data_member(),
                   clause.designator().member))
        return aggregate_class(*c, cursor, true);
    if (designated)
        clause = clause.operand();
    if (clause.kind() == ExpressionKind::BracedList) {
        cursor.next++;
        braced_scalar(type, clause);
        /* ("or is initialized with the brace-or-equal-initializer of the
           corresponding designated-initializer-clause") */
        bool direct_list = named && named->direct;
        Restore<bool> copies(converting, converting && !direct_list);
        return list_initialize(type, clause, !direct_list);
    }
    if (initializes_from_string(type, clause)) {
        cursor.next++;
        return string_initialize(type, clause);
    }
    /* /16: "if the assignment-expression can initialize an element, the
       element is initialized.  Otherwise, if the element is itself a
       subaggregate, brace elision is assumed" */
    bool elided = static_cast<bool>(type.as_array());
    if (c) {
        if (Checked made = complete(type); !made)
            return made.failure();
        Type source = clause.type();
        elided = c->is_aggregate() &&
                 !(context.unqualified(source) == Type::of_class(*c)) &&
                 !derived_to_base(source, type);
        /* ([over.match.copy]: by a conversion function of the source's) */
        if (elided && ExpressionRules(context).has_conversions(clause)) {
            auto chosen =
                UserConversionRules(context, false).to_class(clause, type);
            if (!chosen)
                return chosen.failure();
            elided = !chosen->function && !chosen->ambiguous;
        }
    }
    if (elided && designated)
        return context.not_yet(clause.where(), "dcl.init.aggr",
                               "brace elision of an anonymous union's "
                               "designated member");
    /* [ext:gnu_vector_size]: a vector is initialized like an aggregate of
       its lanes */
    if (type.as_vector() && !clause.type().as_vector() &&
        !clause.type().as_class())
        return vector_lanes(type, cursor, true);
    /* [ext:gnu_designated_initializers] (clang: neither a conversion nor a
       substitution has it) */
    if (elided && named) {
        static constexpr const char *message =
            "brace elision for designated initializer is a C99 extension";
        if (context.errors_trapped())
            return context.ill_formed(clause.where(), "dcl.init.aggr", message);
        context.extension_warning(clause.where(), "c99-designator", message);
    }
    if (elided && c)
        return aggregate_class(*c, cursor, true);
    if (elided)
        return aggregate_array(type, cursor, true);
    cursor.next++;
    if (c)
        return copy_initialize(type, clause);
    return list_element(type, clause);
}

/* [dcl.init.aggr]/3.1 [ext:gnu_designated_initializers]: the clause
   designates the element itself: its operand is its initializer, or, of
   several designators, one of the element's own list, with the clauses
   after it that designate the same element; else it starts the element,
   braces elided, with the clauses after it that have no designator */
Analysed<Expression> InitializationRules::designated_element(Type type,
                                                             ListCursor &cursor)
{
    Expression first = cursor.clause();
    DesignatedElement named = first.designator();
    bool nested = first.operand().kind() == ExpressionKind::Designated;
    ScratchFrame<Expression> own(context.scratch);
    if (nested) {
        for (uint32_t i = cursor.next; i < cursor.list.argument_count(); i++) {
            Expression clause = cursor.list.argument(i);
            if (clause.kind() != ExpressionKind::Designated ||
                clause.operand().kind() != ExpressionKind::Designated)
                break;
            DesignatedElement other = clause.designator();
            if (other.array != named.array || other.member != named.member ||
                other.first != named.first || other.last != named.last)
                break;
            own.append(clause.operand());
        }
        cursor.next += own.size();
        /* (the current object is then inside the element) */
        if (!cursor.done() &&
            cursor.clause().kind() != ExpressionKind::Designated)
            return context.not_yet(cursor.clause().where(), "dcl.init.aggr",
                                   "a clause without a designator after "
                                   "several designators");
        if (auto c = type.as_class()) {
            if (Checked made = complete(type); !made)
                return made.failure();
            if (!c->is_aggregate() ||
                (c->key() == ClassKey::Union && own.size() > 1))
                return context.not_yet(first.where(), "dcl.init.aggr",
                                       "several designators into this "
                                       "element");
        } else if (!type.as_array()) {
            return context.not_yet(first.where(), "dcl.init.aggr",
                                   "several designators into this element");
        }
        Expression list =
            new (context) BracedListNode(cursor.list.where(), own);
        return list_initialize(type, list, true);
    }
    own.append(first.operand());
    for (uint32_t i = cursor.next + 1; i < cursor.list.argument_count(); i++) {
        Expression clause = cursor.list.argument(i);
        if (clause.kind() == ExpressionKind::Designated)
            break;
        own.append(clause);
    }
    ListCursor taken{.list = new (context)
                         BracedListNode(cursor.list.where(), own)};
    auto value = aggregate_element(type, taken, named);
    cursor.next += taken.next;
    return value;
}

Expression InitializationRules::empty_array(Type element, Location at)
{
    ScratchFrame<Expression> none(context.scratch);
    Type empty = context.array_of(element, Optional<uint64_t>(0u));
    return new (context) ArrayInitialization(at, empty, none);
}

/* /5: "For a non-union aggregate, each element that is not an explicitly
   initialized element is initialized as follows: If the element has a
   default member initializer ([class.mem]), the element is initialized
   from that initializer.  Otherwise, if the element is not a reference,
   the element is copy-initialized from an empty initializer list
   ([dcl.init.list]).  Otherwise, the program is ill-formed." */
Analysed<Expression> InitializationRules::omitted_element(Declaration element,
                                                          Location at)
{
    Type type = element_type(element);
    if (auto member = element.as_data_member()) {
        /* [ext:gnu_zero_length_array]: a flexible array member no clause
           reaches has no element */
        if (auto array = type.as_array(); array && !array->has_bound())
            return empty_array(array->element(), at);
        if (Checked made = TemplateRules(context).member_initializer(*member);
            !made)
            return made.failure();
        if (auto initializer = member->default_initializer()) {
            if (Checked used =
                    ConstantExpressionRules(context).default_initialized(
                        *member, context.enclosing_function());
                !used)
                return used.failure();
            /* ([impl.clang]: in an unevaluated operand too) */
            TemplateRules(context).use_default(*initializer);
            /* (clang: the closing brace's) */
            return SourceLocationRules(context).used_at(
                *initializer, context.closing_brace(at));
        }
        if (type.as_reference()) {
            Failed failed = context.ill_formed(
                at, "dcl.init.aggr",
                "reference member of type '{}' uninitialized", type);
            context.note(member->where(), "uninitialized reference member is "
                                          "here");
            return failed;
        }
    }
    return omitted_value(type, at);
}

/* an element copy-initialized from an empty initializer list, the default
   arguments of its constructor naming the closing brace, as clang's do */
Analysed<Expression> InitializationRules::omitted_value(Type type, Location at)
{
    auto value = empty_list_initialize(type, at);
    if (!value)
        return value;
    return SourceLocationRules(context).used_at(*value,
                                                context.closing_brace(at));
}

Analysed<Expression> InitializationRules::empty_list_initialize(Type type,
                                                                Location at)
{
    /* [impl.clang]: an _Atomic scalar no initializer-clause reaches is
       zero, though it takes no braced-init-list */
    if (auto atomic = type.as_atomic(); atomic && !atomic->value().as_class())
        return value_initialize(type, at);
    ScratchFrame<Expression> none(context.scratch);
    Expression list = new (context) BracedListNode(at, none);
    /* (C++03's /7, value-initialized: nobody wrote the list) */
    if (auto c = type.as_class();
        c && !type.is_dependent() &&
        !context.has(LanguageFeature::ListInitialization)) {
        if (Checked made = complete(type); !made)
            return made.failure();
        if (!c->is_aggregate())
            return class_list_initialize(*c, list, true);
    }
    return list_initialize(type, list, true);
}

/* [class.union.anon]/1: the member `name` is `member`, or one of the
   anonymous union or struct it is */
bool InitializationRules::designates(DataMember member, Name name)
{
    auto inner = member.anonymous_class();
    if (!inner)
        return member.name() == name;
    bool found = false;
    for (Declaration d : inner->members())
        if (auto one = d.as_data_member())
            found = found || designates(*one, name);
    return found;
}

/* the element of `elements` a designator names: /3.1: "the identifier in
   each designator shall name a direct non-static data member of the
   class" */
Analysed<uint32_t> InitializationRules::designated_member(
    Class c, const ScratchFrame<Declaration> &elements, Expression clause)
{
    DesignatedElement designator = clause.designator();
    if (designator.array)
        return context.ill_formed(clause.where(), "dcl.init.aggr",
                                  "array designator cannot initialize "
                                  "non-array type '{}'",
                                  Type::of_class(c));
    for (uint32_t i = 0; i < elements.size(); i++)
        if (auto member = elements[i].as_data_member();
            member && designates(*member, designator.member))
            return i;
    return context.ill_formed(clause.where(), "dcl.init.aggr",
                              "field designator '{}' does not refer to any "
                              "field in type '{}'",
                              designator.member, Type::of_class(c));
}

/* [impl.clang] `{1}` for a scalar element or parameter (-Wbraced-scalar-init);
   not in an instantiation, whose template may have been given a class */
void InitializationRules::braced_scalar(Type type, Expression list)
{
    if (type.is_scalar() && list.argument_count() == 1 &&
        list.argument(0).kind() != ExpressionKind::BracedList &&
        !context.errors_trapped() && !context.instantiation_depth)
        context.warning(list.where(), "braced-scalar-init",
                        "braces around scalar initializer");
}

/* [ext:gnu_designated_initializers] a designator names an element already
   initialized: the later initializer is the element's, the earlier one not
   evaluated (-Winitializer-overrides) */
Checked InitializationRules::overridden(Expression earlier, Expression clause)
{
    static constexpr const char *message =
        "initializer overrides prior initialization of this subobject";
    /* (clang: a conversion or a substitution that overrides fails) */
    if (context.errors_trapped())
        return context.ill_formed(clause.where(), "dcl.init.aggr", message);
    context.extension_warning(clause.where(), "initializer-overrides", message);
    context.note(earlier.where(), "previous initialization is here");
    return done;
}

/* ... a part of it, or another member of a union: an error unless
   -Wno-error or -Wno-initializer-overrides */
Checked InitializationRules::partially_overridden(Expression earlier,
                                                  Expression clause)
{
    static constexpr const char *message =
        "initializer partially overrides prior initialization of this "
        "subobject";
    Location at = clause.where();
    if (context.errors_trapped())
        return context.ill_formed(at, "dcl.init.aggr", message);
    if (context.is_error(DiagnosticId::SemaInitializerOverrides, at)) {
        Failed failed = context.ill_formed(at, "dcl.init.aggr", message);
        context.note(earlier.where(), "previous initialization is here");
        return failed;
    }
    if (context.is_warning(DiagnosticId::SemaInitializerOverrides, at)) {
        context.warning(at, "initializer-overrides", message);
        context.note(earlier.where(), "previous initialization is here");
    }
    return done;
}

/* /3.1: "the ordered identifiers in the designators of the
   designated-initializer-list shall form a subsequence of the ordered
   identifiers in the direct non-static data members of T": [impl.clang] a
   warning unless -Werror (-Wreorder-init-list), `member` being designated
   after the later `before` */
Checked InitializationRules::reordered(Declaration before, Declaration member,
                                       Expression earlier, Expression clause)
{
    /* ([over.ics.list]/2: no conversion's concern) */
    if (tried)
        return done;
    static constexpr const char *message =
        "ISO C++ requires field designators to be specified in declaration "
        "order; field '{}' will be initialized after field '{}'";
    static constexpr const char *previous =
        "previous initialization for field '{}' is here";
    /* (clang: a substitution failure) */
    if (context.errors_trapped())
        return context.ill_formed(clause.where(), "dcl.init.aggr", message,
                                  before.name(), member.name());
    /* (an anonymous union, by its class) */
    Location at = clause.where();
    if (member.name() == Name(0)) {
        at = clause.operand().where();
        member = *member.as_data_member()->type().as_class();
        context.extension_warning(at, "reorder-init-list", message,
                                  before.name(), member);
    } else if (before.name() == Name(0)) {
        before = *before.as_data_member()->type().as_class();
        context.extension_warning(at, "reorder-init-list", message, before,
                                  member.name());
        context.note(earlier.where(), previous, before);
        return done;
    } else {
        context.extension_warning(at, "reorder-init-list", message,
                                  before.name(), member.name());
    }
    context.note(earlier.where(), previous, before.name());
    return done;
}

/* /3: the elements of a class from the clauses at `cursor`, in braces of
   their own (`elided`: only as many clauses as they take) */
Analysed<Expression>
InitializationRules::aggregate_class(Class c, ListCursor &cursor, bool elided)
{
    /* (of this class's members alone, not of its subobjects') */
    bool top = may_fill_flexible;
    Restore<bool> fills(may_fill_flexible, false);
    if (c.key() == ClassKey::Union)
        return aggregate_union(c, cursor, elided);
    Location at = cursor.list.where();
    Restore<Optional<Context::Initialized>> written_as(
        context.initialized, initialized_as(c, entity_place(cursor.list)));
    ScratchFrame<Declaration> elements(context.scratch);
    class_elements(c, &elements);
    /* (clang's words) */
    if (elided && elements.empty())
        return context.ill_formed(cursor.clause().where(), "dcl.init.aggr",
                                  "initializer for aggregate with no elements "
                                  "requires explicit braces");
    ScratchFrame<Optional<Expression>> given(context.scratch);
    for (uint32_t i = 0; i < elements.size(); i++)
        given.append(none_value);
    uint32_t position = 0;
    Failures failures;
    ScratchFrame<uint8_t> parts(context.scratch);
    for (uint32_t i = 0; i < elements.size(); i++)
        parts.append(0);
    while (!cursor.done()) {
        Expression clause = cursor.clause();
        bool itself = false;
        if (clause.kind() == ExpressionKind::Designated) {
            if (elided &&
                !(c.anonymous_object() && !clause.designator().array &&
                  designates(*c.anonymous_object()->as_data_member(),
                             clause.designator().member)))
                break;
            auto named = designated_member(c, elements, clause);
            if (!named)
                return named.failure();
            /* (`position` is past the clause before's) */
            if (*named + 1 < position && given[position - 1])
                if (Checked ordered =
                        reordered(elements[position - 1], elements[*named],
                                  *given[position - 1], clause);
                    !ordered)
                    return ordered.failure();
            position = *named;
            auto member = elements[*named].as_data_member();
            itself = member->name() == clause.designator().member;
        }
        if (position == elements.size())
            break;
        bool partly = given[position] && elements[position].name() == Name(0);
        if (partly)
            if (Checked replaced =
                    partially_overridden(*given[position], clause);
                !replaced)
                return replaced.failure();
        bool nested = clause.kind() == ExpressionKind::Designated &&
                      clause.operand().kind() == ExpressionKind::Designated;
        if (nested && !itself)
            return context.not_yet(clause.where(), "dcl.init.aggr",
                                   "several designators of an anonymous "
                                   "union's member");
        /* [impl.clang]: the object made before would not be destroyed */
        if (nested && given[position] && !parts[position] &&
            given[position]->kind() == ExpressionKind::Call) {
            Type made = element_type(elements[position]);
            auto of = made.as_class();
            if (of && of->has_nontrivial_destructor()) {
                Failed failed = context.ill_formed(
                    clause.where(), "dcl.init.aggr",
                    "initializer would partially override prior "
                    "initialization of object of type '{}' with non-trivial "
                    "destruction",
                    made);
                context.note(given[position]->where(),
                             "previous initialization is here");
                return failed;
            }
        }
        /* (an element designated in part and as a whole) */
        if (given[position] && (nested || parts[position]))
            return context.not_yet(clause.where(), "dcl.init.aggr",
                                   "an element designated in parts and again");
        if (given[position] && !partly)
            if (Checked replaced = overridden(*given[position], clause);
                !replaced)
                return replaced.failure();
        if (nested)
            parts.set(position, 1);
        Type element = element_type(elements[position]);
        uint32_t before = cursor.next;
        /* where the next element's clauses start is known after a failure
           only of an element of one clause: braces of its own, or a scalar */
        bool one_clause =
            cursor.clause().kind() == ExpressionKind::BracedList ||
            element.is_scalar();
        Analysed<Expression> value(Failed{Failure::Diagnosed});
        if (itself)
            value = designated_element(element, cursor);
        else
            value = aggregate_element(element, cursor);
        if (!value) {
            if (!goes_on(value.failure()) || !one_clause ||
                cursor.next != before + 1)
                return value.failure();
            failures.add(value);
            position++;
            continue;
        }
        if (!top && fills_flexible(element_type(elements[position]), *value))
            return context.ill_formed(clause.where(),
                                      "ext:gnu_zero_length_array",
                                      "initialization of flexible array "
                                      "member is not allowed");
        given.set(position++, Optional<Expression>(*value));
    }
    /* /7: "An initializer-list is ill-formed if the number of
       initializer-clauses exceeds the number of elements of the
       aggregate." (clang's words) */
    if (!elided && !cursor.done() &&
        (c.lacks_subobject() || c.has_lost_members()))
        return Failed{Failure::Diagnosed};
    if (!elided && !cursor.done())
        return context.ill_formed(cursor.clause().where(), "dcl.init.aggr",
                                  "excess elements in struct initializer");
    for (uint32_t i = 0; i < elements.size(); i++) {
        if (given[i])
            continue;
        auto value = omitted_element(elements[i], at);
        if (!value) {
            failures.add(value);
            if (!goes_on(value.failure()))
                return failures.failed();
            continue;
        }
        given.set(i, Optional<Expression>(*value));
    }
    if (failures)
        return failures.failed();
    if (Checked destroyed = elements_destructible(elements, at); !destroyed)
        return destroyed.failure();
    ScratchFrame<Expression> listed(context.scratch);
    for (uint32_t i = 0; i < elements.size(); i++)
        listed.append(*given[i]);
    return new (context) AggregateInitialization(at, c, listed);
}

/* /8: "The destructor for each element of class type is potentially invoked
   ([class.dtor]) from the context where the aggregate initialization
   occurs." */
Checked InitializationRules::elements_destructible(
    const ScratchFrame<Declaration> &elements, Location at)
{
    for (Declaration element : elements) {
        Type type = element_type(element).element_type();
        auto what = AccessRules::Destroyed::Base;
        if (element.as_data_member())
            what = AccessRules::Destroyed::Field;
        if (auto c = type.as_class())
            if (Checked checked =
                    AccessRules(context).destructor_accessible(at, *c, what);
                !checked)
                return checked.failure();
    }
    return done;
}

/* /19: "When a union is initialized with an initializer list, there shall
   not be more than one explicitly initialized element."; /5.2: "If the
   aggregate is a union and the initializer list is empty, then if any
   variant member has a default member initializer, that member is
   initialized from its default member initializer; otherwise, the first
   member of the union (if any) is copy-initialized from an empty
   initializer list" */
Analysed<Expression>
InitializationRules::aggregate_union(Class c, ListCursor &cursor, bool elided)
{
    Location at = cursor.list.where();
    ScratchFrame<Declaration> elements(context.scratch);
    class_elements(c, &elements);
    Optional<DataMember> member;
    for (Declaration d : elements) {
        if (!member)
            member = d.as_data_member();
        if (cursor.done() && d.as_data_member()->has_variant_initializer()) {
            member = d.as_data_member();
            break;
        }
    }
    ScratchFrame<Expression> listed(context.scratch);
    if (cursor.done()) {
        if (!member)
            return new (context) AggregateInitialization(at, c, listed);
        auto value = omitted_element(*member, at);
        if (!value)
            return value.failure();
        listed.append(*value);
        return new (context) AggregateInitialization(at, c, *member, listed);
    }
    Expression clause = cursor.clause();
    if (clause.kind() == ExpressionKind::Designated) {
        auto named = designated_member(c, elements, clause);
        if (!named)
            return named.failure();
        member = elements[*named].as_data_member();
    }
    if (!member)
        return context.ill_formed(clause.where(), "dcl.init.aggr",
                                  "excess elements in union initializer");
    Analysed<Expression> value(Failed{Failure::Diagnosed});
    if (clause.kind() == ExpressionKind::Designated &&
        member->name() == clause.designator().member)
        value = designated_element(member->type(), cursor);
    else
        value = aggregate_element(member->type(), cursor);
    if (!value)
        return value.failure();
    /* [ext:gnu_designated_initializers] the last member designated is the
       one initialized */
    while (!elided && !cursor.done() &&
           cursor.clause().kind() == ExpressionKind::Designated) {
        Expression later = cursor.clause();
        auto named = designated_member(c, elements, later);
        if (!named)
            return named.failure();
        DataMember other = *elements[*named].as_data_member();
        bool same = Declaration(other) == Declaration(*member);
        Checked replaced = done;
        if (same)
            replaced = overridden(*value, later);
        else
            replaced = partially_overridden(*value, later);
        if (!replaced)
            return replaced.failure();
        member = other;
        if (other.name() == later.designator().member)
            value = designated_element(other.type(), cursor);
        else
            value = aggregate_element(other.type(), cursor);
        if (!value)
            return value.failure();
    }
    if (fills_flexible(member->type(), *value))
        return context.not_yet(clause.where(), "ext:gnu_zero_length_array",
                               "a flexible array member of a union given "
                               "elements");
    if (!elided && !cursor.done())
        return context.ill_formed(cursor.clause().where(), "dcl.init.aggr",
                                  "excess elements in union initializer");
    listed.append(*value);
    return new (context) AggregateInitialization(at, c, *member, listed);
}

/* [ext:gnu_vector_size]: a vector initialized by a list of its lanes'
   values, the lanes after them 0; [impl.clang]: a first clause that is a
   vector initializes all of it */
Analysed<Expression>
InitializationRules::vector_lanes(Type type, ListCursor &cursor, bool elided)
{
    VectorType vector = *type.as_vector();
    Location at = cursor.list.where();
    ScratchFrame<Expression> lanes(context.scratch);
    while (!cursor.done() && lanes.size() < vector.lanes()) {
        Expression clause = cursor.clause();
        if (clause.kind() == ExpressionKind::BracedList ||
            clause.kind() == ExpressionKind::Designated)
            return context.not_yet(clause.where(), "ext:gnu_vector_size",
                                   "this clause of a vector's initializer");
        cursor.next++;
        if (lanes.empty() &&
            (clause.type().as_vector() || clause.type().as_class())) {
            if (!elided && !cursor.done())
                return excess_lanes(cursor.clause().where());
            return copy_initialize(type.unqualified(), clause);
        }
        auto lane = list_element(vector.element(), clause);
        if (!lane)
            return lane.failure();
        lanes.append(*lane);
    }
    if (!elided && !cursor.done())
        return excess_lanes(cursor.clause().where());
    return new (context) VectorInitialization(at, type.unqualified(), lanes);
}

Failed InitializationRules::excess_lanes(Location at)
{
    return context.ill_formed(at, "ext:gnu_vector_size",
                              "excess elements in vector initializer");
}

/* /3, /6: "An array of unknown bound initialized with a brace-enclosed
   initializer-list containing n initializer-clauses is defined as having
   n elements" (n of them after brace elision) */
Analysed<Expression>
InitializationRules::aggregate_array(Type type, ListCursor &cursor, bool elided)
{
    ArrayType array = *type.as_array();
    Type element = array.element();
    Location at = cursor.list.where();
    /* (a flexible array member's elements are subobjects of it) */
    Restore<bool> fills(may_fill_flexible, false);
    /* /16, clang's words: a subaggregate with no elements takes no clause */
    if (elided && array.has_bound() && !array.bound())
        return context.ill_formed(cursor.clause().where(), "dcl.init.aggr",
                                  "initializer for aggregate with no elements "
                                  "requires explicit braces");
    if (array.is_variable())
        return context.not_yet(at, "ext:clang_vla",
                               "an initialized variable length array");
    /* (none: as many as the clauses initialize) */
    Optional<uint64_t> bound;
    if (array.has_bound())
        bound = array.bound();
    /* (one frame: its clauses' analysis nests frames above it) */
    struct Given {
        Optional<Expression> value;
        /* designated in parts */
        bool split = false;
    };
    ScratchFrame<Given> given(context.scratch);
    uint32_t position = 0;
    Failures failures;
    while (!cursor.done()) {
        Expression clause = cursor.clause();
        uint32_t last = position;
        if (clause.kind() == ExpressionKind::Designated) {
            if (elided)
                break;
            DesignatedElement designator = clause.designator();
            if (!designator.array)
                return context.ill_formed(clause.where(), "dcl.init.aggr",
                                          "field designator cannot initialize "
                                          "a non-struct, non-union type '{}'",
                                          type);
            position = designator.first;
            last = designator.last;
            if (bound && last >= *bound)
                return context.ill_formed(
                    clause.where(), "dcl.init.aggr",
                    "array designator index ({}) exceeds array bounds ({})",
                    common::Int128{last}, common::Int128{*bound});
            if (last >= designated_limit)
                return context.not_yet(clause.where(), "dcl.init.aggr",
                                       "an array designator this large");
            /* ([ext:gnu_designated_initializers] evaluates a range's
               initializer once) */
            if (last > position &&
                clause.operand().kind() != ExpressionKind::Literal)
                return context.not_yet(clause.where(), "dcl.init.aggr",
                                       "a range designator of an initializer "
                                       "other than a literal");
        }
        if (bound && position >= *bound)
            break;
        /* as a class's elements: after a failed one of one clause */
        uint32_t before = cursor.next;
        bool one_clause =
            cursor.clause().kind() == ExpressionKind::BracedList ||
            element.is_scalar();
        bool designated = clause.kind() == ExpressionKind::Designated;
        bool nested =
            designated && clause.operand().kind() == ExpressionKind::Designated;
        /* (an element designated in part and as a whole) */
        for (uint32_t i = position; i <= last && i < given.size(); i++)
            if (given[i].value && (nested || given[i].split))
                return context.not_yet(clause.where(), "dcl.init.aggr",
                                       "an element designated in parts and "
                                       "again");
        Analysed<Expression> value(Failed{Failure::Diagnosed});
        if (designated)
            value = designated_element(element, cursor);
        else
            value = aggregate_element(element, cursor);
        if (!value) {
            if (!goes_on(value.failure()) || !one_clause ||
                cursor.next != before + 1)
                return value.failure();
            failures.add(value);
            position = last + 1;
            continue;
        }
        while (given.size() <= last)
            given.append(Given{});
        for (; position <= last; position++) {
            if (given[position].value)
                if (Checked replaced =
                        overridden(*given[position].value, clause);
                    !replaced)
                    return replaced.failure();
            given.set(position, Given{.value = *value, .split = nested});
        }
    }
    if (failures)
        return failures.failed();
    if (!elided && !cursor.done())
        return context.ill_formed(cursor.clause().where(), "dcl.init.aggr",
                                  "excess elements in array initializer");
    /* ([ext:gnu_zero_length_array]: none of them, of no elements) */
    if (!bound)
        type = context.array_of(element, Optional<uint64_t>(given.size()));
    /* /5: the others, each from an empty initializer list: one initializer
       for them all */
    bool rest = bound && given.size() < *bound;
    bool hole = rest;
    for (Given element_given : given)
        hole = hole || !element_given.value;
    Analysed<Expression> omitted(cursor.list);
    uint32_t errors = context.errors();
    if (hole)
        omitted = omitted_value(element, at);
    if (omitted.diagnosed() && context.errors() == errors)
        context.omitted_elements_refused();
    if (!omitted)
        return omitted.failure();
    ScratchFrame<Expression> listed(context.scratch);
    for (Given element_given : given)
        listed.append(element_given.value.value_or(*omitted));
    if (rest)
        listed.append(*omitted);
    return new (context) ArrayInitialization(at, type, listed);
}

} // namespace cplusplus::sema2
