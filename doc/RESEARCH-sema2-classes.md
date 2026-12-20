# Classes in sema2: what a port needs first (2026-12-20)

The question: can sema2 take a reasonably complete port of classes
([class], [class.derived], [class.access], [special], [class.conv]) from
the old analysis now, and what has to come before it?  This study
measures what sema2 does today and maps the old code against it.
"Port" here means what PLAN-sema2.md's rule allows: the old logic read
and written again in sema2's terms, its tests with it, no old code
called.

## Where sema2 is

Each line was one small file through `v++ -std=c++20 -fsema2` on the
`sema2/overload` branch:

| Construct | sema2 |
|---|---|
| `struct S { int a; double b; };`, a variable of class type, unions, access specifiers, member typedefs | analysed |
| a local of class type, compiled and run | runs |
| member function declarations and inline definitions; bodies deferred to the complete-class context ([class.mem]/6) | analysed |
| `s.a`, `p->a`, `s.f()`, `this` | refused: [expr.post] |
| a data member's name inside a member function | refused: [expr.prim.id.unqual] |
| `S::f` defined out of class, `N::x` | refused: [dcl.meaning], [expr.prim.id.qual] |
| constructors, destructors | refused: [class.mem] (no decl-specifiers) |
| static members | refused: [class.static] |
| base-clause | refused: [class.derived] |
| default member initializers, bit-fields | refused: [class.mem] |
| `S s = {1, 2}`, `S s(1)`, `S s{}` | refused: [expr.pre], [dcl.init] |
| copying a class object, passing one by value | refused: [class.copy.ctor], [basic.lookup.argdep] |
| `sizeof(S)` | refused: [expr.unary] |
| friends, operator functions, enumerations, local classes | refused |

What exists to build on: the class model (`Class`, `DataMember`,
`MemberAccess`, standard-layout), the member scope, the deferred bodies,
overload resolution with ranked conversion sequences (PR 1501) and
calls through function pointers.  What does not exist anywhere in sema2:
data member offsets in lowering, temporaries and their lifetime, and any
call of a destructor.

## The old code

`sema/class/` is 20,006 lines:

| File | Lines | Subject |
|---|---:|---|
| class-specifier.cpp | 5876 | [class.pre], [class.mem], layout and completion |
| constructor.cpp | 5317 | [class.ctor], [class.dtor], [class.init] |
| friend.cpp | 2046 | [class.friend] |
| base-clause.cpp | 1611 | [class.derived], [class.member.lookup] |
| virtual-function.cpp | 1364 | [class.virtual], [class.abstract] |
| defaulted-comparison.cpp | 1184 | [class.compare.default] |
| conversion-function.cpp | 938 | [class.conv.fct] |
| implicit-assignment.cpp | 558 | [class.copy.assign] |
| special-members.cpp | 531 | which special members a class's own ones call |
| bit-field.cpp | 232 | [class.bit] |
| triviality.cpp, deleted-special-members.cpp, class.cpp | 349 | [special] trivial and deleted |

A complete port also needs class code that lives elsewhere:
`expression/member-access.cpp` (1,605 lines, [expr.ref]),
`declaration/initializer.cpp` (3,839, [dcl.init] with aggregates and
lists), `basic/name-lookup.cpp` (1,965, class and qualified lookup), and
the class parts of `overload/` (user-defined conversions, operator
candidates).  Together that is roughly 30,000 lines of old code.  sema2
has so far come out at a fraction of the old size for the same rules.

## How much a class port unlocks

The refusals of sema2 on the 607 clang test files the old analysis
takes, by file:

- 318 files have a class refusal ([class.*], [expr.ref] and [expr.post]
  member access, [special], [over.oper], [dcl.init.aggr],
  [dcl.init.list], argument-dependent lookup).
- 213 of them also have a template refusal, and 105 do not.
- 19 of the 105 have nothing but class refusals.
- The others among the 105 also meet: `auto` (33), calls (21),
  attributes (14), `new` (13), enumerations (12), exception
  specifications (12), function specifiers (11), decltype (10), inline
  (10).

So classes without templates move about a third of the files that need
classes.  Templates are not a prerequisite of classes, but most of the
measured payoff waits for them.  Classes must come before templates:
templates of classes are most of what the template refusals are.

## Dependencies

What a class port needs, and whether it must come first.

**Must come first, or as the port's first steps:**

1. **Initializers beyond `= expression`** ([dcl.init]/16-17): direct-
   initialization `( )`, list-initialization `{ }`, value- and default-
   initialization, aggregates ([dcl.init.aggr]).  No class object is
   made by a constructor, a list or an aggregate without them.  The
   scalar forms (`int i(1)`, `int i{1}`, `int i{}`) can and should land
   first, with narrowing ([dcl.init.list]/7).  They are small, and they
   carry the class forms.
2. **Qualified names** ([basic.lookup.qual], [expr.prim.id.qual],
   [dcl.meaning]): `S::f` defined out of class, `S::member`, `Base::f`,
   static members, namespaces' names.  This is 502 refusals on its own.
   Member functions defined outside their class are the common case, so
   classes stall without it.
3. **Lowering class objects**: data member offsets (the layout:
   [class.mem]/19-20 and the Itanium ABI's), copying a trivially
   copyable object, passing and returning one by value (the calling
   convention's aggregate rules, which `codegen/` has for C).  Without
   them nothing a class rule analyses can run.
4. **Temporaries and lifetime** ([class.temporary], [conv.rval],
   [stmt.dcl]/2, [stmt.jump]/2): temporary materialization, references
   bound to temporaries (refused today), and destructor calls at the end
   of a full-expression, a block, a `return`, a `break`.  This is the
   largest piece and the one with the most risk: lowering has no cleanups
   yet.  Classes with trivial destructors can go first without it.  A
   class with a user-declared destructor cannot.

**Can go alongside:**

- **Enumerations** ([dcl.enum], [conv.prom]/3-4, [over.ics.rank]/4.2):
  small and independent, and they fill the enumeration branches the
  overload port left as refusals.
- **Member access, member functions, `this`, the implicit object
  parameter** ([expr.ref], [class.mfct.non.static], [over.match.funcs]):
  the first class step proper.  Overload resolution gets the implicit
  object argument's sequence (`object_sequence` in the old
  `implicit-conversion-sequence.cpp`).

**Can come after the core:**

- **Bases**: derived-to-base conversions (the refusals left in
  `implicit-conversion-sequence.cpp`), member lookup through bases and
  its ambiguity ([class.member.lookup]), access control
  ([class.access]), friends.
- **User-defined conversions** (converting constructors, conversion
  functions, [over.ics.user], [over.match.copy], [over.match.conv]) and
  **operator overloading** ([over.oper], [over.match.oper],
  [over.built]): with them the rest of `sema/overload/` comes across.
- **Virtual functions** and abstract classes: vtables, their mangling
  and thunks in lowering.
- Defaulted comparisons, bit-fields, local classes, nested classes
  declared outside.
- **Not needed for classes**: templates, constraints, constant
  evaluation of class objects (a constexpr constructor's evaluation can
  stay refused at first), `new`/`delete`.

## Proposed order

| Step | Content | Old source to read |
|---|---|---|
| C0 | scalar `( )`, `{ }`, value and default initialization, narrowing | declaration/initializer.cpp |
| C1 | qualified names: namespace and class members, out-of-class member definitions | basic/name-lookup.cpp, declaration/declarator-meaning.cpp |
| C2 | layout and lowering of trivial class objects: offsets, `sizeof`, copy, pass and return by value | class/class-specifier.cpp (layout), lower/ |
| C3 | member access, member functions, `this`, the implicit object parameter in overload resolution, static members | expression/member-access.cpp, overload/ |
| C4 | aggregates and list-initialization of classes; default member initializers | declaration/initializer.cpp |
| C5 | constructors and destructors as declared, implicit special members, triviality, `= default`/`= delete`; constructor calls in initialization | class/constructor.cpp, special-members.cpp, triviality.cpp, deleted-special-members.cpp |
| C6 | temporaries and lifetime: materialization, references to temporaries, destructor calls at every scope exit (lowering's cleanups) | constructor.cpp, the old lowering |
| C7 | bases, member lookup through them, access, friends | base-clause.cpp, friend.cpp |
| C8 | user-defined conversions and operator overloading (the rest of `sema/overload/`) | conversion-function.cpp, overload/ |
| C9 | virtual functions, abstract classes, defaulted comparisons, bit-fields | virtual-function.cpp, defaulted-comparison.cpp, bit-field.cpp |

Enumerations can run beside C0-C2.  C0-C2 touch no class rule and could
be in parallel sessions; from C3 on each step needs the one before.

## Verdict

Feasible, and nothing has to wait for templates.  Three things should
land before or as the first steps: the initializer forms (C0), qualified
names (C1) and lowering of class objects (C2).  Each is small next to
the class rules, and each unblocks other refusals too.  The one large
prerequisite is lifetime (C6): destructor calls in lowering.  It can be
deferred by porting classes with trivial destructors first, but a
"reasonably complete" port needs it.  The measured payoff of classes
alone is limited (105 of 318 files with class refusals have no template
refusals, and 19 have nothing else), so templates should follow C5-C7
closely.
