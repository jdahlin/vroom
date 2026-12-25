/* rust-fail-flags: -target x86_64-linux-gnu */
/* (a safe one, as a value, is an unsafe fn but where its features are given) */
#[target_feature(enable = "avx2")]
fn wide() {}
#[target_feature(enable = "avx2")]
fn other() {}
#[target_feature(enable = "avx2")]
unsafe fn unsafe_wide() {}
fn plain() {}
fn call(f: impl Fn()) { f() }

#[target_feature(enable = "avx2")]
fn enough() {
    let f: fn() = wide;
    f();
    let both = [wide, other];
    both[0]();
}
fn as_unsafe() {
    let ok: unsafe fn() = wide;
    let ok2: unsafe fn() = unsafe_wide;
    let ok3 = [plain, wide];
    unsafe { ok3[1]() }
}

fn as_pointer() {
    let f: fn() = wide;
}
fn as_argument() {
    call(wide);
}
fn as_cast() {
    let g = wide as fn();
}
fn as_common() {
    let h = [wide, plain];
    h[0]();
}
fn main() {}
