/* rust-run-needs: newer std */
/* rust-run-flags: -Zon-broken-pipe=kill */
/* what std's start makes of SIGPIPE is what the option says: without it, that it
   is ignored */
unsafe extern "C" {
    fn signal(number: i32, handler: usize) -> usize;
}

fn main() {
    const SIGPIPE: i32 = 13;
    let before = unsafe { signal(SIGPIPE, 0) };
    println!("{}", if before == 0 { "default" } else { "ignored" });
}
