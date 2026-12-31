/* cxx-run-requires: cpu=aarch64 */
/* [ext:clang_builtin_functions] arm64's CRC32 builtins against the checksum
   computed a bit at a time, also with an argument used after the call */
using Word = unsigned;
static Word by_bits(Word crc, unsigned long long data, int bytes, Word polynomial)
{
    for (int i = 0; i < bytes * 8; i++) {
        bool odd = (crc ^ (data >> i)) & 1;
        crc = crc >> 1 ^ (odd ? polynomial : 0);
    }
    return crc;
}
static constexpr Word ieee = 0xedb88320, castagnoli = 0x82f63b78;

int main()
{
    volatile unsigned long long given = 0x8182f3c4d5e6f708;
    unsigned long long data = given;
    Word crc = ~0U;
    for (int i = 0; i < 8; i++, data = data << 7 | data >> 57) {
        auto byte = static_cast<unsigned char>(data);
        auto half = static_cast<unsigned short>(data);
        auto word = static_cast<Word>(data);
        if (__builtin_arm_crc32b(crc, byte) != by_bits(crc, byte, 1, ieee) ||
            __builtin_arm_crc32h(crc, half) != by_bits(crc, half, 2, ieee) ||
            __builtin_arm_crc32w(crc, word) != by_bits(crc, word, 4, ieee) ||
            __builtin_arm_crc32d(crc, data) != by_bits(crc, data, 8, ieee))
            return 1;
        if (__builtin_arm_crc32cb(crc, byte) !=
                by_bits(crc, byte, 1, castagnoli) ||
            __builtin_arm_crc32ch(crc, half) !=
                by_bits(crc, half, 2, castagnoli) ||
            __builtin_arm_crc32cw(crc, word) !=
                by_bits(crc, word, 4, castagnoli) ||
            __builtin_arm_crc32cd(crc, data) !=
                by_bits(crc, data, 8, castagnoli))
            return 2;
        crc = __builtin_arm_crc32d(crc, crc) + crc;
    }
    /* (narrower than the operand given: the low bits count) */
    return __builtin_arm_crc32b(1, 0x1ff) == __builtin_arm_crc32b(1, 0xff) ? 0
                                                                           : 3;
}
