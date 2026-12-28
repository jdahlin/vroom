/* diag-vxx-flags: -ferror-limit=0 -std=c++20 */
/* [impl.clang]: what memcmp, memchr, strlen and memcpy read and copy in
   constant expressions, the notes on what they do not, and the values a failed
   static_assert shows: no address but a null one */
constexpr int a[]={1,2};
static_assert(__builtin_memchr(a, 1, 1) == a);
struct S { char a[3]; char b[3]; }; constexpr S s = {{1,2,3},{4,5,6}};
static_assert(__builtin_memcmp(s.a, s.a, 4) == 0);
static_assert(__builtin_memcmp(s.a, s.a, 3) == 0);
static_assert(__builtin_strlen(s.a) == 0);
constexpr char big[8] = "ab"; static_assert(__builtin_memcmp(big, "ab", 3) == 0); static_assert(__builtin_strlen(big+1)==1);
struct A { int x; constexpr A(int i):x(i){} A(const A&)=default; constexpr A& operator=(const A&o){x=o.x;return *this;} };
constexpr bool f(){ A a[2]={1,2}; __builtin_memcpy(a,a+1,sizeof(A)); return true; } 
static_assert(f());
constexpr char one='a'; static_assert(__builtin_memchr(&one,'a',1)==&one); static_assert(__builtin_memchr(&one,'b',2)==&one);
constexpr bool g(){ const char*p[2]={"a","b"}; char*q[2]={}; __builtin_memcpy(q,p,sizeof p); return true; }
static_assert(g());
constexpr bool h(){ int*p[2]={}; const int*q[2]={}; __builtin_memcpy(q,p,sizeof p); return true; }
static_assert(h());
constexpr int md(){ int a[2][2]={1,2,3,4}; __builtin_memmove(a,a+1,8); return a[0][0]*10+a[0][1];}
static_assert(md()==34);
constexpr int md2(){ int a[2][2]={1,2,3,4}; __builtin_memmove(a[0],a[1],16); return a[0][0]*10+a[0][1];}
static_assert(md2()==34);
constexpr int un(){ int a[2]; int b[2]={1,2}; __builtin_memcpy(a,b,8); return a[1];}
static_assert(un()==2);
constexpr int un2(){ int a[2]={}; int b[2]; b[0]=1; __builtin_memcpy(a,b,8); return a[0];}
static_assert(un2()==1);
constexpr const int *p = a;
static_assert(p == a + 1);
static_assert(p == nullptr);
void f1(), g1();
static_assert(f1 == g1);
struct Incomplete;
extern Incomplete incomplete;
static_assert(__builtin_memchr(&incomplete, 0, 1) == nullptr);
static_assert(__builtin_memcmp(&incomplete, "", 1) == 0);
static_assert(__builtin_strchr("abc", 'a' + 256) == nullptr);
static_assert(__builtin_memcpy(nullptr, &one, 1) == nullptr);
constexpr int overlap() { int a[3] = {1, 2, 3}; __builtin_memcpy(a, a + 1, 8); return a[0]; }
static_assert(overlap() == 2);
constexpr int partial() { int a[3] = {1, 2, 3}; __builtin_memcpy(a, a + 1, 3); return a[0]; }
static_assert(partial() == 2);
