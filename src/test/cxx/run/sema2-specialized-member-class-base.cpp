/* cxx-run-flags: -std=c++20 -fsema2 */
/* [basic.lookup.unqual]/7: the base-clause of an explicitly specialized member class template names what the class or namespace around the template declares */
struct Message {
    template <class F, F> struct Field;

  private:
    struct Hidden {
        int hidden = 3;
    };
};
template <> struct Message::Field<int, 1> {
    static int name() { return 1; }
};
template <> struct Message::Field<long, 12> : Field<int, 1> {
};
template <> struct Message::Field<char, 'a'> : private Hidden {
    int read() { return hidden; }
};
namespace inner
{
struct Base {
    int wide = 2;
};
template <class T> struct Part;
} // namespace inner
struct Base {
    char wide = 9;
};
template <> struct inner::Part<int> : Base {
};
int main()
{
    return !(Message::Field<long, 12>::name() == 1 && Message::Field<char, 'a'>().read() == 3 &&
             inner::Part<int>().wide == 2);
}
