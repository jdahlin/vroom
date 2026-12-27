/* [dcl.init.aggr]/5, [class.base.init]/9: a member of a class that is not
   trivial, initialized by a list in place, may hold an array of scalars or
   trivial classes whose list is shorter than the array: the rest is zero
   (WebKit's JSONAtomStringCache: std::array<Slot, 512> m_cache { }) */
void *operator new(__SIZE_TYPE__, void *at) noexcept { return at; }

struct Pointer {
    int *p = nullptr;
    Pointer() {}
    Pointer(const Pointer &o) : p(o.p) {}
    ~Pointer() { p = nullptr; }
};

struct Pair {
    int a, b;
};

struct Slot {
    char16_t buffer[27]{};
    char16_t length{7};
    int given[4]{1, 2};
    Pair pairs[3]{{3, 4}};
    int grid[2][3]{{5}};
    Pointer pointer;
};

struct Array {
    Slot slots[5];
};

struct Cache {
    Array by_default{};
    Array by_constructor;
    int after = 9;
    Cache() : by_constructor{} {}
};

static int sum(const Array &array)
{
    int bad = 0;
    for (const Slot &s : array.slots) {
        for (char16_t c : s.buffer)
            bad += c != 0;
        bad += s.length != 7;
        bad += s.given[0] != 1 || s.given[1] != 2 || s.given[2] || s.given[3];
        bad += s.pairs[0].a != 3 || s.pairs[0].b != 4;
        bad += s.pairs[1].a || s.pairs[1].b || s.pairs[2].a || s.pairs[2].b;
        bad += s.grid[0][0] != 5 || s.grid[0][1] || s.grid[0][2];
        bad += s.grid[1][0] || s.grid[1][1] || s.grid[1][2];
        bad += s.pointer.p != nullptr;
    }
    return bad;
}

alignas(Cache) static unsigned char storage[sizeof(Cache)];

int main()
{
    for (unsigned char &byte : storage)
        byte = 0xa5;
    Cache *cache = new (storage) Cache;
    int result = sum(cache->by_default) + sum(cache->by_constructor) +
                 (cache->after != 9);
    cache->~Cache();
    return result;
}
