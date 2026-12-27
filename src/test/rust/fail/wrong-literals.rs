// What is wrong with a literal is said for all of them, and the rest is checked.
macro_rules! drops {
    ($($t:tt)*) => {};
}

drops!("kept"suffix 10u123 1f7);

fn main() {
    let _ = '';
    let _ = 'ab';
    let _ = '\x1';
    let _ = '\xff';
    let _ = '\q';
    let _ = "\u{}\u{110000}\u{d800}\u{1234567}\u12";
    let _ = "\xz1";
    let _ = b'é';
    let _ = b"é\u{41}";
    let _ = c"a\0b";
    let _ = 0b12;
    let _ = 0o8;
    let _ = 0x;
    let _ = 0x1.0;
    let _ = 0o1f32;
    let _ = 1e+;
    let _ = 1_u7;
    let _ = 1i;
    let _ = 1.0f16x;
    let _ = 0B1;
    let _ = 340282366920938463463374607431768211456;
    let _ = "text"suffix;
    let _ = b'a'suffix;
    let _ = 1.0_;
    let _ = (1, 2).0u8;
    let r#self = 1;
    let _ = #"text"#;
    let _: u8 = "text";
}
