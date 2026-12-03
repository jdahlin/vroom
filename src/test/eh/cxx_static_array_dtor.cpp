// [except.ctor]/2, [basic.start.term]/1: a static array's elements are destroyed at exit, last first;
// when one's destructor throws the elements before it are still destroyed while the exception
// propagates, as clang's __cxx_global_array_dtor (its landing pad destroys the rest).  Seen only when
// something catches it: exit called through a pointer (not known to be nothrow) inside a try-block.
extern "C" void _exit(int);
extern "C" void exit(int);

static int gone, order, wrong;

struct D {
    int i;
    ~D() noexcept(false)
    {
        /* the function-local array (constructed last) first, each last first: 5, 4, 3, 2, 1, 0 */
        if (i != 5 - order)
            wrong = 1;
        order++;
        gone |= 1 << i;
        if (i == 2)
            throw i;
    }
};

static D arr[4] = {{0}, {1}, {2}, {3}};

void (*volatile quit)(int) = exit;

static int local_array()
{
    static D in_function[2] = {{4}, {5}};
    return in_function[1].i;
}

int main()
{
    if (local_array() != 5)
        return 2;
    try {
        quit(0);
    } catch (int e) {
        /* 5, 4, 3, 2 (throws), 1, 0 */
        if (e == 2 && gone == 0x3f && !wrong)
            _exit(0);
        _exit(1);
    }
    return 3;
}
