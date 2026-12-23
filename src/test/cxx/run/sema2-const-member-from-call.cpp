/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* [expr.const]/4, [class.static.data]/4: a const static data member
   initialized by a constexpr call, of a class or of a class template, is a
   constant: a read of it needs no object, and none is defined (a reference to
   one did not link) */
typedef __SIZE_TYPE__ size_t;
template <class T> struct Limits {
    static constexpr T max()
    {
        return ~T(0);
    }
};
constexpr int five()
{
    return 5;
}

template <class T> struct Pool {
    bool full = false;
    size_t first();
    bool none(size_t i);

private:
    static const size_t NO_ITEM = Limits<size_t>::max();
    static const size_t NO_DEPENDENT_ITEM = Limits<T>::max();
    static const int FIVE = five();
};

template <class T> size_t Pool<T>::first()
{
    if (!full)
        return 0;
    return NO_ITEM;
}

template <class T> bool Pool<T>::none(size_t i)
{
    return i == NO_ITEM && i != NO_DEPENDENT_ITEM + 1 && FIVE == 5;
}

struct Tile {
    int v;
    constexpr int base() const
    {
        return v;
    }
};
constexpr Tile invalid_tile{-1};

struct Map {
    static const int INVALID = invalid_tile.base();
};

int same(int v)
{
    return v;
}

int main()
{
    Pool<unsigned long> pool;
    pool.full = true;
    return !pool.none(pool.first()) || same(Map::INVALID) != -1;
}
