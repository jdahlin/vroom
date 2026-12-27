//% flags -std=c++17
/* [cpp.predefined]: the two macros of allocation, and what they promise: an
   over-aligned object comes from the aligned operator new */
#if __cpp_aligned_new != 201606L
#error "__cpp_aligned_new"
#endif
#if __cpp_sized_deallocation != 201309L
#error "__cpp_sized_deallocation"
#endif
struct alignas(256) Wide {
    char bytes[256];
};
int main()
{
    int wrong = 0;
    Wide *made[8];
    for (Wide *&each : made) {
        each = new Wide;
        wrong += reinterpret_cast<__UINTPTR_TYPE__>(each) % 256 != 0;
    }
    for (Wide *each : made)
        delete each;
    return wrong;
}
