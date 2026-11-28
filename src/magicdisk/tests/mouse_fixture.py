"""A small FAT12 floppy whose data sectors hold their cluster number."""


def floppy(path):
    """A 1.44 MB FAT12 image with a few files, built without host tools."""
    data = bytearray(1474560)
    boot = bytearray(512)
    boot[0:3] = b'\xeb\x3c\x90'
    boot[3:11] = b'MAGICTST'
    boot[11:13] = (512).to_bytes(2, 'little')
    boot[13] = 1
    boot[14:16] = (1).to_bytes(2, 'little')
    boot[16] = 2
    boot[17:19] = (224).to_bytes(2, 'little')
    boot[19:21] = (2880).to_bytes(2, 'little')
    boot[21] = 0xf0
    boot[22:24] = (9).to_bytes(2, 'little')
    boot[24:26] = (18).to_bytes(2, 'little')
    boot[26:28] = (2).to_bytes(2, 'little')
    boot[38] = 0x29
    boot[43:54] = b'MOUSE      '
    boot[54:62] = b'FAT12   '
    boot[510:512] = b'\x55\xaa'
    data[0:512] = boot
    fat = bytearray(9 * 512)
    entries = {0: 0xff0, 1: 0xfff}
    root = bytearray(224 * 32)
    cluster = 2
    for index, size in enumerate([3000, 9000, 20000]):
        count = (size + 511) // 512
        for n in range(count):
            entries[cluster + n] = cluster + n + 1 if n + 1 < count else 0xfff
        entry = bytearray(32)
        entry[0:11] = f'FILE{index}   BIN'.encode()
        entry[11] = 0x20
        entry[26:28] = cluster.to_bytes(2, 'little')
        entry[28:32] = size.to_bytes(4, 'little')
        root[index * 32:index * 32 + 32] = entry
        for n in range(count):
            at = (33 + cluster - 2 + n) * 512
            data[at:at + 512] = bytes([(cluster + n) & 255]) * 512
        cluster += count
    for number, value in entries.items():
        at = number * 3 // 2
        if number & 1:
            fat[at] = (fat[at] & 0x0f) | ((value << 4) & 0xf0)
            fat[at + 1] = (value >> 4) & 0xff
        else:
            fat[at] = value & 0xff
            fat[at + 1] = (fat[at + 1] & 0xf0) | ((value >> 8) & 0x0f)
    data[512:512 + len(fat)] = fat
    data[512 + len(fat):512 + 2 * len(fat)] = fat
    data[19 * 512:19 * 512 + len(root)] = root
    path.write_bytes(data)
    return bytes(data)
