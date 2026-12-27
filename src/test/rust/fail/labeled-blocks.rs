// Jumps to and out of a labeled block.
fn main() {
    let a = 'a: {
        continue 'a;
    };
    'b: {
        break;
    }
}
