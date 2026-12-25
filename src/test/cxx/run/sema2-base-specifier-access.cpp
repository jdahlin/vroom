/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.access]/7: a base-specifier's names are used from the class: a friend's base may be a private member class */
template <class T> class Subgraph;
class Builder {
    class Sub {
      public:
        using Variable = int;
        int v = 3;
    };
    template <class T> friend class Subgraph;
    friend class Friend;
};
class Friend : public Builder::Sub {};
template <> class Subgraph<Builder> : public Builder::Sub {
  public:
    using Sub = Builder::Sub;
    using Variable = Sub::Variable;
};
template <class T> class Subgraph<T *> : public T::Sub {};
int main()
{
    Friend f;
    Subgraph<Builder> s;
    Subgraph<Builder *> p;
    Subgraph<Builder>::Variable v = 3;
    return !(f.v == v && s.v == v && p.v == v);
}
