/*
 * diagnostics.h: the errors analysis reports, as clang prints one
 * (doc/PLAN-sema.md, "Context"): an ill-formed program, or what sema
 * refuses; each makes the Failed a rule returns (analysed.h).
 */
#pragma once

#include "../diagnostic-sink.h"
#include "analysed.h"
#include "diagnostic-text.h"
#include "source.h"

namespace cplusplus::sema
{

/* [impl.sema] one failure as it was reported (doc/PLAN-sema-recovery.md,
   SR2); `trapped`: a Trap was open, the path speculative */
struct FailureRecord {
    Location at;
    const char *subclause;
    Failure why;
    bool trapped;
};

/* clang: a data member by its name, an anonymous union or struct by its
   class: "(anonymous struct at FILE:LINE:COL)" */
struct FieldName {
    DataMember member;
};
/* a diagnostic's arguments, besides a Type, a Name, text and an integer
   (common::Int128, in decimal): a value of the model of a type of that
   signedness, a value with its digits grouped by ' (clang's -Winteger-
   overflow), and a floating-point value printed to `digits` significant
   digits (DiagnosticText::append_floating) */
struct ModelInteger {
    uint64_t value;
    bool is_signed;
};
struct GroupedInteger {
    common::Int128 value;
};
/* a value of the integral or enumeration type `type`, without digit
   groups */
struct ShownInteger {
    ConstantValue value;
    FundamentalType type;
};
struct FloatingValue {
    double value;
    unsigned digits;
};
/* [impl.clang] a function template specialization's arguments by its
   template's parameter names, "T = int, U = char" */
struct TemplateBindings {
    Specialization of;
};
/* a member's name, not qualified: a conversion function's with the type it
   converts to, "operator int" */
struct MemberName {
    Declaration of;
};

/* [impl.clang] how a class or enumeration is named where the diagnostics'
   spelling is not the one wanted (__PRETTY_FUNCTION__'s): the type at the
   bottom of a declarator */
class TypeNaming
{
  public:
    virtual void append(DiagnosticText &out, Declaration named) const = 0;
    /* ... before a :: */
    virtual void append_scope(DiagnosticText &out, Declaration scope) const = 0;
    /* the value of pointer or reference type `type` that names `named`, or a
       subobject of it: a template argument or, `nested`, in one */
    virtual void append_referent(DiagnosticText &out, Type type,
                                 ConstantValue value, Declaration named,
                                 bool nested) const = 0;

  protected:
    ~TypeNaming() = default;
};

/* how many arguments of a specialization its name is printed with */
class ShownArguments
{
  public:
    virtual uint32_t count(Specialization s) const = 0;

  protected:
    ~ShownArguments() = default;
};

/* [lex.icon]/2 Table 8's suffix of a literal of `type`, as clang prints it
   ("": int's or a type without one) */
const char *integer_suffix(FundamentalType type);

/* one of the character types of [basic.fundamental]/7, /8 */
bool is_character(FundamentalType type);

/* [lex.ccon]: the character-literal of `type` with the value `v`, as clang
   prints it */
void append_character(DiagnosticText &out, uint64_t v, FundamentalType type);

/* (a SourceReader: a diagnostic is at a place in the source) */
class Diagnostics : public SourceReader
{
  public:
    Diagnostics(TokenStream &tokens, DiagnosticSink &sink)
        : SourceReader(tokens), sink(sink)
    {
    }
    /* a template's specialization is being made (or a substitution of one is
       under way): the declarations met are the specialization's, no longer the
       template's */
    bool instantiating = false;

  protected:
    /* the module units there are, once there is another than this */
    Optional<const ModuleUnits &> units;

  public:
    /* the integer of `type` as a message's argument */
    static ShownInteger shown_integer(ConstantValue value, FundamentalType type)
    {
        return {.value = value, .type = type};
    }
    /* a constant of the arithmetic type `type`, spelled as a message shows
       it */
    void append_value(DiagnosticText &out, ConstantValue value,
                      FundamentalType type) const;
    /* [impl.clang] `value` of the integral or enumeration type `type` as a
       template-argument: a character's literal, an enumerator, a number;
       `typed`: with its type, 1U or (short)1, as a parameter of placeholder
       type needs it to tell arguments apart */
    void append_integral_argument(DiagnosticText &out, ConstantValue value,
                                  Type type, bool typed) const;
    /* [impl.clang] the i-th argument of `s`, a value of no integral type */
    void append_other_argument(DiagnosticText &out, Specialization s,
                               uint32_t i) const;
    /* sema has no rule yet for `what`, of [subclause] */
    [[gnu::cold]] Failed not_yet(SyntaxRef at, const char *subclause,
                                 const char *what);
    [[gnu::cold]] Failed not_yet(SyntaxElement at, const char *subclause,
                                 const char *what);
    [[gnu::cold]] Failed not_yet(Location at, const char *subclause,
                                 const char *what);
    /* the program violates [rule]: `message` */
    [[gnu::cold]] Failed ill_formed(SyntaxElement at, const char *rule,
                                    const char *message);
    [[gnu::cold]] Failed ill_formed(Location at, const char *rule,
                                    const char *message);
    /* ... with "did you mean" or the name that nothing declares
       (DiagnosticSink::Report) */
    struct NameHint {
        const char *replacement = {};
        const char *undeclared = {};
    };
    [[gnu::cold]] Failed ill_formed(Location at, const char *rule,
                                    const char *message, NameHint hint);
    /* a warning of clang's group -W`group` ("": of none) at `at`: `message` (no
       failure: analysis goes on, also when -Werror makes it an error) */
    [[gnu::cold]] void warning(Location at, const char *group,
                               const char *message);
    /* ... that is off unless the options name its group (clang's
       DefaultIgnore) */
    [[gnu::cold]] void optional_warning(Location at, const char *group,
                                        const char *message);
    template <typename... Arguments>
    [[gnu::cold, gnu::noinline]] void
    optional_warning(Location at, const char *group, const char *pattern,
                     const Arguments &...arguments)
        requires(sizeof...(Arguments) > 0)
    {
        DiagnosticText message;
        format(message, pattern, arguments...);
        optional_warning(at, group, message.text());
    }
    /* ... whether the command line turned it on (a pragma's region is not
       asked: for a check that reads the whole unit) */
    bool enables(const char *group) const;
    /* ... of an extension, clang's ExtWarn: an error by -pedantic-errors */
    [[gnu::cold]] void extension_warning(Location at, const char *group,
                                         const char *message);
    /* ... clang's Extension: a warning by -pedantic only */
    [[gnu::cold]] void pedantic_extension(Location at, const char *group,
                                          const char *message);
    /* ... that is an error unless the options say otherwise (clang's ExtWarn
       of DefaultError): analysis goes on, but a substitution fails */
    [[gnu::cold]] Checked extension_error(Location at, const char *group,
                                          const char *message);
    /* a note to the diagnostic before it, at `at` */
    [[gnu::cold]] void note(Location at, const char *message);
    /* the same, of a message made of `pattern` with each {} the next of
       `arguments` (none allocated: the text is a buffer of the stack); at
       least one argument, so that a message alone is never a pattern */
    template <typename At, typename... Arguments>
    [[gnu::cold, gnu::noinline]] Failed
    ill_formed(At at, const char *rule, const char *pattern,
               const Arguments &...arguments)
        requires(sizeof...(Arguments) > 0)
    {
        /* (a Trap's message is read by a Trapped alone) */
        if (errors_trapped() && !explained)
            return ill_formed(at, rule, pattern);
        DiagnosticText message;
        format(message, pattern, arguments...);
        return ill_formed(at, rule, message.text());
    }
    template <typename... Arguments>
    [[gnu::cold, gnu::noinline]] void warning(Location at, const char *group,
                                              const char *pattern,
                                              const Arguments &...arguments)
        requires(sizeof...(Arguments) > 0)
    {
        DiagnosticText message;
        format(message, pattern, arguments...);
        warning(at, group, message.text());
    }
    template <typename... Arguments>
    [[gnu::cold, gnu::noinline]] void
    extension_warning(Location at, const char *group, const char *pattern,
                      const Arguments &...arguments)
        requires(sizeof...(Arguments) > 0)
    {
        DiagnosticText message;
        format(message, pattern, arguments...);
        extension_warning(at, group, message.text());
    }
    template <typename... Arguments>
    [[gnu::cold, gnu::noinline]] void
    pedantic_extension(Location at, const char *group, const char *pattern,
                       const Arguments &...arguments)
        requires(sizeof...(Arguments) > 0)
    {
        DiagnosticText message;
        format(message, pattern, arguments...);
        pedantic_extension(at, group, message.text());
    }
    template <typename... Arguments>
    [[gnu::cold, gnu::noinline]] Checked
    extension_error(Location at, const char *group, const char *pattern,
                    const Arguments &...arguments)
        requires(sizeof...(Arguments) > 0)
    {
        DiagnosticText message;
        format(message, pattern, arguments...);
        return extension_error(at, group, message.text());
    }
    template <typename... Arguments>
    [[gnu::cold, gnu::noinline]] void note(Location at, const char *pattern,
                                           const Arguments &...arguments)
        requires(sizeof...(Arguments) > 0)
    {
        DiagnosticText message;
        format(message, pattern, arguments...);
        note(at, message.text());
    }
    /* `pattern` appended to `out`, each {} the next of `arguments` */
    template <typename... Arguments>
    void format(DiagnosticText &out, const char *pattern,
                const Arguments &...arguments) const
    {
        const char *rest = pattern;
        (format_hole(out, rest, arguments), ...);
        out.append(rest);
    }
    /* [impl.clang] the type as clang prints it in a diagnostic: `int *`,
       `const int *const`, `int[3]`, `int (*)(int)` */
    void append_type(DiagnosticText &out, Type type) const;
    /* ... its classes and enumerations named by it (none: as here) */
    Optional<const TypeNaming &> naming;
    /* ... the defaults its last arguments are left out (none: with all) */
    Optional<const ShownArguments &> shown;
    /* a template argument of class type is told with its values, "N<P{1, 2}>"
       (a message leaves them out, "N<P{...}>") */
    bool object_arguments_whole = false;
    /* clang's -g: "A<B<int> >", an enumerator "(E)0", bounded by nothing */
    bool debug_names = false;
    void append_name(DiagnosticText &out, Name name) const
    {
        size_t length = 0;
        const char *text = spelling(name, &length);
        out.append(text, length);
    }
    /* [class.conv.fct]/1: a conversion function's conversion-type-id, after
       `operator`; of another declaration nothing */
    void append_conversion_type(DiagnosticText &out, Declaration d) const;
    /* a specialization of itself twice, nested, doubles its name at each
       level: arguments past this many bytes are left out */
    static constexpr size_t name_bound = 1 << 16;
    /* a specialization's template-argument-list, "<int, 3>" */
    void append_template_arguments(DiagnosticText &out, Specialization s) const;
    /* a class's, if any: of an explicit specialization, as its declaration
       has them ([impl.clang]) */
    void append_class_arguments(DiagnosticText &out, Class c) const;
    /* ... its argument `i`, no pack */
    void append_template_argument(DiagnosticText &out, Specialization s,
                                  uint32_t i) const;
    /* a class with its arguments' types said too: "A<char, 1UL>" */
    void append_typed_class(DiagnosticText &out, Class c) const;
    /* ... as the type of what `declarator` declares */
    void append_declaration(DiagnosticText &out, Type type,
                            const DiagnosticText &declarator) const;
    /* [impl.clang] a declaration's name as clang prints it, qualified by
       the namespaces and classes it is a member of: `N::J`, `N::S` */
    /* "(unnamed struct at FILE:LINE:COL)", "(lambda at ...)" */
    void append_unnamed(DiagnosticText &out, Declaration d) const;
    void append_qualified_name(DiagnosticText &out, Declaration d) const;
    /* how many errors were reported */
    uint32_t errors() const
    {
        return error_count;
    }
    /* [impl.sema] a refusal that follows from an earlier one (a name
       whose declaration was refused): counted, not reported again */
    Failed refused_quietly(uint32_t origin = 0)
    {
        refusal_count++;
        return {Failure::Unsupported, origin};
    }
    /* the origin of the refusal reported last, 0 before one */
    uint32_t last_refusal() const
    {
        return refusal_origin;
    }
    /* ... of the report made last, an error or a refusal */
    uint32_t last_report() const
    {
        return records.size();
    }
    /* the report `origin` names (not 0) */
    const FailureRecord &failure_record(uint32_t origin) const
    {
        VCHECK(origin != 0 && origin <= records.size());
        return records[origin - 1];
    }
    /* what failed is ill-formed, or names what is: no refusal is its
       origin */
    bool stems_from_error(Failed failed) const
    {
        return failed.why == Failure::Diagnosed || failed.origin == 0 ||
               failure_record(failed.origin).why == Failure::Diagnosed;
    }
    /* an error now is a Trap's */
    bool errors_trapped() const
    {
        return trapping > 0;
    }
    /* the error reported next is that a deleted function was chosen, or one
       not accessible ([class.access]/4: overload resolution is over) */
    void deleted_chosen()
    {
        deleted_error = trapped_count + 1;
        deleted_depth = trapping;
    }
    /* the error reported next is that no function was viable, or none best */
    void none_chosen()
    {
        unchosen_error = trapped_count + 1;
        deleted_depth = trapping;
    }
    /* how many refusals (not_yet) were reported */
    uint32_t refusals() const
    {
        return refusal_count;
    }
    /* a Trap is open and something failed in it: what is analysed now
       cannot change its answer, and [temp.deduct]/7 has the substitution
       stop there, in lexical order.  A traversal asks this once, on entry
       (operand_of_target), so that no rule does */
    bool doomed() const
    {
        return trapping != 0 && (trapped_count != innermost_trapped ||
                                 refusal_count != innermost_refused);
    }
    /* the failure that doomed it, again: nothing is reported */
    Failed doomed_failure() const
    {
        if (refusal_count != innermost_refused)
            return {Failure::Unsupported, refusal_origin};
        return {Failure::Diagnosed};
    }
    /* [temp.deduct]/8, [temp.constr.atomic]/3: whether a deduction succeeds
       or a constraint is satisfied: once that is known, the errors trapped
       on the way are its answer, and an enclosing Trap does not see them */
    class Question
    {
      public:
        explicit Question(Diagnostics &d) : d(d), before(d.trapped_count)
        {
        }
        Question(const Question &) = delete;
        Question &operator=(const Question &) = delete;
        template <typename Answer> Answer settled(Answer answer)
        {
            if (answer)
                d.answered(before);
            return answer;
        }

      private:
        Diagnostics &d;
        uint32_t before;
    };

    /* [temp.constr.atomic]/3, [temp.deduct]/8: while one lives, an error
       is not reported but counted (trapped()); a refusal still is */
    /* (a Trap is open: what is reported now is a substitution's) */
    bool is_trapping() const
    {
        return trapping != 0;
    }
    class Trap
    {
      public:
        explicit Trap(Diagnostics &d)
            : d(d), before(d.trapped_count), outer_trapped(d.innermost_trapped),
              outer_refused(d.innermost_refused)
        {
            d.innermost_trapped = d.trapped_count;
            d.innermost_refused = d.refusal_count;
            d.trapping++;
        }
        ~Trap()
        {
            d.trapping--;
            d.innermost_trapped = outer_trapped;
            d.innermost_refused = outer_refused;
        }
        Trap(const Trap &) = delete;
        Trap &operator=(const Trap &) = delete;
        /* an error was trapped */
        bool sprung() const
        {
            return d.trapped_count != before;
        }
        /* its last error was that overload resolution chose a deleted or
           an inaccessible function, not one inside a trap in it */
        bool chose_deleted() const
        {
            return sprung() && d.deleted_error == d.trapped_count &&
                   d.deleted_depth == d.trapping;
        }
        bool chose_none() const
        {
            return sprung() && d.unchosen_error == d.trapped_count &&
                   d.deleted_depth == d.trapping;
        }
        /* its errors were an answer: an enclosing trap does not see them */
        void answered()
        {
            d.answered(before);
        }

      private:
        Diagnostics &d;
        uint32_t before;
        uint32_t outer_trapped;
        uint32_t outer_refused;
    };

    /* [impl.clang]: while one lives, what the first error a Trap opened next
       traps would have said, for the note that explains the answer */
    class Trapped
    {
      public:
        explicit Trapped(Diagnostics &d) : d(d), outer(d.explained)
        {
            d.explained = *this;
        }
        ~Trapped()
        {
            d.explained = outer;
        }
        Trapped(const Trapped &) = delete;
        Trapped &operator=(const Trapped &) = delete;
        Optional<Location> at() const
        {
            return where;
        }
        const char *text() const
        {
            return message.text();
        }

      private:
        friend class Diagnostics;
        Diagnostics &d;
        Optional<Trapped &> outer;
        Optional<Location> where;
        DiagnosticText message;
    };

    /* [temp.deduct]/8: "invalid types and expressions ... in the immediate
       context" alone fail a deduction: while one lives, inside whatever
       Traps, errors are reported (a definition instantiated for a
       substitution) */
    class Reported
    {
      public:
        explicit Reported(Diagnostics &d)
            : d(d), trapping(d.trapping), trapped(d.trapped_count),
              deleted(d.deleted_error), unchosen(d.unchosen_error),
              depth(d.deleted_depth), explained(d.explained)
        {
            d.trapping = 0;
            d.explained = none_value;
        }
        /* (what the traps made inside have trapped is theirs: an enclosing
           one does not see it) */
        ~Reported()
        {
            d.trapping = trapping;
            d.trapped_count = trapped;
            d.deleted_error = deleted;
            d.unchosen_error = unchosen;
            d.deleted_depth = depth;
            d.explained = explained;
        }
        Reported(const Reported &) = delete;
        Reported &operator=(const Reported &) = delete;

      private:
        Diagnostics &d;
        uint32_t trapping;
        uint32_t trapped;
        uint32_t deleted;
        uint32_t unchosen;
        uint32_t depth;
        Optional<Trapped &> explained;
    };

  private:
    template <typename Argument>
    void format_hole(DiagnosticText &out, const char *&rest,
                     const Argument &argument) const
    {
        const char *hole = strstr(rest, "{}");
        VCHECK(hole);
        out.append(rest, static_cast<size_t>(hole - rest));
        append_argument(out, argument);
        rest = hole + 2;
    }
    void append_argument(DiagnosticText &out, Type type) const
    {
        append_type(out, type);
    }
    void append_argument(DiagnosticText &out, const char *text) const
    {
        out.append(text);
    }
    void append_argument(DiagnosticText &out, Name name) const
    {
        /* [class.dtor]/1: a destructor is spelled ~ class-name */
        if (name.is_destructor())
            out.append("~");
        append_name(out, name);
    }
    /* (clang names a specialization with its arguments) */
    void append_argument(DiagnosticText &out, Declaration d) const;
    void append_argument(DiagnosticText &out, common::Int128 value) const
    {
        out.append_integer(value, '\0');
    }
    void append_argument(DiagnosticText &out, ModelInteger value) const
    {
        out.append_integer(value.value, value.is_signed);
    }
    void append_argument(DiagnosticText &out, GroupedInteger value) const
    {
        out.append_integer(value.value, '\'');
    }
    void append_argument(DiagnosticText &out, ShownInteger given) const
    {
        append_value(out, given.value, given.type);
    }
    void append_argument(DiagnosticText &out, FloatingValue value) const
    {
        out.append_floating(value.value, value.digits);
    }
    void append_argument(DiagnosticText &out, FieldName field) const
    {
        if (auto c = field.member.anonymous_class())
            append_qualified_name(out, *c);
        else
            append_argument(out, field.member.name());
    }
    void append_argument(DiagnosticText &out, TemplateBindings bindings) const;
    void append_argument(DiagnosticText &out, MemberName name) const
    {
        append_argument(out, name.of.name());
        append_conversion_type(out, name.of);
    }
    /* a function type's cv-qualifier-seq and ref-qualifier: "const &" */
    void append_argument(DiagnosticText &out, FunctionQualifiers of) const;
    Failed record(Location at, const char *subclause, Failure why)
    {
        records.append({.at = at,
                        .subclause = subclause,
                        .why = why,
                        .trapped = trapping != 0});
        uint32_t origin = records.size();
        if (why == Failure::Unsupported)
            refusal_origin = origin;
        return {why, origin};
    }
    void warn(Location at, const DiagnosticNature &d, const char *message);
    bool shows_warning(Location at, const char *group) const;
    DiagnosticSink &sink;
    /* the last warning was not shown: nor are the notes to it */
    bool notes_dropped = false;
    OwnedArray<FailureRecord> records;
    uint32_t refusal_origin = 0;
    uint32_t trapping = 0;
    Optional<Trapped &> explained;
    /* an error is trapped */
    void trap(Location at, const char *message);
    /* the counts when the innermost Trap opened */
    uint32_t innermost_trapped = 0;
    uint32_t innermost_refused = 0;
    void answered(uint32_t trapped_before)
    {
        if (trapped_count == trapped_before)
            return;
        trapped_count = trapped_before;
        /* (the counts after it are given out again) */
        deleted_error = 0;
        unchosen_error = 0;
    }
    uint32_t trapped_count = 0;
    uint32_t deleted_error = 0;
    uint32_t unchosen_error = 0;
    uint32_t deleted_depth = 0;
    uint32_t error_count = 0;
    uint32_t refusal_count = 0;
};

} // namespace cplusplus::sema
