/* cxx-run-flags: -std=c++20 */
/* vtest-expect exit=0
   [dcl.enum]/3: an enumeration an opaque-enum-declaration declares and an
   enum-specifier defines later.  An alias made in between names its
   enumerators, so that T object(Alias::a) declares a variable, no function */
namespace outer
{
enum class Command : int;
enum Plain : short;
namespace inner
{
/* (Mojo's generated headers write these) */
using Command = Command;
typedef Plain Named;
using Again = Command;
} // namespace inner
enum class Command : int { insert = 3, select };
enum Plain : short { plain = 5 };
} // namespace outer

struct Intent {
    explicit Intent(outer::Command c) : value(static_cast<int>(c)) {}
    Intent(outer::Plain p, outer::Command c)
        : value(p * 10 + static_cast<int>(c))
    {
    }
    int value;
};

Intent global(outer::inner::Command::select);

struct Holder {
    enum class Kind : int;
    using Alias = Kind;
    enum class Kind : int { a = 6 };
    enum class Outside : int;
    using Other = Outside;
};
enum class Holder::Outside : int { b = 7 };

struct Taken {
    explicit Taken(Holder::Kind k) : value(static_cast<int>(k)) {}
    explicit Taken(Holder::Outside o) : value(static_cast<int>(o)) {}
    int value;
};

template <class T> struct Generic {
    enum class Kind : int;
    using Alias = Kind;
    struct Item {
        explicit Item(Kind k) : value(static_cast<int>(k)) {}
        int value;
    };
    int sum()
    {
        Item one(Kind::c);
        Item two(Alias::c);
        return one.value + two.value;
    }
};
template <class T> enum class Generic<T>::Kind : int { c = 8 };

int main()
{
    if (global.value != 4)
        return 1;
    Intent first(outer::inner::Command::insert);
    if (first.value != 3)
        return 2;
    Intent second(outer::inner::Named::plain, outer::inner::Again::select);
    if (second.value != 54)
        return 3;
    Taken kind(Holder::Alias::a);
    if (kind.value != 6)
        return 4;
    Taken outside(Holder::Other::b);
    Taken direct(Holder::Outside::b);
    if (outside.value != 7 || direct.value != 7)
        return 5;
    if (Generic<int>().sum() != 16)
        return 6;
    return 0;
}
