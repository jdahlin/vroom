/* vcc-requires: os=emscripten */
/* The low half of a symbol's address is no constant: the lowering that writes a narrowed constant as an i32 took the
   symbol for 0 (vcc/unsigned_divconst on wasm64). */
static int anchor[4];

__attribute__((noinline)) unsigned low(const void *p)
{
    return (unsigned)(__UINTPTR_TYPE__)p;
}

int main(void)
{
    unsigned here = (unsigned)(__UINTPTR_TYPE__)&anchor[1];
    return here != low(&anchor[1]) || !here;
}
