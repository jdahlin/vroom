// [dcl.constexpr]/6 (no diagnostic required), as clang: a constexpr
// function whose call of a non-constexpr function takes an argument that
// needs a parameter's value is not diagnosed (V8's CheckInstanceMapRange)
struct Map {
    unsigned long p;
    constexpr unsigned long ptr() const
    {
        return p;
    }
};

struct Scheme {
    static unsigned compress(unsigned long a)
    {
        return static_cast<unsigned>(a);
    }
};

constexpr bool at_least(unsigned low, Map map)
{
    unsigned compressed = Scheme::compress(map.ptr());
    return compressed >= low;
}

int main()
{
    if (!at_least(1, Map{2}) || at_least(3, Map{2}))
        return 1;
    return 0;
}
