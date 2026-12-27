/* 0x9e3779b97f4a7c15 in a comment */
const char *text = "0x9e3779b97f4a7c15";
uint64_t fnv1a(const char *s)
{
    uint64_t h = 0xcbf29ce484222325;
    while (*s)
        h = (h ^ static_cast<uint8_t>(*s++)) * 1099511628211ULL;
    return h;
}
uint32_t of(uint32_t k)
{
    return k * 0x9E37'79B1u;
}
uint32_t no_hash(uint32_t k)
{
    return k * 1099511 + 0x9e3779;
}
