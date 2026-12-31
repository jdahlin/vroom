/* clang's CRC32 builtins, which zlib calls by name, are one instruction each.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * MATCH: _Z1bjh: (.*\n)*?crc32b w\d+, w\d+, w\d+\n
 * MATCH: _Z1hjt: (.*\n)*?crc32h w\d+, w\d+, w\d+\n
 * MATCH: _Z1wjj: (.*\n)*?crc32w w\d+, w\d+, w\d+\n
 * MATCH: _Z1djy: (.*\n)*?crc32x w\d+, w\d+, x\d+\n
 * MATCH: _Z2cbjh: (.*\n)*?crc32cb w\d+, w\d+, w\d+\n
 * MATCH: _Z2chjt: (.*\n)*?crc32ch w\d+, w\d+, w\d+\n
 * MATCH: _Z2cwjj: (.*\n)*?crc32cw w\d+, w\d+, w\d+\n
 * MATCH: _Z2cdjy: (.*\n)*?crc32cx w\d+, w\d+, x\d+\n
 */
unsigned b(unsigned crc, unsigned char data)
{
    return __builtin_arm_crc32b(crc, data);
}
unsigned cb(unsigned crc, unsigned char data)
{
    return __builtin_arm_crc32cb(crc, data);
}
unsigned h(unsigned crc, unsigned short data)
{
    return __builtin_arm_crc32h(crc, data);
}
unsigned ch(unsigned crc, unsigned short data)
{
    return __builtin_arm_crc32ch(crc, data);
}
unsigned w(unsigned crc, unsigned data)
{
    return __builtin_arm_crc32w(crc, data);
}
unsigned cw(unsigned crc, unsigned data)
{
    return __builtin_arm_crc32cw(crc, data);
}
unsigned d(unsigned crc, unsigned long long data)
{
    return __builtin_arm_crc32d(crc, data);
}
unsigned cd(unsigned crc, unsigned long long data)
{
    return __builtin_arm_crc32cd(crc, data);
}
