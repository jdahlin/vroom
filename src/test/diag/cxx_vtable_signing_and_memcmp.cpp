/* diag-vxx-flags: -std=c++20 -fsyntax-only -ferror-limit=0 */
/* [ext:clang_ptrauth_vtable_pointer], [impl.clang]: the policy's arguments, and
   the classes it may be an attribute of */
#define V(...) [[clang::ptrauth_vtable_pointer(__VA_ARGS__)]]
struct V(no_authentication, no_address_discrimination, no_extra_discrimination) A1 { virtual void f(); };
struct V(process_independent, address_discrimination, custom_discrimination, 42) A2 { virtual void f(); };
struct V(process_independent, address_discrimination) A3 { virtual void f(); };
struct V(process_independent, address_discrimination, bogus) A4 { virtual void f(); };
struct V(process_independent, bogus, type_discrimination) A5 { virtual void f(); };
struct V(default_key, address_discrimination, type_discrimination) A6 { virtual void f(); };
struct V(process_independent, address_discrimination, type_discrimination, 4) A7 { virtual void f(); };
struct V(process_independent, address_discrimination, custom_discrimination) A8 { virtual void f(); };
struct V(process_independent, address_discrimination, custom_discrimination, 1, 2) A9 { virtual void f(); };
struct V(process_independent, address_discrimination, type_discrimination) B1 { };
struct V(process_independent, address_discrimination, type_discrimination) B2 : A1 { };
constexpr int k = 3;
struct [[clang::ptrauth_vtable_pointer]] B5 { virtual void f(); };
struct __attribute__((ptrauth_vtable_pointer(process_independent, address_discrimination, custom_discrimination, 70000))) B6 { virtual void f(); };
struct V(process_independent, 1, type_discrimination) B7 { virtual void f(); };
template <class T> struct V(process_independent, address_discrimination, type_discrimination) C1 { };
C1<int> c1;
/* [impl.clang]: memcmp and bcmp of narrow characters alone are constant */
constexpr char ca[] = {1, 2};
constexpr unsigned char u[] = {1, 2};
constexpr int b[] = {1, 2};
constexpr short s[] = {1, 2};
constexpr unsigned ub[] = {1, 2};
static_assert(__builtin_memcmp(b, b, 8) == 0);
static_assert(__builtin_memcmp(b, ub, 8) == 0);
static_assert(__builtin_memcmp(ca, u, 2) == 0);
static_assert(__builtin_bcmp(ca, u, 2) == 0);
static_assert(__builtin_memcmp(ca, b, 2) != 0);
static_assert(__builtin_memcmp(s, b, 2) == 0);
static_assert(__builtin_memcmp(ca, b, 0) == 0);
static_assert(__builtin_bcmp(b, b, 8) == 0);
static_assert(__builtin_bcmp(b, ub, 8) == 0);
static_assert(__builtin_bcmp(ca, b, 1) == 0);
