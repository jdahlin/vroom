// [class.access]/6: names in an out-of-class definition of a member of a
// class template (its return type and qualified declarator-id) have the
// member's access (V8's ExternalEntityTable<>::Space).
extern "C" int printf(const char *, ...);

template <class E> class base_table
{
  protected:
    struct head {
        int n;
    };
};
template <class E> class table : public base_table<E>
{
  protected:
    using Base = base_table<E>;
    using head = Base::head;
    struct space {
      public:
        bool contains(int i);
        head peek();

      protected:
        int v = 3;
    };
    head first();

  public:
    using S = space;
    int get() { return first().n; }
};
template <class E> bool table<E>::space::contains(int i)
{
    return i == v;
}
template <class E> typename table<E>::head table<E>::space::peek()
{
    return {v + 1};
}
template <class E> typename table<E>::head table<E>::first()
{
    return {9};
}
class user : public table<int>
{
  public:
    static void print()
    {
        S s;
        table<int> t;
        printf("%d %d %d\n", s.contains(3), s.peek().n, t.get());
    }
};

int main()
{
    user::print();
}
