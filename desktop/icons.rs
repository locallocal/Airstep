// Emit the Win32 .res records directly. MSVC's linker accepts these without rc.exe.
fn record(out: &mut Vec<u8>, kind: u16, number: u16, data: &[u8]) {
    out.extend((data.len() as u32).to_le_bytes());
    out.extend(32u32.to_le_bytes());
    for word in [0xffff, kind, 0xffff, number, 0, 0, if kind == 0 {0} else {0x30}, 0, 0, 0, 0, 0] {
        out.extend(word.to_le_bytes());
    }
    out.extend(data);
    while out.len() % 4 != 0 { out.push(0); }
}

pub fn resources() -> Vec<u8> {
    let ico = include_bytes!("assets/Airstep.ico");
    let count = u16::from_le_bytes([ico[4], ico[5]]);
    let mut out = Vec::new();
    let mut group = ico[..6].to_vec();
    record(&mut out, 0, 0, &[]);
    for i in 0..count {
        let pos = 6 + 16 * i as usize;
        let entry = &ico[pos..pos+16];
        let start = u32::from_le_bytes(entry[12..16].try_into().unwrap()) as usize;
        let len = u32::from_le_bytes(entry[8..12].try_into().unwrap()) as usize;
        record(&mut out, 3, i + 1, &ico[start..start + len]);
        group.extend(&entry[..12]);
        group.extend((i+1).to_le_bytes());
    }
    record(&mut out, 14, 1, &group);
    out
}

#[test]
fn five_png_icons_and_one_group() {
    let bytes = resources();
    let mut pos = 32;
    for _ in 0..5 {
        let length = u32::from_le_bytes(bytes[pos..pos+4].try_into().unwrap()) as usize;
        assert_eq!(&bytes[pos+32..pos+36], b"\x89PNG");
        pos += 32 + ((length+3)&!3);
    }
    assert_eq!(bytes[pos+10], 14);
    assert_eq!(&bytes[pos+32..pos+38], &[0,0,1,0,5,0]);
}
