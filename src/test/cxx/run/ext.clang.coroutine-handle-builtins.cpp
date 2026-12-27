/* [ext:clang_builtin_functions] the coroutine handle builtins, on a frame
   written by hand: the resume and destroy functions, then the promise at its
   alignment; the resume function is null once the coroutine is done */
//% flags -fexceptions
struct Frame {
    void (*resume)(void *);
    void (*destroy)(void *);
    int promise;
};
struct alignas(32) Wide {
    int value;
};
struct WideFrame {
    void (*resume)(void *);
    void (*destroy)(void *);
    Wide promise;
};

static int resumed, destroyed;
static Frame *running;

static void resume(void *at)
{
    Frame *frame = running;
    if (at != frame)
        return;
    resumed++;
    if (frame->promise-- == 0)
        frame->resume = nullptr;
    if (resumed == 9)
        throw 7;
}
static void destroy(void *)
{
    destroyed++;
}

template <class P> struct Handle {
    void *frame;
    void *promise() const
    {
        return __builtin_coro_promise(frame, alignof(P), false);
    }
    static Handle from_promise(P &p)
    {
        return {__builtin_coro_promise(&p, alignof(P), true)};
    }
    bool done() const
    {
        return __builtin_coro_done(frame);
    }
    void operator()() const
    {
        __builtin_coro_resume(frame);
    }
};

int main()
{
    int wrong = 0;
    Frame frame{resume, destroy, 2};
    running = &frame;
    Handle<int> handle{&frame};
    while (!handle.done())
        handle();
    wrong += (resumed != 3) * 1;
    __builtin_coro_destroy(handle.frame);
    wrong += (destroyed != 1) * 2;
    wrong += (handle.promise() != &frame.promise) * 4;
    wrong += (Handle<int>::from_promise(frame.promise).frame != &frame) * 8;
    WideFrame wide{resume, destroy, {5}};
    Handle<Wide> other{&wide};
    wrong += (other.promise() != &wide.promise) * 16;
    wrong += (Handle<Wide>::from_promise(wide.promise).frame != &wide) * 32;
    void *noop = __builtin_coro_noop();
    wrong += __builtin_coro_done(noop) * 64;
    __builtin_coro_resume(noop);
    __builtin_coro_destroy(noop);
    wrong += (noop != __builtin_coro_noop()) * 64;
    resumed = 8;
    frame = {resume, destroy, 2};
    int caught = 0;
    try {
        handle();
    } catch (int i) {
        caught = i;
    }
    wrong += (caught != 7) * 128;
    return wrong != 0;
}
