/* cxx-run-flags: -std=c++20 -fsema2 */
// [basic.lookup.classref]/3: the type-name after ~ is looked up in the object's
// class and in the context: an inaccessible member of the class that names
// another type is not the one used (optional<optional<T>>'s _Stored_type)
int destroyed = 0;
template <class T> class Base {
  protected:
    using Stored = T;
};
template <class T> class Holder : Base<T> {
    using Stored = T;

  public:
    union {
        T value;
    };
    Holder() : value() {}
    ~Holder()
    {
        destroyed++;
        value.~Stored();
    }
};
int main()
{
    {
        Holder<Holder<int>> h;
    }
    return destroyed != 2;
}
