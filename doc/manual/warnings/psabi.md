# Vector passed without AVX: `-Wpsabi`

You pass a vector of 32 bytes or more to a function, and you compile without AVX. The vector then goes on the stack and not in a register.

```c
typedef double Four __attribute__((vector_size(32)));

void scale(Four v);
void run(Four *v) { scale(*v); }
```

```console
$ v++ -x c -c scale.c
scale.c:4:21: warning: AVX vector argument of type 'Four' (vector of 4 'double' values) without 'avx' enabled changes the ABI [-Wpsabi]
    4 | void run(Four *v) { scale(*v); }
      |                     ^
1 warning generated.
```

If `scale` is in a file that's compiled with `-mavx`, it looks in a register, and gets garbage. Compile all files that share the function with the same option:

```sh
v++ -x c -mavx -c scale.c
```

Passing a pointer to the vector avoids the question.

## Turn it on or off

In C, it's on by default. `-Wno-psabi` turns it off. In C++, `v++` doesn't give it yet.
