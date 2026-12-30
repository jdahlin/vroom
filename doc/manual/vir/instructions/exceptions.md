# Exceptions and coroutines

A call that may throw has two ways out: the ordinary one, and one to a landing pad that cleans up or catches. These instructions describe that. They're allowed only in a function with a [`personality`](../structure.md#functions), the routine that finds the right landing pad when an exception is thrown.

This function catches an `int`:

```rust
extern @may_throw
extern @__cxa_begin_catch
extern @__cxa_end_catch
extern @_ZTIi
extern @__gxx_personality_v0
sig %s = (int) -> int
sig %p = (int) -> int
sig %v = () -> none

func @catches %s personality @__gxx_personality_v0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = invoke @may_throw %s (v0) -> b1 unwind b2
b1:
  ret v1
b2 lpad:
  v2:multi = landingpad catch @_ZTIi
  v3:ptr = proj v2, 0
  v4:i32 = proj v2, 1
  v5:i32 = ehtypeid @_ZTIi
  v6:i32 = icmp.eq v4, v5
  brif v6, b3, b4
b3:
  v7:ptr = call @__cxa_begin_catch %p (v3)
  call @__cxa_end_catch %v ()
  ret 1:i64
b4:
  resume v3
}
```

`_ZTIi` is the type information for `int`. If no exception is thrown, none of this costs any time.

## invoke

```text
invoke FUNCTION SIGNATURE (ARGUMENT, ...) -> BLOCK unwind BLOCK
RESULT = invoke FUNCTION SIGNATURE (ARGUMENT, ...) -> BLOCK unwind BLOCK
```

A [`call`](calls.md#call) that ends the block. It goes to the first block when the function returns, and to the second, a landing pad, when it throws. You can use the result only on the first way.

An exception from an ordinary `call` leaves the function, even if the function has landing pads.

## landingpad

```text
RESULT:multi = landingpad cleanup
RESULT:multi = landingpad CLAUSE ...
```

The first instruction of a block with the flag `lpad`. It says what the block does with an exception:

| Clause | The block |
|---|---|
| `cleanup` | Runs destructors and then lets the exception go on |
| `catch @type` | Catches this type |
| `catchall` | Catches everything: `catch (...)` |
| `filter(@type ...)` | Handles an exception that isn't one of these types, for old exception specifications |

`proj` 0 is the address of the exception. `proj` 1 is a number that says which clause matched, called the selector.

## ehtypeid

```text
RESULT:i32 = ehtypeid SYMBOL
```

The selector for a type. If it equals the one from the landing pad, the exception has that type.

## resume

```text
resume EXCEPTION
```

A terminator. Lets the exception go on to the caller.

## unwind

```text
unwind EXCEPTION, SELECTOR
```

The same as `resume`, in a function that may be inlined. After inlining, this becomes a jump to the caller's landing pad. In a function that's compiled by itself, a `resume` takes its place.

## suspend

```text
suspend BLOCK
```

A terminator for coroutines: `co_await` and `co_yield`. The function returns, and the next call goes on in the given block.

```rust
suspend b1
```

Before any pass runs, the function is split at each `suspend`. The values that are needed later move to the coroutine's frame, and a `switch` at the start finds the place to go on. That's why you see no `suspend` in what `v++` prints.
