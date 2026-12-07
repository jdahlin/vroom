// increment-sink: a post-increment's sum is made before the access of the old pointer; it moves
// behind that pointer's last use (zlib's inflate_fast copy loop), so the old and the new value
// are not live together and the loop's back edge needs no copies.
// ROW: increment-sink
// STAGE: increment-sink
// CHECK: copy: i32 = load.1u v11
// CHECK-NEXT: copy: ptradd v4, 3
void copy(unsigned char *out, const unsigned char *from, unsigned len)
{
    do {
        *out++ = *from++;
        *out++ = *from++;
        *out++ = *from++;
        len -= 3;
    } while (len > 2);
}
