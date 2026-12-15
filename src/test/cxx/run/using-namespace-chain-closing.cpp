/* [namespace.udecl]/10: a using-declaration of a name whose overloads in
   another namespace end with this scope's own function (<cmath>'s std::abs
   after `using ::abs`, then math.h's `using std::abs`) brings all of them
   without making the chain a cycle. */
int absolute(int);
namespace other {
long absolute(long);
double absolute(double);
using ::absolute;
}
using other::absolute;

int absolute(int x) { if (x < 0)
        return -x;
    return x; }
long other::absolute(long x) { if (x < 0)
        return -x;
    return x; }
double other::absolute(double x) { if (x < 0)
        return -x;
    return x; }

int main()
{
    if (absolute(-2) != 2 || absolute(-3L) != 3L || absolute(-1.5) != 1.5)
        return 1;
    return 0;
}
