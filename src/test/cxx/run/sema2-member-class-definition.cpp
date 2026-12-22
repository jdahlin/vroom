/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.nest]/3: a member class defined outside its class, used as a
   base, its members naming the enclosing class's */
namespace n
{
class Locale {
  public:
    typedef int Category;
    class Facet;
    class Id;
    struct Impl;
    static const int count = 3;
};
class Locale::Facet {
    Category held = count;

  public:
    Category get() const { return held; }
};
struct Locale::Impl {
    Category first;
    Locale::Facet *facet;
};
class Locale::Id : public Locale::Facet {
  public:
    int twice() const { return get() * 2; }
};
/* [class.protected]/1: a protected constructor of a base, called for the
   derived class's base subobject */
class Guarded {
  protected:
    Guarded(int v) : value(v) {}

  public:
    int value;
};
struct Open : Guarded {
    Open() : Guarded(7) {}
};
}
int main() {
    n::Locale::Id id;
    n::Locale::Facet f;
    n::Open open;
    n::Locale::Impl impl{1, &f};
    return open.value == 7 && id.twice() == 6 && impl.first == 1 && impl.facet->get() == 3 &&
                   sizeof(id) == sizeof(int)
               ? 0
               : 1;
}
