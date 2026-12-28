// failed: the target of its alias is in itself and in a header it does not include
extern "C" {
__attribute__((weak)) int emitted_target()
{
    return 4;
}
int own_alias() __attribute__((alias("emitted_target")));
}
