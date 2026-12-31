/* rust-depfile/library-object: a program larger than the compiler: the linker
   unmaps none of the compiler's own memory when it is done */
#[used]
static LARGE: [u8; 48 << 20] = [7; 48 << 20];
/* a function of the library's object that is run at compile time */
const LETTER: Option<char> = char::from_u32(0x61);

fn main() {
    let digit = char::from_u32(LARGE[LARGE.len() - 1] as u32 + 0x30);
    println!("{:?} {:?}", LETTER, digit);
}
