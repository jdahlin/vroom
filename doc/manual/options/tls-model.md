# Thread-local variables: `-ftls-model`

Each thread has its own copy of a `thread_local` variable, and there are several ways to find it. The general way works everywhere and calls a function. The fast ones are a single instruction, but work only in some places.

| Model | Where it works |
| --- | --- |
| `global-dynamic` | everywhere; the default with `-fPIC` |
| `local-dynamic` | for variables used only inside the library |
| `initial-exec` | in programs, and in libraries loaded when the program starts |
| `local-exec` | in the program itself only |

`v++` already picks the fastest one that's safe when it can tell. The option is for libraries that never get loaded with `dlopen`, where `initial-exec` avoids the call.

If you use it and somebody does load the library with `dlopen`, loading can fail with `cannot allocate memory in static TLS block`.

For a single variable, use `__attribute__((tls_model("initial-exec")))`. `v++` makes the same code for `local-dynamic` as for `global-dynamic`.
