/* a bundle that uses its program's symbols (-bundle_loader, or -undefined dynamic_lookup); it exports only what
   link-darwin-plugin.exports names */
extern __thread int host_per_thread;
int host_value(void);

int plugin_helper(void)
{
    return 0;
}
int plugin_entry(void)
{
    return host_value() + host_per_thread + plugin_helper();
}
