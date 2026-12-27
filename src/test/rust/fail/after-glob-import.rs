// what a failed `*` might have named is no other error
use missing::*;

fn main() {
    unknown();
    let _: Unknown = 1;
    let wrong: u8 = "a";
}
