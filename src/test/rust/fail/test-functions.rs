/* rust-fail-flags: --target=x86_64-linux-gnu --test */
#[test]
fn takes(_: i32) {}
#[test]
fn generic<T>() {}
#[test]
fn returns() -> i32 { 1 }
#[test]
unsafe fn dangerous() {}
#[test]
#[should_panic]
fn returns_in_panic() -> i32 { 1 }
