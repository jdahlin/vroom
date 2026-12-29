// [class.default.ctor]/4: a default constructor written `= default` is defined
// where it is used, not where a function returns an object of the class: the
// member's destructor, which it would call, needs the complete type.
template <class T> struct Owner {
    T *held = nullptr;
    Owner() = default;
    Owner(Owner &&from) : held(from.held) { from.held = nullptr; }
    ~Owner()
    {
        static_assert(sizeof(T) > 0);
        delete held;
    }
};
class Table {
    class Rows;
    Table() = default;

  public:
    ~Table();
    Table(Table &&) = default;
    static Table make(int count);
    int count() const;

  private:
    Owner<Rows> rows;
};
static int use()
{
    auto braced{Table::make(1)};
    Table parenthesized(Table::make(2));
    Table copied = Table::make(3);
    Table::make(4);
    return braced.count() + parenthesized.count() + copied.count();
}
class Table::Rows {
  public:
    int count;
    static int destroyed;
    ~Rows() { destroyed += count; }
};
int Table::Rows::destroyed;
Table::~Table() = default;
Table Table::make(int count)
{
    Table made;
    made.rows.held = new Rows{count};
    return made;
}
int Table::count() const { return rows.held->count + 100 * Rows::destroyed; }

int main()
{
    if (use() != 6 + 3 * 400)
        return 1;
    return Table::make(0).count() != 1000;
}
