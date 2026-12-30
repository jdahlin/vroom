// -Wpointer-to-int-cast, -Wint-to-pointer-cast and their groups, all on by default
enum E { A, B = 5 };
struct S { int f; };
#define INT(e) ((int)(e))
enum { K = 4 };
int fn(void);
void t(void *p, struct S *s, int n, short h, unsigned char u, long l, _Bool b, enum E e, char a[4])
{
	int i = (int)p;
	i = (int)s;
	i = (short)a;
	i = (int)fn;
	i = INT(p);
	i = (_Bool)p;
	i = (int)(long)p;
	i = (enum E)p;
	i = (enum E)s;
	l = (long)p;
	l = (long long)s;
	i = (int)&i;
	i = (int)"text";
	i = (int)(void *)0;
	p = (void *)n;
	p = (void *)h;
	p = (void *)(n + u);
	p = (void *)l;
	p = (void *)b;
	p = (void *)e;
	p = (void *)4;
	p = (void *)K;
	p = (void *)(n ? 1 : 2);
	s = (struct S *)n;
	s = (struct S *)u;
	s = (struct S *)-1;
#pragma clang diagnostic ignored "-Wpointer-to-int-cast"
	i = (int)p;
	i = (int)s;
#pragma clang diagnostic ignored "-Wint-to-pointer-cast"
	p = (void *)n;
	s = (struct S *)n;
}
