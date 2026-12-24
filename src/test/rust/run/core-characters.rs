/* rust-run-needs: core */
fn main() {
    for c in ['a', 'Z', '7', ' ', 'é', 'ß', '中', '\n', '\u{1F600}'].iter() {
        println!("{} {} {} {} {} {} {} {}", c.is_alphabetic(), c.is_numeric(), c.is_alphanumeric(), c.is_whitespace(), c.is_uppercase(), c.is_lowercase(), c.is_control(), c.is_ascii());
        println!("{} {} {} {}", c.len_utf8(), c.len_utf16(), c.to_ascii_uppercase(), c.is_ascii_punctuation());
        for u in c.to_uppercase() { print!("{}", u); }
        for u in c.to_lowercase() { print!("{}", u); }
        for u in c.escape_default() { print!("{}", u); }
        for u in c.escape_unicode() { print!("{}", u); }
        println!("");
    }
    println!("{:?} {:?} {:?}", '7'.to_digit(10), 'f'.to_digit(16), 'g'.to_digit(16));
    println!("{:?} {:?}", std::char::from_digit(7, 10), std::char::from_u32(0xd800));
    println!("{:?} {}", std::char::from_u32(0x41), char::from(66u8));
    let mut b = [0u8; 4];
    println!("{}", '中'.encode_utf8(&mut b).len());
    println!("{:?} {}", b, 'a' < 'b');
    println!("{}", std::char::MAX as u32);
    let units = [0x48u16, 0xd83d, 0xde00];
    for r in std::char::decode_utf16(units.iter().cloned()) { print!("{} ", r.unwrap_or('?')); }
    println!("");
    println!("{} {}", b'a'.is_ascii_hexdigit(), b'a'.eq_ignore_ascii_case(&b'A'));
    for x in ('a'..='e').rev() { print!("{}", x); }
    println!("");
}
