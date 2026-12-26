/// A record's delay that means 2046 µs or more.
pub const DELAY_MORE: u16 = 2046;
/// A record's delay that means that no exposure began.
pub const DELAY_NONE: u16 = 2047;

/// What one pulse's 32 bits say: the contract's part 5, by its fields' names.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct RecordWord {
    /// The box's one reading of the barcode line. It is never written into an eye's `barcode` field.
    pub barcode: bool,
    pub face: bool,
    pub body: bool,
    pub left_sent: bool,
    /// 3 means three or more.
    pub left_exposures: u8,
    /// µs from the pulse to the first exposure, or [`DELAY_MORE`] or [`DELAY_NONE`].
    pub left_delay: u16,
    pub right_sent: bool,
    pub right_exposures: u8,
    pub right_delay: u16,
}

impl RecordWord {
    /// None for what the box never says: a number that does not fit, a body trigger without a face trigger, a count without a delay or a
    /// delay without a count.
    pub fn pack(self) -> Option<u32> {
        if self.body && !self.face {
            return None;
        }
        let left = eye(self.left_sent, self.left_exposures, self.left_delay)?;
        let right = eye(self.right_sent, self.right_exposures, self.right_delay)?;
        Some(u32::from(self.barcode) | u32::from(self.face) << 1 | u32::from(self.body) << 2 | left << 3 | right << 17)
    }

    /// Every word says something. One that contradicts itself is given as it stands, and is the reader's to doubt; bit 31 is ignored.
    pub fn unpack(word: u32) -> Self {
        let bit = |at: u32| word >> at & 1 == 1;
        let exposures = |at: u32| (word >> at & 0x3) as u8;
        let delay = |at: u32| (word >> at & 0x7FF) as u16;
        RecordWord {
            barcode: bit(0),
            face: bit(1),
            body: bit(2),
            left_sent: bit(3),
            left_exposures: exposures(4),
            left_delay: delay(6),
            right_sent: bit(17),
            right_exposures: exposures(18),
            right_delay: delay(20),
        }
    }
}

/// One eye's 14 bits.
fn eye(sent: bool, exposures: u8, delay: u16) -> Option<u32> {
    if exposures > 3 || delay > DELAY_NONE || (exposures == 0) != (delay == DELAY_NONE) {
        return None;
    }
    Some(u32::from(sent) | u32::from(exposures) << 1 | u32::from(delay) << 3)
}
