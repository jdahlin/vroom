/* rust-fail-flags: --remap-path-prefix=remapped=first --remap-path-prefix=remapped-paths.r=no --remap-path-prefix=remapped-paths.rs=kept/here.rs --remap-path-scope=diagnostics,debuginfo */
/* A message has the path that --remap-path-prefix gives, for whole names. */
fn main() {
    missing
}
