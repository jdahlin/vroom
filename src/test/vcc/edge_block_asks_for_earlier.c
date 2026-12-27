/* x86-64: the moves on an edge are a block behind the function, and a copy of
 * a branch in one asked for the block of an earlier edge, which was past: a
 * jump to a label nothing defined (rasqal's rasqal_expr_evaluate.c) */
#include <stdio.h>

static int released, objects;

__attribute__((noinline)) static int *evaluate(int which)
{
	static int object = 7;
	int *made = 0;

	if (which & 1)
		made = &object;
	objects += made != 0;
	return made;
}

__attribute__((noinline)) static const char *text_of(const int *object, int which)
{
	const char *text = 0;

	if (which & 2)
		text = "text";
	released += *object == 0;
	return text;
}

__attribute__((noinline)) static void release(const int *object)
{
	released += *object;
}

__attribute__((noinline)) static int *copy(int which, int *error)
{
	int *object = evaluate(which);
	const char *text;

	if ((error && *error) || !object)
		goto failed;
	text = text_of(object, which);
	if ((error && *error) || !text)
		goto failed;
	return evaluate(1);
failed:
	if (error)
		*error = 1;
	if (object)
		release(object);
	return 0;
}

int main(void)
{
	for (int which = 0; which < 4; which++)
		for (int before = 0; before < 3; before++) {
			int error = before == 1, *at = &error;

			if (before == 2)
				at = 0;
			int made = copy(which, at) != 0;
			printf("%d %d: %d %d %d %d\n", which, before, made, error, released, objects);
		}
	return 0;
}
