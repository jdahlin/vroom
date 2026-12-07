// [temp.inst]/2: a specialization named before its template is defined is
// instantiated where a complete type is needed, also when a template
// argument is itself incomplete (V8's
// OffHeapCompressedObjectSlot<V8HeapCompressionScheme> in globals.h).

template <class S> class Slot;
struct Opaque;
template <class T> struct Impl {};
using A = Slot<Opaque>;
using B = Slot<Impl<int>>;

template <class S> class Slot {
public:
    int v;
};

int by_value(A a) { return a.v; }
int member(B b) { return b.v; }

int main()
{
    A a{40};
    B b{2};
    return by_value(a) + member(b) == 42 ? 0 : 1;
}
