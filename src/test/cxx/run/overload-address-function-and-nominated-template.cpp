// A function and a function template of the same name, the template in a
// namespace a using-directive nominates (V8's TEST macro: an unnamed
// namespace's template TestX and the static function TestX): the address
// of the name selects the non-template function.
namespace {
template <class T> int TestX() { return 1; }
}
static int TestX();
static int run(int (*callback)()) { return callback(); }
static int TestX() { return 0; }

int main() { return run(TestX) + run(&TestX); }
