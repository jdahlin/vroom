# Switch statements: `-fno-jump-tables`

A `switch` with many cases becomes a table of addresses, and the program jumps to the right one in a single step. `-fno-jump-tables` uses comparisons instead.

It's meant for kernels and other code that avoids indirect jumps, because an attacker can try to steer them. For other programs it makes a large `switch` slower and gains nothing.

It works in C. In C++, `v++` accepts it but still makes tables.
