// eh-vflags: -fvir-cxx=only
// eh-prebuilt: _Z4makei
// the storage of a new-expression is freed when the initialization throws
// ([expr.new]/25), through a landing pad built directly
extern "C" void *malloc(__SIZE_TYPE__);
extern "C" void free(void *);
// ... and before the locals built before the allocation are destroyed
int freed, destroyed, destroyed_at_free;
void *operator new(__SIZE_TYPE__ size)
{
    return malloc(size);
}
void operator delete(void *p) noexcept
{
    freed++;
    destroyed_at_free = destroyed;
    free(p);
}
void operator delete(void *p, __SIZE_TYPE__) noexcept
{
    freed++;
    destroyed_at_free = destroyed;
    free(p);
}
struct Guard {
    ~Guard()
    {
        destroyed++;
    }
};
struct Thrower {
    int x;
    Thrower(int v) : x(v)
    {
        if (v)
            throw v;
    }
};
[[gnu::noinline]] Thrower *make(int v)
{
    Guard g;
    return new Thrower(v);
}
int main()
{
    try {
        make(5);
        return 1;
    } catch (int v) {
        if (v != 5 || freed != 1 || destroyed != 1)
            return 2;
        if (destroyed_at_free != 0)
            return 4;
    }
    Thrower *p = make(0);
    if (freed != 1 || destroyed != 2)
        return 3;
    delete p;
    return freed != 2;
}
