/*
 * scope.h: [basic.scope.declarative] a declarative region and the entities
 * declared in it (doc/PLAN-sema.md): a namespace's
 * ([basic.scope.namespace]), the global namespace's among them.
 */
#pragma once

#include "declaration.h"
#include "iterator.h"

namespace cplusplus::sema
{

class Namespace;

/* [basic.scope]: the kinds of declarative region */
enum class ScopeKind : uint8_t {
    Namespace,          /* [basic.scope.namespace] */
    Class,              /* [basic.scope.class] */
    TemplateParameters, /* [basic.scope.temp] */
    FunctionParameters, /* [basic.scope.param] */
    Block,              /* [basic.scope.block] */
    Enumeration,        /* [basic.scope.enum] */
};

/* [stmt.dcl]/3, [stmt.if]/2, [ext:gnu_statement_expressions], [except.pre]:
   a scope only control flowing through its statement enters, no jump to a
   label in it */
enum class ScopeEntry : uint8_t {
    Free,
    ConstexprIf,         /* a constexpr if's substatement */
    StatementExpression, /* ({ ... }) */
    Try,                 /* a try-block */
    Handler,             /* its handlers */
};

class Class;
class Function;

class Scope : public Handle<ScopeIndex>
{
    SEMA_HANDLE_OPTIONAL(Scope)
    Scope(const Storage &storage, ScopeIndex record)
        : Handle<ScopeIndex>(storage, record)
    {
    }
    /* [namespace.memdef]/3: the class of this name a friend declaration
       first declared, a member of it no lookup finds yet */
    Optional<Class> hidden_class(Name name) const;
    /* [basic.scope.namespace]/4: the outermost declarative region, the
       global namespace's */
    bool is_global() const;
    /* [namespace.def]/7: a member is an inline namespace */
    inline bool has_inline_namespaces() const;
    /* ... the first of them; the others by Namespace::next_inline */
    inline Optional<Namespace> first_inline_namespace() const;
    /* [namespace.unnamed]/1: an unnamed namespace's region, or one in it
       ([basic.link]/4: its members have internal linkage) */
    bool in_unnamed_namespace() const;
    /* [namespace.udir]/1: the last using-directive in it, for
       Context::next_directive */
    inline Optional<UsingDirectiveIndex> first_directive() const;
    /* [temp.local]/6: the region of a template-declaration's parameters
       (owned by no entity) */
    inline bool is_template_parameters() const;
    /* [temp.mem.func]/1: ... of the template-heads of a member's definition
       outside its class: the parameters of the class templates around it
       have these names there, not those of their own template-heads */
    inline bool renames_parameters() const;
    /* ... the innermost region around it, or it, that is none */
    Scope outside_template_parameters() const;
    /* [temp.mem]: how many template-heads are around what it declares (a
       parameter's depth is one less) */
    inline uint16_t template_levels() const;
    /* [temp.pre]/8: within a template's declaration, so that what it
       declares is a templated entity */
    bool is_templated() const;
    inline ScopeKind kind() const;
    /* [basic.scope.block], [basic.scope.param]: a scope of a function's
       body, where a declaration declares a local entity ([basic.pre]/7) */
    bool is_block() const;
    /* [class.local]/1: the function a scope of its body is in; none for a
       region that is not in one, nor of a class or namespace */
    Optional<Function> function() const;
    /* [basic.scope.pdecl]/7.2: the smallest namespace or block scope this
       is, or is in (a function parameter scope of a declarator is
       neither) */
    Scope namespace_or_block() const;
    /* whether a jump may enter it */
    ScopeEntry entry() const;
    /* the scope it is in; none for the global namespace */
    inline Optional<Scope> enclosing() const;
    /* OPTIMIZATION: this scope, or the first around it that is no scope of a
       function's body or may have `name`: most of a lookup's steps outwards
       are over blocks that declare something else, or nothing */
    inline Scope past_blocks_without(Name name) const;
    /* whether only blocks are between this scope and `outer`, which is
       around it or is it */
    inline bool is_in_blocks_of(Scope outer) const;
    /* whether `inner` is this scope or one in it */
    bool encloses(Scope inner) const;
    /* the namespace, class or function whose region it is; none for the
       global namespace, a template's parameters and a block */
    inline Optional<Declaration> owner() const;
    /* [basic.scope.declarative]/4: the entity declared here with this
       name, if one is (a list searched in order: a table when it
       matters) */
    inline Optional<Declaration> find(Name name) const;
    /* the same, as the declaration that introduces the name here: the
       entity's own, or a using-declaration's ([namespace.udecl]/1,
       [enum.udecl]/2), which find() resolves to its target */
    inline Optional<Declaration> introduction(Name name) const;
    /* [basic.scope.hiding]/2: the class or enumeration of this name
       declared here, found also where a variable, function or enumerator
       hides it ([basic.lookup.elab]) */
    Optional<Declaration> class_or_enumeration(Name name) const;
    /* ... one so hidden, as the declaration that introduces it here */
    Optional<Declaration> hidden_type(Name name) const;

    /* [basic.scope.namespace]/1: its members, in the order of their first
       declarations: for (Declaration d : scope) */
    class Members : public ForwardIterator<Members, Declaration>
    {
      public:
        Members() = default;
        Declaration operator*() const;
        inline Members &operator++();
        friend bool operator==(const Members &a, const Members &b)
        {
            return a.home == b.home && a.at == b.at;
        }

      private:
        friend class Scope;
        friend struct MembersAfter;
        Members(const Storage *home, Optional<DeclarationIndex> at)
            : home(home), at(at)
        {
        }
        const Storage *home{};
        Optional<DeclarationIndex> at;
    };
    inline Members begin() const;
    Members end() const;
    /* the entities declared here after `last` (none: all of them), as a
       range: what a declaration declared that was not here before it.
       `last` is this scope's (last(), earlier): another's fails a check */
    struct MembersAfter {
        Members first;
        Members begin() const
        {
            return first;
        }
        Members end() const
        {
            return {first.home, none_value};
        }
    };
    MembersAfter members_after(Optional<Declaration> last) const;
    /* the entity declared here last, if any */
    Optional<Declaration> last() const;
};

/* where an unqualified name was written: its scope, and the first
   declaration made after it */
struct LookupPoint {
    Scope scope;
    DeclarationIndex before;
};

} // namespace cplusplus::sema
