// eh-vflags: -fvir-cxx=only
// eh-prebuilt: _ZL19by_cleanup_functionv
// eh-prebuilt: _ZL13by_destructorv
// [stmt.dcl]/2, [except.ctor]: a forward goto destroys what it leaves, and
// when one of those throws, what is below it is destroyed too.

static int destroyed;

struct Counted {
    ~Counted()
    {
        destroyed++;
    }
};

struct Throwing {
    ~Throwing() noexcept(false)
    {
        throw 1;
    }
};

static void bad(int *)
{
    throw 2;
}

__attribute__((noinline)) static void by_cleanup_function()
{
    {
        Counted a;
        int x __attribute__((cleanup(bad))) = 0;
        goto out;
    }
out:;
}

__attribute__((noinline)) static void by_destructor()
{
    {
        Counted a;
        Throwing t;
        goto out;
    }
out:;
}

int main()
{
    int caught = 0;
    try {
        by_cleanup_function();
    } catch (int e) {
        caught += e;
    }
    try {
        by_destructor();
    } catch (int e) {
        caught += e;
    }
    return caught != 3 || destroyed != 2;
}
