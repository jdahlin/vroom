/* [dcl.type.elab]/1 with a GNU attribute after the class-key: clang's
   type_visibility("default") (libc++abi's _LIBCXXABI_TYPE_VIS) in a
   forward declaration, which libc++abi's private_typeinfo.h has */
class __attribute__((__type_visibility__("default"))) A;
struct __attribute__((type_visibility("default"))) B;
struct catch_info {
    const A *a;
    const B *b;
};
class __attribute__((__type_visibility__("default"))) A {
public:
    int x;
};
struct B {
    int y;
};
int main()
{
    A a;
    B b;
    a.x = 1;
    b.y = 2;
    catch_info c = {&a, &b};
    if (c.a->x + c.b->y == 3)
        return 0;
    return 1;
}
