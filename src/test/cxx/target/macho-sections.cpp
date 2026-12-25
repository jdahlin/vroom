/* a section aligned to 16 bytes after code whose end is not: its bytes in the
   object are as far from the first section's as its address is */
extern const unsigned __int128 wide = static_cast<unsigned __int128>(1) << 70;

int odd(int a)
{
    return a + 1;
}
