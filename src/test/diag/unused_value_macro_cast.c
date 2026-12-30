// -Wunused-value: a cast that comes from a macro is none (GLib's g_object_ref)
struct S { int f; };
void *take(void *);
#define REF(o) ((__typeof__(o)) (take)(o))
#define INT(e) ((int)(e))
void t(struct S *s, void *p, long n)
{
	REF(s);
	REF(p);
	INT(REF(s) != 0);
	INT(n);
	INT(n++);
	(struct S *)take(s);
	(long)REF(s);
	(int)n;
}
