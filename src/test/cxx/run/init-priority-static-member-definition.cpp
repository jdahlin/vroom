// [ext:gnu_attributes] init_priority on a static data member defined at
// namespace scope is a file-scope definition (protobuf's generated _table_)
struct A { int a; };
struct S { static const A x; static A y; };
__attribute__((init_priority(101))) const A S::x = {1};
__attribute__((init_priority(101))) A S::y = {2};
int main()
{
    return S::x.a + S::y.a - 3;
}
