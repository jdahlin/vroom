// Another name of a function, with its definition
#pragma once
extern "C" {
__attribute__((weak)) int emitted_target()
{
    return 3;
}
int emitted_alias() __attribute__((alias("emitted_target")));
}
