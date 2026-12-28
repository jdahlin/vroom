/*
 * The address of a symbol in a module whose place the loader chooses: a sum
 * with its base for what the module itself defines, an imported global for
 * what another may, a weak hidden one included.
 *
 * Why: an absolute address is refused by the linker, and an offset before the
 * relocation's name by the assembler.
 *
 * TARGET: wasm32-unknown-emscripten
 * FLAGS: -fPIC -fvisibility=default -pthread
 * TEXT: own: __memory_base(.|\n)*hidden@MBREL
 * TEXT: inside: hidden@MBREL\+16
 * TEXT: outside: global\.get.other@GOT
 * TEXT: maybe: global\.get.perhaps@GOT
 * TEXT: function: __table_base(.|\n)*local@TBREL
 * TEXT: thread: global\.get.each@GOT@TLS
 */
extern int other;
__attribute__((visibility("hidden"))) extern int hidden[9];
__attribute__((visibility("hidden"), weak)) extern int perhaps;
extern _Thread_local int each;
static int local(void)
{
    return 1;
}
int own(void)
{
    return hidden[0];
}
int *inside(void)
{
    return &hidden[4];
}
int outside(void)
{
    return other;
}
int *maybe(void)
{
    return &perhaps;
}
int (*function(void))(void)
{
    return local;
}
int *thread(void)
{
    return &each;
}
