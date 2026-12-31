# Code in the order written: `-fno-reorder-blocks`

`v++` guesses which way a branch usually goes, and puts the code for the other way behind the rest of the function. The usual path then runs straight on. `-fno-reorder-blocks` leaves the code in the order in which you wrote it.

```cpp
int report(int);

int add(int *p, int n) {
  if (!p)
    return report(n);
  return *p + n;
}
```

A null pointer is unlikely, so with `-O2` the call of `report` comes last:

```asm
	testq	%rdi, %rdi
	je	.LBB4_2
.LBB4_3:
	addl	(%rdi), %esi
	movq	%rsi, %rax
.LBB4_4:
	retq
.LBB4_2:
	movq	%rsi, %rdi
	jmp	_Z6reporti@PLT
```

With `-fno-reorder-blocks`, the usual path has to jump over it:

```asm
	testq	%rdi, %rdi
	jne	.LBB4_3
.LBB4_2:
	movq	%rsi, %rdi
	jmp	_Z6reporti@PLT
.LBB4_3:
	addl	(%rdi), %esi
	movq	%rsi, %rax
.LBB4_4:
	retq
```

`v++` also takes negative numbers and paths that return an error as unlikely. The same goes for a path that only returns a constant, such as `return 0`, in a function that works out its result elsewhere. If it guesses wrong, say what you know with `[[likely]]` or `[[unlikely]]`.

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

GCC has the same option.
