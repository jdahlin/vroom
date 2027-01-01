/* the messages of constants of more than 128 bits, in decimal as clang has them */
//% flags -std=c23
constexpr signed _BitInt(200) m = (signed _BitInt(200))1 << 198;
signed _BitInt(200) a = m * 4;
signed _BitInt(200) b = -m - m - m;
signed _BitInt(200) b2 = (-m - m) % (signed _BitInt(200))-1;
constexpr signed char d = m;
constexpr float e = m + 1;
constexpr _Bool f = (signed _BitInt(200))-1;
constexpr double g = m;
constexpr float h = 16777217;
constexpr float i = 16777216;
constexpr _Float16 j = 65536;
