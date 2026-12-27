/* A product by a constant that two of lea, shl, add and sub make is those; one that needs three
 * steps stays a multiplication.
 *
 * Why: imul takes 3 cycles and the two steps 2 (LLVM's combineMul has the same set).
 *
 * TARGET: x86_64-linux-gnu
 * NO-MATCH: by_24: \timul
 * NO-MATCH: by_45: \timul
 * NO-MATCH: by_31: \timul
 * NO-MATCH: by_33: \timul
 * MATCH: by_31: \tsubl\t
 * MATCH: by_46: \timull\t\$46
 */
unsigned by_24(unsigned x)
{
	return x * 24;
}
unsigned by_45(unsigned x)
{
	return x * 45;
}
unsigned by_31(unsigned x)
{
	return x * 31;
}
unsigned by_33(unsigned x)
{
	return x * 33;
}
unsigned by_46(unsigned x)
{
	return x * 46;
}
