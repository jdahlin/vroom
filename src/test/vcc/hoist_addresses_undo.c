/* hoist-loop-addresses gives up on a loop with more invariant address additions than it keeps:
   the reassociations it tried are undone in reverse, or an address reads a later value */
int printf(const char *, ...);

struct D {
	long pad;
	int *f[3][3][3][3][3];
	int next[3];
};

__attribute__((noinline)) static int *get(const struct D *d, int s0, int b, int c, int e, int p)
{
	while (1) {
		int s = s0;
		do {
			if (d->f[s][b][c][e][p] != 0)
				return d->f[s][b][c][e][p];
			s = d->next[s];
		} while (s != -1);
		if (p == 2)
			break;
		p = 2;
	}
	return 0;
}

int main(void)
{
	static struct D d;
	static int x = 42;

	d.next[0] = 1;
	d.next[1] = 2;
	d.next[2] = -1;
	d.f[2][1][2][1][2] = &x;
	printf("%d %d\n", *get(&d, 0, 1, 2, 1, 0), get(&d, 0, 0, 0, 0, 0) == 0);
	return 0;
}
