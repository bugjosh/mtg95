"""Make a 32-bit EXE load DLL by adding an import of DLL!FUNC.

A new section (.mtg95) holds a new import directory: the DLL's descriptor first, then copies of the
original descriptors (which still point at the original name tables and IATs). Nothing else in
the file moves. Refuses files with an overlay, bound imports it cannot drop, or no room for
another section header.
Usage: python -I addimport.py EXE DLL FUNC"""
import struct, sys


def align(v, a):
    return (v + a - 1) // a * a


def add_import(data, dll, func):
    d = bytearray(data)
    pe = struct.unpack_from('<I', d, 0x3C)[0]
    if d[pe:pe + 4] != b'PE\0\0':
        raise ValueError('not a PE file')
    nsec, = struct.unpack_from('<H', d, pe + 6)
    optsz, = struct.unpack_from('<H', d, pe + 20)
    opt = pe + 24
    if struct.unpack_from('<H', d, opt)[0] != 0x10B:
        raise ValueError('not PE32')
    salign, falign = struct.unpack_from('<II', d, opt + 32)
    sizehdr, = struct.unpack_from('<I', d, opt + 60)
    dd = opt + 96
    imp_rva, imp_size = struct.unpack_from('<II', d, dd + 8)
    sh = opt + optsz
    secs = [struct.unpack_from('<8sIIIIIIHHI', d, sh + 40 * i) for i in range(nsec)]

    def r2o(rva):
        for s in secs:
            vsz, va, rsz, rptr = s[1:5]
            if va <= rva < va + max(vsz, rsz):
                return rptr + rva - va
        raise ValueError(f'rva {rva:#x} not in a section')

    def cstr(rva):
        o = r2o(rva)
        return bytes(d[o:d.index(b'\0', o)]).decode('latin-1')

    descs = []
    o = r2o(imp_rva)
    while True:
        raw = bytes(d[o:o + 20])
        oft, ts, fwd, name, ft = struct.unpack('<IIIII', raw)
        if name == 0 and ft == 0:
            break
        if cstr(name).lower() == dll.lower():
            raise ValueError(f'already imports {dll}')
        descs.append(raw)
        o += 20

    hdr_end = sh + 40 * (nsec + 1)
    first_raw = min(s[4] for s in secs if s[3])
    if hdr_end > first_raw or hdr_end > sizehdr:
        raise ValueError('no room for another section header')
    last_end = max(s[4] + s[3] for s in secs)
    if len(d) > align(last_end, falign):
        raise ValueError(f'file has {len(d) - last_end} bytes of overlay')

    new_va = align(max(s[2] + max(s[1], s[3]) for s in secs), salign)
    ndesc = len(descs) + 2
    body = bytearray(ndesc * 20)
    name_rva = new_va + len(body)
    body += dll.encode('ascii') + b'\0'
    if len(body) % 2:
        body += b'\0'
    hint_rva = new_va + len(body)
    body += b'\0\0' + func.encode('ascii') + b'\0'
    body += b'\0' * (-len(body) % 4)
    ilt_rva = new_va + len(body)
    body += struct.pack('<II', hint_rva, 0)
    iat_rva = new_va + len(body)
    body += struct.pack('<II', hint_rva, 0)
    struct.pack_into('<IIIII', body, 0, ilt_rva, 0, 0, name_rva, iat_rva)
    for i, raw in enumerate(descs):
        body[20 * (i + 1):20 * (i + 2)] = raw

    raw_ptr = align(len(d), falign)
    d += b'\0' * (raw_ptr - len(d))
    raw_size = align(len(body), falign)
    d += body + b'\0' * (raw_size - len(body))
    struct.pack_into('<8sIIIIIIHHI', d, sh + 40 * nsec, b'.mtg95\0\0', len(body), new_va, raw_size,
                     raw_ptr, 0, 0, 0, 0, 0xC0000040)
    struct.pack_into('<H', d, pe + 6, nsec + 1)
    struct.pack_into('<I', d, opt + 56, align(new_va + len(body), salign))        # SizeOfImage
    struct.pack_into('<I', d, opt + 64, 0)                                        # CheckSum
    struct.pack_into('<II', d, dd + 8, new_va, ndesc * 20)                        # import directory
    struct.pack_into('<II', d, dd + 11 * 8, 0, 0)                                 # bound imports
    return bytes(d), new_va


if __name__ == '__main__':
    path, dll, func = sys.argv[1:4]
    out, va = add_import(open(path, 'rb').read(), dll, func)
    open(path, 'wb').write(out)
    print(f'{path}: imports {dll}!{func} (new import directory at RVA {va:#x})')
