/* struct Text { char *p; size_t n, cap; }; in a comment */
struct Text {
    char *p;
    size_t n, cap;
};
struct Bytes {
    const uint8_t *data = nullptr;
    size_t length = 0;
    std::size_t capacity = 0;
    port::JobRegion *region;
#if VCC_ASAN
    bool poisoned;
#endif
};
struct Span { /* no capacity */
    const char *p;
    size_t n;
};
struct Table { /* not bytes */
    int *p;
    size_t n, cap;
};
struct State { /* more than a buffer */
    char *p;
    size_t n, cap;
    common::vector<int> list;
};
struct Methods {
    char *p;
    size_t cap;
    void grow(size_t n);
};
void write(int fd, const char *p, size_t n)
{
    while (n) {
        ptrdiff_t w = port::file_write_bytes(fd, p, n);
        if (w <= 0)
            return;
        p += w;
        n -= static_cast<size_t>(w);
    }
    (void)!port::file_write_bytes(fd, p, n);
    bool same = n == 1;
    port::file_write_bytes(fd, "\n", 1);
}
void write_file(port::File &file, const char *p, size_t n)
{
    ptrdiff_t w = file.write(p, n);
    (void)!file.write(p, n);
    bool same = w == 1;
}
