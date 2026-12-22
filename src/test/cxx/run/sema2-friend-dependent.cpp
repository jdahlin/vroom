/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.friend], [temp.inst]/3: the friend declarations of a class template
   that its arguments decide are made again in each specialization */
struct User;

/* [class.friend]/3: `friend T;`, ignored when T is no class */
template <class T> class Keeps
{
    int secret = 3;
    friend T;
};
struct User {
    static int read(Keeps<User> &k)
    {
        return k.secret;
    }
};

/* a friend template-id of a class, elaborated or not */
template <class T> class Reader;
template <class T> class Vault
{
    int secret = 5;
    friend class Reader<T>;
    friend Reader<T *>;
};
template <class T> class Reader
{
  public:
    static int read(Vault<T> &v)
    {
        return v.secret;
    }
};
template <class T> class Reader<T *>
{
  public:
    static int read(Vault<T> &v)
    {
        return v.secret + 1;
    }
};

/* a member named through the template's parameter */
struct Opener {
    static int open(void *);
    int peek(void *);
};
template <class T> class Locked
{
    int secret = 7;
    friend int T::open(void *);
    friend int T::peek(void *);
};
int Opener::open(void *p)
{
    return static_cast<Locked<Opener> *>(p)->secret;
}
int Opener::peek(void *p)
{
    return static_cast<Locked<Opener> *>(p)->secret + 1;
}

/* a member of another template's specialization */
template <class T> struct Other {
    static int get(void *p);
};
template <class T> class Held
{
    int secret = 11;
    friend int Other<T>::get(void *);
};
template <class T> int Other<T>::get(void *p)
{
    return static_cast<Held<T> *>(p)->secret;
}

/* a function template's specialization, its arguments deduced or written */
template <class T> class Box;
template <class T> int unwrap(Box<T> &);
template <class T> int weigh(Box<T> &);
template <class T> class Box
{
    int secret = 13;
    friend int unwrap<>(Box &);
    friend int weigh<T>(Box<T> &);
};
template <class T> int unwrap(Box<T> &b)
{
    return b.secret;
}
template <class T> int weigh(Box<T> &b)
{
    return b.secret + 1;
}

/* a namespace's function whose parameters depend */
template <class T> class Sealed;
namespace tools
{
int crack(Sealed<int> &);
}
template <class T> class Sealed
{
    int secret = 17;
    friend int tools::crack(Sealed<T> &);
};
int tools::crack(Sealed<int> &s)
{
    return s.secret;
}

/* qualified friend class templates */
namespace lib
{
inline namespace v1
{
template <class T> struct Peek;
}
} // namespace lib
template <class T> class Cellar
{
    int secret = 19;
    template <class U> friend struct ::lib::Peek;
};
template <class T> struct lib::v1::Peek {
    static int at(Cellar<int> &c)
    {
        return c.secret;
    }
};

/* [temp.friend]/9: a friend template an enclosing template's parameter
   constrains is each specialization's own, and leaves the namespace's */
template <class A, class B> concept Same = __is_same(A, B);
struct Tag {
    int v;
};
template <class L, class R> int twin(const L &a, const R &b)
{
    return a.v + b.v;
}
template <class T> struct Pair {
    int v = 1;
    template <Same<T> U> friend int twin(const Pair &a, const Pair<U> &b)
    {
        return a.v + b.v + static_cast<int>(sizeof(T));
    }
};

/* a friend that each specialization declares alike */
template <class T> struct Many {
    friend void shared();
};
void shared() {}

int main()
{
    Keeps<User> k;
    Keeps<int> unused;
    Vault<int> v;
    Locked<Opener> l;
    Opener o;
    Held<char> h;
    Box<long> b;
    Sealed<int> s;
    int sum = User::read(k) + Reader<int>::read(v) + Reader<int *>::read(v) +
              Opener::open(&l) + o.peek(&l) + Other<char>::get(&h) +
              unwrap(b) + weigh(b) + tools::crack(s);
    Cellar<int> c;
    Pair<int> wide;
    Pair<char> narrow;
    Many<int> one;
    Many<char> two;
    Tag x{20}, y{21};
    sum += lib::Peek<void>::at(c) + twin(wide, wide) + twin(narrow, narrow) +
           twin(x, y);
    (void)unused;
    (void)one;
    (void)two;
    return sum != 3 + 5 + 6 + 7 + 8 + 11 + 13 + 14 + 17 + 19 + 6 + 3 + 41;
}
