/* sema2: `retain` places a function or variable in a section with
 * SHF_GNU_RETAIN (R), which --gc-sections keeps, and `used` emits it though
 * nothing here names it, also with internal linkage ([ext:gnu_attributes]).
 *
 * Why: sema2 took retain as a hint, and the linker dropped the section; a
 * used variable of internal linkage was not emitted.
 *
 * (a definition's .section directive is in the text of the one before it)
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * MATCH: _Z5firstv: \.section\t\.text\._ZL8functionv,"Rax"
 * MATCH: _ZL8functionv: \.section\t\.data\._ZL5local,"Raw"
 * MATCH: _ZL5local: \.section\t"mine","Raw"
 */
int first() { return 1; }
__attribute__((used, retain)) static int function() { return 2; }
__attribute__((used, retain)) static int local = 1;
__attribute__((used, retain, section("mine"))) int in_section = 2;
