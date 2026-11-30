#!/usr/bin/env python3
"""Combine the whyred shim (BOOT_MENU build), a Linux boot.img and an XNU payload into one boot image.

  mkdual.py SHIM_IMAGE LINUX_BOOT_IMG XNU_PAYLOAD OUT_BOOT_IMG

Kernel field: gzip(shim padded to 0x80000 | Linux Image) followed by the Linux kernel's appended
DTBs, so ABL picks and fixes up the same DTB as for stock Linux. The shim loads at 0x80000000
(text_offset 0), so the Linux Image runs in place at 0x80080000, and the image ends where the stock
kernel ends (with the 17 MB payload inside the kernel blob ABL stayed in fastboot).
Ramdisk: Linux's initrd, then (4K aligned) the XNU payload as LZ4 legacy frames (lz4 -l), which the
shim unpacks for XNU and cuts off (/chosen linux,initrd-end) for Linux.
Cmdline: Linux's own. Header fields: the stock whyred values (mkbootimg reproduces the stock boot.img
byte for byte with them).
"""
import gzip
import struct
import subprocess
import sys
import tempfile
import zlib

LINUX_OFF = 0x80000
MAGIC = b'WHYBOOT2'


def align(n, a):
    return (n + a - 1) & ~(a - 1)


def read_bootimg(path):
    d = open(path, 'rb').read()
    assert d[:8] == b'ANDROID!', 'not an Android boot image'
    ksize, _, rsize = struct.unpack('<III', d[8:20])
    page = struct.unpack('<I', d[36:40])[0]
    hv = struct.unpack('<I', d[40:44])[0]
    assert hv == 0, 'expected boot image header v0'
    cmdline = (d[64:576].split(b'\0')[0] + d[608:1632].split(b'\0')[0]).decode()
    k0 = page
    r0 = k0 + align(ksize, page)
    return d[k0:k0 + ksize], d[r0:r0 + rsize], cmdline


def main():
    shim_path, boot_path, payload_path, out_path = sys.argv[1:5]
    shim = bytearray(open(shim_path, 'rb').read())
    assert shim[0x38:0x3c] == b'ARM\x64', 'shim Image header missing'
    assert len(shim) <= LINUX_OFF, 'shim larger than 0x80000'
    kernel, ramdisk, cmdline = read_bootimg(boot_path)
    z = zlib.decompressobj(31)
    linux = z.decompress(kernel)
    dtbs = z.unused_data
    assert linux[0x38:0x3c] == b'ARM\x64', 'Linux Image header missing'
    text_offset, linux_image_size = struct.unpack('<QQ', linux[8:24])
    assert text_offset == LINUX_OFF, 'Linux text_offset 0x%x, expected 0x80000' % text_offset
    assert dtbs[:4] == b'\xd0\x0d\xfe\xed', 'no DTB after the Linux kernel'
    payload = open(payload_path, 'rb').read()
    assert payload[:8] == b'SWEETXNU', 'not an XNU payload (tools/mkpayload.py)'

    lz = subprocess.run(['lz4', '-l', '-9', '-c', payload_path], check=True, capture_output=True).stdout
    xnu_off = align(len(ramdisk), 0x1000)
    end = LINUX_OFF + linux_image_size

    t = shim.find(MAGIC)
    assert t > 0 and shim.find(MAGIC, t + 1) < 0, 'boot table not found once'
    shim[t + 8:t + 56] = struct.pack('<QQQQQQ', LINUX_OFF, len(linux), len(ramdisk), xnu_off, len(lz), len(payload))
    shim[16:24] = struct.pack('<Q', end)            # image_size: ABL places DTB and ramdisk after this

    blob = bytes(shim) + bytes(LINUX_OFF - len(shim)) + linux
    initrd_size = len(ramdisk)
    ramdisk = ramdisk + bytes(xnu_off - len(ramdisk)) + lz

    with tempfile.TemporaryDirectory() as tmp:
        kpath, rpath = tmp + '/kernel', tmp + '/ramdisk'
        open(kpath, 'wb').write(gzip.compress(blob, 9, mtime=0) + dtbs)
        open(rpath, 'wb').write(ramdisk)
        subprocess.run(['mkbootimg', '--header_version', '0', '--pagesize', '4096', '--base', '0x0',
                        '--kernel_offset', '0x8000', '--ramdisk_offset', '0x01000000', '--tags_offset', '0x100',
                        '--os_version', '14.0.0', '--os_patch_level', '2026-09',
                        '--kernel', kpath, '--ramdisk', rpath, '--cmdline', cmdline, '-o', out_path], check=True)
    print('shim 0x%x, Linux Image 0x%x at 0x%x, image_size 0x%x (kernel ends at 0x%x)'
          % (len(shim), len(linux), LINUX_OFF, end, 0x80000000 + end))
    print('ramdisk: initrd 0x%x, XNU payload 0x%x as LZ4 0x%x at +0x%x, total 0x%x'
          % (initrd_size, len(payload), len(lz), xnu_off, len(ramdisk)))


if __name__ == '__main__':
    main()
