pub struct Word(pub u16);
impl PartialEq<Word> for u8 {
    fn eq(&self, other: &Word) -> bool {
        u16::from(*self) == other.0
    }
}
