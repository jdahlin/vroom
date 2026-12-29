//% xfail kind=max_align_t bug=T-own-toolchain
/* An exception through three frames of a thread that has a thread-local object. */
#include <stdexcept>
#include <string>
#include <thread>

static int destroyed;
struct Counted {
    ~Counted() { destroyed++; }
};
static thread_local Counted local;

static void descend(int depth)
{
    Counted here;
    if (!depth)
        throw std::runtime_error("deep");
    descend(depth - 1);
}

int main()
{
    std::string caught;
    std::thread thread([&] {
        (void)&local;
        try {
            descend(2);
        } catch (const std::exception &error) {
            caught = error.what();
        }
    });
    thread.join();
    return caught == "deep" && destroyed == 4 ? 0 : 1;
}
