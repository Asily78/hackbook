//! Reads single bits. Ours: the reader in cros-codecs is not open to others

pub struct BitReader<'a> {
    data: &'a [u8],
    at: usize,
}
impl<'a> BitReader<'a> {
    pub fn new(data: &'a [u8], _: bool) -> Self {
        Self { data, at: 0 }
    }
    pub fn read_bit(&mut self) -> Result<bool, String> {
        let byte = self.data.get(self.at / 8).ok_or("the header is cut off")?;
        let bit = byte >> (7 - self.at % 8) & 1;
        self.at += 1;
        Ok(bit != 0)
    }
    pub fn read_bits<U: TryFrom<u32>>(&mut self, count: usize) -> Result<U, String> {
        let mut n = 0;
        for _ in 0..count {
            n = n << 1 | self.read_bit()? as u32;
        }
        U::try_from(n).map_err(|_| "a number is too large".into())
    }
    /// In bits
    pub fn position(&self) -> u64 {
        self.at as u64
    }
}
