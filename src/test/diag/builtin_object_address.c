/* What __builtin_align_up and its like, __builtin_launder, __builtin_clear_padding and the functions of bits take, as clang */
struct I *inc;
struct F { int a; char b; int c[]; } *flex;
int i, *p, arr[4];
const int ci = 1;
unsigned u;
float f;
_Bool bo;
enum E { A } en;
void fn(void);
void *vp;

void align(void)
{
	(void)__builtin_align_up(f, 8);
	(void)__builtin_align_up(en, 8);
	(void)__builtin_align_up(bo, 8);
	(void)__builtin_align_down(fn, 8);
	(void)__builtin_align_up(p, f);
	(void)__builtin_align_up(p, 3);
	(void)__builtin_align_up(p, 0);
	(void)__builtin_align_up(p, -8);
	(void)__builtin_align_up((unsigned char)u, 256);
	(void)__builtin_align_up(p, 1);
	(void)__builtin_is_aligned(p, 1);
	(void)__builtin_align_up(p);
	(void)__builtin_align_up(arr, u);
}

void objects(void)
{
	(void)__builtin_launder(i);
	(void)__builtin_launder(vp);
	(void)__builtin_launder(fn);
	(void)__builtin_launder(inc);
	(void)__builtin_launder(arr);
	__builtin_clear_padding(i);
	__builtin_clear_padding(vp);
	__builtin_clear_padding(inc);
	__builtin_clear_padding(flex);
	__builtin_clear_padding(&ci);
	__builtin_clear_padding(&fn);
	__builtin_clear_padding(p);
}

void bits(void)
{
	(void)__builtin_stdc_bit_ceil(i);
	(void)__builtin_stdc_bit_width(f);
	(void)__builtin_stdc_has_single_bit(en);
	(void)__builtin_stdc_count_ones(bo);
	(void)__builtin_stdc_bit_floor(u, 1);
	(void)__builtin_bswapg(p);
	(void)__builtin_bswapg((unsigned _BitInt(24))1);
	(void)__builtin_bitreverseg(f);
	(void)__builtin_alloca_with_align(8, 3);
	(void)__builtin_alloca_with_align(8, 4);
	(void)__builtin_alloca_with_align(8, u);
}
