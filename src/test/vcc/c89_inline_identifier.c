/* vcc-flags: -std=c89 */
/* strict C90 has neither `inline` nor `restrict` as a keyword */
static __inline__ int sum(int inline, int restrict)
{
	return inline + restrict;
}
int main(void)
{
	return sum(40, 2) != 42;
}
