# Plan: special members as ordinary functions (steps SM0-SM6)

Status: proposal, 2026-12-15.  Nothing built.  Counts are from main at
`a661473b1`; what was run, read or only estimated is said where it matters.

A class's implicit and defaulted constructors, assignment operators and
destructor become functions that name lookup, overload resolution and access
checking see like any others.  Today the ones that are trivial or deleted are
mostly flags on the class, and the code that needs them works out what
overload resolution would have said.

This is the first step of a larger aim: a few general operations in `sema/`
(initialize, resolve, convert, declare, match, instantiate, query subobjects)
that every construct uses.  It comes first because it is contained and clang
gives an exact answer to check it by.

## Why

### What is there

| Special member | Has an entity today |
|---|---|
| User-provided | yes |
| Implicit or defaulted, not trivial | yes (`declare_implicit`, `declare_implicit_assignment`) |
| Trivial assignment | only once named, or restricted (`named_assignment_operators`) |
| Trivial constructor | no: flags and a candidate without a function |
| Deleted implicit constructor | no: `implicit_copy_deleted`, `implicit_move_deleted`, `implicit_default_deleted` |

So three mechanisms answer one question.  About 20 members of `Entity` and
`EntityDetails` carry the flags, with some 270 uses, nearly all in `sema/`.
Code that cannot find a function simulates it:

- `overloaded_operator` (`sema/overload/operator-candidates.cpp`) spends about
  510 lines deciding whether the implicit `operator=`, "a candidate too, which
  analysis does not form", would be viable or better, and refuses where it
  cannot tell.
- `implicit_special_members` (613 lines) scans each subobject's constructors
  and does access, deletion, constraints and `X&` against `const X&` itself.
- `subobject_assignment` (272 lines) does that again for assignment.
- `construct` adds up to four candidates without a function and recognises the
  winner by its index.
- Triviality, deletion and the traits each scan once more.

### What it gets wrong

Each pair is clang 23 and vcc on the same source, `-std=c++20`, run
2026-12-15.

| Source | clang | vcc |
|---|---|---|
| `struct M { M() = default; M(M&&) = default; M& operator=(M&&) = default; int i; }; struct X { M m; };` then `a = static_cast<X&&>(b)` | accepts | rejects: "copy assignment operator is defined as deleted" |
| the same: `__is_aggregate(X)` | true | false |
| `class P { P(const P&) = default; public: P() = default; }; struct X { P p; };` then `X b = a;` | rejects | **accepts** |
| `struct X { ~X() {} int i; };`: `__is_trivially_constructible(X)` | false | true |
| a member whose copy constructor is chosen by `requires`, copied | accepts | rejects |

A generated matrix was run as a probe: 13 kinds of subobject (trivial,
move-only, user-provided copy, `X(X&)`, private copy, forwarding templates,
deleted destructor, throwing moves, volatile, const and reference members, a
copy constructor constrained either way) x 10 sets of written members x
member, base, array, union (no virtual function there).  Each class is asked 33 facts
(constructible, assignable; plain, trivially, nothrow; trivially copyable,
aggregate, destructible).  Clang accepts 504 of the 507 classes and its own
recorded answers for all 504.  vcc agrees on every fact for 190 classes and
differs on at least one, or refuses, for **314**.  The matrix is made of
awkward cases on purpose: 62 % is no estimate for real code.  It does show
that the simulation has no small remainder to patch.

## The model

The rules of [class.default.ctor], [class.copy.ctor], [class.copy.assign] and
[class.dtor] come down to two questions:

1. **Declaration**: is this member declared, with which parameter?  From what
   the class writes, and for copies from its subobjects' forms.
2. **Definition**: for each subobject, which function would overload
   resolution choose for the same operation?  Deleted, trivial, `noexcept` and
   `constexpr` are all read off those choices.

Clang is built this way (`LookupSpecialMember`, `ShouldDeleteSpecialMember`,
implicit members declared when needed), so its answers are the reference for
the structure as well.

### The record

One record per class that is not plain (below), in `sema/`, in the style of
`EnumProperties`.  Names are a sketch.

```cpp
enum class SpecialMember : uint8_t {
    DefaultConstructor, CopyConstructor, MoveConstructor,
    CopyAssignment, MoveAssignment, Destructor
};

enum class SpecialMemberOrigin : uint8_t {
    NotDeclared, Implicit, DefaultedInClass, UserProvided
};

struct SpecialMemberState {
    EntityIndex function;         /* made on first use when implicit */
    SpecialMemberOrigin origin;
    bool non_const_source : 1;    /* X(X&), operator=(X&) */
    bool judged : 1;              /* the members below are known */
    bool deleted : 1;
    bool trivial : 1;
    bool non_throwing : 1;
    bool constexpr_ : 1;
};

struct ClassSpecialMembers {
    SpecialMemberState members[6];
};
```

It holds the implicit or first-defaulted member of each kind.  A class may
declare several copy constructors (`X(X&)` beside `X(const X&)`, or ones that
differ in their constraints); the others are on the constructor and overload
chains as now.  Whether one function is trivial is a question about that
function, so `trivial_assignment` becomes `trivial`, for all six kinds.

### The operations

```cpp
/* [class.copy.ctor]/6-8 and the like: which implicit ones the class has */
void declare_special_members(EntityIndex c);

/* what calling `kind` on class `m` chooses, from a member of `from` */
SpecialMemberChoice choose_special_member(EntityIndex m, SpecialMember kind,
                                          Qualifiers source_cv,
                                          ValueCategory source,
                                          EntityIndex from);

/* deleted, trivial, non_throwing, constexpr_: from each subobject's choice */
const SpecialMemberState &judge_special_member(EntityIndex c,
                                               SpecialMember kind);

/* the function, its entity made if it has none */
EntityIndex special_member_function(EntityIndex c, SpecialMember kind);
```

- `choose_special_member` builds the candidates as `construct` and
  `operator=` do and calls `best_viable_function`.  Its answer is a function,
  none, ambiguous, or unknown.  **Unknown stays distinct from deleted**: it is
  a refusal at the use, never a guess.
- It keeps its answer per class, kind, cv and category, without access.
  Access depends on `from`, and is asked of the chosen function afterwards.
  Nothing is kept while the class or a constraint it needs is incomplete.
- `judge_special_member` is lazy.  A default member initializer and an
  exception specification are complete-class contexts ([class.mem]/6), so
  neither may be asked for at the closing brace.
- A defaulted move that would be deleted is ignored by overload resolution
  ([over.match.funcs]/8) in the one place candidates are collected.

### Candidates before entities

`OverloadCandidate` can already stand for a function without an entity: it has
a type.  It gains the special member's kind, so ranking needs no entity and
the winner says what it is.  `special_member_function` then makes the entity
only if something needs a function: a call that is not trivial, an address, a
lookup that names it, a using-declaration.

A trivial copy or move that wins yields the tree it does today: the operand,
with no `Construct` node.  That keeps the semantic tree, constant evaluation
and the builder's input as they are.

### What is made eagerly

- **Written `= default`**: the declaration makes the entity.  It has a
  location, access, a ref-qualifier, `explicit` and a noexcept-specifier,
  which today need flags of their own until the closing brace.
- **A virtual destructor**, and an implicit `operator=` that overrides a
  virtual one: the vtable needs the slot at the closing brace.
- A user-provided member, as now.

### Plain classes

Most classes write none of the six.  A class is *plain* if it writes none, is
not dynamic, has no reference, const or volatile member,
no default member initializer, and each subobject is of scalar or plain
class type.  All its members are then declared, public, trivial, `noexcept`
and `constexpr`: one bit on the entity, no record.  The bit is computed at the
closing brace in one pass over the members.  Whatever is not clearly plain is
not plain.

The bit is an optimization only.  A debug build judges plain classes in full
and checks that the answers agree.

## What stays special

- **Before C++11**: no deleted functions; what cannot be defined is an error at
  the class ([impl.clang]).  `choose_special_member` is the same, the report
  differs.  The `cxx03_*` lists stay.
- **Unions**: a variant member with a non-trivial member of the kind makes the
  union's deleted.  One condition in `judge_special_member`.
- **Closure types**: assignment deleted with a capture, otherwise as a class.
- **`-fms-compatibility`**: a written move assignment leaves the copy
  constructor alone; a condition in `declare_special_members`.
- **Constraints** ([class.copy.ctor], P0848): the eligible one of several
  decides triviality.
- **Clang's own answers** (`__has_trivial_*`, `__is_pod`, `trivial_abi`): stay
  in `ext/clang/`, reading the record in place of scanning constructors.
- **Trivial is not trivially copyable for calls**: how a class is passed stays
  `emit/call-rules.cpp`'s question.

## What goes

Lines are the functions' today, without the comments above them.

| What | Lines |
|---|---:|
| the implicit-assignment block of `overloaded_operator` | ~510 |
| `implicit_special_members` | 613 |
| `implicit-assignment.cpp`: `subobject_assignment`, `implicit_assignments`, `subobject_moved_by_template`, `template_moves_assignment`, `move_assigned_by_template`, `value_parameter_constructible`, `named_assignment_operators`, `variant_member_prevents_assignment`, `defaulted_assignment_access`, `assignment_not_trivial` | ~690 |
| `triviality.cpp`: all but `destroys` and `trivial_class` | ~340 |
| `deleted-special-members.cpp`: all but the inheriting constructors' and `bytewise_const_member` | ~290 |
| `operator-function.cpp`: `assigned_bitwise`, `moved_bitwise`, `copied_bitwise`, `restricted_trivial_assignment`, `copy_assignment_needs_non_const`, `rvalue_assignment_binds` and the like | ~220 |
| `constructor.cpp`: `trivial_constructor_candidate`, `trivial_implicit_move_declared`, `moved_by_template`, `copy_argument_candidate`, `has_const_copy_constructor`, `inherit_trivial_default_constructor` | ~100 |
| **Total** | **~2,760** |

Also part of `construct` (487), `defaulted_or_deleted_special_member` (211),
`defaulted_copy_assignment` (176) and the class traits.

The flags that go: `defaulted_default_constructor`,
`defaulted_copy_constructor`, `defaulted_nonconst_copy_constructor`,
`defaulted_move_constructor`, `defaulted_copy_assignment`,
`defaulted_copy_assignment_non_const`, `defaulted_move_assignment`,
`defaulted_assignment_ref_qualified`, `defaulted_member_throws`,
`explicit_default_constructor`, `implicit_copy_deleted`,
`implicit_move_deleted`, `implicit_default_deleted`,
`defaulted_default_ctor_at`, the three `defaulted_*_access`, and the memos
`copy_deleted_by_move_memo`, `assigned_bitwise_memo` and
`copy_assignment_subobjects_memo`.

**Estimate, not a measurement:** 800-1,200 new lines, so about 2,000 fewer net
and up to 2,500 with the partial ones.  If SM3 has not cut lines, stop and
look again before SM4.

## Steps

Each step is one PR, leaves main green and states its net line count.

### SM0 The oracle
The matrix above as a `vtest` suite, `cxx-special-members`: the classes and
clang's answers checked in under `src/test/cxx/special-members/`, retaken by
`vtest snapshot`, no clang at test time.  Known disagreements are listed by
class and fact; one that starts to agree must leave the list.  Add uses beside
the traits (`X b = a;`, `a = b`), since the probe shows both can be wrong, and
a C++03 and a C++17 column.  No change to `sema/`.

### SM1 The record, in shadow
`ClassSpecialMembers`, the plain bit, `choose_special_member` and
`judge_special_member`, read by nothing.  A debug check compares them with
today's predicates over `cxx-run`, `cxx-sema` and the matrix; every difference
is either a bug in the new code or a line on SM0's list that clang settles.
**Gate:** the new answers equal clang's for the whole matrix, and cost is
measured here, before anything depends on them.

### SM2 Written `= default` makes the entity
Declared where it is written.  Removes the flags that carry access, location,
ref-qualifier, `explicit` and exceptions.

### SM3 Constructors
`construct`, default-initialization and the constructibility traits take
candidates from one function, `constructor_candidates`.
`implicit_special_members` goes, as do the constructor flags and the private,
constrained and move-only constructor bugs.

### SM4 Assignment
The implicit `operator=` is a candidate.  The block in `overloaded_operator`
and `implicit_assignments` go.  Lookup finds the class's own `operator=` even
when implicit, so it hides a base's in one place instead of three.

### SM5 Destructors, triviality and traits
`destructor_deleted`, `trivial_default_constructor`, `copy_copies_bytes` and
the class traits read the record.  The builder and `definition-policy.cpp` ask
the function whether it is trivial instead of working it out again.

### SM6 Clean-up
The remaining flags and memos, the shadow check, and the empty files.  Record
the real numbers here.

## Checks for every step

- `ctest --preset vcc`; `vtest suite cxx-run` at `-O 0` to `-O 3`, where `-O 0`
  also compares the defined symbols with clang's.  An entity that now exists
  must not be emitted unless used.
- `vtest suite cxx-sema`: no new failure.
- Object files of the Stockfish package byte for byte, except where a listed
  bug is fixed.
- A fixed bug gets a run test where it runs and a `diag` test where it is
  refused.
- **Speed and memory** on `-fsyntax-only` of Stockfish and one template-heavy
  translation unit: at most +0.5 % user-mode instructions and +0.5 % peak
  memory per step.  An entity is 120 bytes and its details more, so six for
  every class would be felt; the plain bit and candidates before entities are
  there to avoid it.

## Risks

| Risk | What is done |
|---|---|
| **Recursion**: judging X's copy asks for a conversion that asks for X's copy | A state "being judged"; meeting it again is unknown, not deleted, and is not kept |
| **Too early**: judged before the class or a base is complete | Lazy; refuses to judge an incomplete class |
| **Deleted by mistake**: overload resolution refuses something inside a judgement | Unknown is its own answer; `unsupported` is never cut back to hide it |
| **More instantiation**: overload resolution may instantiate templates the scan did not | Exact non-template matches first, as `best_viable_function` ranks them; compare the instantiation count in SM1 |
| **Tables move**: making an entity invalidates references | Indices, not references, across `special_member_function` |
| **`const` queries** cannot make entities | They read the record; only a use calls `special_member_function` |
| **Conflicts**: `constructor.cpp` had 162 commits in three weeks | SM0 and SM1 are new files; SM3 and SM4 are short-lived PRs, not a long branch |

## Decisions

Taken, following clang: lazy judging; deleted moves ignored at collection;
trivial calls keep today's tree.  Open until SM1's numbers: whether the record
sits in a side table or in `EntityDetails`, and whether the plain bit pays for
itself.

## After this

One function that collects candidates for calls, constructors and operators,
then one context value and one `try_analysis` in place of the saved fields and
hand-cut refusal lists.  Those are separate plans.
