/* a friend with a namespace-qualified declarator-id: its parameter types
   not found from the namespace are found in the class it is in (clang) */
namespace N {
typedef int type;
int h(type);
}
class C {
    typedef N::type T2;
    friend int N::h(T2);
    static int secret() { return 4; }
};
int N::h(type x) { return x + C::secret(); }
int main()
{
    if (N::h(3) != 7)
        return 1;
    return 0;
}
