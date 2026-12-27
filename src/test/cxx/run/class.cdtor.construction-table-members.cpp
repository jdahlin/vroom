// cxx-run-flags: -std=c++23 -fno-rtti
// [basic.def.odr]/7, Itanium C++ ABI 2.6.2: the virtual tables of a class with
// virtual bases come with construction virtual tables, which have its base
// classes' own functions: a template's are instantiated, and what an implicit
// destructor among them destroys is (LibreOffice's UnoControlModel).  The unit
// of Container's constructor and destructor, weak here, is missing.
extern "C" int printf(const char *, ...);

struct Interface {
    virtual void query() = 0;

  protected:
    ~Interface() {}
};
template <class T> struct Tree {
    T *root = nullptr;
    ~Tree() { delete root; }
};
template <class T> struct Map {
    Tree<T> tree;
    Map() = default;
    ~Map() = default;
};
template <class T> struct Model : virtual Interface {
    Map<T> properties;
    void query() override { printf("%d\n", static_cast<int>(sizeof(T))); }
    virtual void replaced() { properties.tree.root = new T(); }
    virtual ~Model() = default;
};
struct Plain : virtual Interface {
    Map<char> properties;
    void query() override {}
    virtual void changed();
    virtual ~Plain() = default;
};
void Plain::changed() {}
struct Container : Model<long> {
    Plain *plain = nullptr;
    __attribute__((weak)) Container();
    __attribute__((weak)) ~Container();
    void replaced() override {}
};
struct Page : Container {
    Page();
    void query() override;
};
/* (the key function: Page's tables are here) */
void Page::query() {}

int main()
{
    printf("linked\n");
}
