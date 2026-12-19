//% flags -std=c++20
/* [class.access]/4: the alias template a using-enum-declaration names through a
   simple-template-id is access-checked as any member's name is (CWG2621): a
   private or protected one is named only by members and friends; a public one,
   and a protected one inside a derived class, by anyone it is accessible to */
/* diag-differs: clang says "'A' is a private member of 'X'" and "'P' is a private member of 'B'" (B is a private base of D) */
enum class E { a };
class X {
    template <class T> using A = T;
    friend void friendly();

  public:
    struct Member {
        using enum A<E>;
    };
    static void member();
};
class B {
  protected:
    template <class T> using P = T;
};
class D : B {
  public:
    using enum P<E>;
};
class Open {
  public:
    template <class T> using A = T;
};
void X::member()
{
    using enum A<E>;
}
void friendly()
{
    using enum X::A<E>;
}
using enum Open::A<E>;
using enum X::A<E>;
using enum D::P<E>;
void rejected()
{
    using enum X::A<E>;
}
