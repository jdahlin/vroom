/* cxx-run-flags: -fsema2 */
/* Microsoft's pointer to member is as large as its class's inheritance
   model says, which the base-clause settles: a class may have a pointer to
   a member of itself, in its members, its nested classes and its constants.
   No class with one was laid out, and a static pointer to its member was an
   internal error.  The sizes are clang's. */
struct Data {
    int *pointer;
    int Data::*member;
};
static_assert(sizeof(Data) == 16);
struct Both {
    void (Both::*function)();
    int Both::*data;
};
static_assert(sizeof(Both) == 16);
struct A {
    int a;
};
struct B {
    int b;
};
struct Multiple : A, B {
    void (Multiple::*function)();
};
static_assert(sizeof(Multiple) == 24);
struct Adjusted : A {
    virtual void f();
    void (Adjusted::*function)();
};
static_assert(sizeof(Adjusted) == 32);
struct Outer {
    struct Inner {
        int Outer::*data;
        void (Outer::*function)();
    } inner;
};
static_assert(sizeof(Outer) == 16);
struct Constants {
    enum { data = sizeof(int Constants::*), code = sizeof(void (Constants::*)()) };
    int x;
};
static_assert(Constants::data == 4 && Constants::code == 8);
struct Array {
    int Array::*members[3];
};
static_assert(sizeof(Array) == 12);
template <class T> struct Template {
    T value;
    T Template::*data;
    void (Template::*function)();
    struct Inner {
        T Template::*data;
    } inner;
};
static_assert(sizeof(Template<int>) == 24);

struct Node {
    int first, second;
    int Node::*chosen;
    int get() const
    {
        return this->*chosen;
    }
};
static int calls;
static decltype(nullptr) null()
{
    calls++;
    return nullptr;
}
/* (each its four bytes: a neighbour is not written over) */
int Node::*computed[] = {null(), &Node::second, null()};
int Node::*alone = null();
int Node::*constant = &Node::second;
static Node node = {3, 4, null()};
Template<int> made = {5, &Template<int>::value, nullptr, {nullptr}};

int main()
{
    static_assert(sizeof alone == 4 && sizeof computed == 12);
    if (calls != 4 || alone || computed[0] || computed[2] || node.chosen)
        return 1;
    if (node.*computed[1] != 4 || node.*constant != 4)
        return 2;
    node.chosen = &Node::first;
    if (node.get() != 3)
        return 3;
    if (made.*made.data != 5 || made.function || made.inner.data)
        return 4;
    return 0;
}
