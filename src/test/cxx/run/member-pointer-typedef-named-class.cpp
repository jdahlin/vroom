/* [dcl.typedef]/9: a member pointer into an unnamed class named by a typedef
   (breakpad's MDRawContextAMD64) */
typedef struct { unsigned long rax, rdx; } Context;
struct Register { const char *name; unsigned long Context::*member; };
static const Register table[] = {{"rax", &Context::rax}, {"rdx", &Context::rdx}};
template <unsigned long Context::*M> unsigned long get(const Context &c) { return c.*M; }
int main()
{
    Context c = {1, 2};
    if (c.*table[0].member != 1 || c.*table[1].member != 2)
        return 1;
    return get<&Context::rdx>(c) != 2;
}
