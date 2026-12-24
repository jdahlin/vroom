/* `v++ -T empty.ld -DSTATUS=0 link-script.c -o x`: the option after a linker script reaches the compile. */
int main(void)
{
    return STATUS;
}
