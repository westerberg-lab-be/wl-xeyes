use crate::{Fault, MAX_ENCODED};

/// The most bytes in one group. Its code, 255, says that no zero follows it.
const FULL: usize = 254;

/// Codes `data` into `out`, without the `0x00` that ends a frame, and gives the length. No empty group follows a full one that ends the
/// data. None if `out` is too short.
pub fn cobs_encode(data: &[u8], out: &mut [u8]) -> Option<usize> {
    let (mut rest, mut at) = (data, 0);
    loop {
        let length = rest.iter().take(FULL).take_while(|byte| **byte != 0).count();
        let (group, after) = rest.split_at_checked(length)?;
        let (code, room) = out.get_mut(at..)?.split_first_mut()?;
        *code = u8::try_from(length + 1).ok()?;
        room.get_mut(..length)?.copy_from_slice(group);
        at += length + 1;
        match after.split_first() {
            None => return Some(at),
            Some((_zero, more)) if length < FULL => rest = more,
            Some(_) => rest = after,
        }
    }
}

/// Decodes a run without its `0x00` into `out` and gives the length. [`Fault::Long`] if `out` is too short; any run of [`MAX_ENCODED`] fits
/// in as many bytes.
pub fn cobs_decode(run: &[u8], out: &mut [u8]) -> Result<usize, Fault> {
    if run.is_empty() || run.contains(&0) {
        return Err(Fault::Cobs);
    }
    let (mut rest, mut at) = (run, 0);
    while let Some((code, after)) = rest.split_first() {
        let length = usize::from(*code).checked_sub(1).ok_or(Fault::Cobs)?;
        let (group, next) = after.split_at_checked(length).ok_or(Fault::Cobs)?;
        out.get_mut(at..).and_then(|room| room.get_mut(..length)).ok_or(Fault::Long)?.copy_from_slice(group);
        at += length;
        if length < FULL && !next.is_empty() {
            *out.get_mut(at).ok_or(Fault::Long)? = 0;
            at += 1;
        }
        rest = next;
    }
    Ok(at)
}

/// Takes what comes over the line apart at every `0x00`.
pub struct Deframer {
    run: [u8; MAX_ENCODED],
    length: usize,
    long: bool,
}

impl Deframer {
    pub const fn new() -> Self {
        Deframer { run: [0; MAX_ENCODED], length: 0, long: false }
    }

    /// The next byte. At a `0x00` it gives the run before it, without that zero, or [`Fault::Long`], once, for one of more than
    /// [`MAX_ENCODED`] bytes however long it was. An empty run is nothing.
    pub fn push(&mut self, byte: u8) -> Option<Result<&[u8], Fault>> {
        if byte != 0 {
            match self.run.get_mut(self.length) {
                Some(place) => {
                    *place = byte;
                    self.length += 1;
                }
                None => self.long = true,
            }
            return None;
        }
        let length = core::mem::take(&mut self.length);
        if core::mem::take(&mut self.long) {
            return Some(Err(Fault::Long));
        }
        if length == 0 { None } else { self.run.get(..length).map(Ok) }
    }
}

impl Default for Deframer {
    fn default() -> Self {
        Self::new()
    }
}
