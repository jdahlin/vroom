// [abi:vtable-components]: a primary virtual base's vcall offsets are nearest the
// address point, before its vbase offsets; a vbase offset read through the wrong
// slot made this cross-cast (boost get_error_info) return another subobject.
struct Base
{
    virtual ~Base() {}
    int data = 5;
};
struct Root
{
    virtual ~Root() {}
};
struct Mid : virtual Base, virtual Root
{
};
struct Top : virtual Mid
{
};
template <class E> struct Wrapped : E
{
    int extra = 9;
};
template <class E> struct Final : Wrapped<E>, virtual Base
{
};
extern "C" int main()
{
    Final<Top> object;
    const Root &r = object;
    const Base *b = dynamic_cast<const Base *>(&r);
    if (b && b->data == 5)
        return 0;
    return 1;
}
