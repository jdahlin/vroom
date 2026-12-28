/* A union, or a structure that holds one, whose only member is a scalar is
 * passed as that scalar, as a structure of one is; a union of two is not.
 *
 * TARGET: wasm32-unknown-emscripten
 * LEVEL: -O2
 * NO-TEXT: take: load
 * NO-TEXT: nested: load
 * NO-TEXT: real: load
 * NO-TEXT: make: store
 * TEXT: two: i32\.load
 */
union one { int a; };
struct holder { union one u; };
union number { double d; };
union both { int a; float b; };
int take(union one u) { return u.a; }
int nested(struct holder h) { return h.u.a; }
double real(union number n) { return n.d; }
union one make(int x)
{
    union one u = {x};
    return u;
}
int two(union both u) { return u.a; }
