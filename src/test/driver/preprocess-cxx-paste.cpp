// ## and __VA_OPT__ with placemarkers and pasted ##; digit separators pasted
#define CAT(a,b) a##b
int x = CAT(1'0,00);
#define F(x,y) foo x##bar-y##z
#define S(x) #x
#define T(x) S(x)
T(F(,B))
#define G(x,y,...) a __VA_OPT__(x ## y) b
G(#,#,1)
#define H(x,...) __VA_OPT__(x) ## b
H(,1)
#if not == 0
int not_is_a_name;
#endif
