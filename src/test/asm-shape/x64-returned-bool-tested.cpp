/* A branch on a bool that a call returned reads the byte: testb %al, %al.
 *
 * Why: the ABI leaves the rest of the register unspecified, so the front end zero-extends the byte;
 * a branch asks only whether it is zero, and the extension was made for each of the calls of predicates that
 * large programs consist of (V8's elements.cc: 611 of them, clang 0).
 *
 * TARGET: x86_64-linux-gnu
 * NO-MATCH: when: movzbl
 * NO-MATCH: unless: movzbl
 * MATCH: when: \ttestb\t%al, %al
 * MATCH: unless: \ttestb\t%al, %al
 */
bool predicate(int);
void act();
extern "C" int when(int x)
{
	if (predicate(x))
		act();
	return 1;
}
extern "C" int unless(int x)
{
	if (!predicate(x))
		act();
	return 2;
}
