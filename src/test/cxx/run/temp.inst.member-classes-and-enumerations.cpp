// [temp.inst]/3: member classes, unions and enumerations of class templates,
// their members and enumerators, partial specializations of member templates
extern "C" int printf(const char*,...);
template<class T> struct V { enum { value = sizeof(T), next }; enum E { a, b = 7, c }; enum class S : char { x, y = 5 };
  static int f(){ return value + next; } E e; S s = S::y; int g(){ e = c; return e + (int)s; } int arr[value]; };
template<class T, int N> struct L { struct Node { T v; Node *next; Node(T x):v(x),next(0){} int size(){ return sizeof(Node); } T twice(){ return v+v; }
     struct Deep { T d[N]; T sum(){ T s = 0; for (int i=0;i<N;i++) s += d[i]; return s; } }; Deep deep; };
  Node *head = 0; Node own{T(3)}; L():own(3){} void push(Node *n){ n->next = head; head = n; } T total(){ T t = 0; for (Node *n = head; n; n = n->next) t += n->v; return t; }
  union U { T t; char c[8]; }; U u; class Hidden { T h; public: void set(T x){h=x;} T get() const { return h; } }; Hidden hid; };
template<class T> struct is { enum { value = 0 }; }; template<> struct is<int> { enum { value = 1 }; };
template<class T> struct both { enum { value = is<T>::value || is<T*>::value }; };
template<class T> struct M { template<class U> struct B { enum { v = 1 }; }; template<class U> struct B<U*> { enum { v = 2 }; T t; U u; int s(){ return sizeof(t)+sizeof(u); } template<class W> int w(W x){ return sizeof(T)*100+sizeof(U)*10+sizeof(W); } }; };
struct Virt { virtual int f(){ return 1; } virtual ~Virt(){} };
template<class T> struct Own { struct Impl : Virt { T t; Impl(T x):t(x){} int f() override { return (int)t; } }; Impl i; Own(T x):i(x){} Virt *get(){ return &i; } };
template<class T> int in_function(T t){ enum { k = 2, j }; return k * j; }
int main(){
  V<int> v; V<char> w; printf("%d %d %d %d %d %d\n", V<int>::f(), V<char>::f(), v.g(), w.g(), (int)sizeof v, (int)sizeof w);
  L<int,4> l; L<int,4>::Node n(5), m(6); l.push(&n); l.push(&m); printf("%d %d %d\n", l.total(), n.size(), m.twice());
  for (int i=0;i<4;i++) l.own.deep.d[i]=i; l.u.t = 9; l.hid.set(11); printf("%d %d %d\n", l.own.deep.sum(), l.u.t, l.hid.get());
  printf("%d %d\n", (int)both<int>::value, (int)both<char>::value);
  printf("%d %d\n", (int)M<int>::B<int>::v, (int)M<int>::B<char*>::v);
  Own<short> o(12); printf("%d %d\n", o.get()->f(), in_function(3L));
}
