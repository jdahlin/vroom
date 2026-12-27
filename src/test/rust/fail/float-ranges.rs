fn ranges() {
    match 1.0 {
        2.0..=1.0 => {}
        1.0..1.0 => {}
        -1.0..=-1.0 => {}
        _ => {}
    }
}
fn main() {
    match Ok::<u8, u8>(1) {
        Ok(a) | (Err(b) | Ok(b)) => {}
    }
}
