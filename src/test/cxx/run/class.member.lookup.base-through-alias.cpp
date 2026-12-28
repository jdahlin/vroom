// [class.member.lookup], [dcl.typedef]/2: a base named by a typedef-name of a
// specialization that derives from its template argument: that class's
// members, a type or an object's, are found (LibreOffice's
// using X_Base = cppu::ImplInheritanceHelper<Y, ...>)
extern "C" int printf(const char *, ...);

struct Mutex {
    int locked;
};
struct Guard {
    Mutex &held;
    Guard(Mutex &m) : held(m) { held.locked++; }
};
struct Interface {};
struct Base {
    Mutex mutex{};
    struct Inner {
        int x;
    };
};

template <class First, class... Rest>
struct Helper : public First, public Rest... {};
template <class T> struct Twice : Helper<T> {};

using Alias = Helper<Base, Interface>;
typedef Helper<Base> Typedef;
using Again = Alias;
using Nested = Twice<Typedef>;

struct Direct : Helper<Base> {
    int f();
};
struct A : Alias {
    int f();
};
struct B : Typedef {
    int f();
};
struct C : Again {
    int f();
};
struct D : Nested {
    int f();
};

int Direct::f()
{
    Guard guard(mutex);
    return static_cast<Inner *>(nullptr) == nullptr && mutex.locked == 1;
}
int A::f()
{
    Guard guard(mutex);
    return static_cast<Inner *>(nullptr) == nullptr && mutex.locked == 1;
}
int B::f()
{
    Guard guard(mutex);
    return static_cast<Inner *>(nullptr) == nullptr && mutex.locked == 1;
}
int C::f()
{
    Guard guard(mutex);
    return static_cast<Inner *>(nullptr) == nullptr && mutex.locked == 1;
}
int D::f()
{
    Guard guard(mutex);
    return static_cast<Inner *>(nullptr) == nullptr && mutex.locked == 1;
}

int main()
{
    printf("%d %d %d %d %d\n", Direct().f(), A().f(), B().f(), C().f(), D().f());
}
