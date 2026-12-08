/* cxx-run-vflags: -fvir-cxx=only */
// reads of internal const variables with constant initializers that are not
// usable in constant expressions: their values, as the C lowering folds them
extern "C" int printf(const char *, ...);

static const double ratio = 2.5;
static const float small = 0.5f;

namespace
{
const double hidden = -1.25;
}

__attribute__((noinline)) int sum()
{
    static const double local = 4.75;
    return static_cast<int>((ratio + small + hidden + local) * 4);
}

int main()
{
    printf("%d\n", sum());
}
