// match arms that leave values out
enum Color {
    Red,
    Green,
    Blue,
}
fn main() {
    let c = Color::Green;
    match c {
        Color::Red => {}
        Color::Blue => {}
    }
    match 5u8 {
        0..=99 => {}
        101..=255 => {}
    }
    match (true, Some(1)) {
        (true, _) => {}
        (false, None) => {}
    }
    let Some(x) = Some(1);
}
