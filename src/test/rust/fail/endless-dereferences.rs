// Dereferencing without an end stops at a limit.
use std::ops::Deref;

struct Same;

impl Deref for Same {
    type Target = Same;
    fn deref(&self) -> &Same {
        self
    }
}

struct Growing<T>(T);

impl<T> Deref for Growing<T> {
    type Target = Growing<Growing<T>>;
    fn deref(&self) -> &Growing<Growing<T>> {
        loop {}
    }
}

fn main() {
    let s = Same;
    s.missing();
    s.missing;
    s[1];
    let _: &i32 = &s;
    let g = Growing(1u8);
    g.missing();
}
