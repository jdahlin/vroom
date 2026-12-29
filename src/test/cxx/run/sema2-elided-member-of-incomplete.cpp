// A member that a call's result initializes: no constructor of its class is
// called, and the destructor is another unit's, so nothing here destroys the
// owner in it, whose class may stay incomplete (flang's IntrinsicProcTable in
// SemanticsContext).
extern "C" int printf(const char *, ...);

template <class T> struct Owner {
    T *held = nullptr;
    Owner() = default;
    Owner(Owner &&other) noexcept : held(other.held) {}
    ~Owner()
    {
        static_assert(sizeof(T) > 0);
        delete held;
    }
};
class Table {
    class Implementation;
    Table() = default;

  public:
    ~Table();
    Table(Table &&) = default;
    static Table configure();

  private:
    Owner<Implementation> implementation;
};
struct Aggregate {
    Table table;
};
struct Holder {
    Holder() : table{Table::configure()} {}
    const Table table;
};
inline Aggregate made() { return Aggregate{Table::configure()}; }
inline void discarded() { Aggregate{Table::configure()}; }

int main()
{
    printf("%d\n", sizeof(Holder) == sizeof(void *));
    return 0;
}
