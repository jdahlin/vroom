/* [temp.inst]: what an instance evaluates and copies: the right operand of
   an assignment once, a class template returned by value by its copy
   constructor, a member initialized from a type-dependent expression by the
   constructor its type chooses, a copied closure object with its captures,
   the operand of typeid when it is a polymorphic glvalue */
//% flags -frtti
extern "C" const void *const _ZTVN10__cxxabiv117__class_type_infoE[4] = {};
namespace std {
class type_info
{
  public:
    virtual ~type_info();
};
} // namespace std

struct Text {
    int n;
    Text(int v) : n(v) {}
    Text(const Text &o) : n(o.n + 1) {}
};
template <class X> struct Box {
    X data;
    explicit Box(const X &v) : data(v) {}
    Box(const Box &o) : data(o.data) {}
};
static Box<Text> copy(const Box<Text> &v)
{
    return v;
}
struct Holder {
    Text data;
    template <class T> explicit Holder(const T &v) : data(v) {}
};
template <class T> int assigned(T start)
{
    int i = 0;
    int total = 0;
    total = start + i++;
    return total * 10 + i;
}
template <class T> int captured(T k)
{
    auto counter = [k]() mutable { return k++; };
    auto other = counter;
    counter();
    return counter() * 10 + other();
}
struct Shape {
    virtual int area()
    {
        return 1;
    }
};
static int asked;
static Shape &shape(Shape &s)
{
    asked++;
    return s;
}
template <class T> void identify(T &t)
{
    (void)typeid(shape(t));
}

int main()
{
    int wrong = 0;
    wrong += (assigned(4) != 41) * 1;
    Box<Text> box(Text(40));
    wrong += (copy(box).data.n != box.data.n + 1) * 2;
    wrong += (Holder(7).data.n != 7) * 4;
    wrong += (captured(3) != 43) * 8;
    Shape s;
    identify(s);
    wrong += (asked != 1) * 16;
    return wrong;
}
