// [class.temporary]/4: a member or a conversion function of an aggregate
// prvalue whose destructor is deleted or inaccessible
struct X {
    int n;
    static constexpr int k = 1;
    int get() const { return n; }
    operator int() const { return n; }
    ~X() = delete;
};
template <class T> struct W {
    T n;
    static constexpr int k = 1;
    operator T() const { return n; }
    ~W() = delete;
};
class P {
    ~P();

  public:
    int n;
};
int a = X{1}.k;              // expected-error {{attempt to use a deleted function}}
int b = X{1}.n;              // expected-error {{attempt to use a deleted function}}
int c = X{1}.get();          // expected-error {{attempt to use a deleted function}}
int d = X{1};                // expected-error {{attempt to use a deleted function}}
int e = W<int>{1}.k;         // expected-error {{attempt to use a deleted function}}
int f = W<int>{1};           // expected-error {{attempt to use a deleted function}}
int g = P{1}.n;              // expected-error {{temporary of type 'P' has private destructor}}
void h() { int i = X{1}.n; } // expected-error {{attempt to use a deleted function}}
struct B {
    int n;

  protected:
    ~B() {}
};
struct D : B {
    static int f() { return B{1}.n; } // expected-error {{temporary of type 'B' has protected destructor}}
};
