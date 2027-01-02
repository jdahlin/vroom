# All VIR instructions

This list has every instruction that you can see in a printed function, in alphabetical order. The pages behind the links show how each one is written, what it does, and when it's undefined.

| Instruction | Does |
|---|---|
| [`acas`](instructions/atomics.md#acas) | Compare and exchange |
| [`add`](instructions/integer.md#add) | Integer addition |
| [`addc`](instructions/integer.md#addc-subb-and-carry) | Addition with a carry |
| [`afence`](instructions/atomics.md#afence) | Full memory barrier |
| [`alloca`](instructions/system.md#alloca) | Take memory from the stack |
| [`aload`](instructions/atomics.md#aload) | Atomic load |
| [`and`](instructions/bits.md#and-or-and-xor) | Bitwise and |
| [`ashr`](instructions/bits.md#lshr-and-ashr) | Shift right, signed |
| [`asm`](instructions/calls.md#asm) | Inline assembly |
| [`asmgoto`](instructions/terminators.md#asmgoto) | Inline assembly that can jump |
| [`astore`](instructions/atomics.md#astore) | Atomic store |
| [`axadd`](instructions/atomics.md#axadd) | Atomic addition |
| [`axchg`](instructions/atomics.md#axchg) | Atomic exchange |
| [`barrier`](instructions/system.md#barrier) | Keep memory accesses in order |
| [`bitcast`](instructions/conversions.md#bitcast) | The same bits as another type |
| [`br`](instructions/terminators.md#br) | Go to a block |
| [`brif`](instructions/terminators.md#brif) | Go to one of two blocks |
| [`bswap`](instructions/bits.md#bswap) | Reverse the bytes |
| [`call`](instructions/calls.md#call) | Call a function |
| [`carry`](instructions/integer.md#addc-subb-and-carry) | The carry of an addition or subtraction |
| [`clz`](instructions/bits.md#clz-and-ctz) | Count the zeros at the top |
| [`crc32c64`](instructions/integer.md#crc32c64) | Update a CRC-32C checksum |
| [`ctz`](instructions/bits.md#clz-and-ctz) | Count the zeros at the bottom |
| [`data`](instructions/memory.md#data) | The address of a constant table |
| [`debugtrap`](instructions/system.md#debugtrap) | Breakpoint |
| [`ehtypeid`](instructions/exceptions.md#ehtypeid) | The selector for an exception type |
| [`ext`](instructions/conversions.md#ext) | Extend from a smaller width |
| [`f2s`](instructions/conversions.md#f2s-and-f2u) | Floating point to signed integer |
| [`f2u`](instructions/conversions.md#f2s-and-f2u) | Floating point to unsigned integer |
| [`fabs`](instructions/floating-point.md#fabs) | Absolute value |
| [`fadd`](instructions/floating-point.md#fadd-fsub-fmul-and-fdiv) | Floating-point addition |
| [`fcmp`](instructions/comparison.md#fcmp) | Compare floating-point numbers |
| [`fdiv`](instructions/floating-point.md#fadd-fsub-fmul-and-fdiv) | Floating-point division |
| [`fext`](instructions/conversions.md#fext) | `f32` to `f64` |
| [`fma`](instructions/floating-point.md#fma) | Multiply and add with one rounding |
| [`fmax`](instructions/floating-point.md#fmin-and-fmax) | The larger of two numbers |
| [`fmin`](instructions/floating-point.md#fmin-and-fmax) | The smaller of two numbers |
| [`fmul`](instructions/floating-point.md#fadd-fsub-fmul-and-fdiv) | Floating-point multiplication |
| [`fneg`](instructions/floating-point.md#fneg) | Change the sign |
| [`fpcontrol`](instructions/system.md#fpcontrol) | Read the floating-point control register |
| [`frameaddr`](instructions/system.md#frameaddr-and-retaddr) | The address of a stack frame |
| [`fsqrt`](instructions/floating-point.md#fsqrt) | Square root |
| [`fround`](instructions/floating-point.md#fround) | Rounding to an integral number |
| [`fsub`](instructions/floating-point.md#fadd-fsub-fmul-and-fdiv) | Floating-point subtraction |
| [`ftrunc`](instructions/conversions.md#ftrunc) | `f64` to `f32` |
| [`hext`](instructions/conversions.md#hext) | `_Float16` to `f32` or `f64` |
| [`hint`](instructions/system.md#hint) | arm64 hint or barrier |
| [`htrunc`](instructions/conversions.md#htrunc) | `f32` or `f64` to `_Float16` |
| [`i2p`](instructions/conversions.md#i2p) | Integer to pointer |
| [`ibr`](instructions/terminators.md#ibr) | Go to the address of a block |
| [`icmp`](instructions/comparison.md#icmp) | Compare integers or pointers |
| [`invoke`](instructions/exceptions.md#invoke) | Call a function that may throw |
| [`isconst`](instructions/comparison.md#isconst) | Ask if a value is a constant |
| [`landingpad`](instructions/exceptions.md#landingpad) | Receive an exception |
| [`load`](instructions/memory.md#load) | Read memory |
| [`longjmp`](instructions/system.md#longjmp) | Go back to a `setjmp` |
| [`lshr`](instructions/bits.md#lshr-and-ashr) | Shift right, unsigned |
| [`memcpy`](instructions/memory.md#memcpy) | Copy a number of bytes |
| [`memset`](instructions/memory.md#memset) | Fill a number of bytes |
| [`mul`](instructions/integer.md#mul) | Integer multiplication |
| [`neg`](instructions/integer.md#neg) | Integer negation |
| [`nop`](instructions/system.md#nop) | Nothing |
| [`not`](instructions/bits.md#not) | Flip every bit |
| [`objsize`](instructions/memory.md#objsize) | The bytes left in an object |
| [`or`](instructions/bits.md#and-or-and-xor) | Bitwise or |
| [`p2i`](instructions/conversions.md#p2i) | Pointer to integer |
| [`param`](instructions/calls.md#param) | An argument of the function |
| [`popcnt`](instructions/bits.md#popcnt) | Count the 1 bits |
| [`prefetch`](instructions/targets.md#prefetch) | Fetch a cache line ahead of time |
| [`proj`](instructions/calls.md#proj) | One of several results |
| [`psub`](instructions/memory.md#psub) | The distance between two pointers |
| [`ptradd`](instructions/memory.md#ptradd) | Move a pointer |
| [`resume`](instructions/exceptions.md#resume) | Let an exception go on |
| [`ret`](instructions/terminators.md#ret) | Return |
| [`retaddr`](instructions/system.md#frameaddr-and-retaddr) | The return address |
| [`rotl`](instructions/bits.md#rotl) | Rotate left |
| [`s2f`](instructions/conversions.md#s2f-and-u2f) | Signed integer to floating point |
| [`sdiv`](instructions/integer.md#sdiv) | Signed division |
| [`select`](instructions/comparison.md#select) | Choose one of two values |
| [`setjmp`](instructions/system.md#setjmp) | Save a place to come back to |
| [`shl`](instructions/bits.md#shl) | Shift left |
| [`smulhi`](instructions/integer.md#umulhi-and-smulhi) | High half of a signed product |
| [`srem`](instructions/integer.md#srem) | Signed remainder |
| [`stackrestore`](instructions/system.md#stacksave-and-stackrestore) | Free memory from `alloca` |
| [`stacksave`](instructions/system.md#stacksave-and-stackrestore) | Remember the stack pointer |
| [`store`](instructions/memory.md#store) | Write memory |
| [`sub`](instructions/integer.md#sub) | Integer subtraction |
| [`subb`](instructions/integer.md#addc-subb-and-carry) | Subtraction with a borrow |
| [`suspend`](instructions/exceptions.md#suspend) | Pause a coroutine |
| [`switch`](instructions/terminators.md#switch) | Go to a block chosen by a number |
| [`tlsaddr`](instructions/memory.md#tlsaddr) | The address of a thread-local variable |
| [`trap`](instructions/terminators.md#trap) | Stop the program |
| [`trunc`](instructions/conversions.md#trunc) | `i64` to `i32` |
| [`u2f`](instructions/conversions.md#s2f-and-u2f) | Unsigned integer to floating point |
| [`udiv`](instructions/integer.md#udiv) | Unsigned division |
| [`umulhi`](instructions/integer.md#umulhi-and-smulhi) | High half of an unsigned product |
| [`umulwide`](instructions/integer.md#umulwide) | Both halves of an unsigned product |
| [`unwind`](instructions/exceptions.md#unwind) | Let an exception go on, after inlining |
| [`urem`](instructions/integer.md#urem) | Unsigned remainder |
| [`va_arg`](instructions/calls.md#va_arg) | The next variable argument |
| [`va_start`](instructions/calls.md#va_start) | Begin with the variable arguments |
| [`vbitsel`](instructions/vectors.md#vbitsel) | Choose bit by bit with a mask |
| [`vconst`](instructions/vectors.md#vconst) | Constant vector |
| [`vextract`](instructions/vectors.md#vextract) | Take a lane out |
| [`vf2s`](instructions/vectors.md#vs2f-and-vf2s) | Floating-point lanes to integers |
| [`vfcmp`](instructions/vectors.md#vicmp-and-vfcmp) | Compare floating-point lanes |
| [`vhalf`](instructions/vectors.md#vjoin-and-vhalf) | Half of a vector |
| [`vicmp`](instructions/vectors.md#vicmp-and-vfcmp) | Compare integer lanes |
| [`vinsert`](instructions/vectors.md#vinsert) | Replace a lane |
| [`vjoin`](instructions/vectors.md#vjoin-and-vhalf) | Join two vectors |
| [`vnarrow`](instructions/vectors.md#vwiden-and-vnarrow) | 16-bit lanes to bytes |
| [`vreduce`](instructions/vectors.md#vreduce) | Add up the lanes |
| [`vrev`](instructions/vectors.md#vrev) | Reverse the lanes |
| [`vs2f`](instructions/vectors.md#vs2f-and-vf2s) | Integer lanes to floating point |
| [`vseries`](instructions/vectors.md#vseries) | 0, 1, 2, and so on |
| [`vshuffle`](instructions/vectors.md#vshuffle) | Rearrange bytes |
| [`vsplat`](instructions/vectors.md#vsplat) | One number in every lane |
| [`vwiden`](instructions/vectors.md#vwiden-and-vnarrow) | Bytes to 16-bit lanes |
| [`neon`](instructions/targets.md#neon) | An arm64 vector instruction |
| [`neoninto`](instructions/targets.md#neoninto) | An arm64 vector instruction that changes its destination |
| [`wasm`](instructions/targets.md#wasm) | A WebAssembly instruction |
| [`wasmeffect`](instructions/targets.md#wasmeffect) | A WebAssembly instruction with an effect |
| [`x86`](instructions/targets.md#x86) | An x86 instruction |
| [`x86dot`](instructions/targets.md#x86dot) | An x86 instruction with three operands |
| [`x86gather`](instructions/targets.md#x86gather-and-x86gathermask) | Load lanes from different addresses |
| [`x86gathermask`](instructions/targets.md#x86gather-and-x86gathermask) | The same, for some lanes |
| [`x86maskload`](instructions/targets.md#x86maskload-and-x86maskstore) | Load some lanes |
| [`x86maskstore`](instructions/targets.md#x86maskload-and-x86maskstore) | Store some lanes |
| [`x87`](instructions/targets.md#x87) | Arithmetic on `long double` |
| [`xor`](instructions/bits.md#and-or-and-xor) | Bitwise exclusive or |

Six more exist only inside the compiler, because the text has a shorter form for them. `iconst`, `fconst`, `symaddr`, `slotaddr`, and `labeladdr` are [constants](types.md#constants), and `bparam` is a [block parameter](control-flow.md#block-parameters).

## How to read an instruction

```text
RESULT:TYPE = NAME.SUFFIX OPERAND, OPERAND FLAG ...
```

The suffix is a part of what the instruction does: the condition of a comparison, or the number of bytes of an access. An operand is a value or a constant. In the descriptions, capital letters stand for something that you fill in, and the type is there only if there's just one that fits. The flags at the end add a promise or a detail. An instruction without a result starts with its name.
