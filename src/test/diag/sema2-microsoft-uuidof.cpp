/* diag-vxx-flags: --target=x86_64-pc-windows-msvc -std=c++20 */
/* [ext:microsoft_uuidof], [ext:microsoft_declspec] uuid: what has no GUID, or two */
struct None {
};
const auto &before = __uuidof(None);
struct _GUID {
    unsigned long Data1;
    unsigned short Data2, Data3;
    unsigned char Data4[8];
};
struct __declspec(uuid("10000000-0000-0000-C000-000000000046")) A {
};
struct __declspec(uuid("20000000-0000-0000-C000-000000000046")) B {
};
struct Derived : A {
};
template <class, class = int> struct Holder {
};
template <class T> struct __declspec(uuid("30000000-0000-0000-C000-000000000046")) Own {
};
const auto &none = __uuidof(None);
const auto &derived = __uuidof(Derived);
const auto &fundamental = __uuidof(int);
const auto &one = __uuidof(1);
const auto &twice = __uuidof(A **);
const auto &several = __uuidof(Holder<A, B>);
const auto &own = __uuidof(Own<int>);
template <class T> const _GUID &of()
{
    return __uuidof(T);
}
const auto &instantiated = of<None>();
struct __declspec(uuid("20000000-0000-0000-C000-000000000047")) A;
struct __declspec(uuid("20000000-0000-0000-c000-000000000046")) B;
struct __declspec(uuid("20000000-0000-0000-C000")) Short;
struct __declspec(uuid("{20000000-0000-0000-C000-000000000046")) Brace;
struct __declspec(uuid("2000000g-0000-0000-C000-000000000046")) Digit;
struct __declspec(uuid(3)) Number;
