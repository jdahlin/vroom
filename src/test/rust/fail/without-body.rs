/* a function that has a semicolon for its body */
struct S;

fn free(of: i32) -> i32;

async fn waits();

impl S {
    fn own(&self) -> i32;
    fn after(&self) {}
}

trait T {
    fn wanted(&self) -> i32;
}

impl T for S {
    fn wanted(&self) -> i32;
}

/* only what is left out may be written so */
#[cfg(any())]
fn left_out();

macro_rules! none {
    ($i:item) => {};
}
none! { fn matched(); }

/* they are there all the same */
fn main() {
    let a: i32 = free(1) + S.own() + S.wanted();
    S.after();
    let b: bool = free(a);
}
