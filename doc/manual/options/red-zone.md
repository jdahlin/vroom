# Stack below the stack pointer: `-mno-red-zone`

On x86-64 Linux, a function that calls no others may keep data just below the stack pointer without reserving the space. That area is the red zone. An interrupt handler that runs on the same stack would overwrite it.

Compile with `-mno-red-zone` if your code runs in a kernel, or has interrupt handlers on x86-64. Ordinary programs don't need it, because Linux skips the area when it delivers a signal.
