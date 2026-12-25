#[derive(Clone)]
#[repr(packed)]
struct NotCopy { a: u8, s: Own }
#[derive(Clone)]
struct Own(u32);
/* (Eq's function reads no field) */
#[derive(Eq)]
#[repr(packed)]
struct Ok(u8, Own);
impl PartialEq for Own { fn eq(&self, other: &Own) -> bool { true } }
impl Eq for Own {}
impl PartialEq for Ok { fn eq(&self, other: &Ok) -> bool { self.0 == other.0 } }
fn main() {}
