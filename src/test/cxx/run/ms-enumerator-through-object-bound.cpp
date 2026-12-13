/* [impl.clang] -fms-compatibility: an enumerator named through an object
   that is a variable is a constant (an array bound). */
struct S { enum { k = 5 }; int v; };
int f(S &s) { int a[s.k]; return sizeof a / sizeof a[0]; }
int main() { S s{1}; return f(s) - 5; }
