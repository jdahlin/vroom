// [basic.start.static]/2: what is constant-initialized has its value before
// any dynamic initialization: seen() runs first in the file and reads the
// variables defined after it
extern int *const null_base;
extern const int element;
struct Aggregate {
    int a;
    int b = a + 1;
};
extern Aggregate aggregate;
extern int comma;
extern bool compared;
extern int &chosen;
int one = 1, two = 2;

int seen()
{
    int bad = 0;
    if (null_base != nullptr)
        bad |= 1;
    if (element != 7)
        bad |= 2;
    if (aggregate.a != 4 || aggregate.b != 5)
        bad |= 4;
    if (comma != 3)
        bad |= 8;
    if (!compared)
        bad |= 16;
    if (&chosen != &two)
        bad |= 64;
    return bad;
}
int wrong = seen();

decltype(nullptr) null_call()
{
    return nullptr;
}
int *const null_base = nullptr;
const int element = int{7};
Aggregate aggregate = {4};
int comma = (1, 3);
bool compared = &one == &one;
int &chosen = false ? one : two;

int main()
{
    return wrong;
}
