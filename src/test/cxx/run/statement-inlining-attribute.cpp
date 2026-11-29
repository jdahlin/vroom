// std: c++20
// [ext:clang_attributes] [[clang::always_inline]] and [[clang::noinline]] on a
// statement change how its calls are inlined, nothing else
static int calls;
static int twice(int x)
{
	calls++;
	return 2 * x;
}

static int pick(int x)
{
	if (x > 0)
		[[clang::always_inline]] return twice(x);
	[[clang::noinline]] return twice(-x);
}

int main()
{
	int y = 0;
	[[clang::always_inline]] y = twice(1);
	return pick(3) + pick(-4) + y != 16 || calls != 3;
}
