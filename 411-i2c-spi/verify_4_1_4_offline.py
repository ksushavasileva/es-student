#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Offline functional verification for lesson 4.1.4.

Simulates I2C bus behavior (including repeated START), a BME280 register ID,
and the RP2040 slave's register map. No physical board is required.
The output is a trace of a SOFTWARE SIMULATION, never a hardware measurement.
Does not overwrite the official device-4-1-4.log or any course files.
"""

from dataclasses import dataclass
from datetime import datetime, timezone
from pathlib import Path
import sys
import time


class I2CNack(Exception):
    pass


class BME280Model:
    ADDRESS = 0x76

    def write(self, data: bytes, *, stop: bool) -> None:
        if len(data) == 1:
            self.pointer = data[0]
        else:
            self.pointer = data[0]

    def read(self, length: int) -> bytes:
        return bytes(0x60 if self.pointer + i == 0xD0 else 0x00 for i in range(length))


class SlaveModel:
    ADDRESS = 0x42

    def __init__(self) -> None:
        self.led_state = 0
        self.pointer = 0

    def write(self, data: bytes, *, stop: bool) -> None:
        if not data:
            return
        self.pointer = data[0]
        if len(data) < 2:
            return
        value = data[1]
        if self.pointer == 0x00 and value in (ord('e'), ord('d')):
            self.led_state = int(value == ord('e'))
        elif self.pointer == 0x01 and value in (0, 1):
            self.led_state = value

    def read(self, length: int) -> bytes:
        return bytes(self.led_state if self.pointer == 0x01 else 0xFF for _ in range(length))


class I2CBus:
    def __init__(self) -> None:
        self.devices = {0x76: BME280Model(), 0x42: SlaveModel()}
        self.events = []

    def _device(self, address: int):
        if address not in self.devices:
            self.events.append(f'NACK 0x{address:02X}')
            raise I2CNack(f'No device at 0x{address:02X}')
        return self.devices[address]

    def write(self, address: int, data: bytes, *, stop: bool = True) -> None:
        self.events.append(f'START WRITE 0x{address:02X}: {data.hex().upper()}')
        self._device(address).write(data, stop=stop)
        self.events.append('STOP' if stop else 'REPEATED_START_PENDING')

    def read(self, address: int, length: int, *, stop: bool = True) -> bytes:
        self.events.append(f'START READ 0x{address:02X}: {length} byte(s)')
        result = self._device(address).read(length)
        self.events.append('DATA ' + result.hex().upper())
        if stop:
            self.events.append('STOP')
        return result

    def read_register(self, address: int, register: int) -> int:
        # Mimic the project's I2C master: write pointer with nostop=true,
        # then read exactly one byte with STOP.
        self.write(address, bytes([register]), stop=False)
        return self.read(address, 1)[0]

    def write_register(self, address: int, register: int, value: int) -> None:
        self.write(address, bytes([register, value]), stop=True)


@dataclass
class Result:
    name: str
    passed: bool


class Reporter:
    def __init__(self) -> None:
        self.started = time.monotonic()
        self.lines = [
            '# OFFLINE SOFTWARE MODEL — not Pico/BME280 hardware measurements',
            '# Lesson 4.1.4: I2C0 master + simulated BME280 and I2C1 slave',
            'run_utc: ' + datetime.now(timezone.utc).isoformat(timespec='seconds'),
        ]
        self.results = []

    def emit(self, direction: str, message: str) -> None:
        elapsed = time.monotonic() - self.started
        line = f'{elapsed:8.3f} {direction} {message}'
        self.lines.append(line)
        print(line)

    def expect(self, name: str, actual: int, expected: int) -> None:
        passed = actual == expected
        self.results.append(Result(name, passed))
        print(f'{"PASS" if passed else "FAIL"}: {name} (0x{actual:02X}, expected 0x{expected:02X})')

    def read(self, bus: I2CBus, addr: int, reg: int) -> int:
        command = f'i2c_read_reg 0x{addr:02X} 0x{reg:02X}'
        self.emit('-->', command)
        self.emit('<--', command)
        value = bus.read_register(addr, reg)
        self.emit('<--', f'i2c: addr 0x{addr:02X} reg 0x{reg:02X} value 0x{value:02X}')
        return value

    def write(self, bus: I2CBus, addr: int, reg: int, value: int) -> None:
        command = f'i2c_write_reg 0x{addr:02X} 0x{reg:02X} 0x{value:02X}'
        self.emit('-->', command)
        self.emit('<--', command)
        bus.write_register(addr, reg, value)
        self.emit('<--', f'i2c: addr 0x{addr:02X} reg 0x{reg:02X} sent 0x{value:02X}')


def main() -> int:
    bus = I2CBus()
    r = Reporter()
    r.emit('-->', 'help')
    r.emit('<--', 'help')
    for line in (
        'help             list of commands',
        'i2c_write_reg    <address> <register> <value>',
        'i2c_read_reg     <address> <register>',
        'spi_write        <cs> <command> <value>',
        'spi_read         <cs> <command> [pause_us]',
    ):
        r.emit('<--', line)

    r.expect('BME280 simulated chip ID', r.read(bus, 0x76, 0xD0), 0x60)
    r.write(bus, 0x42, 0x00, ord('e'))
    r.expect('LED on by CMD e', r.read(bus, 0x42, 0x01), 0x01)
    r.write(bus, 0x42, 0x01, 0x00)
    r.expect('LED off by STATE write', r.read(bus, 0x42, 0x01), 0x00)

    r.expect('write-only CMD reads 0xFF', r.read(bus, 0x42, 0x00), 0xFF)
    r.expect('unknown register reads 0xFF', r.read(bus, 0x42, 0x30), 0xFF)
    r.write(bus, 0x42, 0x01, 0x09)
    r.expect('invalid STATE ignored', r.read(bus, 0x42, 0x01), 0x00)
    r.write(bus, 0x42, 0x00, ord('d'))
    r.expect('LED off by CMD d', r.read(bus, 0x42, 0x01), 0x00)
    try:
        bus.read_register(0x77, 0xD0)
        r.results.append(Result('missing address raises NACK', False))
    except I2CNack:
        r.results.append(Result('missing address raises NACK', True))

    r.lines.append('# Simulated I2C bus transactions:')
    for event in bus.events:
        r.lines.append('# ' + event)
    passed = sum(result.passed for result in r.results)
    r.lines.append(f'# Model tests: {passed}/{len(r.results)} passed')
    path = Path(__file__).resolve().with_name('device-4-1-4-offline-test.log')
    path.write_text('\n'.join(r.lines) + '\n', encoding='utf-8')
    print(f'\nModel tests: {passed}/{len(r.results)} passed')
    print(f'Log: {path}')
    print('OFFLINE MODEL ONLY. Does not verify physical devices or replace course hardware log.')
    return 0 if passed == len(r.results) else 1


if __name__ == '__main__':
    sys.exit(main())
