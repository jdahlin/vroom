/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: the operators' errors and clang's warnings and notes: invalid
   operands, constants a constexpr variable cannot have, and the warnings
   of known operands in full-expressions */
int *p;
int a = 1 / 0;
int b = 1 % 0;
int c = 2147483647 + 1;
int d = 1 << 32;
int e = 1 << -1;
int g = (-2147483647 - 1) / -1;
unsigned h = 4294967295u + 1;
int i = p * 2;
int j = 2 << p;
long k = 1 >> 64;
int m = -1 >> 1;
int n = -1 << 1;
int q = p & 1;
int r = -p;
int s = ~p;
bool t = !p;
int *u = +p;
int v = -(-2147483647 - 1);
unsigned w = -1u;
constexpr int ca = 2147483647 + 1;
constexpr int cb = 1 << 32;
constexpr int cc = 1 << -1;
constexpr int cd = 1 % 0;
constexpr int ce = (-2147483647 - 1) / -1;
constexpr long long cf = 9223372036854775807 * 2;
constexpr int cg = -(-2147483647 - 1);
int x = 3;
constexpr int ch = x + 1;
const int ci = x;
constexpr int cj = ci;
int f2(int);
int fk()
{
    return 2147483647 * 2;
}
int fm()
{
    2147483647 * 2;
    -1;
    !3;
    1 == 2;
    1 < 2;
    return f2(2147483647 + 2);
}
long o = 2147483647 + 2147471304 + 0L;
void none();
bool y = !none();
int z = 1 + none();
