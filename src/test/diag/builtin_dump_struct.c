/* What __builtin_dump_struct and the small builtins with a string take */
struct S {
	int a;
	struct {
		int z;
	} q[2];
} s;
struct T;
int printf(const char *, ...);
void one(void *);
void t(struct T *u, int i, int *ip, struct S sv, const char *text)
{
	__builtin_dump_struct(u, printf);
	__builtin_dump_struct(ip, printf);
	__builtin_dump_struct(sv, printf);
	__builtin_dump_struct(&s, i);
	__builtin_dump_struct(&s);
	__builtin_dump_struct(&s, one);
	int r = __builtin_dump_struct(&s, printf);
	(void)__builtin_allow_runtime_check(text);
	(void)__builtin_annotation(i, text);
	(void)__builtin_annotation(sv, "x");
	(void)__builtin_addressof(1);
	(void)__builtin_function_start(i);
}
