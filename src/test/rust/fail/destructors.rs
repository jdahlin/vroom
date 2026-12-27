// A destructor is not called by its name; one whose value moves is not
// supported yet.
struct D(u8);

impl Drop for D {
    fn drop(&mut self) {}
}

fn main() {
    let mut d = D(1);
    d.drop();
}
