#[repr(align(8), packed)]
struct Both(u8);
#[repr(packed(3))]
struct Three(u8);
#[repr(packed(2), packed)]
struct Unsure(u8);
#[repr(packed)]
enum Neither { A }
fn main() {}
