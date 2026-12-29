/* inline-frames.c for C++, whose calls are inlined on VIR (vir/debug-saved.cpp): a method, a template and what they
 * call, each at its call's line. */
struct Point {
	int x, y;
	int dot(const Point &o) const { return x * o.x + y * o.y; }
};

template <class T> static T twice(T v)
{
	return v + v;
}

static int outer(const Point &p, int k)
{
	Point q{k, 2};
	return twice(p.dot(q)) + 1;
}

int entry(const Point &p, int k)
{
	int s = outer(p, k);
	return s * 3;
}
