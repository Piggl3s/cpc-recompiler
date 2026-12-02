"""Write files to a .cdt in the Amstrad firmware's tape format (1000 baud)."""
import struct, sys
def crc16(data):
    c = 0xFFFF
    for b in data:
        c ^= b << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
    return (~c) & 0xFFFF
def record(sync, payload):
    payload = payload + bytes((-len(payload)) % 256)
    out = bytes([sync])
    for i in range(0, len(payload), 256):
        seg = payload[i:i + 256]
        out += seg + struct.pack('>H', crc16(seg))
    return out + b'\xff\xff\xff\xff'
def turbo_block(data, pause=1500):
    one, zero = 2334, 1167
    return bytes([0x11]) + struct.pack('<HHHHHHBH', one, zero, zero, zero, one, 4096, 8, pause) + struct.pack('<I', len(data))[:3] + data
def cpc_file(name, ftype, load, data, entry=0):
    blocks = b''
    chunks = [data[i:i + 2048] for i in range(0, len(data), 2048)] or [b'']
    for n, ch in enumerate(chunks):
        hdr = name.upper().encode()[:16].ljust(16, b'\0')
        hdr += bytes([n + 1, 0xFF if n == len(chunks) - 1 else 0, ftype])
        hdr += struct.pack('<HH', len(ch), load + n * 2048)
        hdr += bytes([0xFF if n == 0 else 0]) + struct.pack('<HH', len(data), entry)
        hdr = hdr.ljust(64, b'\0')
        blocks += turbo_block(record(0x2C, hdr), 20)
        blocks += turbo_block(record(0x16, ch), 2000 if n == len(chunks) - 1 else 50)
    return blocks
if __name__ == '__main__':
    out = sys.argv[1]
    t = b'ZXTape!\x1a\x01\x14'
    args = sys.argv[2:]
    for i in range(0, len(args), 4):
        name, ftype, load, path = args[i], int(args[i + 1]), int(args[i + 2], 16), args[i + 3]
        t += cpc_file(name, ftype, load, open(path, 'rb').read())
    open(out, 'wb').write(t)
    print(out, len(t), 'bytes')
