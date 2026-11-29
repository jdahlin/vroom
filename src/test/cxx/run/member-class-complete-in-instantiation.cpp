/* [temp.inst]/2: a member class of a class template, defined outside it,
   that a static_assert of the template needs complete while the
   specialization is instantiated (V8's SegmentedTable::FreelistHead) */
extern "C" int printf(const char *, ...);

template <typename T> struct trivial {
    static constexpr bool value = __is_trivially_copyable(T);
};

template <typename E, int size> struct Table {
    struct Head;
    static_assert(trivial<Head>::value);
    static int head_size();
};

template <typename E, int size> struct Table<E, size>::Head {
    int next = size;
    E length = 2;
};

template <typename E, int size> int Table<E, size>::head_size()
{
    Head h;
    return h.next * 10 + h.length + static_cast<int>(sizeof(Head));
}

int main()
{
    printf("%d\n", Table<int, 4>::head_size());
    return 0;
}
