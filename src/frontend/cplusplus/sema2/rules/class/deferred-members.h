/*
 * deferred-members.h: [class.mem]/6: "A complete-class context of a class
 * is a function body, default argument, noexcept-specifier, or default
 * member initializer within the member-specification of the class", and one
 * of a nested class is one of the enclosing class too: what the definition
 * of an outermost class keeps until its closing brace, those of the classes
 * nested in it among them, and the analysis of each then.
 */
#pragma once

#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

/* [class.mem]/10: a default member initializer */
struct DeferredInitializer {
    DataMember member;
    syntax::BraceOrEqualInitializer initializer;
    /* ... or the locks a thread-safety attribute of the member names */
    SyntaxElement locks;
};

/* a member's or a friend's noexcept-specifier: its constant-expression, in
   its declarator's function parameter scope, `object` the type of `*this`
   there */
struct DeferredException {
    ExceptionSpecificationIndex specification;
    SyntaxElement argument;
    Scope parameters;
    Optional<Type> object;
    /* a friend, `later` its parameters, declared before: it must have the
       specification of `earlier` */
    SyntaxElement id;
    Optional<Function> earlier;
    FunctionParameters later;
};

/* a default argument */
struct DeferredDefault {
    SyntaxElement initializer;
    /* the parameter, by its place in the list that is of the region `list` */
    ScopeIndex list;
    uint32_t parameter = 0;
    /* the function declared with that list, and the scope its declarator is
       in (DeferredMembers::declared; none: no function was, and nothing uses
       it) */
    Optional<Function> function;
    Optional<Scope> around;
};

class DeferredMembers
{
  public:
    void await(const DeferredInitializer &initializer)
    {
        waiting_initializers.append(initializer);
    }
    void await(const DeferredException &exception)
    {
        waiting_exceptions.append(exception);
    }
    void await(const DeferredDefault &argument)
    {
        waiting_arguments.append(argument);
    }
    /* a nested class's */
    void await(const MemberFunctionBody &body)
    {
        waiting_bodies.append(body);
    }
    /* `function`, just declared in `around` with the parameters `list`, is
       the one whose default arguments they have */
    void declared(Function function, const FunctionParameters &list,
                  Scope around);
    /* `later`, of the friend `id`, declares `earlier` again: compared once
       its exception specification is known (false: it is none of these) */
    bool redeclares(SyntaxElement id, Function earlier,
                    const FunctionParameters &later);

    /* one class's own default member initializers, and those of the classes
       nested in it: dropped when its definition fails before keep() */
    class OfClass
    {
      public:
        explicit OfClass(DeferredMembers &of)
            : of(of), first(of.waiting_initializers.size())
        {
        }
        ~OfClass()
        {
            if (!kept)
                of.waiting_initializers.truncate(first);
        }
        OfClass(const OfClass &) = delete;
        OfClass &operator=(const OfClass &) = delete;
        /* [class.union.anon]/4: "At most one variant member of a union may
           have a default member initializer." */
        Checked one_variant(Context &context, Class defined) const;
        void keep()
        {
            kept = true;
        }

      private:
        DeferredMembers &of;
        uint32_t first;
        bool kept = false;
    };

    /* the outermost class is complete: each analysed, a recovery point, in
       the order they were written */
    void default_arguments(DeclarationRules &rules) const;
    void exceptions(DeclarationRules &rules) const;
    void initializers(Context &context) const;
    void nested_bodies(DeclarationRules &rules) const;
    static void analyse(DeclarationRules &rules, const MemberFunctionBody &body,
                        Scope around);

  private:
    uint32_t function_arguments(DeclarationRules &rules, uint32_t first) const;
    OwnedArray<DeferredInitializer> waiting_initializers;
    OwnedArray<DeferredException> waiting_exceptions;
    OwnedArray<DeferredDefault> waiting_arguments;
    OwnedArray<MemberFunctionBody> waiting_bodies;
};

} // namespace cplusplus::sema2
