/*
 * microsoft-mangling.h: the symbols of sema's entities for a target with
 * Microsoft's C++ ABI, by the grammar of doc/SPEC-msvc-mangling.md (its
 * labels are cited [msvc.*]).  symbol-name.h chooses between this and the
 * Itanium C++ ABI's (mangling.h).
 */
#pragma once

#include "microsoft-tables.h"

namespace cplusplus::sema
{

/* [msvc.special]: which function of a constructor or destructor */
enum class MicrosoftStructor : uint8_t {
    /* a constructor, or the destructor of a class without its virtual
       bases */
    Base,
    /* the destructor with the virtual bases, ?_D */
    Complete,
    /* ?_E */
    VectorDeleting,
};

/* [msvc.table]: the tables of a class */
enum class MicrosoftTable : uint8_t {
    Functions, /* the vftable, ??_7 */
    Bases,     /* the vbtable, ??_8 */
    /* of its run-time type information: the hierarchy's base classes (??_R2),
       the hierarchy (??_R3), and what the entry before a vftable points to
       (??_R4) */
    BaseArray,
    Hierarchy,
    ObjectLocator,
};

class MicrosoftMangler
{
  public:
    MicrosoftMangler(Context &context, common::Buffer *out)
        : context(context), out(out)
    {
    }
    /* the entity's symbol: its decorated name, or the identifier where it
       has none ([msvc.name]) */
    void symbol(Declaration entity);
    /* [msvc.name]: the guard of the `number`th static variable of a
       function, `local` */
    void static_guard(Variable local, uint32_t number);
    /* ... of 32 thread_local ones of a function, the `number`th such,
       `local` the first that has one; `shared` with other units */
    void thread_guard(Variable local, uint32_t number, bool shared);
    /* [msvc.initializer]: of the function that initializes `of`, or runs
       its destructor (`destroys`) */
    void initializer_symbol(Variable of, bool destroys);
    /* ... that runs the destructor of the temporary with this symbol */
    void temporary_exit_symbol(std::string_view temporary);
    /* ... of a constructor or destructor */
    void structor_symbol(Function function, MicrosoftStructor which);
    /* ... of the implicitly-defined default constructor or the destructor
       of `c` */
    void implicit_member_symbol(Class c, bool destructor,
                                MicrosoftStructor which);
    /* [msvc.table]: of a table of `c`, one of several told apart by `path` */
    void table_symbol(MicrosoftTable table, Class c,
                      CheckedSpan<const Class> path);
    /* ... of a type's descriptor, ??_R0, and of a base class's, ??_R1 */
    void type_descriptor_symbol(Type of);
    void base_descriptor_symbol(Class base, const MicrosoftBase &where);
    /* ... of the thunk of a vftable's entry */
    void thunk_symbol(const FunctionTableEntry &entry);
    /* ... of the function that calls `function`, `entry` bytes from the
       start of the object's vftable: what a pointer to it holds */
    void table_call_symbol(Function function, uint32_t entry);
    /* [msvc.throw]: a type in the name of what a throw of it is described
       by; and of the function of one parameter, `reference`, that copies an
       object of `c` with a constructor that has more, ??_O */
    void thrown_type(Type of);
    void copy_closure_symbol(Class c, Type reference);
    /* a type's name in its type descriptor, `.` and the type */
    void type_name(Type of);
    /* the symbol written names an entity unique to the translation unit
       ([basic.link]) */
    bool unit_local() const
    {
        return names_unit_local;
    }

  private:
    /* what is written of a type's own cv-qualifiers ([msvc.cv]) */
    enum class Qualified : uint8_t {
        Drop,   /* nothing: a parameter's, or written after */
        Keep,   /* the code before the type: a pointee's */
        Escape, /* $$C before a qualified one: a template argument's */
        Result, /* ? before a qualified one or a class: a return type's */
    };
    bool is_decorated(Declaration entity) const;
    void identifier(Declaration entity);
    void decorated(Declaration entity);
    /* [msvc.name] */
    void name(Declaration entity);
    void scopes(Declaration entity);
    void local_scope(Declaration entity);
    void unqualified_name(Declaration entity);
    void plain_name(Declaration entity);
    void closure_name(Closure closure);
    void unnamed_type_name(Declaration entity);
    void operator_name(Name name);
    uint32_t block_of(Declaration entity);
    void source_name(std::string_view identifier);
    void source_name(Name identifier);
    /* ?$name@ arguments, with back references of its own */
    void template_name(Specialization specialization, Declaration entity);
    void template_arguments(Specialization specialization);
    /* (`in_function`: of a function template) */
    void template_argument(Specialization of, uint32_t i,
                           const TemplateParameter &parameter,
                           bool in_function);
    void value_argument(Type of, ConstantValue held,
                        const TemplateParameter &parameter, bool in_function);
    void address(ConstantAddress address, Type of);
    /* `in_object`: in an object of class type */
    bool is_whole_object(ConstantAddress address, Type of) const;
    void subobject_address(ConstantAddress address, Type of, bool in_object);
    void member_address(MemberPointerType of, uint64_t held);
    void null_member_pointer(MemberPointerType of, bool in_function);
    /* the value of an object of class type or of a subobject of one */
    void object_value(Type of, Specialization values, uint32_t first,
                      bool typed);
    void element_values(Type element, Type of, Specialization values,
                        uint32_t first);
    void scalar_value(Type of, ConstantValue held, bool typed);
    void parameter_object(Variable object);
    void floating(Type of, ConstantValue held);
    /* [msvc.function] */
    void function_encoding(Function function, bool decorated);
    void function_class(Function function);
    void function_signature(Function function);
    /* (`returns`: what it returns is written as that function's) */
    void function_type(FunctionType function, bool member = false,
                       Optional<Type> declared = none_value);
    void this_qualifiers(FunctionQualifiers of);
    void convention(CallingConvention of);
    void return_type(Function function);
    void placeholder_return(Type written, Type deduced, Qualified qualified);
    bool function_placeholder_return(Type written, Type deduced);
    void parameter(Type of, ParameterAdjustment adjustment);
    void pass_object_size(uint8_t object_size);
    /* [msvc.object] */
    void variable_encoding(Variable variable);
    /* [msvc.fundamental], [msvc.named], [msvc.cv] */
    void type(Type written, Qualified qualified);
    void compound_type(Type written);
    void fundamental_type(FundamentalType of);
    void array_type(ArrayType array);
    void vector_type(VectorType vector);
    void address_space_type(Type pointee);
    void class_type(Declaration named);
    void qualifiers(CvQualifiers cv, bool member);
    void pointer_letter(CvQualifiers cv);
    void pointer_extension(CvQualifiers cv, Optional<Type> pointee);
    /* a type of the compiler's own: `letter`, a name, that of __clang
       around it */
    void artificial_type(std::string_view letter, std::string_view name,
                         bool in_clang);
    void number(common::UInt128 magnitude, bool negative = false);
    void signed_number(int64_t value);
    /* the 32 bits of `value`, unsigned */
    void word(int64_t value);
    void number_of(Type of, ConstantValue held);
    void text(std::string_view characters);
    void refuse(const char *label, const char *what);

    /* [msvc.name]: the first ten names written and the first ten encodings
       of parameters longer than one character, which a digit stands for
       from then on */
    struct References {
        struct Written {
            size_t first = 0, length = 0;
        };
        struct Parameter {
            StoredType type;
            ParameterAdjustment adjustment = ParameterAdjustment::None;
            uint8_t object_size = 0;
            friend bool operator==(const Parameter &,
                                   const Parameter &) = default;
        };
        std::array<Written, 10> names{};
        std::array<Parameter, 10> parameters{};
        uint32_t name_count = 0, parameter_count = 0;
    };
    /* the digit of a parameter written before: false when it is not */
    bool referenced(const References::Parameter &wanted);
    void remember(const References::Parameter &written);
    /* the template-ids written, each the same wherever it is: the arguments
       of one may hold it many times over */
    struct TemplateId {
        DeclarationIndex of;
        size_t first = 0, length = 0;
    };
    OwnedBuffer template_ids;
    OwnedArray<TemplateId> written_ids;

    Context &context;
    common::Buffer *out;
    References references;
    /* the function whose own variant is named */
    Optional<Function> structor;
    MicrosoftStructor variant = MicrosoftStructor::Base;
    bool names_unit_local = false;
    /* where the entity symbol() names is declared */
    Optional<Location> named_at;
};

} // namespace cplusplus::sema
