static struct Watched {
    int *closed = nullptr;
    ~Watched()
    {
        if (closed && *closed == 1)
            *closed = 2;
    }
} watched;

__attribute__((destructor)) static void library_end()
{
    if (watched.closed)
        ++*watched.closed;
}

extern "C" void watch(int *closed)
{
    watched.closed = closed;
}

/* (calls a helper, which is the library's own and not one it exports) */
extern "C" long quotient(__int128 a, __int128 b)
{
    return static_cast<long>(a / b);
}
