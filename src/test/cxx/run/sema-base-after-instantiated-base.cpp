/* [class.derived]/2, [temp.inst]/2: a later base-specifier that
   instantiates a class with bases of its own leaves the direct bases
   already declared as they are */

struct PoolBase {
    int type;
    PoolBase(int t) : type(t) {}
};

template <int N> struct Pool : PoolBase {
    Pool() : PoolBase(N) {}
    struct Item {
        int index = N;
        static int count()
        {
            return N;
        }
    };
};

struct Storage {
    int grfid = 3;
};

struct Persistent : Storage, Pool<5>::Item {};

struct Left {
    int l = 1;
};
template <class T> struct Middle : T {
    int m = 2;
};
struct Right {
    int r = 4;
};
struct Three : Left, Middle<Right>, Pool<6>::Item {};

static_assert(__is_base_of(Pool<5>::Item, Persistent));
static_assert(!__is_base_of(PoolBase, Persistent));
static_assert(__is_base_of(Right, Three));
static_assert(!__is_base_of(PoolBase, Three));
static_assert(sizeof(Three) == 4 * sizeof(int));

int main()
{
    Persistent p;
    if (p.grfid != 3 || p.index != 5 || Persistent::count() != 5)
        return 1;
    Three t;
    if (t.l != 1 || t.m != 2 || t.r != 4 || t.index != 6 ||
        Three::count() != 6)
        return 2;
    return 0;
}
