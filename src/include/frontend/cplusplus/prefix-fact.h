/*
 * prefix-fact.h: what a C++ compile tells of its -include files when the
 * unit may not include them itself (driver::Environment::cxx_prefix_watch;
 * doc/PLAN-header-sharing.md, I2 and I3).  What it means
 * for the compile's result is the caller's to decide.
 *
 * What a change of the analysis has to keep.  A fact that is not told is a
 * wrong object that nothing reports, so each new way for the result to depend
 * on a declaration needs its call, and a file in src/test/vbuild/boundary
 * that fails without it:
 *  - whatever takes a declaration from a lookup tells `uses` of it.  Of a set
 *    of functions the one chosen is told when it is chosen: by a call, or by
 *    its address (Context::uses_brought); when none is, all of them
 *  - a using-declaration that brought it is told beside it
 *  - what is given to an entity after its first declaration is `altered` or
 *    `named_again`
 *  - whatever keeps an answer to give again, in a table or on an entity, is
 *    between answer_begins and answer_ends, and tells uses_answer each time
 *  - a question that must not count (a warning's, a dump's) is in `aside`
 *  - whatever goes by the order of declarations asks unit_order or precedes,
 *    never compares numbers or tokens
 *  - what the preprocessor keeps of a file is replayed when the unit reaches
 *    the file (frontend/pp/translation-unit.cpp)
 *  - the text of a file is the unit's when each name the preprocessor met in
 *    it, in a line it did not skip, is to the unit at that point what it was
 *    then: the same macro, or no macro.  Whoever defined or undefined it in
 *    between, the unit, a -D option or another of the -include files.  So
 *    whatever looks a name up in the macro table for a token of a file tells
 *    pp::prefix_name_read or prefix_macro_read, also when it finds none
 *  - what a declaration leaves for the lowering outside the scopes (assembly
 *    at file scope) has its place, and is left out beyond the unit
 */
#pragma once
#include <cstddef>
#include <cstdint>
namespace cplusplus
{
enum class PrefixFact : uint8_t {
    /* the unit's text includes the file `path`, itself or through a file it
       includes, before its token number `position` */
    Reached,
    /* ... having by then defined a macro of a name that the file's text has,
       which no macro of the -include files has: the file was read without the
       unit's directive (a macro of theirs is MacroUsed's) */
    ReachedAfterMacros,
    /* ... by another path than the -include files did: __FILE__, and what the
       file includes from beside it, are named otherwise */
    ReachedByOtherPath,
    /* ... inside braces, or with a #pragma pack or visibility in effect:
       the file was read outside them */
    ReachedNested,
    /* the macro `path` (its name) is read otherwise than without the
       -include files: by the unit, defined by a file it had not included by
       then; or by a file the unit reaches, which was read with the macro as
       a file the unit does not reach left it, or before a file that the
       unit reaches first defined it */
    MacroUsed,
};

/* a declaration of the analysis: its number (the leading ones, of the
   -include files, have the lowest), and the token it is first named at */
struct PrefixEntity {
    uint64_t number;
    uint32_t token;
};

/* what a watch may ask of the compile */
struct PrefixText {
    /* the -include file, or file it includes, that has the token; null: the
       unit's own text, or no file */
    virtual const char *file(uint32_t token) const = 0;
    /* which stretch of such a file the token is in (pp::prefix_section_at),
       the same throughout the compile; UINT64_MAX: in none */
    virtual uint64_t section(uint32_t token) const = 0;
    /* where the unit reaches a section (pp::prefix_order) */
    virtual uint64_t reached(uint64_t section) const = 0;
};

/* told of a compile whose unit may not include its -include files itself.
   The compile tells what happens, keeps nothing of it and draws no
   conclusion */
struct PrefixWatch {
    virtual void tell(PrefixFact fact, const char *path, uint32_t position) = 0;
    /* the -include files are analysed; the declarations numbered below
       `leading` are theirs, the tokens below `first` - 1 too: that one is
       their end now, and then the unit's first token.  `text` lasts as long
       as the compile */
    virtual void unit_begins(const PrefixText &text, uint64_t leading,
                             uint32_t first) = 0;
    /* the top-level declaration in analysis begins at `token`; UINT32_MAX:
       none is */
    virtual void analyses(uint32_t token) = 0;
    /* the lowering begins, which asks of every class whether it is defined.
       `order`: that of the `count` made_explicitly, as unit_order's */
    virtual void lowers(uint32_t count, uint32_t *order) = 0;
    /* until the matching end, questions the unit does not depend on */
    virtual void aside(bool begins) = 0;

    /* how `number` is named again at `token`.  Befriends: by a friend
       declaration, which makes the name visible nowhere
       ([namespace.memdef]/3).  Defines: the class is complete from there */
    enum class Again : uint8_t { Redeclares, Befriends, Defines };
    virtual void named_again(uint64_t number, uint32_t token, Again how) = 0;
    /* the top-level declaration in analysis gives an entity declared before
       it something that its uses then have: an attribute, a default argument,
       inline, an explicit instantiation or specialization.  `token`: the
       earlier declaration instead, whose linkage a later one takes;
       UINT32_MAX: none */
    virtual void altered(uint64_t number, uint32_t token) = 0;
    /* what a friend declaration first declared is made visible */
    virtual void revealed(uint64_t number) = 0;
    /* the next explicit instantiation or specialization is made */
    virtual void made_explicitly() = 0;

    /* the unit depends on the entity; on what is written at `token` */
    virtual void uses(PrefixEntity entity) = 0;
    virtual void uses_text(uint32_t token) = 0;
    /* ... on a lookup having ended where it did, at functions (whichever is
       then called): on one of the name being declared there.  That matters
       where the lookup would go on to find something else: `ends` says so,
       with the declarations there are and those it would go on to, at any
       time until lowers.
       `lookup`: which name, where.  `token`: a declaration found.  `from`:
       where a template wrote it that is instantiated now, or UINT32_MAX */
    virtual void uses_end(uint64_t lookup, uint32_t token, uint32_t from) = 0;
    struct Entities {
        const PrefixEntity *first;
        std::size_t count;
        const PrefixEntity *begin() const
        {
            return first;
        }
        const PrefixEntity *end() const
        {
            return first + count;
        }
    };
    virtual void ends(uint64_t lookup, Entities at, Entities hidden) = 0;
    /* ... on a class being defined; `from`: what it is an instantiation of,
       else itself.  asks_defined: it was asked, by whatever is in progress */
    virtual void uses_defined(PrefixEntity class_, PrefixEntity from) = 0;
    virtual void asks_defined(PrefixEntity class_, PrefixEntity from) = 0;

    /* what is asked until the matching end is behind an answer the analysis
       keeps, and does not ask for again: a class's or function's
       instantiation, whether constraints are satisfied.  `kept`: its number
       (a declaration's, or above any such), UINT64_MAX when nothing is */
    virtual void answer_begins() = 0;
    virtual void answer_ends(uint64_t kept) = 0;
    /* ... and is used */
    virtual void uses_answer(uint64_t kept) = 0;
    /* the definition of a template's specialization, made for the -include
       files, looks a name up at the call; `lookup`: its number */
    virtual void looks_up(uint32_t lookup) = 0;
    /* ... and the unit declares what that lookup would have found */
    virtual void finds_since(uint32_t lookup) = 0;
    /* until the matching end, what is asked is asked for this candidate of an
       overload resolution alone (its template, when it is made of one) */
    virtual void candidate_begins(PrefixEntity candidate) = 0;
    virtual void candidate_ends() = 0;

    /* the order a compile without the -include files has these in, as
       indices into them; how many: one it does not have is left out */
    virtual uint32_t unit_order(const PrefixEntity *entities, uint32_t count,
                                uint32_t *order) = 0;
    /* something at `token` counts by its order among the unit's own, which
       is not told */
    virtual void order_unknown(uint32_t token) = 0;
    /* the unit has `a` before `b` */
    virtual bool precedes(uint32_t a, uint32_t b) = 0;
    /* the unit includes the file of the token, or is it */
    virtual bool is_reached(uint32_t token) = 0;
    /* the unit has the class, defined; `from`: as for uses_defined.  Nothing
       is made to depend on the answer: for a walk over every class there is */
    virtual bool is_defined(PrefixEntity class_, PrefixEntity from) = 0;
};
} // namespace cplusplus
