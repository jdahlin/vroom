/* sema2: a scalar that code initializes takes its own size and alignment, in
 * its symbol too.
 *
 * Why: each took a pointer's, so a copy relocation or another unit's
 * definition of the symbol had another size.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * MATCH: c: \.size\tc, 1
 * MATCH: i: \.size\ti, 4
 */
int first();
char c = first();
int i = first();
