#[repr(align(3))]
struct A(u8);
#[repr(u8)]
enum B { X = 255, Y }
#[derive(Default)]
enum C { P, Q }
#[derive(Default)]
enum D { #[default] P, Q }
fn main() { let _ = (A(1), B::X, B::Y, C::P, C::Q, D::P, D::Q); }
