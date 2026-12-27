// Constants with more bytes than there may be.
struct Huge([u8; usize::MAX]);

const NONE: Option<Huge> = None;

fn main() {}
