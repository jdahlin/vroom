/* Without -fdirect-access-external-data a position-independent program asks the global offset table for a variable of
 * another file, and with the option's opposite one at a fixed address does too, as clang.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0 -O2
 * FLAGS: -fno-pie -fno-direct-access-external-data
 * MATCH: reads: elsewhere@GOTPCREL
 * NO-MATCH: reads_own: GOT
 */
extern int elsewhere;
int own;
int reads(void) { return elsewhere; }
int reads_own(void) { return own; }
