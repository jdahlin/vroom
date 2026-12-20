/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [basic.fundamental], [dcl.type.simple]: every row of Table 14, keywords
   in any order */
bool b;
char c;
signed char sc;
char signed cs;
unsigned char uc;
wchar_t w;
char8_t c8;
char16_t c16;
char32_t c32;
short s;
short int si;
int short is;
signed short ss;
unsigned short int usi;
int i;
signed sg;
unsigned u;
unsigned int ui;
long l;
long int li;
int long il;
unsigned long ul;
long long ll;
long int long lil;
unsigned long long ull;
long unsigned long int luli;
float f;
double d;
long double ld;
double long dl;
void v();
void w2()
{
    return;
}
template <long N> int t;
struct S {
    unsigned short m;
    double n;
};
int main()
{
    return 0;
}
