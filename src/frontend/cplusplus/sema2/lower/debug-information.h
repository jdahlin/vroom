/*
 * debug-information.h: what -g says of the program the lowering builds
 * (doc/PLAN-debuginfo.md): each entity's name, scope and type, the variables
 * of each function and where they are, its blocks, and the place of each
 * statement.  The code generator writes DWARF from the records of its unit,
 * C's types and symbols, which are made here beside back-end.cpp's; without
 * -g none is, and the code is the same.
 */
#pragma once

#include <stdint.h>

#include <array>
#include <string_view>

#include "codegen/gen.h"
#include "frontend/cplusplus/optional.h"
#include "frontend/cplusplus/owned.h"
#include "../model/class.h"
#include "../model/enumeration.h"
#include "../model/function.h"
#include "../model/type.h"
#include "../model/variable.h"
#include "../context/context.h"
#include "back-end.h"

namespace cplusplus::sema2
{

class DebugInformation
{
  public:
    DebugInformation(Context &context, BackEnd &back_end);

    /* a variable of static storage duration this unit defines, `made`;
       `within`: the function whose static local it is */
    void object(Symbol made, Variable v, Optional<Symbol> within);

    /* the function `made` is built next; `shown`: it has debug information
       ([ext:gnu_attributes]: one declared nodebug has none) */
    void begin(Symbol made, bool shown);
    /* ... its object parameter, of class `of`, then its other parameters in
       order: `at` as variable()'s, none for one without a name */
    void object_parameter(Class of, CvQualifiers qualifiers,
                          codegen::gen::Value value,
                          codegen::gen::FunctionBuilder &b);
    void parameter(Type type);
    void parameter(Variable v, codegen::gen::Value at, bool indirect,
                   codegen::gen::FunctionBuilder &b);
    /* ... after them: it is `f`, whose body is at `where` */
    void define(Function f, Location where);

    /* a variable of the function's is at `at` from here on: a slot, or
       (`indirect`) any address */
    void variable(Variable v, codegen::gen::Value at, bool indirect,
                  codegen::gen::FunctionBuilder &b);
    /* the code built next is of what is written at `where` */
    void place(Location where, codegen::gen::FunctionBuilder &b);
    /* a block with variables of its own begins, ends */
    void enter()
    {
        event(codegen::gen::debug_event::Enter, 0);
    }
    void leave()
    {
        event(codegen::gen::debug_event::Leave, 0);
    }
    /* what the code generator needs of the function built */
    void finish(codegen::gen::NamedBlocks &named);

  private:
    /* a type of the unit's (cc::AstQualifiedType) */
    using RecordedType = uint32_t;
    struct RecordedClass {
        RecordedType type = 0;
        bool completed = false;
        bool awaited = false;
    };
    void event(uint32_t kind, uint32_t payload);
    /* the variable's symbol: its name, its type and what it refers to */
    uint32_t local(const char *name, size_t length, Type type, bool parameter);
    uint32_t local(Variable v, bool parameter);
    void slot(uint32_t symbol, codegen::gen::Value at, bool indirect,
              codegen::gen::FunctionBuilder &b);
    void name_and_scope(Symbol made, Declaration entity);
    void debug_type(uint32_t symbol, Type type);
    /* a base class subobject or data member; `kind`: cc::AstDebug* */
    struct Member {
        RecordedType type = 0;
        int kind = 0;
        const char *name = "";
        size_t length = 0;
        uint64_t bit_offset = 0;
        int32_t bit_width = -1;
    };

    /* what is said of a class: all, after the one being described, or its
       name alone, unless another says more */
    enum class Described : uint8_t { Now, Later, Named };

    /* a class or enumeration, of the name it has in its namespace */
    void append_member_name(DiagnosticText &out, Declaration entity) const;
    void append_name(DiagnosticText &out, Declaration entity) const;
    void append_namespaces(DiagnosticText &out, Declaration entity) const;

    void append_arguments(DiagnosticText &out, Specialization of) const;

    /* `type`, every class it names completed */
    RecordedType recorded(Type type);
    void complete_named();
    /* (behind a pointer a class is described later: it may have the one
       being completed as a member) */
    RecordedType type_of(Type type, Described how);
    RecordedType unqualified_type(Type type, Described how);
    RecordedType fundamental(FundamentalType which);
    RecordedType bytes(uint64_t count);
    RecordedType character(uint32_t which, std::string_view name,
                           FundamentalType type);
    RecordedType represented(FundamentalType which);
    RecordedType class_type(Class c, Described how);
    RecordedType enumeration_type(Enumeration e);
    /* `object`: the type of `this`, a member function's first parameter */
    RecordedType function_type(FunctionType function,
                               Optional<RecordedType> object, Described how);
    uint32_t string(const DiagnosticText &text);
    uint32_t string(Name name);
    void template_arguments(OwnedArray<cc::AstDebugChild> &out,
                            Specialization s);
    void template_argument(OwnedArray<cc::AstDebugChild> &out, Specialization s,
                           uint32_t i, uint32_t name);
    void describe_children(Class c, RecordedType made, bool whole);
    cc::AstDebugChild static_member(Variable v);
    RecordedType member_function_pointer();
    void complete(Class c);
    Member data_member(DataMember member, Name name);
    Member captured(const Capture &capture);
    void virtual_bases(Class c, RecordedType made);
    void lay_out(RecordedType made, const OwnedArray<Member> &members,
                 ObjectLayout layout);

    Context &context;
    cc::Unit &unit;
    /* -g; -O0, where every variable keeps its place in the frame */
    bool enabled;
    bool keeps_variables;
    Table<DeclarationIndex, RecordedClass> classes;
    Table<DeclarationIndex, RecordedType> enumerations;
    OwnedArray<Class> named_only;
    RecordedType pair_of_words = 0;
    std::array<RecordedType, 4> characters{};

    /* of the function being built */
    Optional<Symbol> building;
    bool shown = false;
    Optional<RecordedType> this_type;
    OwnedArray<uint32_t> parameters;
    OwnedArray<uint32_t> events;
};

/* a statement's block: what its init-statement or condition declares */
class DebugBlock
{
  public:
    explicit DebugBlock(DebugInformation &debug) : debug(debug)
    {
        debug.enter();
    }
    ~DebugBlock()
    {
        debug.leave();
    }
    DebugBlock(const DebugBlock &) = delete;
    DebugBlock &operator=(const DebugBlock &) = delete;

  private:
    DebugInformation &debug;
};

} // namespace cplusplus::sema2
