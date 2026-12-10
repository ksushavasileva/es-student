#!/usr/bin/env python3
"""Capture REAL serial answers from a wired Raspberry Pi Pico.

Usage: python scripts/capture-4-3-1.py --port COM5
Does not emulate a board and never invents responses.
"""
import argparse
import pathlib
import sys
import time

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    sys.exit('Install dependency: python -m pip install pyserial')

COMMANDS = [
    'disp_backlight 0',
    'disp_backlight 1',
    'disp_backlight 2',
    'disp_test_bus',
    'disp_id',
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--port', help='COM port, e.g. COM5')
    ap.add_argument('--baud', type=int, default=115200)
    args = ap.parse_args()
    ports = list(list_ports.comports())
    if args.port:
        port = args.port
    else:
        pico_ports = [p.device for p in ports if '2E8A' in (p.hwid or '').upper() or 'PICO' in (p.description or '').upper()]
        if len(pico_ports) != 1:
            print('Available ports:', ', '.join(f'{p.device} ({p.description})' for p in ports) or 'none')
            sys.exit('Specify the correct serial port with --port COM5')
        port = pico_ports[0]
    path = pathlib.Path(__file__).with_name('device-4-3-1.log')
    t0 = time.monotonic()
    records = []

    def record(direction, line):
        entry = f'{time.monotonic() - t0:8.3f} {direction} {line}'
        print(entry)
        records.append(entry)

    with serial.Serial(port, args.baud, timeout=0.15, write_timeout=2) as ser:
        # USB may reconnect after resetting/connecting; give it time.
        time.sleep(2)
        ser.reset_input_buffer()
        for cmd in COMMANDS:
            record('-->', cmd)
            ser.write((cmd + '\n').encode('ascii'))
            ser.flush()
            deadline = time.monotonic() + 5.0
            lines = []
            while time.monotonic() < deadline:
                raw = ser.readline()
                if not raw:
                    continue
                line = raw.decode('utf-8', 'replace').strip()
                if not line:
                    continue
                record('<--', line)
                lines.append(line)
                if line == 'OK' or line.startswith('OK ') or line.startswith('ERR_'):
                    break
            if not any(s == 'OK' or s.startswith('OK ') or s.startswith('ERR_') for s in lines):
                record('!!!', 'TIMEOUT: no complete response from Pico')
    path.write_text('\n'.join(records) + '\n', encoding='utf-8')
    print(f'REAL board log saved to: {path.resolve()}')
    print('This utility is NOT the official es-book check-4-3-1.py.')


if __name__ == '__main__':
    main()
