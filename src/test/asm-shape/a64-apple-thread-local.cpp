/* [basic.stc.thread], [impl.clang]: on Apple's targets another unit reaches a
 * thread_local variable by its wrapper _ZTW alone, whose convention
 * (cxx_fast_tlscc) keeps x1-x8, x10-x14 and d0-d31: clang's callers hold
 * values there.  A destructor is registered with _tlv_atexit.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O1
 * FLAGS: -std=c++20 -fno-exceptions -fno-asynchronous-unwind-tables
 * MATCH: __ZTW5local: \tstp\tx1, x2, .*\n(?:.*\n)*?\tstp\tx7, x8, .*\n(?:.*\n)*?\tstp\tx12, x13, .*\n\tstr\tx14, .*\n
 * MATCH: __ZTW5local: \tstp\tq0, q1, .*\n(?:.*\n)*?\tstp\tq30, q31, .*\n
 * MATCH: __ZTW5local: \tldp\tq0, q1, .*\n(?:.*\n)*?\tldp\tq30, q31, .*\n(?:.*\n)*?\tldp\tx12, x13, .*\n\tldr\tx14, .*\n
 * MATCH: __Z4readv: \tbl\t__ZTW5other\n
 * NO-MATCH: __Z4readv: __ZTW8constant|__ZTH5other
 * MATCH: __ZTW7counted: \tbl\t__tlv_atexit\n
 */
int make();
thread_local int local = make();
extern thread_local int other;
extern thread_local constinit int constant;

struct Counted {
    ~Counted();
};
thread_local Counted counted;

int read()
{
    return other + constant;
}
