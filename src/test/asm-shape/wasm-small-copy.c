/* A small copy on WebAssembly is loads and stores, as clang's: memory.copy is
 * a call in most engines.  The loads come first, so memmove is the same.  The
 * end of a function has neither `return` nor `unreachable`, and a result read
 * at once no local.
 *
 * TARGET: wasm32-unknown-emscripten
 * LEVEL: -O2
 * NO-TEXT: small: memory.copy
 * MATCH: small: (.*\n)*?\ti64.load\t32:p2align=0\n\ti64.store\t32:p2align=0
 * NO-TEXT: small: return
 * MATCH: odd: (.*\n)*?\ti32.load\t3:p2align=0\n\ti32.store\t3:p2align=0
 * TEXT: large: memory.copy
 * NO-TEXT: call: local.tee	5
 * NO-TEXT: call: i64.extend_i32_u
 */
struct small {
    int v[10];
};
struct large {
    int v[20];
};
struct pair {
    long long a, b;
};
int use(struct pair p);

void small(struct small *a, const struct small *b)
{
    *a = *b;
}
void odd(char *a, const char *b)
{
    __builtin_memmove(a, b, 7);
}
void large(struct large *a, const struct large *b)
{
    *a = *b;
}
int call(const struct pair *p)
{
    return use(*p);
}
