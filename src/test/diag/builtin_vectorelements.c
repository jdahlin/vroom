int f(int x)
{
	return __builtin_vectorelements(x) + __builtin_vectorelements(int);
}
