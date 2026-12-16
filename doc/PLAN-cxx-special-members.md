# Special members as ordinary functions

Status: built (SM0-SM6), 2026-12-16.  Compared with #1396 at
`3eba5ad71`, on which it is based.

A class's implicit and defaulted constructors, assignment operators and
destructor are functions that name lookup, overload resolution and access
checking see like any others.  They were mostly flags on the class, and the
code that needed them worked out what overload resolution would have said.

| | Before | After |
|---|---:|---:|
| `src/frontend`, `src/include`: lines added, removed | | +1,930 -6,270 (**-4,340**) |
| Generated classes (of 504) where vcc gives clang's answers | 198 | 500 |
| OpenTTD 15.3 with libstdc++: files (of 526) that compile | 525 | 526 |
| `-fsyntax-only`, user-mode instructions: 252 run tests | | +0.23 % |
| ... 18 headers of libc++, of libstdc++ | | -1.55 %, -1.16 % |
| ... peak memory, libstdc++ | 97.1 MB | 96.8 MB |

## How it works

- **An entity each.**  A special member of a class that is not bytewise is an
  entity from the closing brace; `implicit`, `defaulted`, `trivial`, `deleted`
  and its exceptions are its own bits.  A default constructor's exceptions
  wait for their use ([except.spec]/13).
- **Bytewise classes have none.**  `bytewise_construction` and
  `bytewise_assignment` (`implicit_is_bytewise`) say that the implicit members
  only copy bytes or do nothing; entities are made when one is named.
- **Called and uncalled.**  A constructor or destructor that is implicitly
  trivial or deleted is kept apart from those that are called
  (`first_uncalled_constructor`, `uncalled_destructor`): `destroys` is whether
  `destructor` is set.
- **A judgement is a trial** (`try_special_member`): the subobject's
  construction or assignment, analysed as an unevaluated operand and taken
  back, so overload resolution, access and constraints are the ones every
  expression gets.
- **Several destructors** ([class.dtor]/4): `select_destructor` keeps the
  satisfied, most constrained one.

The core is `sema/class/special-members.cpp`; what a class declares implicitly
is in `implicit-assignment.cpp` and `constructor.cpp`.  The generated classes
are `src/test/cxx/run/special-members-matrix.cpp`, their answers clang's.

## What it costs

On the libstdc++ headers 835 members are judged, 662 subobjects by a trial, for
19.8 M instructions of 3.8 G.  Two shortcuts in overload resolution pay for it:

- `exact_constructor`: no constructor template is deduced where a constructor
  that is no template takes the argument exactly ([over.match.best]/2.4).
- `converting_specializations`: an operator's candidates ask again and again
  whether one class converts to `error_code`, `duration` and the like (2,059
  questions, 193 different ones).  A "no" is remembered until
  `Entities::visible_changes` moves.  **Whatever makes a new name visible to an
  existing use must move it**: `add_declaration` does for a name that is no
  class member, `implicit_special_members` for a completed class.

## Known gaps

- 4 of the 504 classes are refused: "an empty base initializer that has an
  effect".
- `new B[3]`, `const B &b = B();` and `throw b` accept a private destructor.
- `__is_nothrow_constructible` is true for a trivial member written
  `noexcept(false) = default`.

## Next

One function that collects candidates for calls, constructors and operators,
then one context value and one `try_analysis` in place of the saved fields and
hand-cut refusal lists.  Neither is planned yet.
