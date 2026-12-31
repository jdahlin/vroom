/* flags: -std=gnu23 */
/* the lanes of a vector's type, or of an expression's, which is not evaluated */
typedef int V4 __attribute__((vector_size(16)));
typedef _Bool M3 __attribute__((ext_vector_type(3)));
_Static_assert(__has_builtin(__builtin_vectorelements));
_Static_assert(__builtin_vectorelements(V4) == 4 && __builtin_vectorelements(M3) == 3);
_Static_assert(_Generic(__builtin_vectorelements(V4), __typeof__(sizeof(0)): 1, default: 0));

int main(void)
{
	V4 v = {0};
	int x = 0;
	int n = __builtin_vectorelements((x++, v));
	return n != 4 || x;
}
