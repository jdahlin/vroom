/* [special]/7, [impl.clang]: the inaccessible virtual base class of a base is
   destroyed by nothing when its destructor is trivial */
// std: c++20
class V
{
  public:
    int i = 3;
};
class C : virtual V
{
  public:
    int get()
    {
        return i;
    }
};
class D : public C
{
};
int main()
{
    D d;
    return d.get() - 3;
}
