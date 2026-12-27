/* rust-fail-flags: --edition=2018 */
/* What a closure has from 2021 on, where that changes what the program does:
   rust_2021_incompatible_closure_captures. */
#![deny(rust_2021_incompatible_closure_captures)]

struct Loud(u32);
impl Drop for Loud {
    fn drop(&mut self) {}
}
struct Quiet(u32, u32);
#[derive(Clone, Copy)]
struct Shared(*const u32);
struct Sent(Shared);
unsafe impl Send for Sent {}

fn drops() {
    let two = (Loud(1), Loud(2));
    let _one = || two.0;
    let two = (Loud(1), Loud(2));
    let _both = || (two.0, two.1);
    let two = (Loud(1), Loud(2));
    let _all = || two;
    let two = (Loud(1), Loud(2));
    let _borrowed = || &two.0 as *const Loud;
    let two = (Loud(1), 5);
    let _copied = move || two.1;
    let named = Loud(3);
    let _nothing = move || {
        let _ = named;
    };
    let quiet = Quiet(1, 2);
    let _quiet = move || quiet.0;
    #[allow(rust_2021_incompatible_closure_captures)]
    fn allowed() {
        let two = (Loud(1), Loud(2));
        let _one = || two.0;
    }
}

fn traits() {
    let sent = Sent(Shared(&0));
    let _run = move || (sent.0).0;
}

fn generic<T>(value: (T, T)) {
    let _one = || value.0;
}

fn main() {
    drops();
    traits();
    generic((1, 2));
}
