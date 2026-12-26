/* rust-run-needs: std */
use std::ffi::CStr;
use std::os::raw::c_char;
unsafe extern "C" { fn strlen(text: *const c_char) -> usize; }
const NAME: &CStr = c"a constant";
static NAMES: [&CStr; 2] = [c"one", c"\xff\u{e5}"];
macro_rules! named { ($text:literal) => { $text.to_bytes() } }
fn main() {
    println!("{:?} {:?} {:?} {}", NAME, NAMES[0], NAMES[1].to_bytes(), NAMES[1].to_bytes().len());
    println!("{:?} {:?}", cr"a\b", cr#"a "quote""#.to_bytes_with_nul());
    println!("{:?} {}", named!(c"ab\
        cd"), unsafe { strlen(c"hello".as_ptr()) });
    println!("{}", c"".to_bytes().is_empty());
}
