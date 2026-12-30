# Assembly code: `-S`

`-S` shows you the machine instructions that `v++` makes from your code, as text. Use it to see whether a function was inlined or a loop vectorized.

```cpp
int square(int n) {
  return n * n;
}
```

```console
$ v++ -O2 -S square.cpp -o -
_Z6squarei:
	imull	%edi, %edi
	movq	%rdi, %rax
	retq
```

The real output has more lines, which tell the assembler about sections and stack unwinding. With `-o -` it goes to the terminal, and without it to `square.s`.

`_Z6squarei` is the C++ name `square(int)` as the linker sees it. Pipe the output through `c++filt` to get readable names back.

On x86-64 the text is in AT&T syntax, with the destination last. `-masm=intel` isn't supported.
