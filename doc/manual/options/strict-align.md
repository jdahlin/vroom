# Unaligned access: `-mstrict-align`

An `int` normally sits at an address that's a multiple of four. Most arm64 systems can also read one from any other address, and `v++` makes use of that. `-mstrict-align` tells it not to.

You need it for code that runs before the memory system is set up, as in a boot loader, where an unaligned access stops the processor.

The option is for arm64. On x86-64 it's an error, since unaligned access always works there.
