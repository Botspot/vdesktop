#!/usr/bin/python3
"""Mouse and keyboard for test-screen. Usage: vnc-input.py SOCKET click X Y | scroll X Y STEPS (negative: up) | type TEXT | key ctrl+alt+t"""
import socket, struct, sys, time

KEYS = {'enter': 0xff0d, 'tab': 0xff09, 'esc': 0xff1b, 'backspace': 0xff08, 'delete': 0xffff, 'space': 0x20,
        'left': 0xff51, 'up': 0xff52, 'right': 0xff53, 'down': 0xff54, 'home': 0xff50, 'end': 0xff57,
        'pgup': 0xff55, 'pgdn': 0xff56, 'shift': 0xffe1, 'ctrl': 0xffe3, 'alt': 0xffe9, 'super': 0xffeb,
        **{f'f{n}': 0xffbd + n for n in range(1, 13)}}

def read(count):
    data = b''
    while len(data) < count:
        part = s.recv(count - len(data))
        if not part:
            sys.exit('vnc server closed the connection')
        data += part
    return data

def key(sym, down):
    s.sendall(struct.pack('!BBxxI', 4, down, sym))
    time.sleep(0.02)

def pointer(x, y, buttons):
    s.sendall(struct.pack('!BBHH', 5, buttons, x, y))
    time.sleep(0.08)

s = socket.socket(socket.AF_UNIX)
s.settimeout(10)
s.connect(sys.argv[1])
s.sendall(read(12))                       # same protocol version back
types = read(read(1)[0])
if 1 not in types:
    sys.exit(f'vnc server wants authentication: {list(types)}')
s.sendall(b'\x01')
if read(4) != b'\0\0\0\0':
    sys.exit('vnc handshake failed')
s.sendall(b'\x01')                        # shared session
width, height = struct.unpack('!HH', read(4))
read(16)
read(struct.unpack('!I', read(4))[0])     # desktop name

action = sys.argv[2]
if action not in ('click', 'scroll'):                     # wayvnc adds a keyboard for every client, and the first key gets lost while the window notices it
    key(KEYS['shift'], 1)
    key(KEYS['shift'], 0)
    time.sleep(0.3)
if action == 'click':
    x, y = int(sys.argv[3]), int(sys.argv[4])
    button = int(sys.argv[5]) if len(sys.argv) > 5 else 1
    pointer(x - 1, y, 0)
    pointer(x, y, 0)
    time.sleep(0.2)                       # a menu that has just opened needs a moment to notice the mouse
    pointer(x, y, 1 << (button - 1))
    time.sleep(0.1)
    pointer(x, y, 0)
elif action == 'scroll':
    x, y, steps = map(int, sys.argv[3:6])
    pointer(x - 1, y, 0)
    pointer(x, y, 0)
    for _ in range(abs(steps)):
        pointer(x, y, 1 << (4 if steps > 0 else 3))    # the wheel is button 4 (up) and 5 (down)
        pointer(x, y, 0)
elif action == 'type':
    for char in sys.argv[3]:
        sym = 0xff0d if char == '\n' else ord(char)
        #press shift like a person would: some nested desktops only look at the keys, not at the letter. (assumes a US keyboard)
        shift = char.isupper() or char in '~!@#$%^&*()_+{}|:"<>?'
        if shift:
            key(KEYS['shift'], 1)
        key(sym, 1)
        key(sym, 0)
        if shift:
            key(KEYS['shift'], 0)
elif action == 'key':
    syms = [KEYS.get(name) or ord(name) for name in sys.argv[3].split('+')]
    for sym in syms:
        key(sym, 1)
    for sym in reversed(syms):
        key(sym, 0)
# ask for one pixel: the reply proves that everything above was processed
s.sendall(struct.pack('!BBHHHH', 3, 0, 0, 0, 1, 1))
s.recv(1)
