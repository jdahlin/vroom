/* __builtin_addc and __builtin_subc whose two steps both carry: the carry out is 1 (arm64 gave 0 below 64 bits) */
#define CHECK(suffix, type)                                                    \
	__attribute__((noinline)) static int check_##suffix(type two, type three, type four) \
	{                                                                      \
		type carry = 7;                                                \
		if (__builtin_addc##suffix(two, three, four, &carry) != (type)-9 || carry != 1) \
			return 1;                                              \
		if (__builtin_subc##suffix(1, three, four, &carry) != 8 || carry != 1) \
			return 2;                                              \
		if (__builtin_subc##suffix(0, (type)-1, (type)-1, &carry) != 2 || carry != 1) \
			return 3;                                              \
		if (__builtin_addc##suffix(two, 1, 0, &carry) != (type)-1 || carry != 0) \
			return 4;                                              \
		return 0;                                                      \
	}

CHECK(b, unsigned char)
CHECK(s, unsigned short)
CHECK(, unsigned)
CHECK(l, unsigned long)
CHECK(ll, unsigned long long)

int main(void)
{
	return check_b(-2, -3, -4) || check_s(-2, -3, -4) || check_(-2, -3, -4) ||
	       check_l(-2, -3, -4) || check_ll(-2, -3, -4);
}
