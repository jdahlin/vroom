# PLAN: C++ coroutines ([dcl.fct.def.coroutine], [expr.await], [stmt.return.coroutine])

Status (2026-12-19): CO0 done; CO1-CO7 not started.  Motivation: boost cobalt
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
