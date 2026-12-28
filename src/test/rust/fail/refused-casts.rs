// Casts of what is a scalar to what it is not cast to, and of what is none.
#[derive(Clone, Copy)]
enum Choice {
    A,
}

fn main() {
    let choice = Choice::A;
    let _ = &choice as u8;
    let _ = choice as *const u8;
    let _ = &1u32 as f32;
    let _ = &1u8 as *const u8 as *const [u8];
    let _ = () as u8;
    let _ = 1.0 as *const u8;
    let _ = 1u32 as char;
}
