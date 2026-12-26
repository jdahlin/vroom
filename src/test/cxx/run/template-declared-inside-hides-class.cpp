/* [basic.scope.pdecl]/7, [basic.scope.hiding]/1: `template <class T> class S;` declares S in its own scope, where it hides
   an enclosing one's class S before it is defined */
namespace gpu
{
class Stub;
class Other
{
};
int outer(Stub *)
{
    return 1;
}
namespace mojom
{
template <class T> class Stub;
template <class T> class Other;
class Interface
{
  public:
    template <class T> using Stub_ = Stub<T>;
    Stub<int> *stub = nullptr;
    Other<char> *other = nullptr;
};
template <class T> class Stub
{
  public:
    T value = 5;
};
template <class T> class Other
{
  public:
    T value[4];
};
} // namespace mojom
} // namespace gpu
struct Outside {
    template <class T> class Other;
    Other<long> *other;
};
template <class T> class Outside::Other
{
  public:
    T value[2];
};
template <class I> struct Receiver {
    typename I::template Stub_<int> stub;
};
int main()
{
    Receiver<gpu::mojom::Interface> receiver;
    if (receiver.stub.value != 5 || gpu::outer(nullptr) != 1)
        return 1;
    return sizeof(*gpu::mojom::Interface().other) != 4 || sizeof(*Outside().other) != 2 * sizeof(long);
}
