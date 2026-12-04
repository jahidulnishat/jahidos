#!/usr/bin/env python3
"""Headless QEMU test driver for JahidOS (no window needed).
usage: python3 tools/qemu_test.py jahidos.iso OUTDIR [steps...]
steps:  wait:<sec>  type:<text>  key:<qemu-key>  shot:<name>  text:<name>  mon:<cmd>
  type:  types text with the monitor "sendkey" command ("\\n" = Enter)
  text:  dumps VGA text memory to OUTDIR/<name>.txt and prints it
  shot:  saves a screenshot as OUTDIR/<name>.png
example: python3 tools/qemu_test.py jahidos.iso /tmp/t wait:3 type:help\\n wait:1 shot:help
The serial log is printed at the end.
If ./disk.img exists it is attached as a snapshot (the test cannot change it);
set DISK=path to attach a disk image whose changes are kept."""
import os, socket, subprocess, sys, time, zlib, struct

iso, out = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
os.makedirs(out, exist_ok=True)
sock = os.path.join(out, "mon.sock")
serial = os.path.join(out, "serial.log")
for p in (sock, serial):
    if os.path.exists(p): os.remove(p)

# Hard disk: $DISK (changes are kept), else ./disk.img as a throw-away snapshot
disk = []
if os.environ.get("DISK"):
    disk = ["-drive", "file=%s,format=raw,if=ide,index=0" % os.path.abspath(os.environ["DISK"]), "-boot", "d"]
elif os.path.exists("disk.img"):
    disk = ["-drive", "file=%s,format=raw,if=ide,index=0,snapshot=on" % os.path.abspath("disk.img"), "-boot", "d"]
q = subprocess.Popen(["qemu-system-i386", "-smp", os.environ.get("SMP", "4"), "-cdrom", iso, "-display", "none"] + disk + [
                      "-serial", "file:" + serial, "-no-reboot", "-m", "128",
                      # network: QEMU's "user" NAT (gateway 10.0.2.2, DNS 10.0.2.3) on an e1000 card;
                      # NETDUMP=file.pcap records every packet for Wireshark/tcpdump
                      "-netdev", "user,id=net0", "-device", "e1000,netdev=net0"] +
                     (["-object", "filter-dump,id=dump0,netdev=net0,file=" + os.path.abspath(os.environ["NETDUMP"])]
                      if os.environ.get("NETDUMP") else []) + [
                      "-monitor", "unix:mon.sock,server,nowait"] + os.environ.get("QEXTRA", "").split(), cwd=out)
for _ in range(50):
    if os.path.exists(sock): break
    time.sleep(0.1)
s = socket.socket(socket.AF_UNIX); s.connect(sock); s.settimeout(0.5)

def drain():
    try:
        while s.recv(65536): pass
    except socket.timeout: pass

def mon(cmd):
    """send a monitor command and wait until QEMU shows its prompt again"""
    s.sendall((cmd + "\n").encode())
    buf, t0 = b"", time.time()
    while time.time() - t0 < 10:
        try: buf += s.recv(65536)
        except socket.timeout: pass
        if buf.rstrip().endswith(b"(qemu)") and b"\r\n" in buf: return buf
    return buf

KEYMAP = {' ': 'spc', '-': 'minus', '.': 'dot', '/': 'slash', ',': 'comma', '=': 'equal',
          '\n': 'ret', '_': 'shift-minus', '!': 'shift-1', '?': 'shift-slash',
          '&': 'shift-7', '>': 'shift-dot', '<': 'shift-comma', ':': 'shift-semicolon',
          ';': 'semicolon', '*': 'shift-8', '"': 'shift-apostrophe', "'": 'apostrophe',
          '(': 'shift-9', ')': 'shift-0', '+': 'shift-equal', '#': 'shift-3', '~': 'shift-grave_accent'}
def typ(text):
    for ch in text:
        if ch in KEYMAP: k = KEYMAP[ch]
        elif ch.isupper(): k = "shift-" + ch.lower()
        else: k = ch
        mon("sendkey " + k); time.sleep(0.03)

def ppm_to_png(src, dst):
    data = open(src, "rb").read()
    parts = data.split(b"\n", 3)
    w, h = map(int, parts[1].split()); px = parts[3]
    raw = b"".join(b"\x00" + px[y*w*3:(y+1)*w*3] for y in range(h))
    def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) \
        + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    open(dst, "wb").write(png)

def vga_text(name):
    f = name + ".bin"
    if os.path.exists(os.path.join(out, f)): os.remove(os.path.join(out, f))
    mon("pmemsave 0xb8000 4000 %s" % f)
    for _ in range(50):
        if os.path.exists(os.path.join(out, f)) and os.path.getsize(os.path.join(out, f)) == 4000: break
        time.sleep(0.1)
    b = open(os.path.join(out, f), "rb").read()
    lines = ["".join(chr(b[(r*80+c)*2]) if 32 <= b[(r*80+c)*2] < 127 else ' ' for c in range(80)).rstrip()
             for r in range(25)]
    txt = "\n".join(lines)
    open(os.path.join(out, name + ".txt"), "w").write(txt)
    print("----- VGA %s -----\n%s\n-----" % (name, txt))

time.sleep(0.5); drain()
for item in sys.argv[3:]:
    kind, _, arg = item.partition(":")
    if kind == "wait": time.sleep(float(arg))
    elif kind == "type": typ(arg.replace("\\n", "\n"))
    elif kind == "key": mon("sendkey " + arg)
    elif kind == "text": vga_text(arg)
    elif kind == "shot":
        ppm = os.path.join(out, arg + ".ppm"); mon("screendump " + arg + ".ppm")
        for _ in range(50):
            time.sleep(0.1)
            if os.path.exists(ppm) and os.path.getsize(ppm) > 1000: time.sleep(0.2); break
        ppm_to_png(ppm, os.path.join(out, arg + ".png")); os.remove(ppm)
        print("screenshot:", os.path.join(out, arg + ".png"))
    elif kind == "mon": mon(arg)
try: mon("quit")
except Exception: pass
q.wait(timeout=5)
print("----- serial log -----"); print(open(serial, errors="replace").read())
