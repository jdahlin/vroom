/* What plain.o and zlib.o are of (link-test.cpp, debug_compressed):
     clang --target=x86_64-linux-gnu -g -O1 -ffile-prefix-map=$PWD=. -c debug.c -o plain.o
     llvm-objcopy --compress-debug-sections=zlib plain.o zlib.o
   and with zstd ../../vlink-bad/compressed-zstd.o */
struct node {
	struct node *next;
	long value;
	const char *name;
};

static const char *const names[] = {"first", "second"};

long nodes_sum(const struct node *list)
{
	long sum = 0;
	for (const struct node *n = list; n; n = n->next)
		sum += n->value;
	return sum;
}

const char *node_name(const struct node *n)
{
	return n->name ? n->name : names[n->value & 1];
}

long _start(void)
{
	struct node last = {0, 2, 0}, first = {&last, 1, "one"};
	return nodes_sum(&first) + node_name(&last)[0];
}
