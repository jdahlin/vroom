#[repr(u8)]
enum B { X = 255, Y }
fn main() { let _ = (B::X as u8, B::Y as u8); }
