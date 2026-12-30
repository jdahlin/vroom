/* `v++ --target=aarch64-linux-gnu -shared -nostdlib`: a library that needs no other. */
int library_function(int value)
{
    return value * 3;
}
