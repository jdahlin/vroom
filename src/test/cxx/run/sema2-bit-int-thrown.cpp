/* cxx-run-flags: -std=c++20 -fsema2 -fexceptions */
/* cxx-run-requires: os!=windows */
/* [abi:rtti-emission]: a _BitInt's type_info object is each unit's own, for
   a thrown one and its handler */
typedef _BitInt(7) s7;
typedef _BitInt(65) s65;

volatile int seed = 100;

int main()
{
    int n = 0, s = seed;
    try {
        throw static_cast<s65>(-s);
    } catch (s65 thrown) {
        n += thrown != -s;
    }
    try {
        throw static_cast<s7>(s);
    } catch (int) {
        n += 10;
    } catch (s7 thrown) {
        n += thrown != static_cast<s7>(s);
    }
    return n;
}
