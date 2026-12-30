//% flags -std=c++17
/* [namespace.udecl]/14, [class.conv.fct]/1: a conversion function of the
   derived class hides the base's of the same type, not one of another type
   that a using-declaration names (libsass' SharedImpl) */
extern "C" int printf(const char *, ...);

struct Base {
    operator bool() const
    {
        return true;
    }
    operator long() const
    {
        return 1;
    }
};
template <class T> struct Shared : private Base {
    using Base::operator bool;
    operator T *() const
    {
        return nullptr;
    }
};
struct Before : private Base {
    using Base::operator bool;
    operator int *() const
    {
        return nullptr;
    }
};
struct After : private Base {
    operator int *() const
    {
        return nullptr;
    }
    using Base::operator bool;
};
struct Hiding : private Base {
    using Base::operator long;
    operator long() const
    {
        return 2;
    }
};

int main()
{
    Shared<int> shared;
    Before before;
    After after;
    Hiding hiding;
    int count = 0;
    if (Shared<int> copy = shared)
        count++;
    if (before)
        count++;
    if (after)
        count++;
    printf("%d %d %ld\n", count, static_cast<int *>(before) == nullptr,
           static_cast<long>(hiding));
}
