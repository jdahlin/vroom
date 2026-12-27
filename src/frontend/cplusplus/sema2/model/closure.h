/*
 * closure.h: [expr.prim.lambda.closure] what a lambda-expression's class has
 * beyond a class: its captures, its function call operator, and where it is
 * written, which its name in a symbol says ([abi:closure-types]).
 */
#pragma once

#include "class.h"
#include "template.h"

namespace cplusplus::sema2
{

/* [expr.prim.lambda.capture]/1: a lambda-expression's capture-default */
enum class CaptureDefault : uint8_t { None, Copy, Reference };

/* [expr.prim.lambda.capture]: what a lambda-expression captures, and how */
struct CaptureKind {
    /* the local entity captured, a variable or an enclosing closure's
       init-capture (none: `this`, or an init-capture's own variable) */
    Optional<Declaration> entity;
    bool by_copy = false;
    /* `this` or `*this` */
    bool object = false;
    /* an init-capture's variable, the member of its name */
    bool declared = false;
    /* [expr.prim.lambda.capture]/17: in a template, of a pack: the member
       is of a pack-expansion type; `expansion`: of each element of it, not
       of the one an expansion around the lambda-expression is at */
    bool pack = false;
    bool expansion = false;
    /* (in the instantiation, the pattern's pack capture it is made of) */
    Optional<CaptureIndex> from;
};
struct Capture {
    CaptureKind kind;
    /* the closure type's non-static data member that holds it */
    DataMember member;
    /* what the member is initialized with where the lambda-expression is
       evaluated (in a template: the entity, unconverted) */
    Expression initializer;
};

/* [temp.variadic]/5: a pack declared outside the lambda-expression that a
   construct in it does not expand: one of the two */
struct ClosurePack {
    Optional<TemplateParameterPosition> parameter;
    Optional<Declaration> variable;
};

class Closure
{
  public:
    Closure() = default;
    Closure(const Storage &storage, ClosureIndex at) : home(&storage), at(at)
    {
    }
    ClosureIndex index() const
    {
        return at;
    }
    Class type() const;
    /* [expr.prim.lambda.closure]/3: its operator(): a function, or a
       generic lambda's member function template (none: not declared yet) */
    Optional<Declaration> call_operator() const;
    /* /3: the non-template function a call runs (a generic lambda's
       pattern) */
    Optional<Function> call_function() const;
    bool is_generic() const;
    /* /13: written with a lambda-capture */
    bool has_lambda_capture() const;
    CaptureDefault capture_default() const;
    /* [expr.prim.lambda.closure]/4: written with constexpr or consteval */
    bool is_written_constexpr() const;
    /* the class of the default member initializer it is written in */
    Optional<Class> initializer_class() const;
    /* [expr.prim.lambda.capture]/10: its captures, in the order of their
       members */
    Optional<CaptureIndex> first_capture() const;
    Capture capture(CaptureIndex which) const;
    Optional<CaptureIndex> next_capture(CaptureIndex which) const;
    /* [temp.variadic]/5: the packs the expansion the lambda-expression is
       in has to expand */
    Optional<ClosurePackIndex> first_pack() const;
    ClosurePack pack(ClosurePackIndex which) const;
    Optional<ClosurePackIndex> next_pack(ClosurePackIndex which) const;
    /* [abi:closure-types]: the function, or the variable or data member
       whose initializer, or the function whose parameter's default
       argument, it is written in (none: of a namespace's scope) */
    Optional<Declaration> context() const;
    /* ... that parameter's place from the last, 1 the last (0: not in a
       default argument) */
    uint32_t default_argument_of() const;
    /* ... in a function's default argument, its name this unit's alone */
    bool is_unit_local() const;
    /* ... made to check an implied requirement: were it named all the same,
       its name is this unit's alone, not one that another has */
    bool is_implied() const;
    /* ... the closure before it in the same context (none of an implied
       requirement: Context::closures_implied) */
    Optional<Closure> previous() const;
    /* [temp.inst]: in a template's instantiation, the pattern's closure */
    Optional<Closure> pattern() const;
    /* [temp.variadic]/7: ... made for this element of the packs of an
       expansion around it */
    Optional<uint32_t> element() const;
    /* [temp.inst]: ... of templates that are not the function it is written
       in (a concept, a variable template, the class of a member's type):
       the arguments of each, and its depth */
    Optional<ClosureLevelIndex> first_level() const;
    Optional<ClosureLevelIndex> next_level(ClosureLevelIndex which) const;
    Specialization arguments(ClosureLevelIndex which) const;
    uint16_t depth(ClosureLevelIndex which) const;
    /* the levels of template parameters around it that it may name, a bit
       each: all those it is written in, or what an instantiation left */
    uint32_t pattern_levels() const;
    /* the bits of the first `count` levels */
    static uint32_t first_levels(uint32_t count)
    {
        if (count >= 32)
            return UINT32_MAX;
        return (uint32_t{1} << count) - 1;
    }
    /* ... an instantiation left none of them */
    bool is_known() const;

  private:
    const Storage *home{};
    ClosureIndex at;
};

} // namespace cplusplus::sema2
