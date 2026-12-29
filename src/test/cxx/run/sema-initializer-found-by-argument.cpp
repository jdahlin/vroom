// [stmt.ambig], [basic.lookup.argdep]: in a member function's body too,
// T *x(f(N::e)) initializes x with a call of N's f, which no unqualified
// lookup finds; the name of a function outside, `log`, is redeclared.
namespace logging
{
struct Log {
    int level;
};
enum class Channel { Everything };
template <class C> Log *get_log(C)
{
    static Log one{7};
    return &one;
}
} // namespace logging
using logging::Channel;
double log(double value) { return value; }
struct Interpreter {
    int level()
    {
        logging::Log *log(get_log(Channel::Everything));
        return log->level;
    }
};

int main() { return Interpreter().level() != 7; }
