/* WebAssembly: a record whose one member is a bit-field is passed as the type it is declared with, which a call and the
 * function have to agree on (a module that does not is refused); the address of a variable is an asm operand as a value.
 *
 * TARGET: wasm32-unknown-emscripten wasm64-unknown-emscripten
 * LEVEL: -O2
 * NO-TEXT: pass_narrow: i64
 * TEXT: pass_wide: i64
 * TEXT: address: variable
 */
struct narrow_field {
    int value : 1;
};
struct wide_field {
    long long value : 3;
};
int narrow(struct narrow_field f);
int wide(struct wide_field f);
int pass_narrow(struct narrow_field *p)
{
    return narrow(*p);
}
int pass_wide(struct wide_field *p)
{
    return wide(*p);
}
static int variable;
void address(void)
{
    __asm__ volatile("drop %0" : : "r"(0), "g"(&variable));
}
