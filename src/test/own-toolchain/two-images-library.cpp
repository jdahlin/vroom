static int destroyed;
struct Counted {
    ~Counted() { destroyed++; }
};

/* (an exception of the caller's image goes through this frame) */
extern "C" int carry(void (*callback)())
{
    Counted here;
    callback();
    return -1;
}

extern "C" int carried()
{
    return destroyed;
}
