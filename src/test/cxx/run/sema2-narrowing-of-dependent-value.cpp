/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.init.list]/7, [temp.dep.constexpr]: whether a value-dependent value
   narrows is each specialization's to say */
struct Storage {
    int size;
    Storage(int n) : size(n)
    {
    }
};

template <typename T> struct Array {
    Storage storage;
    char width;
    Array() : storage{sizeof(T)}, width{sizeof(T)}
    {
    }
};

template <typename T> int count()
{
    short n{sizeof(T)};
    return n;
}

int main()
{
    Array<long long> a;
    return a.storage.size + a.width + count<long long>() - 24;
}
