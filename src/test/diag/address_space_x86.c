/* x86's segment address spaces: refused, not dropped (the access would be without the
   segment); a number that means nothing to the target is as no attribute */
//% flags --target=x86_64-linux-gnu
int __attribute__((address_space(1))) *other;
unsigned long canary(void)
{
    return *(unsigned long __seg_fs *)0x28;
}
int __attribute__((address_space(256))) *segment;
int other_read(void)
{
    return *other;
}
