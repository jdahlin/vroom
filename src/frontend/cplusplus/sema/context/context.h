/*
 * context.h: what a rule of sema may ask (doc/PLAN-sema.md, "Context"):
 * the source as written (source.h) and the diagnostics (diagnostics.h),
 * its bases; the model it builds; where in the program analysis is.  A
 * rule sees this and the syntax, never storage.
 */
#pragma once

#include "evaluation/memory.h"
#include "analysed.h"
#include "block-entities.h"
#include "diagnostics.h"
#include "list-conversions.h"
#include "measurement.h"
#include "restore.h"
#include "source.h"

namespace cplusplus::sema
{
/* HACK: the unit in parts */
extern uint32_t hack_body_time[1 << 22];
extern int hack_parts, hack_part, hack_forks, hack_lowerers;
extern bool hack_forked;
class Context;
void hack_number_closures(Context &context);
void hack_disown(uint32_t end);
bool hack_split(uint32_t declaration);
bool hack_foreign(uint32_t declaration);
void hack_mark(uint32_t declaration, bool foreign);


/* [ext:clang_builtin_templates] */
enum class BuiltinTemplate : uint8_t {
    MakeIntegerSeq,
    TypePackElement,
    CommonType,
    DedupPack
};
inline constexpr size_t builtin_template_count = 4;

/* [impl.clang] an attribute clang's thread safety analysis reads
   (rules/statement/thread-safety.cpp) */
struct LockAttribute {
    enum class Role : uint8_t {
        Capability,       /* of a class: its objects are locks */
        ScopedCapability, /* ... hold locks as long as they live */
        Acquire,          /* of a function: what it does to locks */
        Release,
        TryAcquire,
        Requires, /* ... has them held */
        Excludes, /* ... has them not held */
        Assert,
        GuardedBy, /* of a variable: the lock to hold to use it */
        PointeeGuardedBy,
        Unchecked, /* of a function: not analysed */
    };
    /* an expression that names a lock; `pack`: ... after it */
    struct Named {
        ExpressionIndex lock;
        bool pack = false;
    };
    Role role = Role::Capability;
    bool shared = false;
    /* release_generic_capability: held either way */
    bool generic = false;
    /* its locks are looked up (Context::locks_named) */
    bool looked_up = false;
    /* it names no lock: *this is meant */
    bool names_none = false;
    /* try_acquire_capability(false): the result that says it is held */
    bool succeeds_on_false = false;
    /* capability("mutex") */
    Optional<Name> kind;
    SyntaxElement arguments;
    uint32_t first = 0, count = 0;
};

/* analysis's state: the translation unit's source and diagnostics (its
   bases, diagnostics.h), the model it builds, and where analysis is */
/* [dcl.enum]/5, /7, /8: what an enumeration is at its closing brace:
   its underlying type, the type it promotes to ([conv.prom]/3) and, of one
   not fixed, the width of its values (/8's M; fixed: the underlying
   type's range, none recorded) */
class EnumerationCompletion
{
  public:
    static EnumerationCompletion fixed(FundamentalType underlying,
                                       FundamentalType promotion)
    {
        return {underlying, promotion, 0, false};
    }
    static EnumerationCompletion inferred(FundamentalType underlying,
                                          FundamentalType promotion,
                                          unsigned value_bits,
                                          bool signed_values)
    {
        return {underlying, promotion, value_bits, signed_values};
    }
    FundamentalType underlying;
    FundamentalType promotion;
    unsigned value_bits;
    bool signed_values;

  private:
    EnumerationCompletion(FundamentalType underlying, FundamentalType promotion,
                          unsigned value_bits, bool signed_values)
        : underlying(underlying), promotion(promotion), value_bits(value_bits),
          signed_values(signed_values)
    {
    }
};

/* what is done here with an object of a class: a new-expression makes one, a
   delete-expression or a destructor destroys one, a variable or a temporary
   is both */
enum class ObjectUse : uint8_t { Made, Destroyed, MadeAndDestroyed };

/* a class the program makes objects of, and where first */
struct ConstructedClass {
    Class class_;
    Location at;
    ObjectUse use = ObjectUse::MadeAndDestroyed;
    /* (of a default argument: Context::mark_default_constructor_used) */
    bool default_constructor = false;
};

/* [temp.mem]/1: the template-heads around a declaration, innermost first */
struct TemplateHeads {
    Optional<const TemplateHeads &> outer;
    const ScratchFrame<TemplateParameter> &parameters;
    const TemplateConstraints &constraints;
};

/* [basic.def.odr]/12.9: a call's result: the type of the prvalue, where the
   call is and where an incomplete type is said, and the function (none:
   called through a pointer) */
struct CallResult {
    Type type;
    Location at, incomplete_at;
    Optional<Function> chosen;
    /* the call, once it is made (`call_made`) */
    Optional<ExpressionIndex> call;
};

/* [temp.deduct]/8: what makes a type invalid with a template's arguments */
struct Invalidity {
    enum class Cause : uint8_t {
        Unknown,
        /* `type` before :: is no class */
        NoMembers,
        /* no type `name` in the class `type` */
        NoTypeNamed,
        /* ... no member at all, asked for as a template's name */
        NoMemberNamed,
        /* [dcl.ref]/1: to `type`, cv void */
        ReferenceToVoid,
        VoidParameter,
        /* [meta.trans.other]: of the enumeration `type`, incomplete */
        UnderlyingIncomplete,
        /* [temp.param]/6: `type`, of a non-type template parameter, is not
           structural */
        NotStructural,
        /* [ext:clang_pack_indexing]: `index` past the end of the pack
           `name`, of `count` elements */
        PackIndex,
        /* [ext:clang_builtin_templates]: __type_pack_element's */
        BuiltinPackIndex,
        /* ... __make_integer_seq's length, negative */
        NegativeLength,
        /* [dcl.array]: an array of `count` elements */
        TooManyElements,
        /* [ext:clang_atomic]: `atomic_fault` of _Atomic(`type`) */
        NotAtomic
    };
    Cause cause = Cause::Unknown;
    StoredType type{};
    Name name = Name(0);
    uint64_t count = 0;
    uint64_t index = 0;
    const char *atomic_fault = "";
    /* whether it is the same part that is invalid */
    bool same_part(const Invalidity &other) const
    {
        return cause == other.cause && type == other.type &&
               name == other.name && count == other.count &&
               index == other.index;
    }
};

/* where in an expression or an initializer analysis is, and what that says
   of the names and calls met there.  A definition instantiated because
   something there needs it is in none of it: a Restore of
   Context::within sets all of it aside, a field added here too */
struct OperandState {
    /* [expr.context]/1: how many unevaluated operands enclose what is being
       analysed, held by a Restore */
    uint32_t unevaluated = 0;
    /* [expr.prim.req]/2: `unevaluated` in the requirement being
       substituted, whose temporaries are destroyed all the same */
    uint32_t requirement_unevaluated = 0;
    /* [dcl.type.decltype], [class.temporary]: `unevaluated` in the
       decltype operand being analysed (0: none) */
    uint32_t decltype_unevaluated = 0;
    /* [expr.const]: a condition that is manifestly constant-evaluated is
       being analysed */
    bool constant_condition = false;
    /* [impl.clang]: the initializer of a constexpr variable or of a static data
       member is being analysed, whose commas are not warned of outside a
       function */
    bool constant_initializer = false;
    /* [dcl.fct.default]: a default argument is being analysed */
    bool in_default_argument = false;
    /* [dcl.fct.default]: the default argument of a template's function is
       being instantiated, used in `argument_used_in` */
    bool instantiates_argument = false;
    Optional<DeclarationIndex> argument_used_in;
    /* [temp.param]/17: the template-head of a template template-parameter
       pack is being analysed, an expansion of the packs it names */
    bool in_expanded_head = false;
    /* [class.base.init]: a mem-initializer is being analysed */
    bool in_mem_initializer = false;
    /* ... of the data member declared here */
    Optional<Location> member_initialized;
    /* [dcl.fct.default]/9: the function parameter scope whose default
       argument is being analysed, in which no parameter is evaluated */
    Optional<Scope> default_argument_of;
    /* [temp.arg]/2: an identifier that is a whole template-argument, which
           clang reports as an expression when it names nothing */
    Optional<Location> type_argument;
    /* [class.mem]/10, [expr.prim.this]/2: the class whose default member
       initializer is being analysed, where `this` is of it */
    Optional<Class> initializer_class;
    /* [class.mem]/10, [dcl.fct.default]/9: a default member initializer or
       a default argument is being analysed, which odr-uses what it calls
       where a constructor or a call uses it (Context::default_uses) */
    bool used_later = false;
    /* [ext:gnu_attributes]: the initializer of an unavailable declaration
       is, where others may be used */
    bool unavailable = false;
    /* the place a default argument's builtins name where it is not
       the diagnostics' of the call: where a callee that is no member access
       begins, the parenthesis of an object's call, the type-id of a
       new-expression */
    Optional<Location> callee_start;
    Optional<Location> constructed_at;
    /* [over.match.class.deduct]/1: the aggregate deduction candidate of the
       deduction being made, whose trailing pack may have more elements than
       there are arguments */
    Optional<DeclarationIndex> aggregate_candidate;
};

/* HACK: a table that is one's order, whoever appends */
template <typename I, typename Record> struct HackTable : Table<I, Record> {
    I append(const Record &record) { HackTypeLock hack; return Table<I, Record>::append(record); }
};
/* HACK: a list that threads append to together */
template <typename T, typename Index = size_t> struct HackList : OwnedArray<T, Index> {
    using Base = OwnedArray<T, Index>;
    HackList() = default;
    HackList &operator=(Base &&other) { Base::operator=(static_cast<Base &&>(other)); return *this; }
    T &append(const T &value) { HackTypeLock hack; return Base::append(value); }
};
/* HACK: a member that the threads of one analysis have together: a worker's
   context refers to the first one's */
#define HACK_SHARED(name, ...)                                                 \
    __VA_ARGS__ name##_own{};                                                  \
    __VA_ARGS__ &name = hack_first ? hack_first->name : name##_own

class Context : public Diagnostics
{
  public:
    Context *const hack_first = nullptr;
    /* a worker's: the walk state its own, the rest `first`'s */
    explicit Context(Context &first);
    void hack_share(bool on);
    void hack_tables(int width, bool begins);
    void hack_room();
    /* from `i` on, the first declaration there is */
    uint32_t hack_skip(uint32_t i) const { return storage.declarations.hack_past_hole(i - 1) + 1; }
    bool storage_room() const { const char *hack = getenv("HACK_SEMA"); return !(hack && *hack == '0'); }
    OperandState within;
    /* the analyses' temporary lists (a call's arguments, its candidates,
       a declaration's declarators, ...), in frames of one stack: none
       allocates once it has grown to the deepest nesting met
       (-fcxx-analysis-statistics: its growths, apart from the tables') */
    struct HackScratch {
        std::array<Scratch, hack_most> of;
        operator Scratch &() { return of[static_cast<size_t>(hack_me)]; }
        uint32_t room() const { return of[0].room(); }
        uint32_t growths() const { return of[0].growths(); }
    } scratch;
    /* [over.ics.list]: what the ranking under way found of nested lists */
    ListConversions list_conversions;
    /* [expr.const]: the objects of constant evaluation, and the values of
       constant variables of class or array type (evaluation/memory.h) */
    std::array<ConstantMemory, hack_most> hack_constants;
    const ConstantMemory &constant_memory() const
    {
        return hack_constants[static_cast<size_t>(hack_me)];
    }
    ConstantMemory &constant_memory()
    {
        return hack_constants[static_cast<size_t>(hack_me)];
    }

    Context(TokenStream &tokens, DiagnosticSink &sink);

    /* -fcxx-analysis-statistics: the model's sizes, the records made and
       analysis's interval, to fd (statistics.cpp) */
    void print_statistics(int fd, const Measurement &analysis) const;
    /* -fcxx-dump=declaration-claims, lookup-claims, layout-claims: what
       was analysed, a line each (claims.cpp) */
    void write_declaration_claims(common::Buffer *out);
    void write_lookup_claims(common::Buffer *out);
    void write_layout_claims(common::Buffer *out);
    void write_declared_places(common::Buffer *out);

    /* ---- the model ---- */

    /* [expr.prim.paren]/1: `e` written in parentheses */
    void parenthesized(Expression e);
    /* [expr.type.conv]: the object `e` was written T{...} of `clauses` */
    void braced(Expression e, uint32_t clauses);
    /* ... in a template, `list` itself, which `made`, the object T{...} or
       T({...}) or that of a new-expression, does not say: a symbol has it as
       it is written ([abi:expressions]) */
    void written_as_list(Expression made, Expression list);
    /* `set`, an overload set, is object.f */
    void names_object(Expression set);
    Optional<Expression> written_list(Expression made) const;
    HACK_SHARED(written_lists, unordered_map<ExpressionIndex, ExpressionIndex>);
    /* [expr.type.conv], [expr.cast]: `made` is what the cast `written` makes of
       `arguments` */
    void constructed(Expression made, WrittenCast written,
                     CheckedSpan<const Expression> arguments);
    /* A failed lowering fold says nothing about constant-expression eligibility. */
    void mark_lowering_nonconstant(Expression e);
    /* how many operator functions overload resolution has chosen */
    uint32_t operators_chosen = 0;
    /* [dcl.fct]/1: a function's type */
    Type type_of(Function function);
    /* how many operators (binary, unary or assignment) were applied: a
       full-expression applied none when the count did not change while it
       was analysed */
    uint32_t binary_count() const
    {
        return binaries;
    }
    /* for expression nodes (expression-nodes.h): a slot for one, in
       turn; its record appended; its expressions listed together; a type
       trait's question kept */
    void *node_slot();
    Expression append(const Storage::ExpressionRecord &record);
    /* an expression made to be read and kept by nothing (a candidate's
       call, for its type and value category): its record given back,
       when it is still the last one made */
    void give_back(Expression read);
    Run<ExpressionIndex> listed(CheckedSpan<const Expression> expressions);
    /* for statement nodes (statement-nodes.h): the same */
    Statement append(const Storage::StatementRecord &record);
    Run<StatementIndex> listed(CheckedSpan<const Statement> statements);
    Run<DeclarationIndex> listed(CheckedSpan<const Variable> variables);
    Run<DeclarationIndex> listed(CheckedSpan<const Declaration> declarations);
    Run<StoredType> listed(CheckedSpan<const Type> types);
    TypeTraitIndex asked(TypeTraitKind trait, CheckedSpan<const Type> arguments,
                         Optional<Expression> operand);
    /* [dcl.ptr]/1: "pointer to" `pointee`, interned once in the
       translation unit */
    /* the type a record holds, of this translation unit */
    Type bound_type(StoredType stored) const
    {
        return Type::bound(storage, stored);
    }
    /* [dcl.spec.auto]/1: the placeholder decltype(auto) */
    Type decltype_auto()
    {
        return Type::decltype_auto(storage);
    }
    /* [dcl.spec.auto]/1: `base`, a placeholder, with the type-constraint
       of the concept's template-id `written` */
    Type constrained_placeholder(Type base, SpecializationIndex written);
    /* [temp.dep.expr]/1: the type of a type-dependent expression */
    Type dependent_type()
    {
        return Type::dependent(storage);
    }
    /* [temp.param]/3: the type of the type-parameter at `position` */
    /* [temp.dep.expr]/3: the type of a non-type template-parameter's name,
       dependent for one "declared with a type that contains a placeholder
       type" */
    Type value_type(const TemplateParameter &parameter)
    {
        Type type = bound_type(parameter.type);
        if (type.has_placeholder())
            return dependent_type();
        return type;
    }
    Type template_parameter_type(TemplateParameterPosition position)
    {
        return Type::template_parameter(storage, position);
    }
    /* [dcl.type.class.deduct]/1: the class template's name as a type */
    Type deduced_class(Template of)
    {
        return Type::deduced_class(storage, of.index());
    }
    /* [temp.res]/5: the member `name` of the dependent type `qualifier` */
    Type
    dependent_name_type(Type qualifier, Name name,
                        Optional<SpecializationIndex> arguments = {},
                        ElaboratedKeyword keyword = ElaboratedKeyword::None)
    {
        return Type::dependent_name(storage, qualifier, name, arguments,
                                    keyword);
    }
    /* [temp.type]/4: decltype(`operand`), of a dependent operand */
    Type dependent_decltype(Expression operand)
    {
        return Type::dependent_decltype(storage, operand.index());
    }
    /* [ext:clang_type_traits]: `which` of the dependent type `operand` */
    Type type_transformation(TypeTransformation which, Type operand)
    {
        return Type::transformation(storage, which, operand);
    }
    Type pointer_to(Type pointee)
    {
        return Type::pointer_to(storage, pointee);
    }
    /* [ext:clang_blocks] */
    Type pack_indexed(Type pattern, Expression index)
    {
        return Type::pack_indexed(storage, pattern, index.index());
    }
    Type block_pointer_to(Type function)
    {
        return Type::block_pointer_to(storage, function);
    }
    /* [dcl.mptr]/1: "pointer to member of" `class_` "of type" `member` */
    Type member_pointer_to(Type class_, Type member)
    {
        return Type::member_pointer_to(storage, class_, member);
    }
    /* [ext:gnu_complex]: _Complex `part` */
    Type complex_of(Type part)
    {
        return Type::complex_of(storage, part);
    }
    /* [ext:clang_atomic]: _Atomic(`value`) */
    Type atomic_of(Type value)
    {
        return Type::atomic_of(storage, value);
    }
    /* [ext:clang_matrix_type]: `columns` of `column`, an array */
    Type matrix_of(Type column, uint32_t columns)
    {
        return Type::matrix_of(storage, column, columns);
    }
    /* [ext:gnu_vector_size], [ext:clang_ext_vector_type]: `lanes` of
       `element` */
    Type vector_of(Type element, uint32_t lanes, bool extended)
    {
        VectorKind kind = VectorKind::Gnu;
        if (extended)
            kind = VectorKind::Extended;
        return vector_of(element, lanes, kind);
    }
    Type vector_of(Type element, uint32_t lanes, VectorKind kind)
    {
        return Type::vector_of(storage, element.unqualified(), lanes, kind);
    }
    /* [ext:clang_bit_int]: _BitInt(`width`), value-dependent */
    Type dependent_bit_int(Expression width, bool is_unsigned)
    {
        return Type::dependent_bit_int(storage, width.index(), is_unsigned);
    }
    /* ... `size` value-dependent: a GNU vector's bytes, an extended one's
       lanes */
    Type dependent_vector_of(Type element, Expression size, bool extended)
    {
        return Type::dependent_vector_of(storage, element.unqualified(),
                                         size.index(), extended);
    }
    /* [dcl.fct]/5: "any parameter of type 'array of T' or of function
       type T is adjusted to be 'pointer to T'" (the element keeps its cv:
       `const int a[2]` is a `const int *`) */
    static ParameterAdjustment adjustment_of(Type type)
    {
        if (type.as_array())
            return ParameterAdjustment::Array;
        if (type.as_function_type())
            return ParameterAdjustment::Function;
        return ParameterAdjustment::None;
    }
    Type adjusted_parameter(Type type)
    {
        if (auto array = type.as_array())
            return pointer_to(array->element());
        if (type.as_function_type())
            return pointer_to(type);
        return type;
    }
    /* [dcl.array]/1, /4: an array of `element`, of `bound` elements or
       (none) of unknown bound */
    Type array_of(Type element, Optional<uint64_t> bound)
    {
        if (bound)
            return Type::array_of(storage, element, *bound);
        return Type::array_of_unknown_bound(storage, element);
    }
    /* [impl.clang]: an array of `n` elements of type `element` is no larger
       than an object can be (2^61 - 1 bytes) */
    bool array_fits(Type element, common::UInt128 n) const;
    /* [impl.clang], [msvc.function]: Microsoft's names write a parameter of a
       function type as the program did, an array or a cv-qualified pointer,
       which the type does not keep ([dcl.fct]/5): whether `function` was
       written so anywhere */
    bool written_apart(FunctionType function) const;
    /* `type`, deduced from an expression or its decltype, has the function
       types of the functions named in it as they were declared */
    void keeps_written_parameters(Type type);
    /* `built` is `pattern` substituted, or with other qualifiers */
    void written_as(FunctionType pattern, FunctionType built);
    void parameters_written_apart(FunctionType function);
    /* the declaration at `index` */
    Declaration declaration(DeclarationIndex index) const
    {
        return {storage, index};
    }
    /* every declaration of the unit, in order */
    auto declaration_indexes() const
    {
        return storage.declarations.indexes();
    }
    Label label(LabelIndex index) const
    {
        return {storage, index};
    }
    /* the expression at `index` (a variable length array's bound) */
    Scope scope_at(ScopeIndex index) const
    {
        return {storage, index};
    }
    Expression expression(ExpressionIndex index) const
    {
        return {storage, index};
    }
    /* the member that a pointer to member's constant value (not null)
       designates */
    Declaration member_of_value(uint64_t value) const
    {
        return MemberPointerValue::member(storage, value);
    }
    /* where its class is in the class of the pointer's type, when the two
       alone do not say it */
    static Optional<int64_t> member_offset_of_value(uint64_t value)
    {
        return MemberPointerValue::offset(value);
    }
    int64_t member_adjustment(Type pointer, uint64_t value, Class owner) const;
    /* [ext:clang_vla] an array of `element` whose bound is `bound`'s
       value */
    Type variable_array_of(Type element, Expression bound)
    {
        return Type::array_of_variable_bound(storage, element, bound.index());
    }
    /* [temp.dep.type]/7.8: an array of `element` whose bound `bound` is
       value-dependent */
    Type dependent_array_of(Type element, Expression bound)
    {
        return Type::array_of_dependent_bound(storage, element, bound.index());
    }
    /* [basic.type.qualifier]/1, /3: `type` with `added` qualifiers too */
    Type qualified(Type type, CvQualifiers added)
    {
        return Type::qualified_in(storage, type, added);
    }
    /* [ext:microsoft_calling_convention]: `type` as what a pointer declared
       __ptr32 points to */
    Type of_narrow_pointer(Type type)
    {
        storage.narrow_pointers = true;
        return qualified(type, {.space = CvQualifiers::narrow});
    }
    /* ... `type` is such a pointer, what one points to, or a pointer, a
       reference or an array of one */
    bool involves_narrow_pointer(Type type) const;
    /* ... one of `a` and `b` is what such a pointer points to, and the other
       is not: whether a reference binds is not known yet */
    bool one_of_narrow_pointer(Type a, Type b) const
    {
        return storage.narrow_pointers &&
               (a.qualifiers().space == CvQualifiers::narrow) !=
                   (b.qualifiers().space == CvQualifiers::narrow);
    }
    /* [basic.type.qualifier]/1, /3: `type` without its cv-qualifiers, an
       array's its elements' */
    Type unqualified(Type type);
    /* [dcl.ref]/1: a reference to `referred`, collapsed as [dcl.ref]/6 */
    Type reference_to(Type referred, bool lvalue)
    {
        return Type::reference_to(storage, referred, lvalue);
    }
    /* [dcl.struct.bind]: the structured binding `variable` is `lvalue` */
    void bind_variable(Variable variable, Expression lvalue);
    /* [dcl.init]: the variable's initializer, analysed after its point of
       declaration */
    void initialize_variable(Variable variable, Expression initializer);
    /* how many declarations were made so far: a later one's index is
       this or more */
    /* the index the next declaration will have: those made from here on
       compare greater or equal */
    DeclarationIndex next_declaration() const;
    LabelIndex next_label() const;
    /* [stmt.break]/1, [stmt.cont]/1, [stmt.switch]/2: the statements
       being analysed a break, a continue or a case label is in */
    struct Nesting {
        uint32_t loops = 0;
        uint32_t breakable = 0;
        /* [except.handle]/13: in a handler of a constructor's
           function-try-block */
        bool constructor_handler = false;
        /* [expr.await]/2: in a handler, where nothing awaits */
        bool handler = false;
        /* [expr.const]/13: in an immediate function context ([ext:clang_later_edition_features]
           if consteval) */
        bool immediate = false;
        /* [ext:gnu_attributes]: in an enable_if condition, part of its
           function's symbol as written ([impl.clang]) */
        bool condition = false;
        /* the innermost switch's promoted condition's type */
        Optional<Type> switch_type;
        /* the scope its body is entered from ([stmt.dcl]/3) */
        Optional<Scope> switch_outer;
        /* [basic.scope.block]/3: the block scope of the innermost
           controlled statement, which the controlling statement's own
           block scope encloses */
        Optional<Scope> controlled;
        /* [stmt.if]/2: in the discarded substatement of a constexpr if,
           whose return statements deduce no return type
           ([dcl.spec.auto]/3) */
        bool discarded = false;
        /* [temp.dep.type]/1: the class template whose member is being
           defined outside it */
        Optional<Declaration> member_defined;
        /* ... whose nested-name-specifier is read, after these
           template-heads */
        Optional<const TemplateHeads &> member_heads;
        /* ... or that nested-name-specifier, while a template-head after
           them is read: the templates it names are the classes defined, not
           each that has the parameters for arguments */
        SyntaxElement member_qualifier;
    };
    Nesting nesting;
    /* [dcl.constexpr]/3: a goto or label of the constexpr function whose body
       is analysed was warned of, once a function */
    bool jumps_reported = false;
    /* one of its return statements was refused: [impl.clang], its return
       type is deduced without it */
    bool return_refused = false;
    /* ... and one was not */
    bool return_accepted = false;
    /* where the last use of an undeclared name was */
    Optional<Location> undeclared;
    /* [impl.clang] ... of one -fms-compatibility takes for a member of a
       dependent base, which is warned of once (a call's qualifier is
       analysed with the call and with its name) */
    Optional<Location> assumed_of_base;
    /* the case labels whose constant-expression was ill-formed, so far: a
       switch with one checks its other labels all the same, then fails */
    uint32_t ill_formed_cases = 0;
    /* [dcl.fct.def.coroutine]: of the function whose body is analysed */
    struct Coroutine {
        /* its promise type and h's std::coroutine_handle<P>, once a
           co_await, co_yield or co_return is met */
        Optional<Class> promise, handle;
        /* a template's coroutine: its promise is each instantiation's */
        bool templated = false;
        /* where the function's definition is */
        Optional<Location> definition;
        /* its first keyword, and where */
        const char *keyword = "";
        Optional<Location> at;
        /* the promise object's initializer, the first of the parameters'
           copies' and the suspend points (CoroutineParts') */
        Optional<Expression> constructed, initial, final;
        uint32_t first_copy = 0;
        /* why it can be no coroutine: reported once (with a promise: what
           its suspend points lack) */
        Optional<Failed> failed;
        /* its first return statement and variable length array, which a
           coroutine shall not have */
        Optional<Location> returns, variable_length;
        /* ... and the first of its label_addresses */
        uint32_t first_label_address = 0;
    };
    Coroutine coroutine;
    /* [dcl.fct.def.coroutine]/5: what the code of coroutine `of` evaluates
       around its body */
    struct CoroutineParts {
        Function of;
        /* the promise object, and what initializes it */
        Class promise;
        Expression constructed;
        /* the parameters' copies' initializers (/13; none: not of class
           type), coroutine_copies[first_copy ...] */
        uint32_t first_copy = 0;
        /* /9, /12 */
        Expression allocated;
        Function released;
        UsualParameters released_by;
        /* /10: `return get_return_object_on_allocation_failure();` */
        Optional<Statement> not_allocated;
        /* /7: get_return_object(), and when the result is of another type,
           the return of that made from it */
        Expression return_object;
        Optional<Statement> converted;
        Expression initial, final;
        Optional<Expression> unhandled_exception;
        /* [stmt.return.coroutine]/3: return_void(), at the body's end */
        Optional<Expression> flows_off;
    };
    HACK_SHARED(coroutines, HackList<CoroutineParts>);
    HACK_SHARED(coroutine_copies, HackList<Optional<Expression>>);
    const CoroutineParts &coroutine_parts(Function of) const;
    /* [ext:clang_vla] the variably sized types written since a collector
       began: their bounds are evaluated where the types are written */
    struct WrittenBounds {
        bool collecting = false;
        OwnedArray<Type> written;
        /* the value-dependent bounds a function body wrote, a variable
           length array's if the substituted one is no constant; and those of
           a template's parameters, where one is not analysed */
        /* (HACK: vla_dependent, vla_refused) */
    };
    WrittenBounds vla;
    HACK_SHARED(vla_dependent, HackList<ExpressionIndex>);
    HACK_SHARED(vla_refused, HackList<ExpressionIndex>);
    bool is_dependent_bound(ExpressionIndex bound) const;
    bool is_refused_bound(ExpressionIndex bound) const;
    /* ... `later` after `first`, either may be none */
    Optional<Expression> sequenced(Optional<Expression> first,
                                   Optional<Expression> later);
    /* ... the value `bounds` (when there are any) before `value` */
    Expression after_bounds(Optional<Expression> bounds, Expression value);
    /* ... and the size `size` of a variably sized type, marked as such
       (Expression::measures_after_bounds()) */
    Expression size_after_bounds(Optional<Expression> bounds, Expression size);
    /* [ext:clang_vla] the bounds a variable's declarator wrote, evaluated
       where it is declared, and those of a definition's parameters,
       evaluated on entry (by their function parameter scope) */
    void set_written_bounds(Variable variable, Expression bounds);
    void add_parameter_bounds(Scope parameters, Expression bounds);
    Optional<Expression> written_bounds(Variable variable) const;
    Optional<Expression> parameter_bounds(Scope parameters) const;
    /* [ext:gnu_labels_as_values]: each && of the functions being analysed */
    OwnedArray<Location> label_addresses;
    /* [temp.param]/11: the template parameters whose type-constraint was
       refused, each of another type than any other declaration's */
    OwnedArray<Location> refused_constraints;
    /* [basic.lookup.unqual]/10: while a friend's qualified declarator is
       read in the class granting friendship: the region it names, whose
       names come first */
    struct FriendDeclarator {
        Scope granting, region;
    };
    Optional<FriendDeclarator> friend_declarator;
    /* [class.access]/6: the names a declaration uses before its
       declarator-id are used by the entity it declares, known after them:
       the uses not allowed to others, kept under `defer_access` and checked
       again as the entity's (rules/class/access.h, DeferredAccessCheck) */
    struct DeferredAccess {
        Location at;
        Declaration member;
        Class naming;
    };
    OwnedArray<DeferredAccess> deferred_access;
    /* [temp.friend]/1: the uses in the pattern of a function template some
       specialization of which is a friend: checked for each specialization */
    struct SpecializationAccess {
        DeclarationIndex pattern;
        DeferredAccess use;
    };
    OwnedArray<SpecializationAccess> specialization_access;
    /* ... those in the requirement being analysed, which decide whether it is
       satisfied ([class.access]/6, [expr.prim.req]/5); and those of the
       requirements analysed (`pattern`: the RequirementNode) */
    Optional<OwnedArray<DeferredAccess> &> requirement_uses;
    struct RequirementAccess {
        ExpressionIndex requirement;
        DeferredAccess use;
    };
    OwnedArray<RequirementAccess> requirement_access;
    bool defer_access = false;
    /* ... the first of them a template-head named, checked with those of
       the declaration after it */
    Optional<uint32_t> head_access;
    struct UsedBy {
        /* ... that entity, a function (a class's friend perhaps);
           [temp.deduct]/8: the template whose declaration is being
           substituted into, names used from it for a class it is a friend
           of */
        Optional<Declaration> entity;
        /* the region of the class it is a member of */
        Optional<Scope> region;
        /* [over.match.class.deduct]/1: where `entity` is a constructor whose
           deduction guide is substituted into: its class template's pattern,
           whose specialization's members the guide names */
        Optional<Class> deduced;
    };
    /* (set as the declaration is analysed, for the DeferredAccessCheck around
       it, which puts it back) */
    UsedBy used_by;
    /* [impl.clang]: the classes of the parameters being copy-initialized by
       a constructor: one that needs a copy of its own parameter's class
       never ends */
    OwnedArray<Type> parameter_copies;
    /* [stmt.label]: the label of this name visible here, if one is
       declared or used in the function so far; one made, of the function
       or (`local`, [ext:gnu_local_labels]) of this block; its labeled
       statement met, here; its address taken by && */
    Optional<Label> find_label(Name name) const;
    Label make_label(Name name, Location at, bool local);
    void place_label(Label label, Location at);
    void take_address(Label label);
    /* [ext:gnu_asm_statements] */
    Assembly make_assembly(const AssemblyForm &form,
                           const ScratchFrame<AssemblyPart> &parts);
    /* [dcl.asm]: the namespaces' asm-declarations, as they are met;
       assemblies_in_unit_order: those the unit has, in its order */
    struct FileAssembly {
        StringUnits text = {};
        Location where;
    };
    HACK_SHARED(file_assemblies, HackList<FileAssembly>);
    /* [ext:clang_objective_c]: the classes an @interface declared */
    HACK_SHARED(objective_c_classes, HackList<DeclarationIndex>);
    OwnedArray<FileAssembly> assemblies_in_unit_order() const;
    /* [ext:clang_source_location]: the builtins' values, in the order of
       their nodes; and the kept blocks of __builtin_source_location()'s
       objects, which lowering names itself */
    HACK_SHARED(source_location_uses, HackList<SourceLocationUse>);
    HACK_SHARED(hack_use_at, unordered_map<ExpressionIndex, uint32_t>);
    HACK_SHARED(source_location_blocks, HackList<uint32_t>);
    /* [ext:gnu_compound_literals]: ... and those of the array objects of
       namespace scope */
    HACK_SHARED(compound_literal_blocks, HackList<uint32_t>);
    /* [ext:gnu_statement_expressions]: jumps may not enter this scope */
    void restrict_entry(ScopeEntry entry);
    /* [stmt.dcl]/3: the jumps of the function's body so far, checked when
       its last statement is met (labels.cpp) */
    struct PendingJump {
        Location at;
        Scope from;
        /* the declarations made before it precede this */
        DeclarationIndex before;
        /* none: a computed goto's */
        Optional<Label> to;
        /* an asm goto's */
        bool assembly = false;
    };
    OwnedArray<PendingJump> pending_jumps;
    /* the function's first jump, and first label, of them and of the
       labels made */
    uint32_t first_jump = 0;
    OwnedArray<Label> function_labels;
    uint32_t first_label = 0;
    /* [basic.scope.pdecl]/1: a variable whose placeholder type its
       initializer, being analysed, deduces: its name, declared before the
       initializer, in `scope` ([dcl.spec.auto]/11) */
    struct Deducing {
        Name name;
        Scope scope;
    };
    Optional<Deducing> deducing;
    /* ... and a partial or explicit specialization of a variable template,
       the arguments its declarator-id has */
    struct DeducingSpecialization {
        Template of;
        CheckedSpan<const TemplateArgument> arguments;
        bool partial = false;
    };
    Optional<DeducingSpecialization> deducing_specialization;
    /* [basic.stc.dynamic]/2: which of the global allocation and
       deallocation functions are declared implicitly so far (Aligned: those
       with a std::align_val_t parameter too) */
    enum class AllocationDeclared : uint8_t { None, Plain, Aligned };
    AllocationDeclared allocation_declared = AllocationDeclared::None;
    /* [temp.friend]/1: while the templates of a friend declaration and of
       a declaration elsewhere are compared: their parameters' depths,
       which the template-heads around the friend's make another */
    struct Depths {
        uint16_t a, b;
    };
    Optional<Depths> equivalent_depths;
    /* [temp.over.link]/5: while two requires-expressions are compared:
       their local parameters' scopes, and those of the ones around */
    struct RequirementScopes {
        Scope a, b;
        Optional<const RequirementScopes &> outer;
    };
    mutable std::array<Optional<const RequirementScopes &>, hack_most> hack_requirements;
    /* [abi:mangle.template-param]: while the types of a mangled name are
       compared, whose template parameters are written by their index */
    std::array<bool, hack_most> hack_by_index{};
    /* ... one of the two compared was made by substitution, which keeps
       neither redundant parentheses nor where an array bound is evaluated */
    bool equivalent_to_substituted = false;
    /* [class.access]: the access of the members a member-specification
       declares now */
    Optional<MemberAccess> specified_access;
    /* [dcl.link]/6: the functions and variables with C language linkage
       declared in a namespace other than the global one */
    HACK_SHARED(namespaced_c, HackList<DeclarationIndex>);
    /* [temp.friend]: the templates only friend declarations declared, which
       a declaration in their namespace finds (reveal) */
    HACK_SHARED(friend_templates, HackList<DeclarationIndex>);
    /* [temp.param]/14: the friend declarations of class templates in class
       templates with a parameter, at `missing`, that needs a default
       template-argument: an error in each instantiation that finds the
       template declared before ([impl.clang]) */
    struct FriendDefaults {
        Class befriending;
        Template declared;
        Location missing;
        bool declared_before = false;
    };
    HACK_SHARED(friend_defaults, HackList<FriendDefaults>);
    /* [temp.over.link]/6: where the constraints of a template declared again
       differ from its first declaration's, a type-constraint or the
       requires-clause */
    struct OtherConstraints {
        Location where;
        bool type_constraint = false;
    };
    /* ... the friend declarations of class templates in class templates, an
       error in each instantiation ([impl.clang]) */
    struct FriendConstraints {
        Class befriending;
        Template declared;
        OtherConstraints differ;
    };
    HACK_SHARED(friend_constraints, HackList<FriendConstraints>);
    /* [class.conv.fct]/1: the last ptr-operator of the conversion functions
       of class templates that have one, where an instantiation whose type
       is ill-formed is reported */
    struct ConversionOperator {
        Function function;
        Location where;
    };
    HACK_SHARED(conversion_operators, HackList<ConversionOperator>);
    /* [dcl.fct.def.default]/1: functions defaulted that cannot be, a
       template's instances diagnosed again when they are instantiated
       ([impl.clang]) */
    HACK_SHARED(defaulted_in_error, HackList<DeclarationIndex>);
    /* [temp.expl.spec]/3: the explicit specializations class templates keep
       of their member function templates, of arguments that depend on the
       class template's parameters; ([temp.deduct.decl]/2) and of the
       templates one is of where the class's arguments leave the constraints
       of those before it (its earlier entries) unsatisfied: `of`, that
       template's specialization the declaration matches */
    struct KeptSpecialization {
        DeclarationIndex function;
        DeclarationIndex of;
    };
    HACK_SHARED(kept_specializations, HackList<KeptSpecialization>);
    /* [namespace.udecl]/1, [enum.udecl]/2: a class's
       using-enum-declarations and its using-declarations of enumerators,
       in the order written: what says one is repeated, and what each
       specialization of a class template makes again (their names are no
       members of the list it instantiates) */
    struct MemberEnumeratorUsing {
        DeclarationIndex of;
        /* the enumeration of a using-enum-declaration; a
           using-declarator's qualifier (none: the global namespace) */
        Optional<DeclarationIndex> qualifier;
        /* a using-declarator's (none: a using-enum-declaration's) */
        Optional<DeclarationIndex> enumerator;
        Location at;
        MemberAccess access{};
        bool access_written = false;
    };
    HACK_SHARED(member_enumerator_usings, HackList<MemberEnumeratorUsing>);
    /* [over.match.class.deduct]/1: the guides of every class template: a
       function or function template, and the place plus one of the same
       template's guide before it */
    struct Guide {
        DeclarationIndex declared;
        GuideKind kind{};
        uint32_t earlier = 0;
    };
    HACK_SHARED(guides, HackList<Guide>);
    /* [over.match.class.deduct]/2: a guide of an alias template, made of the
       guide `from` of the template it names (`made` none: none is formed);
       its parameters as `from`'s arguments are a run of
       alias_guide_arguments */
    struct AliasGuide {
        DeclarationIndex alias;
        DeclarationIndex from;
        Optional<DeclarationIndex> made;
        uint32_t first = 0;
        uint32_t count = 0;
    };
    HACK_SHARED(alias_guides, HackList<AliasGuide>);
    /* [impl.clang]: the alias template the last simple-template-id named
       (none: it named no alias), and the alias templates written as a
       template-id of an alias template that names no class template, which
       have no guides */
    Optional<DeclarationIndex> alias_named;
    HACK_SHARED(aliases_without_guides, HackList<DeclarationIndex>);
    /* [ext:clang_predefined_names]: the typedef-names the preferred_name
       attributes of class templates name */
    struct PreferredName {
        DeclarationIndex of, alias;
    };
    HACK_SHARED(preferred_typedefs, HackList<PreferredName>);
    void add_preferred_name(Template of, Declaration alias);
    /* ... the first of `of`'s that denotes `denoted` */
    Optional<Declaration> preferred_name(Template of, Type denoted) const;
    HACK_SHARED(alias_guide_arguments, HackList<TemplateArgument>);
    /* the alias guide `made` is (none: no alias template's) */
    Optional<AliasGuide> alias_guide(DeclarationIndex made) const
    {
        for (const AliasGuide &guide : alias_guides)
            if (guide.made && *guide.made == made)
                return guide;
        return none_value;
    }
    void add_guide(Template of, Declaration guide, GuideKind kind);
    uint32_t last_guide(Template of);
    /* (true once: the guides of its constructors are to be made) */
    bool begin_implicit_guides(Template of);
    /* [temp.inst]/16: the instantiations being made, one inside another */
    uint32_t instantiation_depth = 0;
    /* [temp.dep.constexpr]: whether an expression analysed now may be
       value-dependent: one written outside every template is not */
    bool may_depend() const
    {
        return instantiation_depth != 0 || scope().is_templated();
    }
    /* how many fallthrough statements were made: a block that made none has
       none misplaced */
    uint32_t fallthroughs = 0;
    /* where the class about to be instantiated is explicitly instantiated */
    Optional<Location> explicitly_instantiated_at;
    /* [temp.point]/7: the functions and variables used (Instantiation::Used) whose
       definitions are made at the end of the translation unit, each with
       the depth of the instantiation that used it */
    struct UsedInstantiation {
        DeclarationIndex function;
        uint32_t depth = 0;
        Location at;
        /* [temp.explicit]/7: an explicit instantiation definition's, whose
           function must be defined by the end */
        bool required = false;
        /* 1 more than the entry whose definition used it (0: none) */
        uint32_t within = 0;
    };
    HACK_SHARED(used_instantiations, HackList<UsedInstantiation>);
    /* [basic.def.odr]/10: the static data members and variable template
       specializations of templates that are used so as to need their
       definitions, each once, in the order of the uses
       (TemplateRules::odr_use) */
    HACK_SHARED(used_variables, HackList<DeclarationIndex>);
    HACK_SHARED(is_used_variable, IndexSet<DeclarationIndex>);
    /* (watched: how many of them the files read before the unit made) */
    uint32_t leading_used = 0;
    uint32_t leading_used_variables = 0; /* ... of used_variables */
    /* [temp.point]/7: the specializations used so far are defined before
       the end of the translation unit (Analysis::leading_declarations).
       Such a definition is the one the end would make unless a call in it
       finds, by argument-dependent lookup, what is declared after it: the
       namespaces searched meanwhile, each with the name, and where the
       declarations after them begin */
    struct EarlyLookup {
        ScopeIndex region;
        Name name;
        /* it is an operator expression's, with so many operands; each one's
           type, an lvalue reference for an lvalue: none when it alone does
           not say what the operand converts to */
        uint32_t operand_count = 0;
        std::array<Optional<Type>, 2> operands = {};
        /* (storage.watch) the operands, a call's too: searched_with's number,
           0 when they are not told */
        uint32_t with = 0;
        bool operator==(const EarlyLookup &) const = default;
    };
    /* [impl.sema] prefix-fact.h, storage.watch: what it asks */
    struct WatchedText final : PrefixText {
        explicit WatchedText(const Context &context) : context(context)
        {
        }
        const char *file(uint32_t token) const override;
        uint64_t section(uint32_t token) const override;
        uint64_t reached(uint64_t section) const override;
        bool may_count(uint32_t with, PrefixEntity one) const override;
        const Context &context;
    };
    const WatchedText watched_text{*this};
    void watched_by(PrefixWatch &watch)
    {
        storage.watch = watch;
    }
    Optional<PrefixWatch &> watch() const
    {
        return storage.watch;
    }
    /* ... and is told, when there is one.  In a class, of what a namespace
       has: by a friend declaration */
    void declared_again(
        Declaration earlier, Location at,
        PrefixWatch::Again how = PrefixWatch::Again::Redeclares) const
    {
        if (!storage.watch) [[likely]]
            return;
        if (scope().kind() == ScopeKind::Class &&
            earlier.scope().kind() != ScopeKind::Class)
            how = PrefixWatch::Again::Befriends;
        (*storage.watch)
            .named_again(earlier.index().hashed(), at.token_number(), how);
        if (how == PrefixWatch::Again::Defines)
            gains(PrefixSearched::Kind::Definition, earlier.index().hashed(),
                  {.number = UINT64_MAX, .token = at.token_number()});
    }
    /* Storage::found_undefined */
    void collect_undefined(Optional<OwnedArray<DeclarationIndex> &> into)
    {
        storage.found_undefined = into;
    }
    Optional<OwnedArray<DeclarationIndex> &> undefined_collected() const
    {
        return storage.found_undefined;
    }
    /* where the top-level declaration in analysis begins */
    Optional<DeclarationIndex> declaration_begins;
    /* prefix-fact.h: this declaration gives `of`, which an earlier one
       declared, what it did not have */
    void altered(Declaration of) const
    {
        if (storage.watch && declaration_begins &&
            of.index().precedes(*declaration_begins)) [[unlikely]]
            altered_explicitly(of);
    }
    /* ... or declares it by what it gives: an explicit instantiation */
    void altered_explicitly(Declaration of) const
    {
        if (storage.watch) [[unlikely]]
            (*storage.watch).altered(of.index().hashed(), UINT32_MAX);
    }
    /* ... or takes something from the first declaration of it */
    void altered_by_first(Declaration of) const
    {
        if (storage.watch) [[unlikely]]
            (*storage.watch)
                .altered(of.index().hashed(), of.where().token_number());
    }
    void uses(Declaration used) const
    {
        if (storage.watch) [[unlikely]]
            tell_use(used);
    }
    void tell_use(Declaration used) const;
    /* prefix-fact.h: a search of the namespace `region` for the name; for its
       using-directives */
    void searches(Scope region, Name name) const;
    void searches_directives(Scope region) const;
    /* ... for the operator of an expression or a call: the number of its
       operands and the first two's types, as EarlyLookup::operands; or of a
       template's arguments, for its partial specializations */
    struct SearchedWith {
        uint32_t count = 0;
        std::array<Optional<StoredType>, 2> operands = {};
        /* a function's name, not an operator's: it may have parameters that
           are given nothing */
        bool is_call = false;
        /* an operand depends on a template's parameters: the functions are
           looked up again when it is known, and that told */
        bool waits = false;
        /* for a delete: the usual deallocation functions alone */
        bool is_usual = false;
        /* how many template arguments are written */
        uint32_t specified = 0;
        /* where the lookup ended with a function that may be viable: any
           other of the name, in a scope before, hides it */
        Optional<ScopeIndex> ends;
        bool operator==(const SearchedWith &) const = default;
        uint32_t hashed() const
        {
            uint32_t number = common::hash_u64(common::pair_key(
                specified << 24 | count << 3 | uint32_t{is_usual} << 2 |
                    uint32_t{is_call} << 1 | static_cast<uint32_t>(waits),
                ends ? (*ends).hashed() : 0));
            for (const Optional<StoredType> &type : operands)
                number = common::hash_u64(common::pair_key(
                    number, type ? type->hashed() : UINT32_MAX));
            return number;
        }
    };
    /* the number of it, from 1 on */
    uint32_t searched_with(const SearchedWith &operands);
    /* what the searches from here on are made with; and the token whose
       place they are made at, when that is not here */
    struct Searching {
        uint32_t with = 0;
        uint32_t from = UINT32_MAX;
        /* (what is instantiated meanwhile searches for itself) */
        uint32_t depth = 0;
    };
    Searching searching;
    Searching searching_with(const SearchedWith &operands,
                             uint32_t from = UINT32_MAX)
    {
        return {.with = searched_with(operands),
                .from = from,
                .depth = instantiation_depth};
    }
    /* ... wherever the lookup ended */
    Searching searching_beyond();
    /* the function may be viable for the operands, in their order or the
       other, by the parameters' types alone: nothing is instantiated to
       tell, and what is not known may be */
    bool may_match(Declaration function, const SearchedWith &with) const;
    /* ... the partial specialization of the arguments `wanted` match a
       template's from the i-th on: the next one, or UINT32_MAX when they
       do not */
    uint32_t may_specialize(Specialization wanted, const SearchedWith &with,
                            uint32_t i) const;
    /* a template's argument, or those of a pack, as a search's operands */
    void searched_argument(TemplateArgument argument, SearchedWith &with) const;
    bool may_match(Type to, Optional<StoredType> operand,
                   uint32_t specified) const;
    /* ... without a constructor of the parameter's class */
    bool may_take(Type to, Type from, uint32_t specified) const;
    /* a template's parameter, the first `specified` given, is deduced from
       it ([temp.deduct.type]/8) */
    bool is_deduced(Type type, uint32_t specified) const;
    bool is_deduced(Specialization named, uint32_t specified) const;
    void lacks(PrefixSearched searched) const;
    /* the next declaration of a sequence is analysed */
    void begins(Location declaration) const
    {
        if (storage.watch) [[unlikely]]
            (*storage.watch).reads(declaration.token_number());
    }
    /* it is given what it lacked (tell_undefined_asked): a variable its initializer or its array's bound,
       a function its body */
    void gains_definition(Declaration defined, Location at) const;
    void gains(PrefixSearched::Kind kind, uint32_t of, PrefixEntity one) const
    {
        if (storage.watch) [[unlikely]]
            (*storage.watch).gains({.kind = kind, .of = of}, one);
    }
    void uses(const LookupResult &found) const;
    /* the function was named in no call: on the using-declarations that
       brought it among others (brought) */
    void uses_brought(Declaration named) const;
    /* ... on the parameter having its default argument, which the
       declaration that gives it may not have been the first to declare */
    void uses_default(const TemplateParameter &parameter) const
    {
        if (storage.watch && parameter.default_argument) [[unlikely]]
            (*storage.watch)
                .uses_text(parameter.default_argument->token_number());
    }
    /* a lookup that ends in `region`: functions there hide what is further
       out, the scopes around (unqualified) and the namespaces nominated */
    struct Hiding {
        ScopeIndex region;
        Name name;
        bool unqualified = false;
        /* the types of an operator's operands: a function that takes no
           such ones is none to hide */
        std::array<Optional<StoredType>, 2> operands = {};
        friend bool operator==(const Hiding &, const Hiding &) = default;
        uint32_t hashed() const
        {
            uint32_t number = common::hash_u64(
                common::pair_key(region.hashed(), name.hashed()));
            for (const Optional<StoredType> &type : operands)
                if (type)
                    number = common::hash_u64(
                        common::pair_key(number, (*type).hashed()));
            return number;
        }
    };
    /* ... on that lookup having ended there, at `found` */
    void uses_as_hiding(const LookupResult &found, const Hiding &by,
                        Location at);
    /* the end of the unit: what each of them hid */
    void hidings_settled() const;
    /* a definition, which may be in another file than the entity's first
       declaration */
    void uses_definition(Location at) const
    {
        if (storage.watch) [[unlikely]]
            (*storage.watch).uses_text(at.token_number());
    }
    void aside(bool begins) const
    {
        if (storage.watch) [[unlikely]]
            (*storage.watch).aside(begins);
    }
    /* the unit depends on the class being defined (what the lowering asks of
       every class there is, it does not) */
    void uses_defined(Class c) const
    {
        if (storage.watch) [[unlikely]]
            (*storage.watch).uses_defined(c.watched(), c.made_from().watched());
    }
    /* [basic.scope]: a region's members, and explicit_instantiation's, in
       the order the unit declares them: the order they are made in but for
       those of files read before the unit */
    OwnedArray<Declaration> in_unit_order(Scope region) const;
    void lowering_begins();
    HACK_SHARED(explicit_order, HackList<uint32_t>);
    /* `a` is before `b` in the translation unit */
    bool precedes(Location a, Location b) const
    {
        if (storage.watch) [[unlikely]]
            return (*storage.watch)
                .precedes(a.token_number(), b.token_number());
        return SourceReader::precedes(a, b);
    }
    /* (storage.watch) `at` is in a file read before the unit that the unit
       does not include: it has no place in the unit's order */
    bool is_beyond_unit(Location at) const
    {
        return storage.watch && !(*storage.watch).is_reached(at.token_number());
    }
    bool is_beyond_unit(Class c) const
    {
        return storage.watch &&
               !(*storage.watch)
                    .is_defined(c.watched(), c.made_from().watched());
    }
    bool early_definitions = false;
    HACK_SHARED(early_lookups, HackList<EarlyLookup>);
    /* (storage.watch) a function, or a function template, that a lookup
       found by a using-declaration, and that one */
    struct Brought {
        DeclarationIndex function;
        DeclarationIndex by;
    };
    HACK_SHARED(brought, HackList<Brought>);
    HACK_SHARED(brought_by, IndexSet<DeclarationIndex>);
    HACK_SHARED(hidings, HackList<Hiding>);
    HACK_SHARED(searches_with, HackList<SearchedWith>);
    HACK_SHARED(searched_numbers, unordered_map<SearchedWith, uint32_t>);
    HACK_SHARED(hiding_numbers, unordered_map<Hiding, uint32_t>);
    bool may_take(Function function, const Hiding &by) const;
    /* the specialization's arguments are deduced from a call's argument, and
       one of type `from` may give them */
    bool may_deduce(Specialization to, Type from, uint32_t specified = 0) const;
    bool may_derive_from(Class derived, Template of) const;
    /* a conversion function converts an object of it implicitly, or may */
    bool may_convert(Class from) const;
    /* ... of something that is no such class */
    bool may_be_made(Class to, Type from) const;
    bool may_be_derived(Class derived, Class base) const;
    void tell_end(uint32_t number) const;
    void found_in(Scope region, const Hiding &by, bool nominated,
                  IndexSet<ScopeIndex> &known,
                  OwnedArray<PrefixEntity> &out) const;
    Optional<DeclarationIndex> early_end;
    /* [basic.def.odr]/10: the functions and variables used before a
       definition (rules/basic/linkage.cpp) */
    struct UndefinedUse {
        DeclarationIndex entity;
        Location at;
    };
    HACK_SHARED(undefined_uses, HackList<UndefinedUse>);
    /* ... each once, its first use */
    void used_undefined(Declaration entity, Location at);
    /* the using-declarations of the classes analysed now, by class: each
       name with the class or type its nested-name-specifier names; and the
       typedef-names of classes of the same name, which declare nothing */
    struct ClassUsing {
        DeclarationIndex of;
        Name name;
        Type qualifier;
        bool typename_ = false;
    };
    HACK_SHARED(class_usings, HackList<ClassUsing>);
    /* `one` is the first of its class (and is kept) */
    bool first_in_class(const ClassUsing &one);
    /* the unnamed classes a used function's template arguments name: their
       linkage is known, and no typedef-name gives them another */
    HACK_SHARED(linkage_computed, HackList<DeclarationIndex>);
    /* [impl.clang] the classes with a friend declaration that clang does not
       support: their members are accessible everywhere */
    OwnedArray<DeclarationIndex> open_classes;
    /* ... of the entry being defined */
    uint32_t defining_use = 0;
    /* [class.compare.default]: what the definition of a defaulted
       comparison (`comparing`, while it is made) calls is used when the
       comparison itself is */
    struct ComparisonUse {
        DeclarationIndex comparison;
        UsedInstantiation of;
        bool taken = false;
    };
    OwnedArray<ComparisonUse> comparison_uses;
    /* [temp.inst]/4: the function templates' specializations and the class
       template specializations' members that default member initializers and
       default arguments call: a definition is needed where the default is
       used, and not where it is written.  Those of one are adjacent, found
       by its expression (TemplateRules::use_default) */
    struct DefaultUses {
        uint32_t first = 0;
        uint32_t count = 0;
    };
    HACK_SHARED(default_uses, HackList<UsedInstantiation>);
    HACK_SHARED(uses_of_default, unordered_map<uint32_t, DefaultUses>);
    /* `value` is the default whose uses were recorded from the `first`th on */
    void uses_of(Expression value, uint32_t first);
    /* [basic.scope.block]: the functions and variables of a dependent type
       that blocks of templates declare, which each specialization declares
       again */
    OwnedArray<DeclarationIndex> block_functions;
    /* ... one defaulted in its class, at `at`, that was declared before it;
       `implicit`: the operator== of a defaulted operator<=> there */
    struct ComparisonDeclaredBefore {
        DeclarationIndex comparison;
        Location at;
        bool implicit = false;
    };
    HACK_SHARED(comparisons_declared_before, HackList<ComparisonDeclaredBefore>);
    Optional<DeclarationIndex> comparing;
    /* a class has asked for trivial_abi: what follows from it for another
       is looked for only then */
    bool has_trivial_abi = false;
    /* [ext:gnu_attributes]: alias("symbol") was written */
    bool has_alias = false;
    /* [ext:gnu_attributes]: where may_alias was written, of anything but a
       union (no access of a union's member has a type's alias tag as it is):
       the types do not keep it, so no access of the unit has one */
    OwnedArray<Location> may_alias;
    bool has_may_alias() const
    {
        for (Location at : may_alias)
            if (!is_beyond_unit(at))
                return true;
        return false;
    }
    /* [abi:non-trivial-parameters]: the classes passed or returned that
       were not complete yet: how each is passed is settled once it is, at
       the latest before the lowering asks */
    HACK_SHARED(unsettled_passing, HackList<Class>);
    /* ... `c` among them, once */
    void settle_passing_later(Class c);
    /* [temp.res]/8: a template's definition is being analysed, whose types
       and names may depend on its parameters */
    bool in_template() const;
    /* [temp.constr.atomic]: the satisfaction checks under way */
    uint32_t constraint_depth = 0;
    /* ... those of templates, with their arguments */
    struct ActiveConstraint {
        Template of;
        CheckedSpan<const TemplateArgument> arguments;
    };
    OwnedArray<ActiveConstraint> active_constraints;
    /* the value of the concept-id or the requires-expression `at`, a literal
       that keeps why it is false */
    Expression satisfaction_value(Location at, Satisfaction found);
    bool is_false_by_assignment(Expression e) const;
    /* the literals satisfaction_value() made for UnsatisfiedByAssignment, as
       they were made: ascending */
    OwnedArray<ExpressionIndex> false_by_assignment;
    /* ... those of concept-ids (true ones no substitution asked), with what
       each asked: ascending */
    struct ConceptValue {
        ExpressionIndex value;
        SpecializationIndex asked;
    };
    OwnedArray<ConceptValue> concept_values;
    /* the concept-id whose value `value` is */
    Optional<SpecializationIndex> concept_id_of(Expression value) const;
    /* why constraints were not satisfied, since the operation that asks
       (ConstraintFailuresSince) began: what its diagnostic says */
    struct ConstraintFailures {
        /* the assignments that made those constraints false, at the atomic
           constraint (TemplateRules::explain_assignments) */
        struct Assignment {
            Location at;
            Type to, from;
        };
        OwnedArray<Assignment> assignments;
        /* the function template deductions that failed by such a constraint */
        uint32_t deductions = 0;
        /* the atomic constraints found unsatisfied for a variable whose
           ill-formed initializer was reported before: with one among its
           candidates a call has none that is viable ([impl.clang]) */
        uint32_t on_diagnosed = 0;
    } constraint_failures;
    /* [temp.inst]/4: the definition of a function "needed for constant
       evaluation" ([basic.def.odr]) and not instantiated yet, made by the
       layer above, which sets this */
    using DefineFunction = Checked (*)(Context &context, Function function);
    Optional<DefineFunction> define_function;
    /* [class.prop]/1: ... and whether a class is trivially copyable, which
       memcpy in a constant expression asks of the objects it finds */
    using IsTriviallyCopyable = bool (*)(Context &context, Class c);
    Optional<IsTriviallyCopyable> is_trivially_copyable;
    /* [temp.inst]/8: ... and a static data member's initializer, which a
       constant expression in an unevaluated operand reads */
    using DefineVariable = Checked (*)(Context &context, Variable variable);
    Optional<DefineVariable> define_initializer;
    /* the translation unit has syntax errors: what did not parse is left
       out (declaration.cpp) */
    bool after_syntax_errors = false;
    /* [temp.alias]/3: while a partial specialization's template-id or a
       function template's signature is analysed, the dependent arguments
       of its alias templates: `default_of` the parameter whose default
       template argument has one */
    bool collecting_obligations = false;
    /* a constrained alias template's unsatisfied constraint would change
       what is analysed (a constraint, a requires-expression, an alias
       template's definition) rather than make the program ill-formed */
    bool constraint_observable = false;
    struct Obliged {
        Type type;
        Optional<uint32_t> default_of;
        /* [dcl.typedef]/6: the type an earlier declaration gave the
           typedef-name declared as `type` */
        Optional<Type> redeclares = none_value;
        /* [temp.variadic]/5: written in the pattern of an expansion that
           names packs `type` does: of each element.  (Of a requirement; a
           signature's is not asked: its substitution ends at the first
           element that fails, [temp.deduct]/7, before the next one's) */
        bool expanded = false;
    };
    OwnedArray<Obliged> obligations;
    /* [temp.names]/7: in a class template's member declaration or a
       templated body's statement, whose instantiation can check a dependent
       constrained alias: the checks go to `saved_checks` */
    bool saves_checks = false;
    OwnedArray<Obliged> saved_checks;
    /* [ext:gnu_attributes]: in a templated body's statement, the dependent
       arguments of annotate attributes, each to be a constant expression
       where the statement is instantiated (StaticAssertNode) */
    struct StatementAssertion {
        Expression condition;
        uint32_t written = 0;
        Location at;
    };
    OwnedArray<StatementAssertion> statement_assertions;
    /* [impl.clang]: where the function being analysed discards a value, warned
       of at its end (StatementRules::unused_values) */
    OwnedArray<Location> unused_values;
    /* ... and the variables its blocks declare, while -Wunused-variable is on
       (StatementRules::unused_variables) */
    OwnedArray<DeclarationIndex> local_variables;
    /* the class whose name qualifies a static data member it inherits,
       "is_same<int, char>::value": what diagnostics print */
    HACK_SHARED(named_through, unordered_map<ExpressionIndex, DeclarationIndex>);
    void name_through(Expression name, Class qualifying)
    {
        auto variable = name.named().as_variable();
        if (variable && !(variable->scope() == qualifying.members()))
            (void)named_through.try_emplace(name.index(), qualifying.index());
    }
    /* [temp.deduct]/8: why the last type a substitution found invalid is
       (invalid_type) */
    Invalidity invalidity;
    /* [impl.clang]: the object of class type being initialized, where its
       type is written: before the declarator-id `at`, or from there on (a
       T(...)'s); for WrittenType alone.  Of a cast: how clang's errors name
       it, and the type cast from */
    struct Initialized {
        Class class_;
        Location at;
        bool declared = false;
        const char *cast = "";
        Optional<Type> cast_from;
    };
    Optional<Initialized> initialized;
    /* [dcl.attr.deprecated]/4: the uses of deprecated entities in the
       declaration being analysed, warned of at its end unless it is
       deprecated itself (DeprecatedUses) */
    struct DeprecatedUse {
        DeclarationIndex used;
        Location at;
    };
    OwnedArray<DeprecatedUse> deprecated_uses;
    struct DeprecatedPlace {
        /* the uses wait, at this depth of instantiation */
        bool waits = false;
        uint32_t depth = 0;
        /* what is declared has the attribute */
        bool deprecated = false;
    };
    DeprecatedPlace deprecated_place;
    /* [impl.clang]: the calls of std::move and its like, which became their
       arguments (ExpressionRules::library_identity) */
    struct LibraryIdentity {
        ExpressionIndex made;
        DeclarationIndex function;
    };
    HACK_SHARED(library_identities, HackList<LibraryIdentity>);
    /* ... of the class-head being analysed, the class's once it is declared
       (DeclarationRules::class_body) */
    OwnedArray<StatementAssertion> class_head_assertions;
    /* ... those of an initializer, default argument or noexcept-specifier,
       which is instantiated apart from the declaration it is in: `held` is
       to be true where `initializer` is instantiated */
    void record_initializer_check(Expression initializer, Expression held);
    /* what `initializer` requires where it is instantiated, if anything */
    Optional<Expression> initializer_check(Expression initializer) const;
    /* [dcl.fct]: a new function, declared (not defined) in the current
       scope */
    Function declare_function(Location at, Name name, Type returns,
                              FunctionParameters parameters, bool main,
                              ConstexprKind constexpr_kind, bool internal);
    /* [dcl.fct]/3: the parameters a declarator gives are added after the
       list's last, then kept by a function's declaration or dropped (a
       redeclaration's) back to `first` */
    FunctionParameters parameters_start() const;
    void add_parameter(FunctionParameters &list, Parameter parameter);
    /* [dcl.fct.default]/4: `function`'s i-th parameter given a default
       argument, its expression when analysed */
    /* [dcl.fct.default]/4: "Declarations in different scopes have completely
       distinct sets of default arguments": those `function`, declared again
       in the current block, has around it are set aside until the block ends;
       `all`: none of them is this declaration's (its first one's are) */
    void hide_default_arguments(Function function, bool all);
    void restore_default_arguments(uint32_t from);
    struct HiddenDefault {
        Function function;
        uint32_t parameter = 0;
        bool has_default = false;
        Optional<ExpressionIndex> value;
    };
    OwnedArray<HiddenDefault> hidden_defaults;
    /* the region of the parameters its exception specification names */
    void set_declarator_scope(Function function, Scope region);
    void set_default_argument(Function function, uint32_t i,
                              Optional<Expression> value);
    /* the same, of parameters no function has yet */
    void set_default_argument(FunctionParameters list, uint32_t i,
                              Expression value);
    void drop_parameters(FunctionParameters list);
    /* [ext:clang_deleted_function_message]: ": message" of the deleted
       function `f`, or nothing */
    const char *deleted_text(Function f) const;
    /* (of an ill-formed one, reported) */
    void set_parameter_type(FunctionParameters list, uint32_t i, Type type);
    void refuse_null_argument(FunctionParameters list, uint32_t i,
                              NullArgument how);
    void mark_alignment_parameter(FunctionParameters list, uint32_t i);
    /* a lambda's unnamed explicit object parameter, through which its body
       reads what it captures: a name no program writes */
    void name_object_parameter(FunctionParameters list);
    /* [ext:gnu_attributes]: what is asked of the function's or variable's
       symbol (Declaration::add_symbol_attributes) */
    /* some declaration asks for a visibility other than default */
    bool asks_visibility() const
    {
        return visibility_asked;
    }
    /* [ext:gnu_pragmas]: the pragmas weak and redefine_extname read so
       far, and those of them whose names are not declared yet */
    size_t symbol_pragmas_read = 0;
    HACK_SHARED(symbol_pragmas_waiting, WaitingSymbolPragmas);
    void set_symbol_attributes(Declaration entity,
                               const SymbolAttributes &asked);
    /* the current scope is in the class-specifier or a member's declarator
       of `c` */
    bool in_definition_of(Class c) const;
    /* where the concept whose satisfaction is asked was named: it uses no
       member as that place may ([class.access]/1), but a class being
       defined there has the members declared so far ([impl.clang]) */
    Optional<Scope> concept_asked;
    /* [basic.scope.param]/1: a new function parameter scope in the current
       one */
    Scope parameter_region();
    /* [except.spec]: what is known of an exception specification that was
       not evaluated where it is written */
    ExceptionSpecificationIndex
    exception_specification(const ExceptionSpecification &known);
    void set_exception_specification(ExceptionSpecificationIndex at,
                                     const ExceptionSpecification &known);
    /* [ext:gnu_attributes]: an enable_if, in no list yet (its `same`: of
       none earlier, itself) */
    EnableIfIndex enable_if(EnableIf made, bool first_of_its_kind);
    void replace_enable_if(EnableIfIndex at, const EnableIf &made);
    /* [ext:clang_diagnose_if]: a condition written in a class, analysed once
       it is complete, in its declarator's function parameter scope, `object`
       the type of `*this` there */
    HACK_SHARED(lock_attributes, HackList<LockAttribute>);
    HACK_SHARED(named_locks, HackList<LockAttribute::Named>);
    struct DeferredDiagnosis {
        EnableIfIndex condition;
        SyntaxElement arguments;
        Scope parameters;
        Type object;
    };
    Optional<OwnedArray<DeferredDiagnosis> &> pending_diagnoses;
    const EnableIf &enable_if(EnableIfIndex at) const
    {
        return storage.enable_ifs[at];
    }
    /* the last of those that are the first of their condition (`other`:
       the one before) */
    Optional<EnableIfIndex> last_condition() const
    {
        return storage.last_condition;
    }
    void set_conditions(Function function, EnableIfIndex first);
    void set_diagnoses(Function function, EnableIfIndex first);
    /* [expr.call]/7: "It is implementation-defined whether the lifetime of a
       parameter ends when the function in which it is defined returns or at
       the end of the enclosing full-expression": the function called ends
       it, of a class with a destructor, in the Microsoft ABI, and of one
       trivial_abi passes by its bytes ([impl.clang]) */
    bool destroyed_by_callee(Type type) const;
    ParameterList parameter_list(FunctionParameters list) const
    {
        return {storage, list};
    }
    /* [dcl.fct]/1, /5: the type "function of (parameter-type-list)
       returning `returns`" of these parameters: their types with the
       top-level cv deleted */
    Type function_type(Type returns, FunctionParameters list);
    FunctionQualifiers type_qualifiers(ParameterList parameters) const;
    /* [ext:gnu_attributes]: `type` with the function type in it (through
       pointers, references and pointers to members) of `convention`; none
       when there is no function type */
    Optional<Type> with_convention(Type type, CallingConvention convention);
    /* [conv.fctptr]/1: "pointer to function" of `function` (a noexcept
       function type) */
    Type pointer_to_throwing(FunctionType function);
    /* [dcl.fct]/12: the parameters, unnamed, of a function declared through
       a typedef-name of `type`, each at `at` */
    FunctionParameters parameters_of(FunctionType type, Location at);
    /* [impl.clang]: the function of `builtin`, declared on first use of
       these types, found by no name lookup */
    /* [ext:clang_builtin_templates]: the hidden template of the builtin
       template named `name` (none: no such one), declared when first
       named; and which one `of` is */
    Optional<Template> builtin_template(Name name, Location at);
    Optional<BuiltinTemplate> builtin_template_of(Template of) const;
    /* the arguments of `type`, when it is __builtin_dedup_pack<T...> as
       written: a pack, to be expanded */
    Optional<SpecializationIndex> dedup_pack_of(Type type) const;
    Function builtin_function(const BuiltinDescriptor &builtin, Location at,
                              Name name, Type returns,
                              CheckedSpan<const Type> parameters);
    /* [namespace.memdef]/3: a function a friend declaration first
       declares, a member of `target` its name is not introduced in */
    Function declare_hidden_function(Scope target, Location at, Name name,
                                     Type returns,
                                     FunctionParameters parameters,
                                     ConstexprKind constexpr_kind);
    /* [class.friend]/1: `friend_` (a function or class) made a friend of
       `of` */
    void befriend(Class of, Declaration friend_);
    /* [namespace.memdef]/3: the hidden function of `target` named `name`
       of these parameters, if a friend declaration declared one */
    /* a function template of `target` a friend definition declared */
    Optional<Template> hidden_template(Scope target, Name name) const;
    Optional<Function> hidden_friend(Scope target, Name name,
                                     ParameterList parameters) const;
    /* [basic.link]/6: ... the variable a block-scope extern declaration
       first declared */
    Optional<Variable> hidden_variable(Scope target, Name name) const;
    /* ... a class a friend declaration first declared */
    Class declare_hidden_class(Scope target, Location at, Name name,
                               ClassKey key);
    /* ... declared in its namespace: ordinary lookup finds it from here
       on */
    void reveal(Declaration hidden);
    /* [namespace.memdef]/3: a function template a friend definition first
       declares: in `target`, found by argument-dependent lookup alone */
    Template
    declare_hidden_template(Scope target, Location at, Name name,
                            DeclarationKind templated,
                            const ScratchFrame<TemplateParameter> &parameters);
    /* [temp.friend]: the function template of `target` a class template's
       friend declaration `from` makes for one of its specializations */
    Template declare_friend_template_instance(Scope target, Template from,
                                              Declaration pattern);
    /* a template of `region` declared by friend declarations only */
    Optional<Template> friend_template(Scope region, Name name,
                                       DeclarationKind templated) const;
    /* [namespace.udir]/1: a using-directive in the current scope */
    void nominate(Namespace nominated, Location at);
    uint32_t written_at(UsingDirectiveIndex directive) const
    {
        return storage.using_directives[directive].token;
    }
    /* the namespace the using-directive at `cursor` (from
       Scope::first_directive) nominates; `cursor` moves to the next */
    Namespace next_directive(Optional<UsingDirectiveIndex> &cursor) const;
    /* the declaration that followed the directive, or will */
    DeclarationIndex declared_after(UsingDirectiveIndex directive) const;
    /* a lookup's result of declarations found in several namespaces
       (introductions, two or more) */
    LookupResult found_together(CheckedSpan<const Declaration> found);
    /* the friend at `cursor` (from first_friend(a class)), which moves
       past it */
    Declaration next_friend(Optional<FriendIndex> &cursor) const;
    /* [basic.lookup.argdep]/4.3: the hidden friend functions and function
       templates of a class named `name`: `cursor` starts at first_friend(the class), and each
       call returns the next one and moves `cursor` past it */
    Optional<Declaration>
    next_hidden_friend(Name name, Optional<FriendIndex> &cursor) const;
    /* [class.pre]/5: `c` is marked final */
    void make_final(Class c);
    /* Class::has_flexible_array_member */
    void make_flexible_array(Class c);
    /* a variable's record, for either declaration below */
    VariableRecordIndex variable_record(Type type, VariableSpecifics specifics);
    /* [temp.spec]/4: a variable template's specialization, of `target`,
       which no lookup finds by its name */
    Variable declare_hidden_variable(Scope target, Location at, Name name,
                                     Type type, VariableSpecifics specifics);
    /* [basic.pre]/6: a new variable, declared in the current scope */
    Variable declare_variable(Location at, Name name, Type type,
                              VariableSpecifics specifics);
    /* a member-declaration of `of` failed */
    void lose_member(Class of)
    {
        get_record(of).lost_members = true;
    }
    /* [temp.static]/1: outside its class template */
    void define_outside(Variable variable, bool has_initializer);
    /* [dcl.pre]/11: a variable declared before (extern), defined */
    void define_variable(Variable variable, Location at, bool inline_);
    /* [dcl.inline]/5: declared inline by a later declaration;
       [temp.expl.spec]/14: an explicit specialization's own inline */
    void declare_inline(Variable variable, bool inline_);
    /* [dcl.constexpr]/1: its definition is constexpr */
    void declare_constexpr(Variable variable);
    /* [dcl.spec.auto]/1: its declared type, deduced by each instantiation */
    void deduced_when_instantiated(Variable variable, Type declared);
    /* [dcl.spec.auto]/3: the return type deduced for the function being
       defined */
    void deduce_return_type(Function function, Type deduced);
    /* [expr.const]/2: the evaluation of its initializer, `value` none
       when it is not a constant expression */
    void remember_constant(Variable variable, Optional<uint64_t> value);
    /* [expr.const]/2: the one query of a variable's constant value, for
       the evaluator and lowering alike.  begin_constant: false when its
       initializer is already being evaluated (a cycle), else marks it so;
       end_constant: the answer found, or none to leave it unknown */
    void refuse_constant(Variable variable);
    void refuse_initializer(Variable variable);
    void initialize_directly(Variable variable);
    void keep_temporaries(Variable variable);
    /* Variable::is_referenced */
    void reference(Variable variable);
    /* `variable` is one a block declares: warned of at the end of the function
       when nothing names it */
    void local_declared(Variable variable);
    Variable local_variable(uint32_t i) const;
    bool begin_constant(Variable variable);
    void end_constant(Variable variable, Optional<Optional<uint64_t>> found);
    /* [dcl.array]/7 ([basic.link]/11): a later declaration's array bound
       completes the variable's type, an array of unknown bound before */
    void complete_variable_type(Variable variable, Type completed);
    /* [temp.expl.spec]/7: a static data member that an explicit
       specialization declares has nothing of the template's definition */
    void forget_definition(Variable variable);
    /* [dcl.constinit]/1: by a declaration after its first */
    void declared_constinit(Variable variable);
    /* [namespace.def]: a new namespace, a member of the current scope, and
       its declarative region */
    Namespace declare_namespace(Location at, Name name, bool inline_);
    /* std, declared at `at` if the program has not: lookup finds that one
       once a namespace-definition declares it */
    Namespace std_namespace(Location at);
    Optional<Namespace> undeclared_std() const
    {
        return implicit_std;
    }
    /* [temp.local]/6: the region of a template-declaration's parameters,
       in the current scope, its named parameters declared in it
       (`renames`: Scope::renames_parameters) */
    Scope
    template_parameter_scope(const ScratchFrame<TemplateParameter> &parameters,
                             Optional<uint16_t> levels = none_value,
                             bool renames = false);
    /* [temp.mem.class]/1: the names in the members of `c`, defined outside
       its class, are looked up in `around` after it */
    void enclose_members(Class c, Scope around);
    /* [temp.pre]: a new template of the templated kind, with these
       parameters: analysis is in its parameters' region, the template a
       member of the scope enclosing that */
    Template
    declare_template(Location at, Name name, DeclarationKind templated,
                     const ScratchFrame<TemplateParameter> &parameters);
    /* [temp.param]/1: a template template-parameter of `position`, of
       these parameters of its own */
    Template declare_template_parameter(
        Location at, Name name,
        const ScratchFrame<TemplateParameter> &parameters,
        TemplateParameterPosition position);
    /* [temp.class.spec]/1: a partial specialization of `primary`,
       `written` its template-id, with these parameters; no lookup finds
       it (the primary is found), its pattern is set as a template's */
    /* a partial specialization's or function template's, from
       `obligations`, those from the `first`th on */
    void set_obligations(Template of, uint32_t first = 0);
    Template declare_partial_specialization(
        Template primary, Location at, Type written,
        const ScratchFrame<TemplateParameter> &parameters);
    /* [temp.dep.temp]: an argument of a dependent type, or value-dependent */
    bool is_dependent(const TemplateArgument &argument) const;
    /* ... of an argument whose parameter is not known yet, kept as its
       expression: whether the expression itself depends */
    bool awaits_instantiation(const TemplateArgument &argument) const;
    /* [temp.variadic]/3: a Pack argument's elements */
    Specialization elements(const TemplateArgument &pack) const
    {
        return {storage, pack.pack()};
    }
    /* [temp.arg.template]: a Template argument's template */
    Template named_template(const TemplateArgument &argument) const
    {
        return {storage, argument.template_index()};
    }
    /* the template a template template-parameter is */
    Template parameter_template(const TemplateParameter &parameter) const
    {
        return {storage, *parameter.template_};
    }
    /* [temp.variadic]/5: the expansion of `pattern` */
    Type pack_expansion(Type pattern)
    {
        return Type::pack_expansion(storage, pattern);
    }
    /* [temp.inst]/3: `made`, a member of a class template specialization,
       is instantiated from the template's member `pattern` */
    void instantiated_from(Declaration made, Declaration pattern);
    /* ... `made` is a pattern itself, with all its own */
    void instantiated_from_none(Declaration made);
    Specialization specialization(SpecializationIndex s) const
    {
        return {storage, s};
    }
    /* [temp.inst]: while an instantiation is made, the declarations of the
       pattern (its parameters, its block's variables) and the ones made
       for them; a lookup of one finds its counterpart, the last made
       first.  A mark is where an instantiation's start, released when it
       ends (instantiations nest) */
    /* [expr.sub]/1: `subscript`, just made, has an array operand */
    void mark_operator_syntax(Expression call, bool rewritten)
    {
        storage.expressions[call.index()].operator_syntax = true;
        storage.expressions[call.index()].rewritten_operator = rewritten;
    }
    void mark_assigning_call(Expression assignment)
    {
        storage.expressions[assignment.index()].operator_syntax = true;
    }
    void mark_written_object(Expression made)
    {
        ExpressionKind kind = made.kind();
        if (kind == ExpressionKind::Aggregate ||
            kind == ExpressionKind::Conditional ||
            kind == ExpressionKind::Dependent)
            storage.expressions[made.index()].array_element = true;
    }
    /* Expression::from_parentheses, of an Aggregate */
    void mark_from_parentheses(Expression made)
    {
        if (made.kind() == ExpressionKind::Aggregate)
            storage.expressions[made.index()].parenthesized_aggregate = true;
    }
    /* `sum`, just made, has its integer, written first, as right operand */
    void mark_right_first(Expression sum)
    {
        storage.expressions[sum.index()].right_first = true;
    }
    void mark_subscript(Expression subscript)
    {
        storage.expressions[subscript.index()].operator_syntax = true;
    }
    void mark_array_element(Expression subscript)
    {
        storage.expressions[subscript.index()].array_element = true;
    }
    /* [temp.inst]: a copy of `e` with `operands` in place of its own (in
       Expression::operands' order), of `type`, naming `declaration` when
       given; its kind, category and payload otherwise its own.  A
       structural copy: what depends on the operands is rebuilt by its
       rule instead */
    Expression rebuilt(Expression e, CheckedSpan<const Expression> operands,
                       Type type, Optional<Declaration> declaration);
    /* [temp.inst]/3: a member template of a class template's
       specialization, in the current (the specialization's) scope: the
       parameters of `from`, the pattern's member template, and `pattern`,
       its declaration with the class's arguments substituted */
    Template declare_member_template(Location at, Name name, Template from,
                                     Optional<Declaration> pattern);
    /* ... its own `parameters`, where their types name the class's; a
       template a friend declared first takes its declaration's */
    void replace_template_parameters(
        Template declared, const ScratchFrame<TemplateParameter> &parameters);
    /* [temp.explicit]/2: the functions explicit instantiation definitions
       and explicit specializations define, and the classes explicit
       specializations declare, in the order declared (their state is
       theirs: Function::explicitly, Class::explicitly) */
    uint32_t explicit_instantiation_count() const;
    Declaration explicit_instantiation(uint32_t i) const;
    void made_explicitly(Declaration made);
    /* [temp.inst]/11: "it is unspecified whether or not an implementation
       implicitly instantiates a virtual member function of a class
       template if the virtual member function would not otherwise be
       instantiated": those of the classes a program makes objects of are,
       at its end ([impl.clang]).  `c` is one, and so are its bases and its
       members' classes; they are listed in the order marked */
    /* [intro.object]/7: a data member of it is potentially-overlapping */
    void mark_overlapping_member(Class c);
    /* [class.mem]/10: a member of it has a default member initializer */
    void mark_member_initialized(Class c);
    /* [special]/1: `c`'s implicit copy and move members are declared from
       here on; false: they were */
    bool mark_copies_declared(Class c);
    /* how its subobjects are passed is settled; false: known */
    bool mark_subobject_calls_settled(Class c);
    void set_class_calls(Class c, ClassCalls calls);
    void set_copied(Class c, bool nontrivially, bool nontrivial_assignment);
    void set_plain(Class c, bool plain);
    void mark_trivially_copyable(Class c);
    void set_default_constructible(Class c, bool constructible);
    void mark_initializers_name_place(Class c);
    void mark_constructed(Class c, Location at,
                          ObjectUse use = ObjectUse::MadeAndDestroyed);
    /* [dcl.fct.default]/9: "A default argument is evaluated each time the
       function is called with no argument for the corresponding parameter":
       the objects `argument` makes, those from `first` of
       argument_objects on, are used by each call that uses it alone */
    void default_argument_objects(Expression argument, uint32_t first);
    void default_argument_used(Expression argument);
    uint32_t argument_object_count() const
    {
        return argument_objects.size();
    }
    /* the subobjects of `c`, which a constructor or destructor of `c`
       defined here potentially destroys ([class.base.init]/12,
       [class.dtor]/13) */
    void mark_subobjects(Class c, ObjectUse use);
    /* the default constructor of `c` is used: one that is implicit, or
       defaulted on its first declaration, makes the subobjects of `c` here,
       with their own default constructors, though `c` declares others */
    void mark_default_constructor_used(Class c, Location at);
    /* ... those of the subobjects of `c`, by its own implicit one */
    void mark_subobjects_defaulted(Class c);
    uint32_t constructed_count() const;
    /* its default constructor is called for a subobject; false: known */
    bool mark_default_constructed(Class c);
    void refuse_default_construction(Class c);
    /* the access of its virtual bases is asked for; false: it was before */
    bool mark_virtual_bases_asked(Class c);
    void set_default_construction(Class c, Expression call);
    void set_selected_default_constructor(Class c, Function selected);
    void set_deallocation(Class c, const DestructorDeallocation &chosen);
    void mark_deallocation_missing(Class c);
    /* [impl.clang], Microsoft's ABI: what frees an array of `c` that the
       destructor in its virtual table destroys (none: nothing can) */
    void set_array_deallocation(Class c, const DestructorDeallocation &chosen);
    Optional<DestructorDeallocation> array_deallocation(Class c) const;
    /* ... how an exception object of class `c` is copied: from an
       expression of kind Caught (none: it cannot be) */
    void set_exception_copy(Class c, Expression copy);
    Optional<Expression> exception_copy(Class c) const;
    ConstructedClass constructed(uint32_t i) const;
    /* [temp.param]/13: a redeclaration's default template-arguments merged
       into the template's; [basic.def]: a definition of it */
    void redeclare_template(Template declared,
                            const ScratchFrame<TemplateParameter> &parameters,
                            bool definition);
    /* [impl.clang]: the number of an unnamed class, enumeration or closure
       type among all those a symbol names, or those of its function, one
       of a function, in the order they are asked for ($_0, $_1, ...) */
    uint32_t unit_number(Declaration unnamed) const;
    /* [class.local], [dcl.enum]: a declaration of a class or enumeration of
       a block */
    struct BlockType {
        DeclarationIndex type;
        /* its block's (block_number()) */
        uint32_t block = 0;
        /* one of a class declared before, and one after its definition */
        bool again = false;
        bool redundant = false;
    };
    /* [abi:mangling-scope]: the number of `local`, a class or enumeration of
       a block, among those of its name in its function; [impl.clang]: each
       declaration has one, `struct A;` too, the entity its definition's;
       `entities`: they are numbered, not their declarations */
    uint32_t local_number(Declaration local, bool entities) const;
    /* [impl.clang]: the number that Microsoft's names give the block which
       declares `local`, a static variable, class or enumeration: its
       function's blocks in the order they begin, from 2 (an instantiation's
       as its template's) */
    uint32_t block_number(Declaration local) const;
    /* ... a block that declares nothing is counted too */
    void count_block()
    {
        blocks.last++;
    }
    /* [impl.clang]: the number of `local` among its function's static
       variables, no thread_local ones (an instantiation's as its
       template's), which Microsoft's guard is named by */
    uint32_t static_guard_number(Variable local) const;
    /* the static and thread_local variables of the function that `local`, one
       of them, is in, in the order of their declarations */
    OwnedArray<Variable> block_statics(Variable local) const;
    /* ... among those a symbol names, in the order they are asked for */
    /* [abi:mangle.name], [impl.clang]: the name a symbol gives `entity`: the
       binding's for the variable that holds its element */
    static bool is_bound_variable(Declaration entity);
    static Name symbol_name(Declaration entity);
    static bool same_symbol_name(Declaration left, Declaration right);
    uint32_t local_unit_number(Declaration local) const;
    /* ... `local` is declared again */
    void declared_again(Class local)
    {
        local_types.append(Declaration(local).scope().function(),
                           {.type = local.index(),
                            .block = blocks.current,
                            .again = true,
                            .redundant = local.is_defined()});
    }
    /* [temp.inst], [expr.prim.lambda.capture]/7: a variable of a pattern's
       body, which a lambda may name without capturing it, and the variable
       an instantiation's body has for it; the first of a function counts */
    void record_local_instance(Variable pattern, Variable instance);
    /* ... the function that `body`'s block declares for the pattern's */
    void record_local_instance(Function pattern, Function instance,
                               Function body);
    Optional<Declaration> local_instance(Declaration pattern,
                                         Function function) const;
    /* [class.local], [dcl.enum]: the classes and enumerations declared in
       the blocks of `function`, in order */
    BlockEntities<BlockType>::Walk
    block_types(Optional<Function> function) const
    {
        return local_types.of(function);
    }
    /* [abi:mangling-scope]: the number of the static variable `local` of a
       block among those of its name in its function */
    uint32_t local_static_number(Variable local) const;
    /* [class.pre]: a class declared, not yet defined, a member of the
       current scope, with its region */
    Class declare_class(Location at, Name name, ClassKey key);
    /* [impl.clang]: the type __builtin_va_list names.  Where the target's
       is a struct, a class the compiler declares on first use (`at`), with
       the target's members: __va_list_tag in the global namespace or
       std::__va_list, neither found by name lookup */
    Type builtin_va_list(Location at);
    /* ... of no namespace, though x86-64's is written in the global one */
    bool is_va_list_tag(Class c) const
    {
        return va_list_class && Declaration(*va_list_class) == Declaration(c) &&
               va_list_form() == VaListForm::TagArray;
    }
    /* [dcl.enum]: an enumeration declared, a member of the current
       scope, with its region (its enumerators' when scoped); the
       underlying type `fixed` by an enum-base, or None */
    Enumeration declare_enumeration(Location at, Name name, bool scoped,
                                    FundamentalType fixed,
                                    FundamentalType promotion);
    /* [dcl.enum]/2: an enumerator of `of`, of `value` and of type
       `initial` before the closing brace, a member of the current scope */
    /* [namespace.udecl]/1: `target`'s name in the current scope, which
       lookup finds as `target` */
    Declaration declare_using(Location at, Declaration target);
    /* [namespace.alias]/1: `name` a synonym for the namespace `target` */
    Declaration declare_using(Location at, Declaration target, Name name);
    Declaration declare_unresolved_using(Location at, Name name);
    /* [basic.link]/6: `target`, a member of the innermost enclosing
       namespace, named by a block-scope declaration in the current scope */
    Declaration declare_in_block(Location at, Declaration target);
    /* [dcl.array]/8: a block-scope extern declaration of an array: its bound
       is what that scope's own declarations specify */
    struct BlockArray {
        Scope scope;
        Variable variable;
        bool bounded = false;
    };
    HACK_SHARED(block_arrays, HackList<BlockArray>);
    /* whether the declaration of the array `variable` that is in scope here
       has no bound, though another one's has */
    bool declared_unbounded(Variable variable) const;
    /* what a record of a constant of `type` keeps, and the value it stands
       for (storage/wide-constants.h) */
    uint64_t kept_constant(Type type, ConstantValue value)
    {
        return storage.kept(type.stored(), value);
    }
    ConstantValue constant_of(Type type, uint64_t kept) const
    {
        return storage.constant_of(type.stored(), kept);
    }
    /* [temp.arg.nontype]: the template-argument `value` of `type`, and a
       Value argument's value */
    TemplateArgument value_argument(Type type, ConstantValue value)
    {
        return TemplateArgument::of_kept(type, kept_constant(type, value));
    }
    ConstantValue value_of(const TemplateArgument &argument) const
    {
        return storage.constant_of(argument.type, argument.kept());
    }
    Enumerator declare_enumerator(Location at, Name name, Enumeration of,
                                  FundamentalType initial, ConstantValue value);
    /* ... of a template's definition: what gave it its value, and whether
       that depends on the template's arguments (its enumeration's
       underlying type, not `fixed`, does then too: [temp.dep.type]/9.2) */
    void pattern_enumerator(Enumerator declared,
                            Optional<Expression> initializer, bool dependent,
                            bool fixed);
    /* [dcl.enum]/5: a fixed underlying type that depends */
    void depend_on_base(Enumeration of, Type base, Location where);
    /* [dcl.enum]/3: `of` is declared again with the underlying type `base` */
    void redeclared_with_base(Enumeration of,
                              const Enumeration::RedeclaredBase &base);
    /* [dcl.enum]/5: the enumeration is complete at its closing brace, of
       what `completed` says */
    void define_enumeration(Enumeration defined,
                            const EnumerationCompletion &completed);
    /* [class.mem]: a non-static data member of the current class */
    Property declare_property(Location at, Name name, Type type,
                              Optional<Name> get, Optional<Name> put);
    DataMember declare_data_member(Location at, Name name, Type type,
                                   bool mutable_);
    /* [class.bit]/1: the data member is a bit-field of `declared` bits */
    void make_bit_field(DataMember member, uint32_t declared);
    /* /2: an unnamed bit-field of `of`, declared after the members it has;
       `like` also says which members of a template's pattern came first */
    void declare_unnamed_bit_field(Class of, const UnnamedBitField &field);
    /* [class.bit]/1: "Allocation of bit-fields within a class object is
       implementation-defined": the Itanium ABI's here, not Microsoft's
       (Windows x64, whose long is 32 bits wide, is not laid out yet) */
    bool lays_out_bit_fields() const;
    /* [dcl.typedef]/1: a typedef-name for `type`, a member of the current
       scope (an alias template's pattern: its parameters') */
    Declaration declare_type_alias(Location at, Name name, Type type);
    /* [temp.res]/8: a class template's value-dependent static_assert */
    void keep_static_assert(Location at, MemberAssertion assertion);
    /* [temp.friend]: a class template's friend declaration its arguments
       decide, with the explicit arguments of its template-id */
    void keep_friend(Location at, DependentFriend friend_,
                     CheckedSpan<const TemplateArgument> arguments);
    /* ... the function such a declaration says, a member of no scope */
    Function friend_pattern(Scope target, Location at, Name name, Type returns,
                            FunctionParameters parameters,
                            ConstexprKind constexpr_kind);
    /* [namespace.udecl]: a class template's using-declarator */
    Declaration declare_base_using(Location at, Name name, BaseUsing using_);
    /* [dcl.init.aggr]/1.1: `c` has a using-declarator of constructors;
       `with_default`: a default constructor and none of its own */
    void inherits_constructors(Class c, bool with_default)
    {
        get_record(c).inherits_constructors = true;
        get_record(c).inherits_default_constructor = with_default;
    }
    /* [namespace.udecl]/14: `introduction`, a using-declaration's in this
       class, is hidden by a member of the class */
    void hide_using(Declaration introduction);
    /* [dcl.typedef]/9: an unnamed class's or enumeration's name for
       linkage */
    void name_for_linkage(Declaration unnamed, Name name);
    /* [impl.clang]: `name` is declared with the decl-specifier-seq
       `declared`: an unnamed class or enumeration is named after the first
       one in Microsoft's names, none: after no declarator */
    void declarator_names(Type declared, Name name);
    Optional<Name> named_after(Declaration unnamed) const;
    /* the path of the unit's main file as it was given, once its code is
       generated */
    Optional<const char *> main_path;
    /* [class.derived]/2: `base` is the next direct base class of
       `derived`, of `access` ([class.access.base]/1) */
    void add_base(Class derived, Class base, MemberAccess access,
                  Location where, bool virtual_ = false);
    /* [class.derived]: the direct base classes of `derived` are all added
       (its members come next): its virtual base classes ([class.mi]/4)
       and its primary base ([abi:class-types]) are known */
    void bases_complete(Class derived);
    /* [impl.sema]: a member of `c` was refused: it gets no layout */
    void member_refused(Class c);
    /* ... and whether one was: `c` has no layout */
    bool member_was_refused(Class c);
    /* [impl.sema] the names lost in `members`, an anonymous union's,
       refused in the current scope too */
    void names_lost_in(Scope members);
    /* ... and one of its member-declarations failed, whatever it was */
    void member_failed(Class c);
    /* [class.mem]/7: the class is complete at the closing }, where it is
       laid out ([abi:class-types]) and its virtual functions have their
       slots.  What the language says of it then is ClassCompletion's
       (rules/class/class-completion.h) */
    void define_class(Class defined);
    /* [class.copy.assign]/2: implicit assignment operators of `defined`,
       declared since, are virtual: its slots and whether it is abstract are
       found again */
    void virtual_assignments_declared(Class defined);
    /* [class.access]/2, [class.access.base]/2: the default access is that
       of the class-key its definition has, not an earlier declaration */
    void defined_with_key(Class defined, ClassKey key);
    /* [basic.types]/4, [basic.align]/1: the size and alignment of an
       object of `type` (a reference's: the pointer that holds it); none
       for an incomplete type, a function type, and one the model does
       not lay out */
    Optional<ObjectLayout> layout(Type type) const;
    /* ... of a data member: a flexible array member, of unknown bound,
       takes no bytes at its element's alignment
       ([ext:gnu_zero_length_array]) */
    Optional<ObjectLayout> member_object_layout(Type type) const;
    /* ... the bytes of an object of class type `type` that `initializer`, a
       braced one, gives a flexible array member elements: up to the last
       of them, when past its size; else none */
    Optional<uint64_t> flexible_extent(Type type, Expression initializer) const;
    /* [impl.clang] Microsoft's inheritance model of a class without virtual
       bases: multiple where an adjustment of `this` may be needed */
    static bool multiple_inheritance_model(Class c);
    Optional<ObjectLayout>
    microsoft_member_pointer_layout(MemberPointerType member) const;
    Optional<ObjectLayout> vector_layout(VectorType vector) const;
    /* [ext:gnu_attributes] aligned: `natural`, or the least alignment a
       typedef-name of `type` has: what a pointer whose declared type is not
       known may point to */
    /* [ext:gnu_attributes] a parameter's object as its typedef-name asks
       (Parameter::alias_alignment) */
    void align_parameter(Variable declared, Type type, uint32_t alias);
    uint32_t weakest_alignment(Type type, uint32_t natural) const;
    /* whether a typedef-name of another alignment names `type` or an array
       of it (an expression of the type may carry it) */
    bool has_realigned(Type type) const;
    /* [ext:gnu_attributes] how an expression may carry a typedef-name of
       another alignment on: as a function's result, through a pointer or a
       reference, or as what a cast names ([impl.clang]: its types keep the
       typedef-name) */
    enum class Carried : uint8_t { Result, Pointee, Cast };
    void carry_alignment(Type type, Carried by);
    bool carries_alignment(Type type, Carried by) const;
    /* whether a pointer of type `type` may be one to such a typedef-name's
       objects without its declaration saying so */
    bool pointer_carries_alignment(Type type) const;
    /* ... `type` came from a decltype or typeof, which may be one */
    void carry_pointer(Type type);
    /* how often a typedef-name of another alignment has been named */
    uint32_t aligned_names = 0;
    /* [impl.clang] -flax-vector-conversions=: a value of the vector type
       `from` initializes the other vector type `to`, its bytes: of as many
       bytes, and not both extended */
    bool vector_bits_convert(Type from, Type to) const;
    /* [class.access]: a non-static data member of `c` has `access` */
    void data_member_accessed(Class c, MemberAccess access);
    /* [class.access]/1: `member` has `access`, given by an
       access-specifier when `written` */
    void member_accessed(Declaration member, MemberAccess access, bool written);
    /* [basic.scope.declarative]/4: the declarations of this name in the
       current scope alone, none of an enclosing one: what a new
       declaration redeclares or overloads */
    LookupResult declarations_here(Name name) const
    {
        return LookupResult(current.introduction(name));
    }
    /* [namespace.qual]/2: "the set of all declarations of m in X", the
       declarations of this name in `region` alone */
    /* the one declaration `d` as a lookup's result (a base class found by
       its injected-class-name, [class.pre]/2) */
    LookupResult lookup_of(Declaration d) const
    {
        /* (the bound ends the walk at any other of the name) */
        return {d, d.index()};
    }
    LookupResult lookup_in(Scope region, Name name) const
    {
        LookupResult found(region.introduction(name));
        if (storage.watch) [[unlikely]] {
            uses(found);
            searches(region, name);
        }
        return found;
    }
    /* ... for a declaration, of what it may declare again: another entity of
       the name changes nothing about it, so it is no search (prefix-fact.h) */
    LookupResult declared_in(Scope region, Name name) const
    {
        LookupResult found(region.introduction(name));
        if (storage.watch) [[unlikely]]
            uses(found);
        return found;
    }
    /* [basic.scope.namespace]/4: the global namespace's region */
    Scope global_scope() const
    {
        return global;
    }
    /* [basic.scope.declarative]: the declarative region analysis is in */
    Scope scope() const
    {
        return current;
    }
    /* [impl.sema] a declaration whose analysis was refused declares
       nothing: the names it would have declared in the current scope are
       kept, so that a lookup that finds nothing of one is refused too, and
       not reported as ill-formed (an undeclared name); [impl.clang] an
       ill-formed alias-declaration's name is undeclared, and an ill-formed
       function template no candidate of a call */
    struct Lost {
        Failure why = Failure::Unsupported;
        bool of_template = false;
        /* not lost: the names an analysed declaration may declare again */
        bool redeclares = false;
    };
    void names_refused(SyntaxElement e)
    {
        names_refused(e, {});
    }
    void names_refused(SyntaxElement e, Lost lost);
    /* `name`, which no lookup finds, is of an ill-formed template */
    bool is_ill_formed_template(Name name) const;
    /* ... and a class whose definition was, never complete */
    void definition_refused(Class c);
    /* a member of `of`, a specialization, that could not be made: its name
       refused in the class */
    void member_name_refused(Class of, Name name)
    {
        refused_names.append({.scope = of.scope().index(),
                              .name = name,
                              .origin = last_refusal()});
    }
    /* the name of `declarator`, of a declaration that failed where no
       declaration-statement records it (a condition's, a for-range's) */
    void declarator_refused(SyntaxElement declarator)
    {
        name_refused(declarator);
    }
    /* [impl.clang]: the parameter declared at `where` has an ill-formed type,
       reported: int for its function, no more errors for its name's uses */
    void parameter_refused(Location where)
    {
        refused_parameters.append(where);
    }
    bool is_refused_parameter(Declaration named) const;
    /* [impl.clang]: the default argument of the member's parameter declared
       at `where` is ill-formed, reported: no constant expression names the
       parameter */
    void parameter_default_refused(Location where)
    {
        refused_defaults.append(where);
    }
    bool has_refused_default(Variable parameter) const;
    /* InitializationRules::check_omitted_elements: an array's omitted
       elements were refused, how many times */
    void omitted_elements_refused()
    {
        omissions++;
    }
    uint32_t refused_omissions() const
    {
        return omissions;
    }
    /* `name` was so refused in `region` (or, of a class template
       specialization's scope, in its pattern's) */
    Optional<uint32_t> refused(Scope region, Name name) const;

    /* ---- where analysis is ---- */

    /* [dcl.link]/4: the language linkage of the declarations analysed
       now, and whether one is directly contained in a
       linkage-specification without braces (/8: as if extern) */
    bool c_linkage() const
    {
        return c_language;
    }
    /* ... in a linkage-specification that says "C++" */
    bool cxx_linkage_written() const
    {
        return cxx_language;
    }
    bool linkage_directly() const
    {
        return linkage_direct;
    }

    /* [module.unit]: the part of the translation unit analysed now, and the
       module it is of (none: no module unit) */
    void enter_module(ModuleUnitPart part, Name module);
    /* [module.import]: the translation unit's text has other module units'
       in it, whose declarations are apart */
    void follow_module_units();
    bool several_module_units() const
    {
        return storage.module_units.several;
    }
    void enter_module_unit(ModuleUnitNumber unit);
    ModuleUnits &common_declarations()
    {
        return storage.module_units;
    }
    void repeated_declares(uint32_t entry, DeclarationIndex first)
    {
        storage.module_units.repeated_declares(entry, first,
                                               next_declaration());
    }
    /* the text from here on: of the unit analysed, attached or not */
    void enter_module_text(TokenIndex first)
    {
        storage.module_units.enter_text(
            first.index(), storage.module_units.current(), attached);
    }
    /* the unit analysed imports `unit` */
    void import_module_unit(ModuleUnitNumber unit, bool exported)
    {
        storage.module_units.import(storage.module_units.current(), unit,
                                    exported);
    }
    const ModuleUnits &module_units() const
    {
        return storage.module_units;
    }
    /* what was declared from `from` to `to` in namespaces the unit analysed
       declares as well; so do the global module's declarations of `name` in
       the current scope */
    void share_with_unit(DeclarationIndex from, DeclarationIndex to);
    void share_name(Name name);
    /* ... of the name in `region` that a friend declaration is about to
       declare: also what another unit of the module declared */
    void share_with_friend(Scope region, Name name);
    /* its definition is in the object of another module unit, unless one is
       made wherever it is used */
    bool is_other_units(Declaration entity) const;
    bool sees_directive(UsingDirectiveIndex directive) const;
    /* the unit analysed sees a declaration of a namespace */
    bool sees(Declaration declared) const
    {
        return !storage.module_units.filters ||
               storage.seen_from(storage.module_units.current(),
                                 declared.index());
    }
    /* ... or another unit of the instantiation context does
       ([module.context]) */
    bool sees_from_context(Declaration declared) const;
    /* [module.import]/7: ... or it needs one that is not found: nothing after
       it is analysed */
    void lose_module()
    {
        module_lost = true;
    }
    bool lost_module() const
    {
        return module_lost;
    }
    ModuleUnitPart module_part() const
    {
        return unit_part;
    }
    /* [basic.link]/3.2: a "non-template variable of non-volatile
       const-qualified type" has internal linkage unless exported; in a module
       interface unit or a partition none has it, exported or not
       ([impl.clang]) */
    bool const_is_internal() const
    {
        return unit_part != ModuleUnitPart::Interface &&
               unit_part != ModuleUnitPart::Partition;
    }
    Optional<Name> module_name() const
    {
        return named_module;
    }
    /* [impl.clang]: the unit is an interface unit or a partition, which has
       an initializer of its own */
    bool has_module_initializer() const
    {
        return named_module && module_initializer;
    }
    /* [module.unit]/7: a declaration made now is attached to the named
       module */
    bool attaches_to_module() const
    {
        return attached;
    }
    /* [module.interface]/1: ... and exported, when a namespace's member */
    bool exports() const
    {
        return exporting;
    }
    /* /5: an exported using-declaration of what the scope has already, which
       makes no declaration: `known` is exported here */
    void export_again(Declaration known);
    /* what is declared in `region` is so by an export-declaration there, not
       by one around a namespace-definition */
    bool exports_directly(Scope region) const
    {
        return exporting && exported_in == region;
    }

    /* [dcl.fct.def.general]: the function whose body is being analysed */
    Optional<Type> enclosing_return_type() const
    {
        return return_type;
    }
    /* ... the function itself, when the body is a declared one's */
    /* the translation-unit's syntax */
    SyntaxRef translation_unit;
    /* [basic.link]/1: the declaration of the translation unit's sequence
       that is being analysed, none before the first and after the last.
       The syntax of those before it is not read again (SyntaxRelease,
       parse.h), but what keeps_syntax was told of */
    SyntaxElement analysed_declaration;
    Optional<SyntaxRelease &> syntax_release;
    /* the analysis is past analysed_declaration */
    void declaration_analysed();
    /* the syntax under `written` is read after its declaration was
       analysed, as an instantiation reads what its template kept as
       written: what to read then, `written` or a copy of it that stays.
       `declaration`: a function-definition, a declaration or a
       lambda-expression, read but for its body */
    SyntaxElement kept_syntax(SyntaxElement written, bool declaration = false);
    /* the declarations whose syntax written_signature reads after they
       were analysed, a template's or a defaulted function's: each by where
       it is declared; an element that is none for what was asked about and
       has no such syntax */
    struct KeptDeclaration {
        SyntaxElement written;
        /* the declaration that was made next, and whether a body follows */
        DeclarationIndex next;
        bool definition = false;
        /* its place's last entry of redeclarations, plus one; 0: none */
        uint32_t later = 0;
    };
    HACK_SHARED(kept_declarations, unordered_map<uint32_t, KeptDeclaration>);
    /* [class.access]/4: a dependent name `type` that a member alias
       template's type has, or the decltype that is a member typedef-name's:
       the access of what it names is that of the class of `alias`, in
       whatever context it is substituted */
    void named_in_alias(Type type, Declaration alias)
    {
        alias_namings.insert_or_assign(type.stored(), alias.index());
    }
    Optional<Declaration> alias_naming(Type type) const
    {
        auto known = alias_namings.find(type.stored());
        if (known == alias_namings.end())
            return none_value;
        return declaration(known->second);
    }
    HACK_SHARED(alias_namings, unordered_map<StoredType, DeclarationIndex>);
    /* [class.mem]: the member-declaration being analysed, if one */
    SyntaxElement declaring_member;
    Optional<SyntaxElement> kept_declaration(Location where) const;
    void keep_declaration(Location where, SyntaxElement written,
                          bool definition = false);
    /* [impl.clang] a function template declared again: a specialization
       is spelled from the declaration its name found, the last there was
       then; each later one is kept in a chain from its place's first, the
       last made first */
    struct Redeclaration {
        KeptDeclaration kept;
        uint32_t earlier = 0;
        /* the class it declares a member of: an explicit specialization's
           member shares its place with the class template's */
        Optional<Class> member_of;
    };
    HACK_SHARED(redeclarations, HackList<Redeclaration>);
    void keep_redeclaration(Function declared, SyntaxElement written,
                            bool definition);
    /* ... a specialization made while a template's body is instantiated
       was named by that body: where the body was defined, for those of
       templates declared again */
    HACK_SHARED(named_before, unordered_map<DeclarationIndex, DeclarationIndex>);
    void specialization_made(Function made);
    /* [temp.inst]: the template's function whose body is being
       instantiated, the innermost */
    Optional<Function> body_instantiated;
    /* ... the declaration `function` is spelled from, if one was kept */
    Optional<SyntaxElement> kept_declaration_of(Function function) const;
    /* [dcl.fct.def.general]: the functions whose bodies are being
       analysed from their syntax, the innermost last, each with its
       function-body */
    struct OpenDefinition {
        Function function;
        SyntaxElement body;
    };
    OwnedArray<OpenDefinition> open_definitions;
    /* [temp.res]/8: the function templates defined whose body no
       specialization has needed yet (-fno-check-uninstantiated-templates),
       by the function's index: its function-body, kept, and where it is
       analysed from */
    struct WaitingBody {
        Function function;
        SyntaxElement body;
        Type return_type;
        FunctionParameters parameters;
        Scope around;
        Location at;
        /* the declarations made from here on were not there for it */
        DeclarationIndex next;
        /* no template's: an imported unit's function, whose own compile
           reported its errors; asked for by a use */
        bool imported = false, asked = false;
        bool foreign = false; /* HACK: another part has it */
        uint32_t hack_state = 0; /* 1: being analysed, 2: analysed */
    };
    HACK_SHARED(waiting_bodies, unordered_map<uint32_t, WaitingBody>);
    /* HACK: the unit in parts: this one, how many, tokens in a chunk */
    int part = 0, parts = 0, chunk = 20000;
    OwnedArray<DeclarationIndex> hack_forced;
    void hack_reserve() { storage.compound_types.hack_reserve(); big_integers.hack_reserve(); hack_constants[0].hack_reserve(); for (size_t i = 1; i < hack_most; i++) hack_constants[i].hack_share(hack_constants[0]); }
    bool ours(uint32_t token) const { return static_cast<int>(token / static_cast<uint32_t>(chunk) % static_cast<uint32_t>(parts)) == part; }
    /* what is analysed now, several files may go on from
       (Analysis::leading_declarations) */
    bool leading = false;
    /* ... and has the units that the translation unit is going to import
       (Analysis::units_ahead) */
    bool units_ahead = false;
    /* `function`, of an imported unit, has its body's analysis to come:
       what uses it asks for that (TemplateRules::define_later) */
    bool body_waits(Function function) const;
    bool hack_c_language() const { return c_language; }
    /* what was used before its definition, once there are several units: the
       use asks for the body when that comes */
    HACK_SHARED(used_undefined_yet, IndexSet<DeclarationIndex>);
    /* [temp.res]/9: "When looking for the declaration of a name used in a
       template definition, the usual lookup rules are used for non-
       dependent names": as they were at the definition.  The body that
       waited and is being analysed: the namespaces are as they were before
       `next`; and of each that was, by its function's index, the same for
       the dependent names it wrote, looked up from its scopes when it is
       instantiated */
    struct WaitedBody {
        DeclarationIndex next;
        uint32_t token = UINT32_MAX; /* where it is written */
    };
    Optional<WaitedBody> waiting_body;
    HACK_SHARED(waited_bodies, unordered_map<uint32_t, DeclarationIndex>);
    /* types substituted lately (Substitution::type), each in the place its
       key's hash gives, the last one there */
    class SubstitutedTypes
    {
      public:
        struct Key {
            uint64_t generation = 0;
            uint32_t findings = 0;
            Optional<uint32_t> element;
            uint32_t how = 0;
            StoredType pattern;
            friend bool operator==(const Key &, const Key &) = default;
        };
        uint64_t next_generation()
        {
            return ++generations;
        }
        /* a class is completed or a friend declared ([temp.inst]/3): an
           expression in a type may be valid now, or find another function */
        void found_otherwise()
        {
            findings++;
        }
        uint32_t current_findings() const
        {
            return findings;
        }
        Optional<StoredType> find(const Key &key) const
        {
            const Entry &entry = entries[place(key)];
            if (!(entry.key == key))
                return none_value;
            return entry.made;
        }
        void keep(const Key &key, StoredType made)
        {
            entries[place(key)] = {.key = key, .made = made};
        }

      private:
        struct Entry {
            Key key;
            StoredType made;
        };
        static constexpr uint32_t count = 1024;
        static uint32_t place(const Key &key)
        {
            return static_cast<uint32_t>(
                (key.generation * 61 + key.pattern.hashed()) % count);
        }
        uint64_t generations = 0;
        uint32_t findings = 0;
        std::array<Entry, count> entries{};
    };
    SubstitutedTypes substituted_types;
    /* OPTIMIZATION: [temp.deduct]/5: a call's deduction that gave a
       specialization, by what was deduced: the default arguments,
       constraints and substitution behind it gave the same before
       (TemplateRules::called_specialization).  A failure is not kept: a class
       completed since may make it valid */
    struct DeducedCall {
        DeclarationIndex of;
        SpecializationIndex arguments;
        /* which template parameters have those, and which were specified */
        uint32_t found = 0;
        uint32_t specified = 0;
        friend constexpr bool operator==(DeducedCall, DeducedCall) = default;
        constexpr uint64_t hashed() const
        {
            return common::hash_combine(
                common::pair_key(of.hashed(), arguments.hashed()),
                common::pair_key(found, specified));
        }
    };
    HACK_SHARED(deduced_calls, unordered_map<DeducedCall, DeclarationIndex>);
    /* the limit of a lookup in a namespace: `before` (the point a dependent
       name was written at, none: here) as its template's definition had
       it */
    Optional<DeclarationIndex>
    namespace_limit(Optional<DeclarationIndex> before) const;
    /* the point a dependent name written here and looked up from `scope` is
       looked up at when it is instantiated; from a namespace (a qualified
       name's), which does not tell the body it is in, what follows the
       definition */
    DeclarationIndex written_at(Scope scope) const;
    Optional<Location> open_definition(Function f) const;
    Optional<Function> enclosing_function() const
    {
        return function_;
    }
    /* [temp.alias]/2: a template-id of an alias template with a dependent
       argument named a type that depends on none (what the symbol of a
       template declared with it encodes, [impl.clang]) */
    bool alias_folded = false;
    /* [impl.clang]: how often a decl-specifier-seq without a type, and a
       type-name that names nothing, was reported: a declaration whose
       specifiers did is analysed as of int */
    struct UnnamedTypes {
        uint32_t missing = 0;
        uint32_t unknown = 0;
    } unnamed_types;
    /* ... such a template-id is the type AliasNamed: a parameter's
       declaration is read again for its symbol */
    bool keeps_aliases = false;
    /* the values among the arguments of the concept-ids being analysed, as
       written; those from `first` on are `id`'s
       (Storage::written_values) */
    struct WrittenValue {
        uint32_t position = 0;
        ExpressionIndex value;
    };
    OwnedArray<WrittenValue> written_values;
    Expression keep_written_values(Expression id, uint32_t first);
    /* ... `made`, a copy of `id`, has its */
    Expression copy_written_values(Expression made, Expression id);
    Optional<Expression> written_value(Expression id, uint32_t position) const;
    Optional<Expression> written_value(SpecializationIndex id,
                                       uint32_t position) const;
    /* ... of the parameters declared `where`, in that order */
    struct WrittenParameter {
        Location where;
        StoredType type;
    };
    OwnedArray<WrittenParameter> written_parameters;
    Type written_parameter(Location where);
    /* ... each type in one that an AliasNamed is or is part of: the type it
       is, and the simple-template-id a class is written as */
    struct WrittenByAlias {
        StoredType written;
        StoredType plain;
        Optional<SpecializationIndex> template_id;
    };
    OwnedArray<WrittenByAlias> types_by_alias;
    Optional<WrittenByAlias> written_by_alias(Type type) const;
    /* [expr.prim.lambda]: the lambda-expression whose function call operator
       is being analysed (the innermost: `outer` the one it is in) */
    struct LambdaBody {
        Class closure;
        /* its operator(), a generic lambda's pattern, once declared */
        Optional<Function> call;
        Optional<LambdaBody &> outer;
        /* the function the outermost one is in (none: an initializer) */
        Optional<Function> enclosing;
        Location introducer;
        /* [expr.prim.lambda.capture]/1: its capture-default */
        CaptureDefault capture_default = CaptureDefault::None;
        /* the lambda-expression is a template's: each instantiation
           converts what its captures are initialized with */
        bool in_template = false;
        /* declared constexpr: its operator() is so whatever its body */
        bool constexpr_ = false;
        /* its lambda-declarator has mutable */
        bool mutable_ = false;
        /* the noexcept-specifier of a lambda-declarator without parameters is
           being analysed: [impl.clang] what it captures by copy is const in
           decltype((x)) alone (parenthesized_decltype), any other operand
           names the variable */
        bool in_specifiers = false;
        /* [expr.prim.lambda.capture]/7.3: the depth of the parameters of
           the outermost generic lambda it is, or is in (none: of none) */
        Optional<uint32_t> generic_depth;
        /* ... of its own */
        Optional<uint32_t> own_depth;
        /* the class of the default member initializer the outermost one is
           in, once that is analysed */
        Optional<Class> initializer_class;
        /* where its names of constants begin in `constant_names` */
        uint32_t constants = 0;
    };
    Optional<LambdaBody &> lambda_body;
    /* ... when the function being analysed is its operator() (not one
       instantiated within) */
    Optional<LambdaBody &> active_lambda() const
    {
        if (!lambda_body || !function_ || !lambda_body->call ||
            !(Declaration(*function_) == Declaration(*lambda_body->call)))
            return none_value;
        return lambda_body;
    }
    /* [expr.prim.id.unqual]/2: the lambda-expression whose lambda-declarator
       is being analysed, past its parameters: its captures are named there as
       in the body */
    Optional<LambdaBody &> lambda_declarator;
    bool parenthesized_decltype = false;
    /* [temp.variadic]/5: the closure type of the innermost lambda-expression
       being analysed, past its captures */
    Optional<Class> lambda_closure;
    /* ... if the current scope is in it */
    Optional<Class> lambda_around() const
    {
        if (!lambda_closure || !lambda_closure->members().encloses(scope()))
            return none_value;
        return lambda_closure;
    }
    /* what follows the parameters in a member function's declarator (static
       or not) is being analysed */
    bool in_member_declarator = false;
    /* [dcl.fct.default]/5: the parameter whose default argument is being
       analysed at the end of its class */
    struct DefaultArgumentOf {
        Function function;
        uint32_t parameter = 0;
    };
    Optional<DefaultArgumentOf> argument_of;
    /* [temp.variadic]/7: whether a pack was named in the declaration or
       statement analysed now (what asks for the walk; PackNames) */
    bool pack_named = false;
    /* [temp.variadic]/7: a pack named in a lambda-expression and not expanded
       was an error; ... and that expression, ill-formed, names no other: it
       is no pattern of an expansion either */
    bool unexpanded_in_lambda = false;
    bool lambda_without_packs = false;
    /* [basic.def.odr]/4: the names in lambda bodies of enclosing variables
       usable in constant expressions: whether each is an odr-use, which
       captures the variable, is known at the end of its body */
    struct ConstantName {
        Expression name;
        /* the lvalue-to-rvalue conversion is applied to it, or to a member
           of it */
        bool value_read = false;
        /* [expr.prim.lambda.capture]/7.3: its full-expression is
           instantiation-dependent */
        bool dependent = false;
    };
    OwnedArray<ConstantName> constant_names;
    /* [expr.prim.lambda.capture]/7.3: what the generic lambda-expression of
       `closure`, a template's or in another generic lambda, names in a
       full-expression that depends on its parameters: each instantiation
       captures it if it can; ... or a call there, which does not depend on
       its own parameters and captures `this` if it chooses a non-static
       member */
    struct InstantiatedCapture {
        Class closure;
        Optional<Declaration> entity;
        Optional<Expression> call;
        Location at;
    };
    HACK_SHARED(instantiated_captures, HackList<InstantiatedCapture, uint32_t>);
    /* [class.inhctor.init]/1: the constructor `made` that passes the arguments
       of a call of `inherited`, one with an ellipsis */
    struct EllipsisConstructor {
        Function inherited;
        Function made;
    };
    HACK_SHARED(ellipsis_constructors, HackList<EllipsisConstructor>);
    /* ... `value_read` of those from `first` on set by the expressions made
       since `from` */
    void find_dependent_names(ExpressionIndex from, uint32_t first);
    void find_value_reads(ExpressionIndex from, uint32_t first);
    void mark_value_read(Expression e, uint32_t first);
    /* the index the next expression will have */
    ExpressionIndex next_expression() const;
    /* [expr.prim.lambda.closure]/1: the closure type of a
       lambda-expression at `at`, a class of the current scope, written in
       `enclosing` */
    Class declare_closure(Location at, Optional<Function> enclosing);
    /* ... its operator() (a function, or a template) */
    void closure_call_operator(Closure closure, Declaration call);
    /* [impl.clang]: `invoker`, the static __invoke of a generic one, is
       named as the operator()'s specialization `call` is */
    void closure_invoker(Function invoker, Function call);
    void closure_written_captures(Closure closure, CaptureDefault by);
    void closure_written_constexpr(Closure closure);
    /* [temp.variadic]/5: a construct in the lambda-expression names `pack`,
       declared outside it, unexpanded */
    void closure_names_pack(Closure closure, const ClosurePack &pack);
    /* the `i`th pack a closure type names, of all */
    ClosurePack named_pack(uint32_t i) const;
    uint32_t closure_pack_count() const
    {
        return storage.closure_packs.size();
    }
    /* ... of the pattern's lambda-expression `pattern`, instantiated */
    void closure_pattern(Closure closure, Closure pattern,
                         Optional<uint32_t> element);
    /* ... with these arguments of a template around it, before those of
       the levels it has */
    void closure_pattern_levels(Closure closure, uint32_t left);
    void closure_level(Closure closure, uint16_t depth,
                       SpecializationIndex arguments);
    /* [expr.prim.lambda.capture]/10: its next capture */
    void add_capture(Closure closure, const Capture &capture);
    /* [expr.prim.lambda.capture]/17: the pack capture `at` is of every
       element */
    void capture_expands(CaptureIndex at);
    /* [abi:closure-types]: the closure types made since `first`, in no
       function, are written in the initializer of `entity`, or in the
       default argument of its parameter `parameter` places from the last */
    ClosureIndex next_closure() const;
    Optional<ClosureIndex> last_closure_in(Class c) const;
    void closures_written_in(ClosureIndex first, Declaration entity,
                             uint32_t parameter, bool unit_local = false);
    /* [impl.clang]: those from `first` on, of the type that is a member
       template's default argument, have their patterns' names */
    void closures_as_their_patterns(ClosureIndex first);
    void closures_before(ClosureIndex first, Closure outer);
    /* [abi:closure-types]: the function a closure type made here is in: none
       in a default argument, which names it afterwards */
    Optional<Function> closure_function() const;
    /* the closure type of `instance`'s own that is made from `pattern` */
    Optional<Class> closure_in(Class instance, Closure pattern) const;
    Optional<Expression> closure_argument(Expression pattern,
                                          Function of) const;
    void keep_closure_argument(Expression pattern, Function of,
                               Expression value);
    /* [abi:closure-types]: whether its name is by its place and signature
       (else it is unique to the translation unit) */
    static bool closure_numbered(Closure closure);
    /* [impl.clang]: the generic lambda's call operator that a call at `at`
       instantiates at once is named there, before the function the call is
       in */
    struct NamedEarly {
        DeclarationIndex closure;
        Location at;
    };
    HACK_SHARED(named_early, HackTable<Index<struct NamedEarlyTag>, NamedEarly>);
    /* (watched: how many of them are of the files read before the unit) */
    uint32_t leading_early = 0;
    /* [expr.prim.id.unqual]/2: `e`, a name, is the expression `as` */
    void name_captured(Expression e, Expression as);
    /* the results of the calls directly in the decltype operands being
       analysed, whose checks each DecltypeOperand makes at its end */
    OwnedArray<CallResult> decltype_calls;
    /* [temp.res]/5: in an implicit typename context (a named cast's or
       new's type-id, an alias's, a trailing return type) */
    bool typename_implied = false;
    /* OperandState::initializer_class */
    Optional<Class> enclosing_initializer_class() const
    {
        return within.initializer_class;
    }
    /* [expr.prim.this]/2: between a declarator's cv-qualifier-seq and its
       end, the type `*this` has there */
    Optional<Type> declarator_object() const
    {
        return object;
    }
    /* [class.mem]/10: `member`'s default member initializer */
    void default_member_initializer(DataMember member, Expression initializer);
    /* ... one written, analysed once the outermost class is complete */
    void await_member_initializer(DataMember member);
    /* [impl.clang] -Wthread-safety: the attributes it reads, and the locks
       those looked up name */
    bool checks_thread_safety() const
    {
        return reads_lock_attributes() && enables("thread-safety-analysis");
    }
    LockAttributes keep_lock_attribute(const LockAttribute &made);
    CheckedSpan<const LockAttribute> lock_attributes_of(Declaration d) const;
    CheckedSpan<const LockAttribute::Named>
    locks_named(const LockAttribute &a) const;
    /* the i-th of `of`'s is `a`, which names `found` */
    void set_locks_named(Declaration of, uint32_t i, LockAttribute a,
                         const ScratchFrame<LockAttribute::Named> &found);
    /* [expr.const]/13: an immediate invocation without a value in a default
       member initializer, or the name of an immediate function there:
       ill-formed where the initializer is used outside an immediate
       function */
    struct PendingInvocation {
        ExpressionIndex call;
        /* (none until the initializer is `member`'s) */
        Optional<DeclarationIndex> member;
        bool reported = false;
        /* [dcl.fct.default]: ... or in this default argument: ill-formed
           where a call uses that */
        Optional<ExpressionIndex> argument;
    };
    OwnedArray<PendingInvocation> pending_invocations;
    /* [expr.const]/13: a call of a constexpr specialization, or its address
       taken, in `enclosing` before its definition is made, which may make it
       an immediate function */
    struct AwaitedImmediate {
        Expression use;
        Function called;
        Optional<Function> enclosing;
        bool checked = false;
    };
    HACK_SHARED(awaited_immediates, HackList<AwaitedImmediate>);
    /* [expr.prim.id]/3: names of immediate functions, their address taken,
       that no immediate invocation or constant expression around them has
       taken yet: until the end of the function's body; and [expr.const]/13:
       immediate invocations without a value, until the end of the statement
       or declaration */
    OwnedArray<AwaitedImmediate> addressed_immediates;
    /* those from `first` on are of the default argument `value` */
    void invocations_of_argument(uint32_t first, Expression value);
    /* whether some are of the initializer or argument being analysed; `name`
       is none of them, in a constant expression there */
    bool invocations_in_progress() const;
    void invocation_taken(Expression name);

    /* [impl.clang]: the names of the library's functions that are builtins
       (library-identity.cpp), made at the first question */
    struct LibraryNames {
        Name std_{0};
        Name move{0};
        Name move_if_noexcept{0};
        Name forward{0};
        Name forward_like{0};
        Name as_const{0};
        Name addressof_{0};
        Name addressof2{0};
        Name fundamental_type_info{0};
    };
    const LibraryNames &library_names()
    {
        if (!library_names_known) {
            library_names_known = true;
            library_names_made = {
                .std_ = name_of("std"),
                .move = name_of("move"),
                .move_if_noexcept = name_of("move_if_noexcept"),
                .forward = name_of("forward"),
                .forward_like = name_of("forward_like"),
                .as_const = name_of("as_const"),
                .addressof_ = name_of("addressof"),
                .addressof2 = name_of("__addressof"),
                .fundamental_type_info = name_of("__fundamental_type_info"),
            };
        }
        return library_names_made;
    }

    bool has_refused_names() const
    {
        return !refused_names.empty();
    }

  private:
    struct RefusedName {
        ScopeIndex scope;
        Name name;
        /* the refusal that lost it (Diagnostics::failure_record) */
        uint32_t origin;
        bool ill_formed_template = false;
    };
    OwnedArray<RefusedName> refused_names;
    OwnedArray<Location> refused_parameters;
    OwnedArray<Location> refused_defaults;
    uint32_t omissions = 0;
    bool name_refused(SyntaxElement d)
    {
        return name_refused(d, {});
    }
    bool name_refused(SyntaxElement d, Lost lost);
    void share_global(DeclarationIndex declared);
    /* the slots `new (context)` gives expression nodes, in turn */
    alignas(16) std::array<std::array<unsigned char, 16 + 64>, 8> node_slots{};
    uint32_t next_node_slot = 0;
    friend class FunctionScope;
    friend class OutsideFunction;
    friend class Specializations;
    friend class Function;
    friend class Declaration;
    friend class Class;
    friend class DataMember;
    friend struct BaseClass;
    friend class ClassLayout;
    friend class MemberInitializerScope;
    friend class BlockScope;
    friend class FunctionScope;
    friend class DeclaratorScope;
    friend class Template;
    friend class EnteredScope;
    friend class ConceptScope;
    friend class LinkageSpecified;
    friend class ExportedDeclarations;
    friend class ImportedUnit;
    friend class InstantiationUnit;
    friend class ReachableNames;
    Storage::DeclarationRecord &get_declaration(Declaration declaration)
    {
        check_element(declaration.stored_in(storage));
        return storage.declarations[declaration.index()];
    }
    Storage::FunctionRecord &get_record(Function function)
    {
        return storage
            .functions[get_declaration(function).detail.function_record()];
    }
    /* what few functions have, to change in place: made when the function
       has none (acquired again after anything that may make another) */
    Storage::RareFunctionRecord &rare_record(Function function)
    {
        Optional<RareFunctionIndex> &rare = get_record(function).rare;
        if (!rare)
            rare = storage.rare_functions.append({});
        return storage.rare_functions[*rare];
    }
    Storage::TemplateRecord &get_record(Template declared)
    {
        return storage
            .templates[get_declaration(declared).detail.template_record()];
    }
    Storage::ClassRecord &get_record(Class type)
    {
        return storage.classes[get_declaration(type).detail.class_record()];
    }
    Storage::VariableRecord &get_record(DataMember member)
    {
        return storage
            .variables[get_declaration(member).detail.variable_record()];
    }
    /* a new entity's record, a member of the current scope */
    /* what a new declaration's record says beyond its kind, name and place */
    /* (no default: a Declared is made with its detail) */
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
    struct Declared {
        DeclarationDetail detail;
        bool defined = false;
        bool internal = false;
    };
    DeclarationIndex declare(Name name, Location at, Declared declared);
    /* the namespaces around `in` are exported, where what is declared is */
    void export_around(Scope in);
    /* a declaration's record, a member of `in` that no lookup finds yet */
    DeclarationIndex create(Name name, Location at, Declared declared,
                            Scope in);
    /* ... made a member lookup finds: on its scope's member list and in
       its name's chain there */
    void publish(DeclarationIndex made);
    /* ... or kept from lookup on its scope's hidden list */
    void hide(DeclarationIndex made);
    void chain_name(ScopeIndex in, Name name, DeclarationIndex made);
    void tell_named(Scope in, Name name, DeclarationIndex made) const;
    bool names_type(DeclarationIndex introduction) const;
    bool hides_types(DeclarationIndex introduction) const;
    FunctionRecordIndex function_record(Type returns,
                                        FunctionParameters parameters,
                                        bool main,
                                        ConstexprKind constexpr_kind);
    /* a new declarative region, in the current scope (none: the global
       namespace's) */
    ScopeIndex region(Optional<DeclarationIndex> owner, ScopeKind kind);
    /* [basic.scope.param]: a function's parameter scope, entered; the
       parameters' names those of `names` when given (a specialization's,
       named as its template's definition names them) */
    void enter_function(Type returns, ParameterList parameters,
                        ParameterList names,
                        Optional<Function> function = none_value);
    /* [basic.scope.block]: a new block scope, entered */
    void enter_block();
    HACK_SHARED(storage, Storage);
    HACK_SHARED(explicit_instantiations, HackTable<Index<struct ExplicitTag>, DeclarationIndex>);
    bool visibility_asked = false;
    HACK_SHARED(constructed_classes, HackList<ConstructedClass>);
    /* ... those of default arguments, and each argument's run of them */
    struct ObjectRun {
        uint32_t first = 0;
        uint32_t count = 0;
    };
    HACK_SHARED(argument_objects, HackList<ConstructedClass>);
    HACK_SHARED(argument_object_runs, HackTable<Index<struct ObjectRunTag>, ObjectRun>);
    HACK_SHARED(objects_of_argument, unordered_map<ExpressionIndex, Index<struct ObjectRunTag>>);
    Scope current;
    /* [basic.scope.namespace]/4: the first region made */
    Scope global;
    Optional<Type> return_type;
    Optional<Function> function_;
    friend class SourceLocationRules;
    Optional<Type> object;
    Optional<Class> va_list_class;
    /* (in step with BuiltinTemplate) */
    HACK_SHARED(builtin_templates, std::array<Optional<Template>, builtin_template_count>);
    /* (in step with builtin_table) */
    HACK_SHARED(builtin_functions, std::array<Optional<Function>, builtin_table.size() + x86_builtin_count + frontend::wasm_builtins.size()>);
    HACK_SHARED(library_names_made, LibraryNames);
    bool library_names_known = false;
    /* (a custom-checked builtin's further signatures) */
    HACK_SHARED(builtin_overloads, HackList<Function>);
    /* [ext:gnu_attributes] aligned: the types of typedef-names of another
       alignment than their types' */
    struct RealignedType {
        StoredType type;
        uint32_t alignment = 0;
    };
    HACK_SHARED(realigned, HackList<RealignedType>);
    struct CarriedType {
        StoredType type;
        Carried by = Carried::Result;
    };
    HACK_SHARED(carried, HackList<CarriedType>);
    /* std, declared for std::__va_list or std::align_val_t alone: a
       namespace-definition of std reveals it */
    Optional<Namespace> implicit_std;
    Class declare_va_list_class(Location at, VaListForm form);
    /* (mutable: a cache of the order the lowering's symbols ask in) */
    HACK_SHARED(unit_numbers, unordered_map<DeclarationIndex, uint32_t>);
    HACK_SHARED(array_deallocations, unordered_map<DeclarationIndex, DestructorDeallocation>);
    HACK_SHARED(exception_copies, unordered_map<DeclarationIndex, Expression>);
    mutable uint32_t unit_numbered = 0;
    HACK_SHARED(declarator_named, unordered_map<DeclarationIndex, Name>);
    /* ... how many a function has */
    HACK_SHARED(numbered_in, unordered_map<DeclarationIndex, uint32_t>);
    HACK_SHARED(local_unit_numbers, BlockEntities<DeclarationIndex>);
    /* [class.local], [dcl.enum]: the classes and enumerations of blocks */
    HACK_SHARED(local_types, BlockEntities<BlockType>);
    /* [abi:vtable-components]: the polymorphic classes nested in one that is
       being defined, as they were defined: an overrider whose covariant
       return type is the enclosing class has a slot of its own when the base
       it converts to is not at offset 0, known once that class has a layout */
    HACK_SHARED(awaiting_enclosing_layout, HackList<DeclarationIndex>);
    /* ... of each, the class being defined whose layout it awaits (none: it
       has its slots), and those classes */
    HACK_SHARED(slots_await, unordered_map<DeclarationIndex, Optional<DeclarationIndex>>);
    HACK_SHARED(slots_awaited, IndexSet<DeclarationIndex>);
    Optional<DeclarationIndex> slots_awaiting(Class c);
    /* true: provisional, to be assigned again */
    bool assign_slots(Class c);
    /* ... and those derived from one, which start with its slots */
    void settle_vtable_slots(Class laid_out);
    /* [stmt.dcl]/3: the static and thread variables of blocks, in the order
       of their declarations */
    struct LocalStatic {
        DeclarationIndex variable;
        uint32_t block = 0;
    };
    HACK_SHARED(local_statics, BlockEntities<LocalStatic>);
    /* the function types with a parameter written apart (written_apart()): of
       a type written so, or only of a declared function's */
    enum class WrittenApart : uint8_t { Declared, Type };
    void parameters_written(ParameterList list, Type function,
                            WrittenApart where);
    HACK_SHARED(apart, unordered_map<CompoundTypeIndex, WrittenApart>);
    /* ... an instantiation's, the variables of its pattern they are from */
    HACK_SHARED(static_patterns, unordered_map<DeclarationIndex, DeclarationIndex>);
    /* the blocks of the function whose body is analysed: the number of the
       last one begun and that of the innermost (block_number()) */
    struct BlockNumbers {
        uint32_t last = 1;
        uint32_t current = 1;
    };
    BlockNumbers blocks;
    uint32_t binaries = 0;

  public:
    /* [temp.spec]/6: "The usual access checking rules do not apply to names
       in a declaration of an explicit instantiation or explicit
       specialization, with the exception of names appearing in a function
       body, default argument, base-clause, member-specification,
       enumerator-list" */
    bool access_exempt = false;

  private:
    bool c_language = false;
    bool cxx_language = false;
    bool linkage_direct = false;
    bool module_initializer = false;
    bool attached = false;
    bool exporting = false;
    /* the region the export-declaration is in */
    Optional<Scope> exported_in;
    ModuleUnitPart unit_part = ModuleUnitPart::Global;
    Optional<Name> named_module;
    bool module_lost = false;
    /* [module.context]/1: the units the instantiations under way are from
       and are asked for in */
    OwnedArray<ModuleUnitNumber> instantiation_units;
};

/* [dcl.link]/2: while it lives, the declarations analysed have the
   language linkage a linkage-specification gives */
class LinkageSpecified
{
  public:
    LinkageSpecified(Context &context, bool c, bool direct,
                     bool written = false)
        : language(context.c_language, c),
          cxx(context.cxx_language, written && !c),
          direct(context.linkage_direct, direct),
          attached(context.attached, false)
    {
    }

  private:
    Restore<bool> language, cxx, direct;
    /* [module.unit]/7.2: what "appears within a linkage-specification"
       is "attached to the global module" */
    Restore<bool> attached;
};

/* [module.interface]/1: while it lives, the declarations analysed are an
   export-declaration's */
class ExportedDeclarations
{
  public:
    /* (`allowed`: the export-declaration may be where it is) */
    ExportedDeclarations(Context &context, bool allowed)
        : exporting(context.exporting, allowed),
          exported_in(context.exported_in, context.current)
    {
    }

  private:
    Restore<bool> exporting;
    Restore<Optional<Scope>> exported_in;
};

/* [module.import]/7: while it lives, the declarations analysed are those of
   the imported unit `unit`, written from `first` to `end` */
class ImportedUnit
{
  public:
    ImportedUnit(Context &context, ModuleUnitNumber unit, TokenIndex first,
                 TokenIndex end);
    ~ImportedUnit();
    ImportedUnit(const ImportedUnit &) = delete;
    ImportedUnit &operator=(const ImportedUnit &) = delete;

  private:
    Context &context;
    ModuleUnitNumber importer;
    TokenIndex end;
    bool importer_attaches;
    Restore<bool> c_language, cxx_language, linkage_direct;
    Restore<bool> module_initializer, attached, exporting;
    Restore<ModuleUnitPart> unit_part;
    Restore<Optional<Name>> named_module;
    Restore<Scope> current;
    Restore<SyntaxElement> analysed;
};

/* while it lives, what is written at `pattern` is instantiated: its names are
   looked up, and what it declares is, where it was written; and in argument-
   dependent lookup from where the instantiation is asked for too
   ([module.context]/3, /5) */
class InstantiationUnit
{
  public:
    InstantiationUnit(Context &context, Location pattern);
    ~InstantiationUnit();
    InstantiationUnit(const InstantiationUnit &) = delete;
    InstantiationUnit &operator=(const InstantiationUnit &) = delete;

  private:
    Context &context;
    ModuleUnitNumber from;
    Restore<bool> attached, exporting;
    /* (not the ReachableNames of what asked for it) */
    Restore<bool> filters;
};

/* [module.reach]: while it lives, a lookup the language makes itself (of a
   library class that an expression's meaning names) finds what is declared in
   any unit, visible or not */
class ReachableNames
{
  public:
    explicit ReachableNames(Context &context)
        : filters(context.storage.module_units.filters, false)
    {
    }

  private:
    Restore<bool> filters;
};

/* [namespace.def]/1, [class.mem]/1: while it lives, analysis is in the
   namespace's body or the class's member-specification, whose
   declarations declare its members */
class EnteredScope
{
  public:
    EnteredScope(Context &context, Scope entered)
        : current(context.current, entered)
    {
    }

  private:
    Restore<Scope> current;
};

/* [temp.constr.atomic]/3: while it lives, the satisfaction of a concept
   declared in `region` is asked: of its own access, not of the class or
   function that names it ([class.access]/1), for the answer is one for the
   whole program; a class being defined there has the members declared so far
   ([impl.clang]).  (No region: of arguments that are dependent, asked where
   they are known) */
class ConceptScope
{
  public:
    ConceptScope(Context &context, Optional<Scope> region)
        : asked(context.concept_asked), function(context.function_),
          class_(context.within.initializer_class), used_by(context.used_by),
          object(context.object), current(context.current)
    {
        if (!region)
            return;
        for (Optional<Scope> s = context.current; s; s = s->enclosing())
            if (auto owner = s->owner(); owner && owner->as_class())
                context.concept_asked = context.current;
        context.current = *region;
        context.function_ = none_value;
        context.within.initializer_class = none_value;
        context.used_by = {};
        context.object = none_value;
    }

  private:
    Restore<Optional<Scope>> asked;
    Restore<Optional<Function>> function;
    Restore<Optional<Class>> class_;
    Restore<Context::UsedBy> used_by;
    Restore<Optional<Type>> object;
    Restore<Scope> current;
};

/* [temp.inst]: while it lives, analysis is of a definition made where the
   expression around it needs one: the definition is no part of that
   expression, nor of the defaulted comparison it is in (what the definition
   uses is used, whether or not the comparison is) */
class DefinitionApart
{
  public:
    explicit DefinitionApart(Context &context)
        : within(context.within, {}), comparing(context.comparing, none_value)
    {
    }

  private:
    Restore<OperandState> within;
    Restore<Optional<DeclarationIndex>> comparing;
};

/* [basic.scope.param], [dcl.fct.def.general]: while it lives, analysis is
   in the body of a function returning `return_type`, its parameters
   declared in the function parameter scope */
class FunctionScope
{
  public:
    FunctionScope(Context &context, Type return_type, ParameterList parameters,
                  Optional<Function> function)
        : FunctionScope(context, return_type, parameters, function, parameters)
    {
    }
    FunctionScope(Context &context, Type return_type, ParameterList parameters,
                  Optional<Function> function, ParameterList written)
        : returns(context.return_type), function_(context.function_),
          current(context.current), blocks(context.blocks, {}),
          nesting(context.nesting, {}),
          jumps_reported(context.jumps_reported, false),
          return_refused(context.return_refused, false),
          return_accepted(context.return_accepted, false),
          coroutine(context.coroutine,
                    {.first_label_address = context.label_addresses.size()}),
          jumps(context.first_jump, context.pending_jumps.size()),
          labels(context.first_label, context.function_labels.size()),
          entered(context), untyped(context.typename_implied, false),
          uncollected(context.vla.collecting, false),
          comparing(context.comparing, none_value),
          used_later(context.within.used_later, false)
    {
        context.enter_function(return_type, parameters, written, function);
        context.function_ = function;
    }
    ~FunctionScope()
    {
        entered.label_addresses.resize(entered.coroutine.first_label_address);
        entered.pending_jumps.resize(entered.first_jump);
        entered.function_labels.resize(entered.first_label);
    }
    FunctionScope(const FunctionScope &) = delete;
    FunctionScope &operator=(const FunctionScope &) = delete;

  private:
    Restore<Optional<Type>> returns;
    Restore<Optional<Function>> function_;
    Restore<Scope> current;
    Restore<Context::BlockNumbers> blocks;
    /* (a function's body is in no loop nor switch) */
    Restore<Context::Nesting> nesting;
    Restore<bool> jumps_reported, return_refused, return_accepted;
    Restore<Context::Coroutine> coroutine;
    Restore<uint32_t> jumps, labels;
    Context &entered;
    /* [temp.res]/5: a body's statements imply no typename */
    Restore<bool> untyped;
    /* (its parameters' bounds are its declarator's) */
    Restore<bool> uncollected;
    /* (what it uses is not a use of the comparison that needs it) */
    Restore<Optional<DeclarationIndex>> comparing;
    /* (a lambda's in a default: its body is a definition made there) */
    Restore<bool> used_later;
};

/* while it lives, analysis is in no function and of no declaration (an
   unrelated context, [meta.unary.prop]) */
class OutsideFunction
{
  public:
    explicit OutsideFunction(Context &context)
        : function_(context.function_, none_value), used_by(context.used_by)
    {
        context.used_by = {};
    }

  private:
    Restore<Optional<Function>> function_;
    Restore<Context::UsedBy> used_by;
};

/* [class.mem]/10: while it lives, a default member initializer of `of` is
   analysed: in no function, `this` of the class ([expr.prim.this]/2) */
class MemberInitializerScope
{
  public:
    MemberInitializerScope(Context &context, Class of)
        : returns(context.return_type), function_(context.function_),
          class_(context.within.initializer_class)
    {
        context.return_type = none_value;
        context.function_ = none_value;
        context.within.initializer_class = of;
    }

  private:
    Restore<Optional<Type>> returns;
    Restore<Optional<Function>> function_;
    Restore<Optional<Class>> class_;
};

/* [basic.scope.param]/1: while it lives, analysis is in `parameters`, the
   function parameter scope of a declarator, in no function; `object`:
   [expr.prim.this]/2, a non-static member function's `*this` */
class DeclaratorScope
{
  public:
    DeclaratorScope(Context &context, Scope parameters, Optional<Type> object)
        : current(context.current, parameters),
          function_(context.function_, none_value),
          class_(context.within.initializer_class, none_value),
          object(context.object, object),
          member(context.in_member_declarator, false)
    {
        auto owner = parameters.outside_template_parameters().owner();
        if (auto around = parameters.enclosing(); around && !owner)
            owner = around->outside_template_parameters().owner();
        context.in_member_declarator = owner && owner->as_class();
    }

  private:
    Restore<Scope> current;
    Restore<Optional<Function>> function_;
    Restore<Optional<Class>> class_;
    Restore<Optional<Type>> object;
    Restore<bool> member;
};

/* [ext:clang_vla] while it lives, variable length arrays may be written:
   `take` is the evaluation of the bounds written since it began, those not
   taken are dropped */
class BoundsCollector
{
  public:
    explicit BoundsCollector(Context &context)
        : context(context), collecting(context.vla.collecting, true),
          mark(context.vla.written.size())
    {
    }
    ~BoundsCollector()
    {
        context.vla.written.resize(mark);
    }
    BoundsCollector(const BoundsCollector &) = delete;
    BoundsCollector &operator=(const BoundsCollector &) = delete;
    /* the bounds written since it began or since the last take, evaluated
       outermost first: none if none */
    Optional<Expression> take(Location at);
    /* whether a variable length array was written; and, of a template's
       parameter, its value-dependent bounds kept to be refused */
    bool any_variable() const;
    void refuse_dependent();

  private:
    Context &context;
    Restore<bool> collecting;
    uint32_t mark;
};

/* the number of a block scope (Context::block_number()): the next one, or
   (one that clang and MSVC do not count) that of the block around it */
enum class BlockNumber : uint8_t { Next, Enclosing };

/* [basic.scope.block]/1: while it lives, analysis is in a new block scope */
class BlockScope
{
  public:
    explicit BlockScope(Context &context,
                        BlockNumber number = BlockNumber::Next)
        : current(context.current),
          number(context.blocks.current, context.blocks.current),
          context(context), hidden(context.hidden_defaults.size())
    {
        context.enter_block();
        if (number == BlockNumber::Next)
            context.blocks.current = ++context.blocks.last;
    }
    ~BlockScope()
    {
        context.restore_default_arguments(hidden);
    }
    BlockScope(const BlockScope &) = delete;
    BlockScope &operator=(const BlockScope &) = delete;

  private:
    Restore<Scope> current;
    Restore<uint32_t> number;
    Context &context;
    uint32_t hidden;
};

/* prefix-fact.h, answer_begins: while it lives, what the analysis asks is
   behind the answer it keeps as `kept` */
class KeptAnswer
{
  public:
    explicit KeptAnswer(const Context &context);
    KeptAnswer(const Context &context, Declaration made) : KeptAnswer(context)
    {
        is(made);
    }
    ~KeptAnswer();
    KeptAnswer(const KeptAnswer &) = delete;
    KeptAnswer &operator=(const KeptAnswer &) = delete;
    void is(Declaration made)
    {
        kept = made.index().hashed();
    }
    /* whether constraints are satisfied, of the arguments' record */
    static uint64_t satisfaction(SpecializationIndex of)
    {
        return uint64_t{1} << 32 | of.hashed();
    }
    /* ... of a function's own requires-clause */
    static uint64_t satisfaction(Declaration of)
    {
        return uint64_t{2} << 32 | of.index().hashed();
    }
    template <typename Of> void is_satisfaction(Of of)
    {
        kept = satisfaction(of);
    }

  private:
    Optional<PrefixWatch &> watch;
    uint64_t kept = UINT64_MAX;
};

/* prefix-fact.h, candidate_begins */
class JudgedCandidate
{
  public:
    JudgedCandidate(const Context &context, Declaration candidate);
    ~JudgedCandidate();
    JudgedCandidate(const JudgedCandidate &) = delete;
    JudgedCandidate &operator=(const JudgedCandidate &) = delete;

  private:
    Optional<PrefixWatch &> watch;
};

} // namespace cplusplus::sema
