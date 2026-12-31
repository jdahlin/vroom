/* cxx-run-requires: os=linux */
/* [ext:gnu_attributes] ifunc("symbol"): the function named, which runs when the
   program is loaded, returns the address of the one that is called (V8's
   PartitionAlloc chooses by the processor's features so). */
namespace
{
int plus_one(int x)
{
    return x + 1;
}
} // namespace
static int twice(int x)
{
    return x * 2;
}
template <bool Negates> int sign(int x)
{
    return Negates ? -x : x;
}

using Chosen = int(int);
extern "C" Chosen *choose_plus_one()
{
    return plus_one;
}
extern "C" Chosen *choose_twice()
{
    return &twice;
}
static Chosen *choose_sign()
{
    return sign<true>;
}

int calls_plus_one(int) __attribute__((ifunc("choose_plus_one")));
extern "C" int calls_twice(int) __attribute__((ifunc("choose_twice")));
namespace n
{
[[gnu::ifunc("_ZL11choose_signv")]] int calls_sign(int);
}

int (*volatile in_data)(int) = calls_plus_one;

int main()
{
    if (calls_plus_one(4) != 5 || calls_twice(4) != 8 || n::calls_sign(4) != -4)
        return 1;
    int (*volatile in_code)(int) = calls_plus_one;
    if (in_data(1) != 2 || in_code(2) != 3)
        return 2;
    return in_data == in_code ? 0 : 3;
}
