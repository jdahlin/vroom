// [temp.explicit]/10, [temp.inst]/4: an explicit instantiation declaration of
// a class template specialization instantiates none of its members, so a
// member defined later, while a class its body needs (PostTree) is still
// incomplete, is not analysed there; the explicit instantiation definition
// after PostTree is complete does (llvm's MachineDomTreeUpdater).
class PostTree;

struct Tree {
    int seen = 0;
    void go(int u) { seen += u; }
};

template <class D, class T, class P> struct Updater {
    T *dt = nullptr;
    P *pdt = nullptr;
    void apply(int u);
    void flush() { apply(1); }
};

struct Mine;
extern template struct Updater<Mine, Tree, PostTree>;

struct Mine : Updater<Mine, Tree, PostTree> {
    ~Mine() { flush(); }
};

template <class D, class T, class P> void Updater<D, T, P>::apply(int u)
{
    if (dt)
        dt->go(u);
    if (pdt)
        pdt->go(u * 10);
}

class PostTree {
public:
    int seen = 0;
    void go(int u) { seen += u; }
};

template struct Updater<Mine, Tree, PostTree>;

int main()
{
    Tree t;
    PostTree p;
    {
        Mine m;
        m.dt = &t;
        m.pdt = &p;
    }
    if (t.seen != 1)
        return 1;
    if (p.seen != 10)
        return 2;
    return 0;
}
