// compiled from standard input (`v++ -x c++ - < stdin.cpp`): the main file is "<stdin>", as clang names it
template <class T> static T twice(T x) { return x + x; }

struct Set {
    Set() { value = 21; }
    int value;
};

static Set global;

int main()
{
    if (__builtin_strcmp(__FILE__, "<stdin>"))
        return 1;
    if (twice(global.value) != 42)
        return 2;
    return 0;
}
