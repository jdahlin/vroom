/* cxx-unsupported: dump */
/* A base-of trait on a class whose definition was refused gives the
   definition's subclause and is held by it ([meta.rel]/5). */
struct B {};
struct K;
using A = K;
struct K {
    int x[sizeof((_Complex double){})];
};
bool b = __is_base_of(B, A);
