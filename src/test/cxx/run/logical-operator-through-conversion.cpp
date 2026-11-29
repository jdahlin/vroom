/* [over.built]/26, [over.match.oper]/10: !, && and || of a class with a
   conversion function, beside a user operator that is not viable, are the
   built-in operators (V8's FlagValue<bool> beside operator!(enum)) */
enum class Status { ok };
inline bool operator!(Status) { return false; }
inline bool operator&&(Status, Status) { return false; }
template <class T> struct Flag { T v; operator T() const { return v; } };
int main()
{
    Flag<bool> a{true}, b{false}; if (!a) return 1; if (!!b) return 2; if (a && b) return 3; if (!(b || a)) return 4; if (b && true) return 5; return 0; }
