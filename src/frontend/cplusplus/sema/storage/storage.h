/*
 * storage.h: where sema's model lives (doc/PLAN-sema.md).  Only the model's
 * handles and the context read and write it; a rule never names it.
 */
#pragma once

#include "module-units.h"
#include "type-interner.h"
#include "table.h"
#include "wide-constants.h"

namespace cplusplus::sema
{

/* a declaration's kind and its own record, made together: a function's
   in functions; a variable's, data member's or type alias's in variables;
   a namespace's, class's or template's in theirs; a template parameter's
   kind.  Only the named constructors make one, so a kind never comes
   without the record its kind says; a read names the record it wants
   and fails a check when the kind has another */
class DeclarationDetail
{
  public:
    static DeclarationDetail function(FunctionRecordIndex i)
    {
        return {DeclarationKind::Function, i.position()};
    }
    static DeclarationDetail variable(VariableRecordIndex i)
    {
        return {DeclarationKind::Variable, i.position()};
    }
    static DeclarationDetail data_member(VariableRecordIndex i)
    {
        return {DeclarationKind::DataMember, i.position()};
    }
    static DeclarationDetail type_alias(VariableRecordIndex i)
    {
        return {DeclarationKind::TypeAlias, i.position()};
    }
    // NOLINTNEXTLINE(readability-identifier-naming): `namespace` is a keyword
    static DeclarationDetail namespace_(NamespaceRecordIndex i)
    {
        return {DeclarationKind::Namespace, i.position()};
    }
    static DeclarationDetail class_type(ClassRecordIndex i)
    {
        return {DeclarationKind::Class, i.position()};
    }
    static DeclarationDetail enumeration(EnumerationRecordIndex i)
    {
        return {DeclarationKind::Enumeration, i.position()};
    }
    static DeclarationDetail property(PropertyRecordIndex i)
    {
        return {DeclarationKind::Property, i.position()};
    }
    static DeclarationDetail enumerator(EnumeratorRecordIndex i)
    {
        return {DeclarationKind::Enumerator, i.position()};
    }
    static DeclarationDetail using_target(DeclarationIndex i)
    {
        return {DeclarationKind::Using, i.position()};
    }
    static DeclarationDetail unresolved_using()
    {
        return {DeclarationKind::UnresolvedUsing, 0};
    }
    static DeclarationDetail static_assertion(VariableRecordIndex i)
    {
        return {DeclarationKind::StaticAssert, i.position()};
    }
    static DeclarationDetail base_using(VariableRecordIndex i)
    {
        return {DeclarationKind::BaseUsing, i.position()};
    }
    static DeclarationDetail friend_declaration(DependentFriendIndex i)
    {
        return {DeclarationKind::Friend, i.position()};
    }
    // NOLINTNEXTLINE(readability-identifier-naming): `template` is a keyword
    static DeclarationDetail template_(TemplateRecordIndex i)
    {
        return {DeclarationKind::Template, i.position()};
    }
    static DeclarationDetail template_parameter(TemplateParameterIndex i)
    {
        return {DeclarationKind::TemplateParameter, i.position()};
    }

    DeclarationKind kind() const
    {
        return kind_;
    }
    FunctionRecordIndex function_record() const
    {
        expect(kind_ == DeclarationKind::Function);
        return FunctionRecordIndex::at(position);
    }
    /* a variable's, a data member's, a type alias's or a kept
       static_assert's (its condition the initializer, its syntax node the
       value) or a base's using-declarator's (its qualifier the type) */
    VariableRecordIndex variable_record() const
    {
        expect(kind_ == DeclarationKind::Variable ||
               kind_ == DeclarationKind::DataMember ||
               kind_ == DeclarationKind::StaticAssert ||
               kind_ == DeclarationKind::BaseUsing ||
               kind_ == DeclarationKind::TypeAlias);
        return VariableRecordIndex::at(position);
    }
    DependentFriendIndex dependent_friend_record() const
    {
        expect(kind_ == DeclarationKind::Friend);
        return DependentFriendIndex::at(position);
    }
    NamespaceRecordIndex namespace_record() const
    {
        expect(kind_ == DeclarationKind::Namespace);
        return NamespaceRecordIndex::at(position);
    }
    ClassRecordIndex class_record() const
    {
        expect(kind_ == DeclarationKind::Class);
        return ClassRecordIndex::at(position);
    }
    PropertyRecordIndex property_record() const
    {
        expect(kind_ == DeclarationKind::Property);
        return PropertyRecordIndex::at(position);
    }
    EnumerationRecordIndex enumeration_record() const
    {
        expect(kind_ == DeclarationKind::Enumeration);
        return EnumerationRecordIndex::at(position);
    }
    EnumeratorRecordIndex enumerator_record() const
    {
        expect(kind_ == DeclarationKind::Enumerator);
        return EnumeratorRecordIndex::at(position);
    }
    DeclarationIndex using_target() const
    {
        expect(kind_ == DeclarationKind::Using);
        return DeclarationIndex::at(position);
    }
    TemplateRecordIndex template_record() const
    {
        expect(kind_ == DeclarationKind::Template);
        return TemplateRecordIndex::at(position);
    }
    TemplateParameterIndex template_parameter_record() const
    {
        expect(kind_ == DeclarationKind::TemplateParameter);
        return TemplateParameterIndex::at(position);
    }

  private:
    DeclarationDetail(DeclarationKind kind, uint32_t position)
        : position(position), kind_(kind)
    {
    }
    static void expect(bool right_kind)
    {
        if (!right_kind) [[unlikely]]
            VBUG("a declaration's record read as another kind's");
    }
    uint32_t position;
    DeclarationKind kind_;
};

/* [dcl.fct]/3: a parameter as the parameters' table holds it (the model's
   Parameter with its type bound) */
struct ParameterRecord {
    StoredType type;
    Location where;
    Optional<Name> name;
    bool has_default = false;
    bool default_refused = false;
    Optional<ExpressionIndex> default_argument;
    uint8_t object_size = 0;
    uint32_t alias_alignment = 0;
    bool written_by_alias = false;
    ParameterAdjustment adjustment = ParameterAdjustment::None;
    bool explicit_object = false;
    /* [impl.clang] lifetimebound: what the call returns refers to its
       argument */
    bool lifetimebound = false;
    /* [ext:gnu_attributes] alloc_align: the argument is an alignment */
    bool alignment = false;
    NullArgument null_argument = NullArgument::Unsaid;
};

/* [class.derived]/2: a direct base class, in its class's run */
struct BaseRecord {
    DeclarationIndex base;
    Location where;
    MemberAccess access{};
    /* [class.mi]/4: declared virtual */
    bool virtual_ = false;
    /* BaseClass::construction_displacement */
    bool construction_displacement = false;
    /* of a class's first virtual base: Class::base_table_pointer */
    uint32_t base_table_pointer = 0;
    /* [abi:class-types]: its offset in the derived class */
    uint64_t offset = 0;
};

/* [temp.dep.type]: a class template pattern's base of a dependent type,
   made a base at instantiation; `position` the bases written before it */
struct DependentBaseRecord {
    StoredType type;
    Location where;
    MemberAccess access{};
    bool virtual_ = false;
    uint32_t position = 0;
};

/* [dcl.enum]/3: the underlying type of an enumeration declared again, by its
   definition or not, and the next such one */
struct RedeclaredBaseRecord {
    StoredType type;
    Location where;
    bool defines = false;
    Optional<RedeclaredBaseIndex> next;
};

/* [class.friend]/1: a friend of a class, a function or a class */
/* [class.friend]/1: `friend_` is a friend of the class `of`; the next
   friend of the same class (ClassRecord::friends) */
struct FriendRecord {
    DeclarationIndex of;
    DeclarationIndex friend_;
    Optional<FriendIndex> next;
};

/* [class.bit]/2: an unnamed bit-field, which is no member: what layout
   reads of it (model/class.h's UnnamedBitField) and the next one of the
   class */
struct UnnamedBitFieldRecord {
    StoredType type;
    /* the members declared before it precede this */
    DeclarationIndex before;
    uint32_t alignment = 0;
    uint32_t width = 0;
    bool packed = false;
    /* of the last of a class, its first */
    UnnamedBitFieldIndex next;
    Optional<ExpressionIndex> dependent_width;
    /* the bit of the class it begins at, once laid out */
    uint32_t bit_offset = 0;
};

/* model/class.h's DependentFriend */
struct DependentFriendRecord {
    Optional<StoredType> type, qualifier;
    Optional<DeclarationIndex> pattern;
    Optional<ScopeIndex> region;
    uint32_t written = 0;
    Run<TemplateArgument> arguments;
    bool written_token = false;
    bool qualified = false;
    bool inline_ = false;
};

/* [expr.prim.lambda]: a closure type and one of its captures
   (model/closure.h) */
struct ClosureRecord {
    DeclarationIndex type;
    Optional<DeclarationIndex> call_operator;
    Optional<CaptureIndex> first, last;
    Optional<ClosurePackIndex> packs;
    bool lambda_capture = false;
    bool constexpr_ = false;
    CaptureDefault capture_default = CaptureDefault::None;
    Optional<DeclarationIndex> context;
    /* the class of the default member initializer it is written in */
    Optional<DeclarationIndex> initializer_class;
    uint32_t default_argument_of = 0;
    /* (one of a member template's instance that is numbered in this
       translation unit alone) */
    bool unit_local = false;
    Optional<ClosureIndex> previous, pattern;
    /* [temp.variadic]/7: one made of `pattern` for an element of the packs
       of an expansion around it: which */
    Optional<uint32_t> element;
    /* ... and of these arguments of the templates it is in, when `context`
       does not say them (Closure::first_level()) */
    Optional<ClosureLevelIndex> levels;
    /* ... which of the templates' levels it is still a pattern of, a bit
       each (Closure::pattern_levels()) */
    Optional<uint32_t> pattern_levels;
};
/* the arguments of the template of depth `depth` around a closure type */
struct ClosureLevelRecord {
    SpecializationIndex arguments;
    uint16_t depth = 0;
    Optional<ClosureLevelIndex> next;
};
struct CaptureRecord {
    Optional<DeclarationIndex> entity;
    DeclarationIndex member;
    ExpressionIndex initializer;
    bool by_copy = false, object = false, declared = false, directly = false;
    bool pack = false, expansion = false;
    Optional<CaptureIndex> next, from;
};

/* [temp.variadic]/5: a pack declared outside a lambda-expression that a
   construct in it names and does not expand: a template parameter pack by
   its position, or a variable; and the next one of the same closure */
struct ClosurePackRecord {
    Optional<TemplateParameterPosition> parameter;
    Optional<DeclarationIndex> variable;
    Optional<ClosurePackIndex> next;
};

/* [namespace.udir]/1: a using-directive of a scope: the namespace it
   nominates, the declaration that followed it, and the next directive of
   the same scope */
struct UsingDirectiveRecord {
    DeclarationIndex nominated;
    DeclarationIndex before;
    Optional<UsingDirectiveIndex> next;
    /* where it is written */
    uint32_t token = UINT32_MAX;
    ModuleUnitNumber unit = own_module_unit;
};

/* OPTIMIZATION: of a class template's specialization, the members whose
   declaration waits for a lookup of their name ([temp.inst]/3 has them
   instantiated with the class: no program sees the difference while nothing
   names them).  Storage only knows that a name may have such members; what
   declares them is the rules', which sema.cpp sets */
class PendingMembers
{
  public:
    virtual void declare(ScopeIndex members, Name name) = 0;

  protected:
    ~PendingMembers() = default;
};

struct Storage {
    Optional<PendingMembers &> pending_members;
    /* [impl.sema] prefix-fact.h: told of the analysis, when it goes on
       from files the unit may not include */
    Optional<PrefixWatch &> watch;
    /* ... the strings made of the path of a file, by the first of their
       units: what the file is told by; and those whose text or length was
       asked for.  What only points to one is the same for any path */
    unordered_map<uint32_t, SourceLocation> path_strings;
    mutable unordered_set<uint32_t> path_strings_read;
    /* the classes asked for while they had no definition; collected while a
       list is here (Context::early_definitions) */
    Optional<OwnedArray<DeclarationIndex> &> found_undefined;
    /* what every expression has, and what its kind has beyond that: one
       payload struct per kind, in a union whose member is the one `kind`
       names.  A payload is written when the record is made and read only
       by the model's accessor of its kind, which checks the kind first
       (an inactive member is never read).  Every payload is trivially
       copyable, so the records still move with realloc */
    struct ExpressionRecord {
        StoredType type;
        ValueCategory category{};
        ExpressionKind kind{};
        /* how many parentheses it is written in ([expr.prim.paren]), which
           change nothing but how it is printed */
        uint8_t parentheses = 0;
        bool lowering_nonconstant : 1 = false;
        /* MemberCall: the function named by a qualified-id, called
           directly though virtual ([class.virtual]/15) */
        bool qualified_call : 1 = false;
        /* [over.match.oper]/2: a call written as an assignment operator,
           whose right operand is sequenced before the left ([expr.ass]/1);
           Binary: a pointer added to an integer, kept as the left operand
           ([expr.sub]/1) */
        bool right_first : 1 = false;
        /* Call, MemberCall: an operator function's call written with the
           operator, which its mangled name writes ([abi:expressions]);
           Indirection: [expr.sub]/1, written as a subscript;
           Assignment: E1.operator=(E2), written as a call */
        bool operator_syntax : 1 = false;
        /* ... of a rewritten or reversed candidate ([over.match.oper]/8),
           another operation than was written */
        bool rewritten_operator : 1 = false;
        /* Indirection: [expr.sub]/1, a subscript with an array operand;
           Aggregate, Conditional, or Dependent that may be one:
           [expr.type.conv]/2, written T{...} (is_written_object) */
        bool array_element : 1 = false;
        /* Aggregate: [dcl.init]/16.6: initialized from parentheses, whose
           temporaries bound to references are not lifetime-extended */
        bool parenthesized_aggregate : 1 = false;
        /* Construct: [class.conv.ctor]/1: an implicit conversion of its
           first argument, no construction written;
           Call: of __builtin_operator_new or __builtin_operator_delete */
        bool implicit_construction : 1 = false;
        Location where;
        /* Literal: [lex.icon] an integer literal's value, in two halves
           (a uint64_t would make every record 8-aligned) */
        struct Literal {
            uint32_t low, high;
            LiteralCategory category;
        };
        /* Constant: its value, as a Literal's, and the call */
        struct Evaluated {
            ExpressionIndex invocation;
            uint32_t low, high;
        };
        /* Name: the variable it names */
        struct Named {
            DeclarationIndex declaration;
        };
        /* LvalueToRvalue: the glvalue */
        struct Converted {
            ExpressionIndex glvalue;
        };
        /* Conversion: the prvalue converted, and how */
        struct ConvertedValue {
            ExpressionIndex prvalue;
            ConversionKind conversion;
            /* the cast that wrote it, if one did */
            WrittenCast written;
        };
        /* ArrayElement: the array and the loops between */
        struct ElementOf {
            ExpressionIndex array;
            uint32_t up;
        };
        /* Call: the function and its arguments */
        struct Called {
            DeclarationIndex function;
            Run<ExpressionIndex> arguments;
            /* how a Construct or an Aggregate was written: T{...}, T(...),
               (T)e or static_cast<T>(e) (Implicit: not known), and the
               clauses or arguments written */
            WrittenCast written = WrittenCast::Implicit;
            uint8_t clauses = 0;
        };
        /* IndirectCall: the function pointer and the arguments */
        struct CalledThrough {
            ExpressionIndex callee;
            Run<ExpressionIndex> arguments;
        };
        /* Binary: the operands and the operator */
        struct Operands {
            ExpressionIndex left, right;
            BinaryOperator op{};
            /* <=>: its value of unordered operands */
            int8_t unordered = 0;
        };
        /* Unary: the operand and the operator */
        struct UnaryOperand {
            ExpressionIndex operand;
            UnaryOperator op{};
        };
        /* TypeTrait: its value, and its keyword and types in the
           storage's type_traits */
        struct TypeTraitValue {
            uint32_t value;
            TypeTraitIndex record;
        };
        /* Noexcept: the unevaluated operand and the result */
        struct NoexceptResult {
            ExpressionIndex operand;
            bool value;
        };
        /* Member: the object expression, the data member, and whether ->
           was written (the object is then the pointer's Indirection) */
        struct MemberOf {
            ExpressionIndex object;
            DeclarationIndex member;
            bool arrow;
        };
        /* SizeOf: the result, and what was measured: a type-id's type, or
           the unevaluated operand (of_expression) */
        struct Measured {
            /* (its low bits and, below, the others) */
            uint32_t low;
            union {
                StoredType type;
                ExpressionIndex operand;
                SpecializationIndex elements;
            } of;
            /* (bit-fields of one type: of several, Microsoft packs none) */
            uint32_t high : 26 = 0;
            uint32_t alignof_ : 1;
            uint32_t of_expression : 1;
            /* [ext:gnu_alignof_expression] written __alignof__ */
            uint32_t vendor : 1;
            /* [expr.sizeof]/5: sizeof...(what), a pack */
            uint32_t pack : 1 = 0;
            /* ... whose elements are counted, the result */
            uint32_t counted : 1 = 0;
            /* ... whose elements an enclosing template's arguments gave,
               expansions among them (of.elements) */
            uint32_t captured : 1 = 0;
            /* (a result of more bits has no record) */
            static constexpr uint64_t limit = uint64_t{1} << 58;
        };
        /* Assignment: the object, its new value, and of a compound
           assignment the operator */
        struct Assigning {
            /* the value is computed from `operand`, the right operand's
               prvalue, emitted before the object ([expr.ass]/1) */
            ExpressionIndex object, value, operand;
            BinaryOperator op{};
            bool compound = false;
            bool is_increment = false;
        };
        /* Logical, Comma: the operands, and of a Logical whether it is && */
        struct Sequenced {
            ExpressionIndex left, right;
            bool and_ = false;
            /* (a Comma: the bounds a size is measured after) */
            bool of_size = false;
            /* (a MemberPointerAccess: written ->*, `left` *E1) */
            bool arrow = false;
        };
        /* VectorOperation: the operator and its operands */
        struct VectorOperands {
            Run<ExpressionIndex> operands;
            VectorOperator op{};
        };
        /* Conditional: the condition and the operands, and of GNU a ?: b
           the operand evaluated once */
        struct Choice {
            ExpressionIndex condition, if_true, if_false;
            ExpressionIndex common;
            bool omitted = false;
        };
        /* Dependent: the operation, its operator and its operands */
        struct DependentOperation {
            Run<ExpressionIndex> operands;
            DependentForm form;
            uint8_t op;
            /* Expression::operator_lookup_point */
            ScopeIndex scope;
            DeclarationIndex before;
        };
        /* UnresolvedName: the name and the scope it was written in */
        struct Unresolved {
            Name name;
            ScopeIndex scope;
            /* UnresolvedName: its nested-name-specifier as written */
            WrittenQualifier written = {};
            /* no declaration of it is found: a builtin's name */
            bool builtin = false;
            /* [temp.dep.candidate]: of a dependent call's name, the
               declarations made before its template's definition (the
               ones its ordinary lookup may find) end before this one */
            DeclarationIndex before;
            /* Expression::only_function */
            Optional<DeclarationIndex> only;
        };
        /* OverloadSet: the functions and templates; the template-id's
           explicit arguments, a written specialization's */
        struct Overloads {
            Run<DeclarationIndex> candidates;
            Optional<SpecializationIndex> arguments;
            bool address;
            /* named as a member of an object (object.f) */
            bool of_object = false;
            WrittenQualifier written;
        };
        /* Property: the object and the subscripts, and the property */
        struct PropertyUse {
            Run<ExpressionIndex> operands;
            DeclarationIndex property;
        };
        /* DependentMember: the name (a DependentName type) and the object
           (`arrow`: ->) */
        struct MemberName {
            StoredType named;
            ExpressionIndex object;
            WrittenQualifier written;
            bool arrow;
        };
        /* DependentScopeName: the name, a DependentName type;
           VariableTemplateId: the template-id written */
        struct ScopedName {
            StoredType named;
            /* its nested-name-specifier as written (a DependentScopeName's:
               what comes before the dependent type) */
            WrittenQualifier written;
            /* DependentScopeName: the alias that names the qualifier
               (WrittenAlias), a name or a template-id, and how many names
               are written after it */
            uint8_t alias_members : 7 = 0;
            uint8_t alias_template : 1 = 0;
            /* (a type of its own: cl gives an anonymous union 8 bytes in a
               file that has the record from a module) */
            union Alias {
                Name name{0};
                SpecializationIndex id;
            };
            Alias alias;
            /* Expression::only_function */
            Optional<DeclarationIndex> only;
        };
        /* Requires: its requirements and its parameters' scope */
        struct Requirements {
            Run<ExpressionIndex> list;
            /* its local parameters, in order (named ones are variables
               of `scope` too) */
            ParameterIndex parameters;
            uint32_t parameter_count : 31;
            /* written in a parameter-declaration-clause or after it */
            uint32_t in_signature : 1;
            ScopeIndex scope;
        };
        /* Requirement: what one requires */
        struct Required {
            ExpressionIndex expression, constraint;
            StoredType type;
            RequirementKind kind;
            bool noexcept_, constrained;
            /* made for a constrained alias template's use, not written
               (RequirementNode's) */
            bool implied;
        };
        /* Designated: the clause and its designator */
        struct DesignatedClause {
            ExpressionIndex clause;
            DesignatedElement element;
        };
        /* StatementExpression: its block, and whether it is in a template
           (whose instantiation makes it again) */
        struct Block {
            StatementIndex body;
            bool templated;
        };
        /* TemplateParameterValue: the parameter's position, packed, and
           whether it is of reference type */
        struct ParameterValue {
            uint32_t position;
            bool reference;
        };
        /* New: its operands (model/expression.h's NewForm says which),
           and its functions */
        struct Allocating {
            Run<ExpressionIndex> operands;
            DeclarationIndex allocation, deallocation;
            NewForm form;
        };
        /* Delete */
        struct Deallocating {
            ExpressionIndex operand;
            DeclarationIndex deallocation;
            StoredType object;
            DeleteForm form;
        };
        /* Destroy: the object, and the type named */
        struct Destroying {
            ExpressionIndex object;
            StoredType named;
            bool virtual_;
        };
        /* Throw: whether it has an operand */
        struct Throwing {
            ExpressionIndex operand;
            bool given;
        };
        /* TypeId: the type; the operand, whether evaluated; __uuidof's */
        struct Identified {
            StoredType type;
            ExpressionIndex operand;
            bool of_expression, evaluated, guid;
        };
        union Payload {
            Literal literal{};
            Allocating allocating;
            Deallocating deallocating;
            Destroying destroying;
            Throwing throwing;
            Identified identified;
            Evaluated evaluated;
            StringUnits string;
            DependentOperation dependent;
            Unresolved unresolved;
            MemberName member_name;
            PropertyUse property;
            DesignatedClause designated;
            ScopedName scoped;
            Overloads overloads;
            ParameterValue parameter;
            Block block;
            /* LabelAddress */
            LabelIndex label;
            Requirements requires_;
            Required requirement;
            Sequenced sequenced;
            Choice choice;
            VectorOperands vector;
            Named name;
            Converted lvalue_to_rvalue;
            ElementOf element;
            Called call;
            CalledThrough call_through;
            ConvertedValue conversion;
            /* AddressOf, Indirection: the operand */
            Converted unary;
            Operands binary;
            UnaryOperand unary_operation;
            Assigning assignment;
            TypeTraitValue type_trait;
            NoexceptResult noexcept_;
            /* Assigned */
            CoroutineValue coroutine;
            Measured measured;
            MemberOf member;
        } payload;
        /* the payload of `expected`, which the record's kind must be */
        const Payload &of(ExpressionKind expected) const
        {
            if (kind != expected) [[unlikely]]
                VBUG("an expression's payload read as another kind's");
            return payload;
        }
    };
    /* the same for statements */
    struct StatementRecord {
        StatementKind kind{};
        /* If: [stmt.if]/2's constexpr if, its condition still
           value-dependent */
        bool constant{};
        union {
            /* While, For: the init-statement is the condition's declaration,
               made anew by each iteration ([stmt.while]/2) */
            bool condition_declared{};
            /* If: of its condition */
            Likelihood likelihood;
        };
        union {
            /* Return: [ext:clang_musttail], its call a jump */
            bool tail{};
            /* RangeFor: [ext:clang_for_co_await] */
            bool awaits;
            /* If: if consteval, whose first substatement is an immediate
               function context */
            bool consteval_;
        };
        Location where;
        /* Binary: the operands and the operator */
        struct Operands {
            ExpressionIndex left, right;
            BinaryOperator op{};
        };
        /* Unary: the operand and the operator */
        struct UnaryOperand {
            ExpressionIndex operand;
            UnaryOperator op{};
        };
        union Payload {
            /* Return, Expression: the operand, if any */
            Optional<ExpressionIndex> operand;
            /* Compound: its statements, and where it ends */
            struct Block {
                Run<StatementIndex> statements;
                Location end;
            } block;
            /* Declaration: its variables, and the class or enumeration it
               declares */
            struct Declared {
                Run<DeclarationIndex> variables;
                Optional<DeclarationIndex> type;
            } declared;
            /* If: its parts */
            struct Selection {
                Optional<StatementIndex> init;
                ExpressionIndex condition;
                StatementIndex then;
                Optional<StatementIndex> otherwise;
            } selection;
            /* While, Do, For, Switch */
            struct Loop {
                Optional<StatementIndex> init;
                Optional<ExpressionIndex> condition, increment;
                StatementIndex body;
            } loop;
            /* Case: its value (none: default), the last of a range's, each
               a Literal of the switch's type unless it is dependent */
            struct Labeled {
                Optional<ExpressionIndex> value, last;
                StatementIndex statement;
            } labeled;
            /* Assembly */
            AssemblyIndex assembly;
            /* Label, Goto, LocalLabel: the label, and the statement after
               it */
            struct Marked {
                LabelIndex label;
                Optional<StatementIndex> statement;
            } marked;
            /* RangeFor: the for-range-initializer, the declared variable,
               a DeclaredValue of its type as written, and the statement */
            struct Ranged {
                ExpressionIndex range;
                DeclarationIndex variable;
                ExpressionIndex declared;
                StatementIndex body;
            } ranged;
            /* StaticAssert: the condition, and the node of the
               static_assert-declaration its messages are made from */
            struct Assertion {
                ExpressionIndex condition;
                uint32_t written;
            } assertion;
            /* Try: its body and handlers */
            struct Guarded {
                StatementIndex body;
                Run<StatementIndex> handlers;
            } guarded;
            /* Handler: what it catches (of no fundamental type: every
               exception) */
            struct Handling {
                StatementIndex body;
                Optional<DeclarationIndex> variable;
                StoredType type;
            } handling;
        } payload;
        /* (of any of the kinds that share a payload) */
        template <typename... Kinds>
        const Payload &of(StatementKind expected, Kinds... others) const
        {
            if (kind != expected && (... && (kind != others))) [[unlikely]]
                VBUG("a statement's payload read as another kind's");
            return payload;
        }
    };
    /* (no default: a record is made with its detail) */
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
    struct DeclarationRecord {
        Name name;
        Location where;
        bool defined : 1 = false;
        /* [basic.link]/3: internal linkage (a function or variable) */
        bool internal : 1 = false;
        /* [dcl.link]/1: C language linkage (of a function or variable) */
        bool c_language : 1 = false;
        /* [module.unit]/7: a namespace's member, attached to the named
           module, and [module.interface]/2: exported by its first
           declaration */
        bool attached : 1 = false;
        bool exported : 1 = false;
        /* [basic.link]/8: a function whose type has no linkage */
        bool without_linkage : 1 = false;
        /* [basic.def.odr]/10: used before a definition
           (Context::undefined_uses has its first use) */
        bool used_undefined : 1 = false;
        /* [class.access]: a member's MemberAccess, and 8 when an
           access-specifier gave it (0: public, of no class) */
        uint8_t access = 0;
        /* [namespace.memdef]/3: a friend declaration first declared it, a
           member of the innermost enclosing namespace that no lookup of
           that namespace finds (argument-dependent lookup does,
           [basic.lookup.argdep]/4.3) until it is declared there: in
           hidden_names, not its scope's member list or name index */
        bool hidden = false;
        /* [basic.link]/6: of a Using, the name a block-scope function or
           extern declaration introduces for the entity of the enclosing
           namespace, not a using-declaration's */
        bool block_declaration = false;
        DeclarationDetail detail;
        /* the scope it is a member of, and the next member there */
        ScopeIndex scope;
        Optional<DeclarationIndex> next;
        /* the next member there of the same name (Storage::names) */
        Optional<DeclarationIndex> same_name;
    };
    struct ScopeRecord {
        /* the namespace, class or function whose region it is, the scope
           that is in (none: the global namespace's) */
        Optional<DeclarationIndex> owner;
        Optional<ScopeIndex> enclosing;
        ScopeKind kind{};
        /* [namespace.unnamed]/1: an unnamed namespace's, or in one */
        bool unnamed = false;
        /* OPTIMIZATION: a template parameter scope, or in one: what is in
           none is not templated, and is asked without a walk outwards */
        bool in_template_parameters = false;
        /* [temp.mem.func]/1: the template-heads of a member's definition
           outside its class, whose names stand for the class template's */
        bool renames_parameters = false;
        bool pending_known = false;
        /* [temp.mem]: the template-heads around what it declares */
        uint16_t template_levels = 0;
        /* its members, a list through DeclarationRecord::next */
        Optional<DeclarationIndex> first, last;
        /* [basic.scope.hiding]/2: the classes and enumerations declared
           here whose name a variable, data member, function or enumerator
           of this scope hides: off their name's chain, a list through
           DeclarationRecord::same_name */
        Optional<DeclarationIndex> hidden_types;
        /* [namespace.udir]: its using-directives, the latest first */
        Optional<UsingDirectiveIndex> directives;
        /* [namespace.def]/7: the first of its members that is an inline
           namespace, a list through NamespaceRecord::next_inline (its
           inline namespace set is searched with it) */
        Optional<DeclarationIndex> inline_namespaces;
        /* whether a jump may enter it */
        ScopeEntry entry{};
        /* [basic.scope.param]/1: a function parameter scope of a function's
           definition: the function */
        Optional<DeclarationIndex> function;
        /* OPTIMIZATION: a bit for each name `names` has here
           (names_first): most lookups in a scope find nothing, and are
           answered without a probe of the unit's table */
        uint64_t names_present = 0;
        /* OPTIMIZATION: ... and for each name whose members may still wait
           (PendingMembers), of a class's scope.  Of a pattern's, once an
           instantiation asked (`pending_known`): those of each
           specialization (TemplateRules::names_waiting) */
        uint64_t names_pending = 0;
    };
    /* [stmt.label]: a label of a function, or of a block that declares it
       with __label__ */
    struct LabelRecord {
        Name name;
        Location where;
        /* its labeled statement's scope, and the first declaration made
           after it; none: not met yet */
        Optional<ScopeIndex> scope;
        Optional<DeclarationIndex> before;
        bool address_taken = false;
    };
    /* [ext:gnu_asm_statements]: AssemblyPart's */
    struct AssemblyPartRecord {
        AssemblyPartKind kind{};
        Name name{0};
        StringUnits constraint{};
        Optional<ExpressionIndex> operand;
        Optional<LabelIndex> label;
    };
    struct AssemblyRecord {
        AssemblyForm form;
        AssemblyPartIndex first;
        uint32_t count = 0;
    };
    struct NamespaceRecord {
        ScopeIndex members;
        bool inline_ = false;
        /* [namespace.std]: it is ::std */
        bool std_ = false;
        Optional<DeclarationIndex> next_inline;
        /* [ext:gnu_attributes]: the visibility of its members' symbols */
        Optional<SymbolAttributesIndex> attributes;
    };
    struct ClassRecord {
        ScopeIndex members;
        /* [expr.prim.lambda.closure]/1: the lambda-expression's, if it is
           a closure type */
        Optional<ClosureIndex> closure;
        /* [temp.spec]/4: the specialization it is, if one */
        Optional<SpecializationIndex> specialization;
        /* [temp.pre]/1: of a template's pattern, the template (a primary
           or a partial specialization) whose declaration it is */
        Optional<DeclarationIndex> templated_by;
        /* [dcl.align]: the alignment its class-head asks for, if any */
        Optional<SymbolAttributesIndex> attributes;
        /* [temp.inst]/1: the class its definition was instantiated from */
        Optional<DeclarationIndex> instantiation_pattern;
        /* ... and of one from a partial specialization, the arguments
           deduced for its parameters, a list ([temp.class.spec.mfunc]/1) */
        Optional<SpecializationIndex> instantiation_arguments;
        /* [class.friend]: its friends, a list through FriendRecord::next */
        Optional<FriendIndex> friends;
        /* [class.bit]/2: the last of its unnamed bit-fields, a ring in
           declaration order through UnnamedBitFieldRecord::next */
        Optional<UnnamedBitFieldIndex> last_unnamed_bit_field;
        /* LaidOutClass's */
        uint32_t largest_empty = 0;
        /* [temp.inst]/2: its definition, instantiated (a specialization's) */
        Instantiation instantiation{};
        Explicitly explicitly{};
        /* a member-declaration was diagnosed or refused: a member may be
           missing */
        bool lost_members = false;
        ClassKey key{};
        /* the MemberAccess bits of its non-static data members */
        uint8_t data_member_access = 0;
        /* [class.prop]/3: found once, when the class is completed */
        bool standard_layout : 1 = false;
        /* [class.default.ctor]/3: its implicit default constructor is not
           trivial: a non-static data member has a default member
           initializer, or is of (an array of) a class whose is not */
        bool nontrivial_default_constructor : 1 = false;
        /* [dcl.init.aggr]/1.1: it inherits constructors (no user-declared
           ones, [class.default.ctor]/1) */
        bool inherits_constructors : 1 = false;
        /* ... one of them a default constructor, and its own constructors
           none: [impl.clang]: an implicit one is declared all the same */
        bool inherits_default_constructor : 1 = false;
        /* [class.mem]/10: a member has a default member initializer */
        bool member_initialized : 1 = false;
        /* [class.copy.ctor]/1: it declares a copy or move constructor;
           /11: its copy constructor is not trivial (declared, or a base's
           or member's is not) */
        bool copy_constructor_declared : 1 = false;
        bool nontrivial_copy : 1 = false;
        /* [class.dtor]/8: its destructor is not trivial (declared, or a
           base's or member's is not) */
        bool nontrivial_destructor : 1 = false;
        /* Class::lacks_subobject */
        bool lacks_subobject : 1 = false;
        /* Class::has_constexpr_destructor, Class::is_literal: not so */
        bool nonconstexpr_destructor : 1 = false;
        bool nonliteral : 1 = false;
        /* Class::has_constexpr_default_constructor: not so;
           Class::has_nothrow_destruction */
        bool nonconstexpr_default_constructor : 1 = false;
        bool nothrow_destruction : 1 = false;
        /* [class.virtual]/1: a polymorphic class: it declares or inherits
           a virtual function */
        bool polymorphic : 1 = false;
        /* [class.abstract]/4 (once it is complete) */
        bool abstract : 1 = false;
        /* [class.pre]/5: its class-virt-specifier final */
        bool final_ : 1 = false;
        /* [ext:gnu_zero_length_array]: it ends in a flexible array member,
           its own or its last member's (a union's, any member's) */
        bool flexible_array : 1 = false;
        /* [abi:class-types]: its primary base class is a (nearly empty)
           virtual one */
        /* before C++20: none of its constructors is user-provided,
           explicit or inherited */
        bool aggregate_despite_constructors : 1 = false;
        bool primary_virtual : 1 = false;
        /* [class.dtor]/16: Class::deallocation's (`deallocation`, below) */
        UsualParameters deallocation_parameters;
        /* [intro.object]/7: a data member of it is potentially-overlapping */
        bool overlapping_members : 1 = false;
        /* Context::mark_virtual_bases_asked */
        bool virtual_bases_asked : 1 = false;
        /* Class::is_nontrivially_copied and has_nontrivial_assignment, once
           copies_declared */
        bool nontrivially_copied : 1 = false;
        bool nontrivial_assignment : 1 = false;
        /* SpecialMemberRules::prepare_calls has settled its subobjects */
        bool subobject_calls_settled : 1 = false;
        /* Context::mark_default_constructor_used has followed it */
        bool default_constructor_used : 1 = false;
        /* (a default argument of its default constructor is ill-formed) */
        bool default_construction_refused : 1 = false;
        /* log2 of Class::required_alignment */
        uint8_t required_alignment = 0;
        /* [class.ctor]: how many constructors it declares, and its default
           constructor among them ([class.default.ctor]/1: "a constructor
           for which each parameter that is not a function parameter pack
           has a default argument (including the case of a constructor with
           no parameters)") */
        uint32_t constructors = 0;
        Optional<DeclarationIndex> default_constructor;
        /* [class.dtor]: its declared destructor */
        Optional<DeclarationIndex> destructor;
        /* the slot of its virtual destructor, declared or implicit
           ([class.dtor]/13), once it is complete */
        Optional<uint32_t> destructor_slot;
        /* a polymorphic class's virtual table's function slots
           ([abi:vtable-components]), its primary base's first */
        uint32_t vtable_functions = 0;
        /* [class.derived]/2: its direct base classes, a run of `bases` */
        BaseIndex first_base;
        uint32_t base_count = 0;
        /* [class.mi]/4: its virtual base classes, direct and indirect,
           each once, in the order a depth-first walk meets them: a run of
           `bases` after its direct ones, with their offsets in a complete
           object of the class */
        BaseIndex first_virtual_base;
        uint32_t virtual_base_count = 0;
        /* [abi:class-types]: its primary base class */
        Optional<DeclarationIndex> primary_base;
        /* [temp.dep.type]: a pattern's dependent bases */
        DependentBaseIndex first_dependent_base;
        uint32_t dependent_base_count = 0;
        /* [abi:class-types]: "POD for the purpose of layout" (C++03's
           POD); its data size, dsize (its size when a POD) */
        bool pod_for_layout : 1 = false;
        /* LaidOutClass's, of Microsoft's layout */
        bool ends_with_empty : 1 = false;
        bool leads_with_empty : 1 = false;
        bool leading_table_pointer : 1 = false;
        /* Class::is_empty (before it is laid out), Class::is_structural */
        bool empty : 1 = false;
        bool structural : 1 = false;
        /* a member's declaration was refused: its layout is not known */
        bool member_refused : 1 = false;
        /* a member-declaration declared nothing, or not all it says */
        bool member_failed : 1 = false;
        /* [over.ass]/1: it declares an operator= (or a template of one) */
        bool assignment_declared : 1 = false;
        /* [special]/1: its implicit copy and move members are declared,
           and its defaulted ones known; [abi:non-trivial-parameters]:
           then, it is non-trivial for the purposes of calls */
        bool copies_declared : 1 = false;
        /* ... asked while it was not complete: it is among the classes
           settled later (Context::unsettled_passing) */
        bool passing_unsettled : 1 = false;
        ClassCalls calls : 2 = ClassCalls::Unsettled;
        ClassCopies copies : 2 = ClassCopies::Unsettled;
        /* Class::is_default_constructible (known: found once) */
        bool default_constructible_known : 1 = false;
        bool default_constructible : 1 = false;
        /* a default member initializer of it, or of an anonymous union or
           struct in it, names the place of the constructor using it
           (SourceLocationRules::bind_initializer) */
        bool initializers_name_place : 1 = false;
        /* [class.dtor]/7, /15: its destructor, or one that it calls, is
           deleted or not public: its uses are checked */
        bool restricted_destructor : 1 = false;
        /* ... Class::has_undestroyable_subobject */
        bool undestroyable_subobject : 1 = false;
        /* an object of it is made, or its virtual tables are emitted: its
           virtual functions are needed ([temp.inst]/11) */
        bool constructed : 1 = false;
        bool destroyed : 1 = false;
        /* [class.default.ctor]/4: its default constructor's call for a
           subobject was analysed, and the call when it has parameters */
        bool default_constructed : 1 = false;
        /* [over.match]: it declares several constructors callable without
           arguments: overload resolution chooses, or finds none */
        bool several_default_constructors : 1 = false;
        /* Class::is_fundamental_type_info */
        bool fundamental_type_info : 1 = false;
        /* [class.dtor]/16: Class::deallocation; /7: lacks_deallocation */
        bool deallocation_chosen : 1 = false;
        bool deallocation_missing : 1 = false;
        /* log2 of Class::natural_alignment */
        uint8_t natural_alignment : 5 = 0;
        Optional<ExpressionIndex> default_construction;
        uint64_t data_size = 0;
        /* [abi:class-types]: its size and alignment in bytes, laid out
           when it is completed (0: not laid out, a member's type has no
           layout in the model) */
        uint32_t alignment = 0;
        /* [class.union.anon]/1: the object an anonymous union (or struct)
           is of: a data member, or a variable of a namespace or block */
        Optional<DeclarationIndex> anonymous_object;
        /* Class::union_objects */
        uint32_t union_objects = 0;
        uint64_t size = 0;
        /* [abi:class-types]: nvsize and nvalign, without its virtual
           bases: what it takes as a base class subobject */
        uint32_t nonvirtual_alignment = 0;
        Optional<DeclarationIndex> deallocation;
        uint64_t nonvirtual_size = 0;
    };
    struct EnumerationRecord {
        ScopeIndex members;
        /* its enumerators, consecutive declarations from `first` */
        Optional<DeclarationIndex> first;
        uint32_t count = 0;
        /* [dcl.enum]/5: None until fixed or found at the closing brace */
        FundamentalType underlying = FundamentalType::None;
        /* [conv.prom]/3, /4 */
        FundamentalType promotion = FundamentalType::None;
        bool scoped = false;
        bool fixed = false;
        /* [dcl.enum]/8: the width M of the values of one not fixed, and
           whether they are signed */
        uint8_t value_bits = 0;
        bool signed_values = false;
        /* [ext:gnu_attributes]: a typedef-name redeclaring its name with
           aligned */
        Optional<SymbolAttributesIndex> attributes;
        /* [temp.dep.type]/9.2: a template's enum-base that depends
           (underlying is a stand-in until an instantiation) */
        Optional<StoredType> dependent_base;
        Optional<Location> base_where;
        /* [dcl.enum]/3: its redeclarations' underlying types, in order */
        Optional<RedeclaredBaseIndex> redeclared_bases;
        /* [temp.dep.type]/9.2: an enumerator's value depends on the
           template's arguments, and so does the underlying type */
        bool dependent = false;
        /* [temp.inst]/3: the template's member it is instantiated from */
        Optional<DeclarationIndex> instantiated_from;
        /* ... and a scoped one's enumerator-list's state */
        Instantiation instantiation{};
    };
    struct EnumeratorRecord {
        DeclarationIndex enumeration;
        /* [dcl.enum]/5: its type before the closing brace */
        FundamentalType initial{};
        /* its value depends on the template's arguments */
        bool dependent = false;
        /* its value is of two words (`value` its index among
           wide_constants) */
        bool wide = false;
        uint64_t value = 0;
        /* of a template's definition: its initializer */
        Optional<ExpressionIndex> initializer;
        Optional<DeclarationIndex> instantiated_from;
        Optional<SymbolAttributesIndex> attributes;
    };
    struct TemplateRecord {
        DeclarationKind templated{};
        /* Template::declared_key */
        ClassKey key = ClassKey::Class;
        /* its parameters, from first on */
        TemplateParameterIndex first;
        uint32_t count = 0;
        /* the declaration specializations are made from */
        Optional<DeclarationIndex> pattern;
        /* [temp.inst]/3: of a class template specialization's member
           template, the class template's member template it is from */
        Optional<DeclarationIndex> instantiated_from;
        /* [temp.friend]/1: the friend declaration's template that defines
           this one, declared elsewhere */
        Optional<DeclarationIndex> defined_by;
        /* [temp.class.spec]/1: a class template's partial
           specializations, from first_partial on, chained through
           next_partial; a partial specialization's arguments as the
           primary's dependent template-id (`partial_of`) */
        Optional<DeclarationIndex> first_partial, next_partial;
        StoredType partial_of;
        bool partial = false;
        /* [temp.concept]/1: a concept (its pattern a bool variable whose
           initializer is the constraint-expression) */
        bool concept_ = false;
        /* [temp.param]/1: a template template-parameter; `position` its
           own, packed */
        bool is_parameter = false;
        /* [over.match.class.deduct]/1: `guides` has its constructors' */
        bool implicit_guides = false;
        uint32_t position = 0;
        /* [temp.constr.decl]/3: its associated constraints, one
           expression (a requires-clause's and type-constraints' joined by
           &&) */
        Optional<ExpressionIndex> constraint;
        /* ... the constraint-expressions it is made of, as written, which
           a specialization's name encodes ([abi:mangle.template-arg]): a
           requires-clause's after the template-parameter-list, a function
           declaration's trailing one */
        Optional<ExpressionIndex> requires_clause, trailing_requires_clause;
        /* its run of `obligations` */
        ObligationIndex first_obligation;
        uint32_t obligation_count = 0;
        /* [over.match.class.deduct]/1: a class template's guides, the last
           one's place in Context::guides plus one (0: none) */
        uint32_t guides = 0;
        /* a guide's own: the constructor, or constructor template, whose
           constraints are its too */
        Optional<DeclarationIndex> guide_of;
        /* [ext:gnu_attributes]: a class template's, of the template itself */
        Optional<SymbolAttributesIndex> attributes;
    };
    /* [temp.spec]/4: a specialization: of `of`, for `arguments`, the
       declaration made */
    struct SpecializationRecord {
        DeclarationIndex of;
        Run<TemplateArgument> arguments;
        DeclarationIndex made;
        /* [temp.dep.type]/9.6: a template-id written with a dependent
           argument, not a specialization made: `made` is the template
           (the same arguments may name one of each: f<int>(x), x
           dependent) */
        bool written = false;
        /* ... how many of its last arguments are default ones, not written
           (a concept's or a variable template's) */
        uint16_t default_arguments = 0;
        /* [impl.clang]: ... of a class template's, how many the first
           template-id that names it leaves out (no part of its key) */
        Optional<uint16_t> left_out;
        /* [temp.constr.constr]: whether the constraints of its template
           are satisfied by its arguments, once asked */
        Optional<Satisfaction> satisfied;
    };
    /* what few functions have (one in ten of a large unit): a record of
       its own, made when the first of these is set */
    struct RareFunctionRecord {
        /* [dcl.spec.auto]/3: the declared one, with a placeholder, once
           return_type is deduced */
        Optional<StoredType> declared_return;
        /* ... /4: explicit ( constant-expression ), value-dependent */
        Optional<ExpressionIndex> explicit_condition;
        /* [dcl.decl]/4: a templated function's trailing requires-clause;
           [temp.constr.decl]/3: whether an instantiated member satisfies
           it, once asked */
        Optional<ExpressionIndex> trailing_requires_clause;
        uint32_t vtable_slot = 0;
        Run<DeclarationIndex> initialized;
        Run<ExpressionIndex> initializers;
        /* [ext:clang_deleted_function_message]: ": message" */
        Optional<Name> deleted_message;
        /* [temp.inst]/1: of a friend definition of a class template, the
           specialization it was made with */
        Optional<DeclarationIndex> friend_of_instance;
        /* [abi:closure-types]: the last closure type written in it */
        Optional<ClosureIndex> last_closure;
        /* [class.inhctor.init]: the base class's constructor it is in a
           class that inherits it */
        Optional<DeclarationIndex> inherited_from;
        /* [ext:gnu_attributes]: what is asked of its symbol, if anything */
        Optional<SymbolAttributesIndex> symbol;
        Optional<Satisfaction> satisfied;
        /* the compiler-declared builtin it is: its row of builtin_table and
           then x86_builtin_table, counted from 1 (0: none) */
        uint16_t builtin = 0;
        /* Function::header_instruction */
        X86Operation header_instruction = X86Operation::None;
        /* Function::library_builtin, of a declaration */
        BuiltinId library_builtin = BuiltinId::None;
        /* Function::is_replaceable_allocation (a byte: GCC 14 takes no
           designated initializer of a record with an enumeration's
           bit-field that has a default) */
        ReplaceableAllocation replaceable_allocation =
            ReplaceableAllocation::None;
    };
    struct FunctionRecord {
        StoredType return_type;
        FunctionParameters parameters, definition_parameters;
        Optional<ScopeIndex> parameter_scope;
        Optional<StatementIndex> body;
        /* [temp.spec]/4: the specialization it is, if one */
        Optional<SpecializationIndex> specialization;
        /* [temp.inst]/3: a member of a class template specialization: the
           template's member it was instantiated from */
        Optional<DeclarationIndex> instantiated_from;
        bool main : 1 = false;
        bool inline_ : 1 = false;
        /* a member first declared inline after its class's definition */
        bool inline_out_of_class : 1 = false;
        /* a member declared again after its class's definition */
        bool declared_outside : 1 = false;
        bool static_member : 1 = false;
        /* [dcl.fct.spec]/3: a constructor declared explicit */
        bool explicit_ : 1 = false;
        bool ineligible : 1 = false;
        /* [class.ctor]: a constructor; its ctor-initializer's
           mem-initializers ([class.base.init]): the base class or data
           member each initializes, and its initializer, in step */
        bool constructor : 1 = false;
        /* [class.virtual]/1: a virtual function, and its function slot in
           its class's virtual table ([abi:vtable-components]: a
           destructor's two from it); /4: marked final */
        bool virtual_ : 1 = false;
        bool final_ : 1 = false;
        /* its declaration says virtual, or override */
        bool virtual_written : 1 = false;
        bool override_written : 1 = false;
        /* a defaulted comparison whose definition is ill-formed, an error
           once it is used */
        bool ill_formed_comparison : 1 = false;
        /* ... whose errors are reported: it stays undefined */
        bool comparison_reported : 1 = false;
        /* [class.abstract]/2: declared with a pure-specifier */
        bool pure : 1 = false;
        /* [dcl.fct.def.delete]/1: defined as deleted */
        bool deleted : 1 = false;
        /* [dcl.attr.noreturn]/1: its first declaration says noreturn */
        bool noreturn_ : 1 = false;
        /* [class.conv.fct]/1: a conversion function to a placeholder type
           with an ill-formed trailing-return-type, which is what it returns
           ([impl.clang]) */
        bool return_known : 1 = false;
        /* [dcl.fct.def.coroutine]/1 */
        bool coroutine : 1 = false;
        /* [dcl.fct.def.default]/1: explicitly defaulted on its first
           declaration, so not user-provided (/5) */
        bool defaulted : 1 = false;
        /* ... after its first declaration: a copy or move member of a class
           template, each specialization's defined memberwise, or a
           comparison */
        bool defaulted_later : 1 = false;
        /* (its definition was looked at and had errors: it has no body, or
           a specialization's is what was left of it) */
        bool body_failed : 1 = false;
        bool failed_coroutine : 1 = false;
        bool diagnosed_body : 1 = false;
        /* [special]/1: implicitly declared (and defaulted); what the
           defaulted copy or move member is, once its class's subobjects
           were looked at ([class.copy.ctor], [class.copy.assign]):
           trivial; a deleted move, which overload resolution ignores;
           one whose analysis was refused */
        bool implicit_ : 1 = false;
        bool trivial : 1 = false;
        bool ignored : 1 = false;
        bool refused : 1 = false;
        bool atomic_copy : 1 = false;
        /* [temp.friend]/2: a friend definition's template pattern, in its
           parameters' region within the class and no member of it */
        bool befriended_pattern : 1 = false;
        /* [temp.friend]/9: ... of a friend template whose constraint names
           a parameter of a template around it */
        bool friend_names_enclosing : 1 = false;
        ConstexprKind constexpr_kind{};
        /* [temp.inst]/4: its definition, instantiated: a specialization's
           or a class template specialization's member's */
        Instantiation instantiation{};
        Explicitly explicitly{};
        Optional<RareFunctionIndex> rare;
    };
    struct VariableRecord {
        StoredType type;
        Optional<ExpressionIndex> initializer;
        bool constexpr_ = false;
        /* [dcl.inline]/3 */
        bool inline_ = false;
        /* [dcl.stc]/8: a data member declared mutable */
        bool mutable_ = false;
        /* [dcl.constinit] */
        bool constinit_ = false;
        bool copied_array = false;
        ThreadStorage thread_ = ThreadStorage::None;
        StorageDuration duration{};
        /* its initializer's constant value, once evaluated; of a
           non-static data member, its offset in bytes in its class
           ([abi:class-types]) */
        ConstantState constant = ConstantState::Unknown;
        /* of a bit-field ([class.bit]): its width (0: not one), and where
           its bits begin in the unit of its type at `value` */
        uint32_t bit_width : 24 = 0;
        uint32_t bit_shift : 8 = 0;
        /* [temp.static]/1: of a class template: defined outside it, and
           initialized there */
        bool defined_outside = false;
        bool initialized_outside = false;
        /* [temp.dep.expr]/3: declared as an array of unknown bound */
        bool completed_array = false;
        /* Variable::keeps_temporaries */
        bool keeps_temporaries = false;
        /* Variable::is_directly_initialized */
        bool directly_initialized = false;
        /* Variable::is_referenced */
        bool referenced = false;
        /* Variable::is_assigned_first */
        bool assigned_first = false;
        /* Variable::names_itself */
        bool names_itself = false;
        /* Variable::is_initializer_refused */
        bool initializer_refused = false;
        /* [temp.inst]/3: such a member's definition, instantiated */
        Instantiation instantiation{};
        Explicitly explicitly{};
        /* [temp.inst]/3: a member of a class template specialization: the
           template's member it was instantiated from */
        Optional<DeclarationIndex> instantiated_from;
        /* [temp.spec]/4: of a variable template's specialization */
        Optional<SpecializationIndex> specialization;
        /* [ext:gnu_attributes]: what is asked of its symbol, if anything */
        Optional<SymbolAttributesIndex> symbol;
        /* [temp.param]/8: a template parameter object's value */
        Optional<SpecializationIndex> parameter_object;
        uint64_t value = 0;
        /* [dcl.spec.auto]/1: the declared type of a templated variable that
           each instantiation deduces (`type` is dependent) */
        Optional<StoredType> placeholder;
        /* [dcl.struct.bind]: of a structured binding, the lvalue its name
           is (it has no object) */
        Optional<ExpressionIndex> binding;
        /* [basic.def]: where it is defined, when declared before */
        Optional<Location> defined_at;
    };
    Table<SymbolAttributesIndex, SymbolAttributes> symbol_attributes;
    Table<ExceptionSpecificationIndex, ExceptionSpecification>
        exception_specifications;
    Table<EnableIfIndex, EnableIf> enable_ifs;
    Optional<EnableIfIndex> last_condition;
    Table<ExpressionIndex, ExpressionRecord> expressions;
    Table<StatementIndex, StatementRecord> statements;
    List<StatementIndex> statement_lists;
    List<DeclarationIndex> variable_lists;
    List<ExpressionIndex> expression_lists;
    Table<DeclarationIndex, DeclarationRecord> declarations;
    /* the declarations of a scope by name (doc/PLAN-sema.md, "Lookup"):
       one table for the translation unit, whose value is the first
       declaration of the name in the scope; the rest follow it through
       DeclarationRecord::same_name, in declaration order.  A lookup in one
       scope costs a hash and a probe, not a walk of its members, and a
       small block scope costs no table of its own */
    using NameIndex =
        unordered_map<IndexPair<ScopeIndex, Name>, DeclarationIndex>;
    NameIndex names;
    /* ... the newest hidden declaration of a scope by its name, and a
       function's by its parameters' types too: a namespace has one
       operator== for each specialization that befriends one.  The older
       ones of the key follow through DeclarationRecord::next */
    struct HiddenKey {
        uint32_t number;
        friend constexpr bool operator==(HiddenKey, HiddenKey) = default;
        constexpr uint32_t hashed() const
        {
            return number;
        }
    };
    HiddenKey hidden_key(Name name) const;
    HiddenKey hidden_key(Name name, ParameterList types) const;
    HiddenKey hidden_key(Declaration hidden) const;
    unordered_map<IndexPair<ScopeIndex, HiddenKey>, DeclarationIndex>
        hidden_names;
    Optional<DeclarationIndex> newest_hidden(ScopeIndex in, HiddenKey key) const
    {
        auto known = hidden_names.find({in, key});
        if (known == hidden_names.end())
            return none_value;
        return known->second;
    }
    Table<LabelIndex, LabelRecord> labels;
    Table<AssemblyIndex, AssemblyRecord> assemblies;
    Table<AssemblyPartIndex, AssemblyPartRecord> assembly_parts;
    /* [stmt.label]/1: "Labels have their own name space" */
    unordered_map<IndexPair<ScopeIndex, Name>, LabelIndex> label_names;
    Table<FunctionRecordIndex, FunctionRecord> functions;
    Table<RareFunctionIndex, RareFunctionRecord> rare_functions;
    Table<ParameterIndex, ParameterRecord> parameters;
    Table<VariableRecordIndex, VariableRecord> variables;
    /* [ext:microsoft_calling_convention]: a type of a __ptr32 pointer was
       made: what CvQualifiers::narrow stands for */
    bool narrow_pointers = false;
    /* [ext:microsoft_declspec]: a property: its type and its accessors'
       names (none: not given) */
    struct PropertyRecord {
        StoredType type;
        Optional<Name> get, put;
    };
    Table<PropertyRecordIndex, PropertyRecord> properties;
    Table<ScopeIndex, ScopeRecord> scopes;
    /* the first declaration of `name` in the scope, if any */
    Optional<DeclarationIndex> names_first(ScopeIndex in, Name name) const
    {
        const ScopeRecord &here = scopes[in];
        const uint64_t bit = name.bit();
        if (!((here.names_present | here.names_pending) & bit))
            return none_value;
        bool waits = here.names_pending & bit;
        auto found = kept_in(names, {in, name});
        if (found || !waits || !pending_members)
            return found;
        /* (all those of a name are declared together: one that has a
           declaration waits for none) */
        (*pending_members).declare(in, name);
        return kept_in(names, {in, name});
    }
    /* ... which names_first then finds */
    void add_first_name(ScopeIndex in, Name name, DeclarationIndex made)
    {
        names.try_emplace({in, name}, made);
        scopes[in].names_present |= name.bit();
    }
    Table<NamespaceRecordIndex, NamespaceRecord> namespaces;
    Table<TemplateRecordIndex, TemplateRecord> templates;
    Table<ClassRecordIndex, ClassRecord> classes;
    Table<BaseIndex, BaseRecord> bases;
    Table<DependentBaseIndex, DependentBaseRecord> dependent_bases;
    Table<RedeclaredBaseIndex, RedeclaredBaseRecord> redeclared_bases;
    Table<FriendIndex, FriendRecord> friends;
    Table<UnnamedBitFieldIndex, UnnamedBitFieldRecord> unnamed_bit_fields;
    Table<DependentFriendIndex, DependentFriendRecord> dependent_friends;
    Table<ClosureIndex, ClosureRecord> closures;
    Table<CaptureIndex, CaptureRecord> captures;
    Table<ClosurePackIndex, ClosurePackRecord> closure_packs;
    Table<ClosureLevelIndex, ClosureLevelRecord> closure_levels;
    Table<UsingDirectiveIndex, UsingDirectiveRecord> using_directives;
    ModuleUnits module_units;
    bool seen_from(ModuleUnitNumber from, DeclarationIndex at) const;
    /* what a lookup found in more than one namespace, each one's
       declarations (LookupResult) */
    List<DeclarationIndex> found_together;
    Table<EnumerationRecordIndex, EnumerationRecord> enumerations;
    Table<EnumeratorRecordIndex, EnumeratorRecord> enumerators;
    /* a TypeTrait's keyword and types */
    struct TypeTraitRecord {
        Run<StoredType> arguments;
        TypeTraitKind trait{};
        /* __array_extent's dimension, where it is value-dependent */
        Optional<ExpressionIndex> operand;
    };
    Table<TypeTraitIndex, TypeTraitRecord> type_traits;
    /* a TypeTrait's, and those of a dynamic-exception-specification */
    List<StoredType> listed_types;
    Table<TemplateParameterIndex, TemplateParameter> template_parameters;
    List<TemplateArgument> template_arguments;
    /* [temp.deduct]/8: a partial specialization's or function template's
       alias template arguments the alias leaves out of the type, which must
       still be valid with the deduced arguments (void_t's) */
    struct Obligation {
        StoredType type;
        /* the parameter whose default template argument has it */
        Optional<uint32_t> default_of;
    };
    Table<ObligationIndex, Obligation> obligations;
    Table<SpecializationIndex, SpecializationRecord> specializations;
    /* [temp.spec]/4: the specializations by template and arguments
       (storage/specialization-keys.h) */
    HashIndex specialization_keys;
    /* [class.base.init]/9: a default member initializer that names its
       constructor's place, as the constructor uses it, by the member and
       the constructor (DeclarationIndex(): the implicit default one); the
       construction of a base that does, by the base and the constructor (the
       class: its implicit default one) */
    unordered_map<IndexPair<DeclarationIndex, DeclarationIndex>,
                  ExpressionIndex>
        bound_initializers;
    /* [temp.names]/7: what an initializer, default argument or
       noexcept-specifier's constrained aliases require, to be true where
       it is instantiated */
    unordered_map<ExpressionIndex, ExpressionIndex> initializer_checks;
    /* [temp.inst], [expr.prim.lambda.capture]/7: the variable or
       block-scope function a function's body has for a pattern's, by the pattern's and the function's
       declarations */
    unordered_map<IndexPair<DeclarationIndex, DeclarationIndex>,
                  DeclarationIndex>
        local_instances;
    /* Class::selected_default_constructor */
    unordered_map<DeclarationIndex, DeclarationIndex>
        selected_default_constructors;
    /* a default argument with lambda-expressions (the pattern's), of a
       function it was instantiated for: [temp.inst] once, so that each call
       has the same closure types */
    unordered_map<IndexPair<ExpressionIndex, DeclarationIndex>, ExpressionIndex>
        closure_arguments;
    /* [impl.clang]: the expression a concept-id's argument for a non-type
       parameter was written as, by the concept-id and the parameter: its
       symbol says Li1E of 1, whatever the parameter's type */
    struct ArgumentPosition {
        uint32_t number;
        friend bool operator==(ArgumentPosition, ArgumentPosition) = default;
        uint32_t hashed() const
        {
            return number;
        }
    };
    unordered_map<IndexPair<ExpressionIndex, ArgumentPosition>, ExpressionIndex>
        written_values;
    /* ... by the template-id's arguments, as first written: a constrained
       placeholder type keeps those alone */
    unordered_map<IndexPair<SpecializationIndex, ArgumentPosition>,
                  ExpressionIndex>
        first_written_values;
    /* [ext:clang_vla] the bounds a variable's declarator wrote, and those
       of a definition's parameters (by their scope), evaluated where the
       declaration or the function is */
    struct VariableBounds {
        DeclarationIndex of;
        ExpressionIndex bounds;
    };
    struct ParameterBounds {
        ScopeIndex of;
        ExpressionIndex bounds;
    };
    OwnedArray<VariableBounds> variable_bounds;
    OwnedArray<ParameterBounds> parameter_bounds;
    /* [temp.expl.spec]/16: a specialized member template and the explicit
       specialization's own head, a template nothing finds */
    struct SpecializedHead {
        DeclarationIndex of, head;
    };
    OwnedArray<SpecializedHead> specialized_heads;
    TypeInterner compound_types;
    WideConstants wide_constants;
    /* what a record of a constant of `type` keeps in its 64 bits, and the
       value it stands for (wide-constants.h) */
    uint64_t kept(StoredType type, ConstantValue value)
    {
        if (has_two_words(type.which()))
            return wide_constants.intern(value);
        return value.low;
    }
    ConstantValue constant_of(StoredType type, uint64_t record) const
    {
        if (has_two_words(type.which()))
            return wide_constants[record];
        return ConstantValue::of(record);
    }
};

/* the handle of an optional index */
template <typename H, typename I>
Optional<H> handle(const Storage &storage, Optional<I> index)
{
    if (!index)
        return none_value;
    return H(storage, *index);
}

} // namespace cplusplus::sema

/* (the accessors that read it, in line) */
#include "model-inline.h"
