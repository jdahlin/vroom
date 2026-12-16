/* Initializers that are constant data are manifestly constant-evaluated
   ([expr.const]/14, [meta.const.eval]/1), and two references whose
   temporaries hold each other's address, one of them initialized at run time
   ([basic.start.static]/2) */
int one, two;
int *chosen = __builtin_is_constant_evaluated() ? &one : &two;

constexpr int f()
{
    return __builtin_is_constant_evaluated() ? 1 : 2;
}
int elements[4];
/* a reference stays bound to what it was initialized with */
int &bound = __builtin_is_constant_evaluated() ? one : two;
int &offset = elements[f()];

/* the null pointer constant's call is made */
struct S {
    int member;
};
int calls;
decltype(nullptr) null()
{
    calls++;
    return nullptr;
}
bool equal = static_cast<int S::*>(null()) == nullptr;

int *second = elements + f();
struct Fields {
    int whole;
    double real;
    int bits : 4;
} fields = {f(), double(f()), f()};

/* a cast of an integer to a pointer is no constant expression
   ([expr.const]/5.15) */
int *cast = reinterpret_cast<int *>(4096ul * f());

/* one mode for the whole initializer: no constant expression, so nothing
   in it is manifestly constant-evaluated */
constexpr double real()
{
    return f();
}
struct Mixed {
    int whole;
    int bits : 4;
    double real;
    int *place;
    int *pointer;
} mixed = {f(), f(), real(), &elements[f()],
           reinterpret_cast<int *>(4096ul * f())};
struct Address {
    int whole;
    unsigned long address;
} address = {f(), reinterpret_cast<unsigned long>(&elements[f()])};
struct Null {
    int whole;
    int *member;
} null_based = {f(), &static_cast<S *>(nullptr)->member};
struct Two {
    int first, second;
};
long distance = reinterpret_cast<char *>(&static_cast<Two *>(nullptr)->second) -
                reinterpret_cast<char *>(static_cast<Two *>(nullptr)) + f();
/* a constant one beside it */
struct Pair {
    int whole;
    int *place;
} pair = {f(), &elements[f()]};

/* nor is the address of what a reference is not bound to yet */
struct Self {
    const void *self;
    int value;
};
const Self &itself = Self{true ? &itself : nullptr, 3};

int at_run_time()
{
    return 7;
}
struct Node {
    const void *other;
    int value;
};
extern const Node &b;
const Node &a = Node{&b, at_run_time()};
const Node &b = Node{&a, 1};

int main()
{
    if (chosen != &one || second != elements + 1)
        return 1;
    if (fields.whole != 1 || fields.real != 1 || fields.bits != 1)
        return 2;
    if (a.value != 7 || b.value != 1 || b.other != &a)
        return 3;
    if (&bound != &one || &offset != elements + 1)
        return 4;
    if (!equal || calls != 1)
        return 5;
    if (cast != reinterpret_cast<int *>(8192))
        return 6;
    if (itself.self || itself.value != 3)
        return 7;
    if (mixed.whole != 2 || mixed.bits != 2 || mixed.real != 2 ||
        mixed.place != elements + 2 ||
        mixed.pointer != reinterpret_cast<int *>(8192))
        return 8;
    if (address.whole != 2 ||
        address.address != reinterpret_cast<unsigned long>(elements + 2))
        return 9;
    if (null_based.whole != 2 || null_based.member)
        return 10;
    if (distance != 6)
        return 12;
    if (pair.whole != 1 || pair.place != elements + 1)
        return 11;
    return 0;
}
