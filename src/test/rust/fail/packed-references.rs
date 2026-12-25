#[derive(Clone)]
#[repr(packed)]
struct NotCopy { a: u8, s: Own }
#[derive(Clone)]
struct Own(u32);
fn main() {}
