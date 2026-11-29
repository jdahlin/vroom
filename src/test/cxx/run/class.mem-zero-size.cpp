/* [ext:gnu_zero_length_array]: a class that is not empty but whose data
   members are all arrays of no elements (or flexible) takes no bytes, as do
   classes made of such (V8's cppgc AgeTable and CagedHeapLocalData) */
extern "C" int printf(const char *, ...);

enum class Age : unsigned char { old, young };

class Table
{
    static constexpr int mask = 7;

  public:
    Age get(int i) const { return entries[i & mask]; }
    void set(int i, Age a) { entries[i & mask] = a; }

  private:
    Age entries[0];
};

struct Flexible {
    static constexpr int k = 1;
    int entries[];
};

struct Data {
    Table table;
};

struct Between {
    char before;
    Table table;
    char after;
};

struct Derived : Table {
};

struct With : Table {
    int i;
};

struct Empty {
};

struct OverEmpty : Empty {
    Table table;
};

struct Ints {
    int none[0];
};

alignas(8) static unsigned char storage[64];

int main()
{
    printf("%zu %zu %zu %zu\n", sizeof(Table), sizeof(Data), sizeof(Between),
           __builtin_offsetof(Between, after));
    printf("%zu %zu %zu %zu %zu\n", sizeof(Derived), sizeof(With),
           sizeof(OverEmpty), sizeof(Ints), alignof(Ints));
    printf("%zu %zu %d %d\n", sizeof(Flexible), sizeof(Table[4]),
           (int)__is_empty(Table), (int)__is_empty(Derived));
    Data &data = *reinterpret_cast<Data *>(storage);
    data.table.set(3, Age::young);
    Between b{1, {}, 2};
    printf("%d %d %d\n", storage[3], (int)data.table.get(3), b.before + b.after);
    Table *table = new Table;
    delete table;
    Flexible *flexible = new Flexible;
    delete flexible;
    Data local;
    Data copy = local;
    copy = local;
    return 0;
}
