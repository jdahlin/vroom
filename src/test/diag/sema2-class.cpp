/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.pre]: classes sema2 analyses: definitions with non-static data
   members, access-specifiers, nested classes, forward declarations */
struct A {
    int x;

  public:
    int y, z;
};
class B;
class B {
  private:
    int b;
    struct Inner {
        int i;
    };
};
union U {
    int a;
};
struct G {
    int G; /* [class.mem]/21: no user-declared constructor */
};
struct B;
struct E {
};
struct F final {
};
namespace N {
struct A;
struct A {
    int x;
};
}
int main()
{
    return 0;
}
