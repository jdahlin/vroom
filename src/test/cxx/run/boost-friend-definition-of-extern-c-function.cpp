/* [class.friend]/6, [dcl.link]/5: a friend defined in a class redeclares an extern "C" function and keeps its language linkage (boost cobalt detail::main). */
namespace n {
extern "C" {
int cmain(int argc, char *argv[]);
}
struct promise {
    friend int cmain(int argc, char *argv[]) { return argc - 1; }
};
}
int main()
{
    char *v[] = {0};
    return n::cmain(1, v);
}
