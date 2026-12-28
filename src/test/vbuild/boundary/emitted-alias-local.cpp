// shared: its own alias, of its own function
extern "C" {
int local_target()
{
    return 5;
}
int local_alias() __attribute__((alias("local_target")));
}
