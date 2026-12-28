/* diag-vxx-flags: -ferror-limit=0 -std=c++20 */
/* [over.oper], [over.literal], [class.conv.fct]: an operator's name names a
   function; [over.inc]: a postfix one's parameter is an int; a conversion
   function's type is all after `operator` */
struct X {int a;}; struct Y{};
int operator+; 
int (*operator-);
int operator*[2];
int operator++ = 3;
struct P { operator int; int operator+; static int operator-; int operator+; operator int*; int (*operator ~); int operator[]; template<class T> int operator/; };
template<class T> int operator<;
X operator++(X&, float);
X operator++(X&, X);
X operator--(X&, const int);
X operator--(X&, int&);
struct Z { Z operator++(float); Z operator--(unsigned); template<class T> Z operator++(T); };
void f(int operator+);
void g() { int operator+; if (int operator- = 1) {} }
int operator ""_x;
extern "C" int operator%;
template<class T> struct Q { Q operator++(T); };
Q<int> qi; Q<float> qf;
typedef int operator+;
struct Wrapped {
    (&operator bool())();
    *operator int();
    template<typename T> (&operator T())();
    **operator char() const;
    *(operator long)();
    &operator short() { return 0; }
    *operator unsigned() const, *operator double();
    *const operator float();
};
