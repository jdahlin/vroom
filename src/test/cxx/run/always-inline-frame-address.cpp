/* an always_inline function's frame is its caller's, as clang's: the frame's and the return address it asks for are too */
__attribute__((always_inline)) static inline void *frame() { return __builtin_frame_address(0); }
__attribute__((always_inline)) static inline void *back() { return __builtin_return_address(0); }

__attribute__((noinline)) static bool same()
{
	return frame() == __builtin_frame_address(0) && back() == __builtin_return_address(0);
}

int main()
{
	return same() ? 0 : 1;
}
