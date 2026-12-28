#!/usr/bin/env python3
import fcntl, os, stat, struct, time

FIFO = '/run/edge-back.fifo'
UI_SET_EVBIT  = 0x40045564
UI_SET_KEYBIT = 0x40045565
UI_DEV_CREATE = 0x5501
UI_DEV_DESTROY = 0x5502
EV_SYN, EV_KEY = 0, 1
KEY_ESC, KEY_BACK, KEY_LEFTALT, KEY_LEFT = 1, 158, 56, 105

if os.path.exists(FIFO):
    os.unlink(FIFO)
os.mkfifo(FIFO, 0o666)
import grp; os.chown(FIFO, 0, grp.getgrnam("input").gr_gid); os.chmod(FIFO, 0o660)

fd = os.open('/dev/uinput', os.O_WRONLY | os.O_NONBLOCK)
fcntl.ioctl(fd, UI_SET_EVBIT, EV_KEY)
for k in (KEY_BACK, KEY_ESC, KEY_LEFTALT, KEY_LEFT):
    fcntl.ioctl(fd, UI_SET_KEYBIT, k)

dev = b'begonia-edge-back'.ljust(80, b'\x00') + struct.pack('<HHHH', 0x03, 0x1234, 0x5679, 1) + struct.pack('<I', 0) + b'\x00' * (4 * 64 * 4)
os.write(fd, dev)
fcntl.ioctl(fd, UI_DEV_CREATE)
time.sleep(0.5)

def tap(code):
    os.write(fd, struct.pack('<qqHHI', 0, 0, EV_KEY, code, 1))
    os.write(fd, struct.pack('<qqHHI', 0, 0, EV_SYN, 0, 0))
    time.sleep(0.02)
    os.write(fd, struct.pack('<qqHHI', 0, 0, EV_KEY, code, 0))
    os.write(fd, struct.pack('<qqHHI', 0, 0, EV_SYN, 0, 0))

try:
    while True:
        with open(FIFO, 'r') as f:
            for line in f:
                cmd = line.strip()
                if cmd == 'back':
                    tap(KEY_BACK)
                elif cmd == 'esc':
                    tap(KEY_ESC)
finally:
    fcntl.ioctl(fd, UI_DEV_DESTROY)
    os.close(fd)
