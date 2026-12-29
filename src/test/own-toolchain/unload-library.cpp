static struct Watched {
    int *closed = nullptr;
    ~Watched()
    {
        if (closed)
            ++*closed;
    }
} watched;

extern "C" void watch(int *closed)
{
    watched.closed = closed;
}
