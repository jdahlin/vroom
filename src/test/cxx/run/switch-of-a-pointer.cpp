//% skip when=arch:wasm32 why=a pointer has 32 bits there and the enumeration 64
/* A switch over the bits of a pointer: the cases' bounds are 64-bit numbers, also where the lowering reads the pointer
   itself.  V8's d8 keeps an access policy in an object's field so, and its check never ended. */
extern "C" int printf(const char *, ...);
enum class Policy : __UINTPTR_TYPE__ { Deny, Allow, SameContext, SecurityToken };
struct Object {
    __attribute__((noinline)) void *field();
    void *p;
};
void *Object::field() { return p; }
__attribute__((noinline)) int same(Object *o) { return o->p != nullptr; }
__attribute__((noinline)) int token(Object *o)
{
    if (o->p)
        return 7;
    return 8;
}

int check(Object *o)
{
    switch (static_cast<Policy>(reinterpret_cast<__UINTPTR_TYPE__>(o->field()))) {
    case Policy::Deny:
        return 0;
    case Policy::Allow:
        return 1;
    case Policy::SameContext:
        return same(o) + 1;
    case Policy::SecurityToken:
        return token(o);
    }
    return -1;
}

/* a table; and a bound that has bits above 32 */
int many(Object *o)
{
    switch (reinterpret_cast<__UINTPTR_TYPE__>(o->field())) {
    case 10: return same(o) + 10;
    case 11: return token(o) + 10;
    case 12: return same(o) * 3;
    case 13: return token(o) * 3;
    case 14: return same(o) * 5;
    case 15: return token(o) * 5;
    case 16: return same(o) - 9;
    case 0x10000000aULL: return token(o) - 9;
    default: return -1;
    }
}

int main()
{
    for (__UINTPTR_TYPE__ i = 0; i < 6; i++) {
        Object o{reinterpret_cast<void *>(i)};
        printf("%d ", check(&o));
    }
    printf("\n");
    for (__UINTPTR_TYPE__ i = 9; i < 18; i++) {
        Object o{reinterpret_cast<void *>(i)};
        printf("%d ", many(&o));
    }
    Object high{reinterpret_cast<void *>(0x10000000aULL)};
    printf("%d\n", many(&high));
}
