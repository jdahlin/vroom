// [temp.arg.nontype]: the symbol of a specialization with a class value
// names the value's subobjects; an empty base before a non-zero one is
// written (tl <type> E), as clang does ([abi:mangle.template-arg]).
extern "C" int printf(const char *, ...);

struct E {};
struct F : E {};
struct D : E {
    int x;
    int y;
};
struct G : F {
    E e;
    int z;
};
struct N {
    int n;
};
struct M : E, N, F {
    int k;
};

template <D d> void hd() { printf("%d %d\n", d.x, d.y); }
template <G g> void hg() { printf("%d\n", g.z); }
template <M m> void hm() { printf("%d %d\n", m.n, m.k); }

int main()
{
    hd<D{{}, 0}>();
    hd<D{{}, 9, 0}>();
    hd<D{{}, 0, 2}>();
    hg<G{}>();
    hg<G{{}, {}, 3}>();
    hm<M{}>();
    hm<M{{}, {1}, {}, 0}>();
    hm<M{{}, {0}, {}, 5}>();
}
