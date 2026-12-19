# PLAN: C++ coroutines ([dcl.fct.def.coroutine], [expr.await], [stmt.return.coroutine])

Status (2026-12-19): CO0-CO4 done for a slice (scalar parameters, void and bool await_suspend, no exceptions, no live locals destroyed at a suspend): `vir-build/coroutines.cpp`, run tests `coroutine-*`; CO5-CO7 not started.  Motivation: boost cobalt
(`libs/cobalt/test/*.cpp`, about 30 programs, nearly all coroutines) is the
acceptance suite; `read.cpp` and `write.cpp` already pass sema.

## Where things stand
- Sema (`sema/expression/await-expression.cpp`, `sema/statement/
  coroutine-return-statement.cpp`): the promise
  (`std::coroutine_traits<R, P...>::promise_type`), `await_transform`,
  `operator co_await`, `await_resume`, `co_return` (`return_void` /
  `return_value`) and `co_yield` (`yield_value`) are analysed.  Semantic nodes:
  `Await(awaiter, resume)`, `CoroutinePromise`; `co_return` is an
  `ExpressionStatement` of the promise call.
- Lowering (`vir-build/`) refuses `Await` ("does not handle await_ yet"), so no
  coroutine is ever compiled as an ordinary function.
- `vir-build/misc-builtins.cpp` already fixes the frame layout the builtins
  read: `[resume fn, destroy fn, promise (at its alignment), ...]`, the resume
  pointer null once the coroutine is done (`__builtin_coro_resume/destroy/
  done/promise/noop`).

## Design: frame-resident locals, one resume function
Each coroutine becomes three functions:
1. the ramp (the function itself, the symbol callers use): allocates the frame
   (`promise_type::operator new(size, params...)` or global `::operator new`),
   stores the resume and destroy pointers, copies the parameters into the
   frame, constructs the promise, calls `get_return_object()`, runs
   `initial_suspend()` as a suspend point, and returns the object;
2. `f.resume(frame*)`: a switch on the frame's state number, whose cases are
   the suspend points; it is the body;
3. `f.destroy(frame*)`: runs the destructors of the variables live at the
   current state, the promise's, then frees the frame.
The frame holds: the two pointers, the promise, the state number, the
parameter copies, every local variable, and every temporary and awaiter that
lives across a suspend point.  Variables of the body are frame fields, never
registers: `Emitter::local_slot` (vir-build/function-internal.h) returns
`frame + offset` instead of a VIR slot in the resume function, so the body's
existing lowering is reused unchanged.
At a suspend point (`Await`): store the state number, evaluate `await_ready`;
if false call `await_suspend(handle)` (void: return; bool: return if true;
handle: symmetric transfer as a `musttail` call of its resume) and return;
the continuation block calls `await_resume`.  `co_return`: the promise call,
then a jump to the final suspend point, which sets the resume pointer null.
An exception out of the body: `promise.unhandled_exception()` in the
function-level handler, then the final suspend ([dcl.fct.def.coroutine]/5).

## Known hard parts
- A VIR value (register) live across a suspend point does not dominate the
  resume entry.  Slice 1 refuses a suspend point inside an expression that has
  a pending value (`f(a, co_await b)`: a is pending); statement-level
  `co_await e;`, `T x = co_await e;`, `x = co_await e;`, `co_return`,
  `co_yield e;` are handled.  Later: spill pending values to frame temporaries.
- Cleanup (`Emitter::cleanups`, pads) at a suspend point: destroy runs the
  cleanups of the state's scope; a table state -> cleanup entry.
- The frame size is known after the body is built: the ramp's `operator new`
  size is a symbol or a patched constant (two-pass, or the frame struct laid
  out from the sema locals first).
- The unit layer schedules one VIR function per entity (variants 1-3 exist for
  structors): the resume and destroy functions are two more variants.
- Debug info (-g) of frame variables; `-O2` passes on the resume function
  (slot promotion must not promote frame fields).

## Steps
- CO0 (done): sema; lowering refuses.
- CO1: the frame layout from the sema locals and temporaries; the variants
  `resume` and `destroy` in `emit/`; symbols `f.resume`, `f.destroy`
  (clang's `_ZN...` names are `f` with `.resume`/`.destroy`/`.cleanup`).
- CO2: the ramp: allocation, promise, `get_return_object`, initial suspend,
  parameter copies; tests: a coroutine that never suspends (suspend_never).
- CO3: suspend points at statement level, `co_await` with `await_suspend`
  returning void, bool and a handle; hand-written `std::coroutine_handle`
  (no libstdc++ headers in `src/test/cxx/run`).
- CO4: `co_return`, `co_yield`, final suspend, `unhandled_exception`,
  `destroy`; a generator and a task as run tests.
- CO5: spilling of pending values; suspend points in conditions and calls.
- CO6: cleanups at suspend points, exceptions, `-g`, `-O1..3`.
- CO7: cobalt: `read.cpp`, `write.cpp`, then `libs/cobalt/test` as a port test.

## CO1 as built, and what the lowering needs (2026-12-19)
Done in sema: `Entity::coroutine`; `coroutine_records` (`get_return_object`,
`initial_suspend` and `final_suspend` awaits, `unhandled_exception`,
`return_void`); `Await(declaration, ready, suspend, resume)`: the awaiter is
a variable (`auto&& e = o`, a DeclarationStatement), `ready`, `suspend` (its
argument a `CoroutineHandle` node) and `resume` are calls on it;
`CoroutinePromise`; `co_return` is an ExpressionStatement of the promise call.
Lowering still refuses by the flag (`vir-build/function-body.cpp`).
What the lowering half needs, found by reading `emit/definitions.cpp` and
`vir-build/`:
- Unit layer: after `definition_body(e, s, 0)`, a coroutine makes two internal
  symbols `NAME.resume` and `NAME.destroy` (type void(void*)) and calls
  `direct_function(e, symbol, at, variant)` with variant 4 (resume), 5
  (destroy), resume first (it fixes the frame size), then the ramp (variant 0).
  `codegen::UnitServices` gets the frame size and the two symbols; `_Znwm` and
  `_ZdlPv` come from `cpu_symbol` (Linux targets; others refuse).
- Frame: `[resume, destroy | state u32 | parameter copies | promise | initial
  awaiter | ...]`.  The same order in the ramp and the resume function; a
  frame mode of `Emitter::local_slot` returns `frame + offset` and bumps
  `frame_bytes`.  Resume declares the same variables as the ramp without
  their initializers.
- The promise must be a variable of the function (sema: an automatic variable
  with a default-initializing DeclarationStatement, kept in the record) so
  that the ramp constructs it and `destroy` destroys it; `CoroutinePromise`
  then names that variable.  A promise constructor taking the parameters is
  refused first.
- `co_return` needs its own statement kind: the call, then the cleanups of the
  scope (`leave`), then a jump to the final suspend; falling off the end of the
  body does the same with `return_void` (record).
- A suspend point (resume function, ramp's initial one): `ready`; if false store
  the state, call `suspend` (void: return; bool: true returns, false goes on;
  a handle: resume that frame, then return); the resumption label is in the
  entry dispatch (`switch (state)`, placed last as `open_entry` does); then
  `resume`.  The final suspend sets the resume pointer to null first; an
  await_ready of true there goes straight to destroy.
- The ramp: allocate, store the two pointers, copy the parameters (trivially
  copyable only at first), construct the promise, build the result from
  `get_return_object` in place, initial suspend (ready or not: when the body
  runs at once, it is a call of resume), return.
- `destroy`: the promise's destructor, `_ZdlPv(frame)`.  Variables live at the
  suspend state are not destroyed yet (CO6).

## CO1-CO4 as built (2026-12-19)
- The resume function's frame addresses are made in its entry block (which
  dominates the code after each resume label): `FunctionBuilder::frame_reserve`
  emits 2048 address instructions there, `slot()` sets the next one's offset
  and `finish` turns the rest into nops; the ramp uses `frame_direct`.
  (Building the function twice and replaying the slots was tried: the second
  build differs from the first, as callees built in between are inlined.)  What only the ramp
  needs (the promise's construction, the return object, the await calls) is
  `frame_pause`d, on the stack, so that the shared slots (promise, state,
  parameters, the initial awaiter) have the same offsets in both.
- `Synthesis::Kind::CoroutineResume/CoroutineDestroy`, symbols
  `__coro_resume.N` and `__coro_destroy.N` (internal), made by
  `CEmitter::coroutine_definitions` before the ramp; the frame's size goes
  from the resume build to the ramp through `UnitServices`.
- Refused for now: class-type parameters (CO5: a parameter of class type is done: sema's `coroutine_parameters` make each copy by its move constructor, the ramp builds it in the frame and the destroy function destroys it), a conditional temporary in the body
  (its flags are cleared at each entry), a promise with its own `operator
  new`, Apple targets.  Done since: `await_suspend` returning a handle (a
  `musttail` jump from the resume function, a call in the ramp), a frame over-aligned
  (aligned `operator new`).  A value held in
  a register over a suspend point fails the verifier (CO5 spills it).
- cxx-sema's `lower` claims compare symbols with clang's -O0 IR, which has
  the `.__await_suspend_wrapper__*` and `.cleanup` functions and not
  resume/destroy: 11 lines in clang-failures.txt.
- Class-type parameters ([dcl.fct.def.coroutine]/13): sema records the
  construct node of each copy (`coroutine_parameters`); the ramp makes the copy
  in the frame by it and the body names the copy; the destroy function finds the
  copies by the same layout (`local_footprint`) and destroys them after the
  promise, last first.  A slot only the ramp needs (the incoming object's
  temporary, `describe_indirect`'s) is made paused, on the stack: the ramp
  checks that its frame objects end where the resume function's do
  (`shared_end`), and refuses otherwise.
