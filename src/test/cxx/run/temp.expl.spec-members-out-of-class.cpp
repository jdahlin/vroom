/* [temp.expl.spec]/1, /17: members of a class template defined outside
   it before or after their use, and explicitly specialized: member
   functions, a constructor, a member template
   beside a member function, and static data members; [class.access]/6: the
   names of private members in those declarations are used by the member. */
template <class T> class Box
{
    static int count;

  public:
    Box(T v);
    T get();
    T peek() const;
    int pick(int) { return 1; }
    template <class U> int pick(U) { return 2; }
    static T initial;
    static int tags() { return count; }
    static Box *last;
    T v;
};

class Outer
{
    typedef int Hidden;
    static Hidden kept;

  public:
    static Hidden read();
    static int tags() { return Box<int>::tags(); }
};
Outer::Hidden Outer::kept = 5;
Outer::Hidden Outer::read() { return kept; }

int before()
{
    Box<char> b('a');
    return b.get() + Box<char>::initial + (Box<char>::last == nullptr);
}

template <class T> Box<T>::Box(T v) : v(v) {}
template <class T> T Box<T>::get() { return v; }
template <class T> T Box<T>::peek() const { return v + 1; }
template <class T> T Box<T>::initial = 3;
template <class T> int Box<T>::count = 4;
template <class T> Box<T> *Box<T>::last;

template <> Box<int>::Box(int v) : v(v * 2) {}
template <> int Box<int>::peek() const { return 100; }
template <> int Box<int>::pick(int) { return 10; }
template <> template <> int Box<int>::pick<>(int) { return 20; }
template <> int Box<int>::initial = 7;
template <> inline long Box<long>::initial = 8;

int main()
{
    if (before() != 'a' + 3 + 1)
        return 1;
    Box<int> i(5);
    const Box<int> c(6);
    if (i.get() != 10 || c.peek() != 100)
        return 2;
    const Box<long> l(5);
    if (l.peek() != 6 || Box<long>::initial != 8 || Box<int>::initial != 7)
        return 3;
    if (Outer::read() != 5 || Outer::tags() != 4)
        return 5;
    if (i.pick(1) != 10 || i.pick<>(1) != 20 || i.pick('a') != 2)
        return 4;
    return 0;
}
