/* [temp.inst]/2, [class.derived]/2: a member class of a specialization
   whose argument is still being defined is instantiated where a
   base-specifier requires it complete */
template <typename D> class Base {
  public:
    struct SavedData {
        int saved;
    };
};
class Scope : public Base<Scope> {
    using B = Base<Scope>;

  public:
    struct SavedData : public B::SavedData {
        int extra;
    };
};
struct Other {
    struct Inner : Base<Other>::SavedData {
        int extra;
    };
};
int main()
{
    Scope::SavedData s;
    s.saved = 1;
    s.extra = 2;
    Other::Inner i;
    i.saved = 3;
    i.extra = 4;
    if (sizeof(s) != 2 * sizeof(int))
        return 1;
    return s.saved + s.extra + i.saved + i.extra - 10;
}
