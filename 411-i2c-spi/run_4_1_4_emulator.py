#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Standalone I2C 4.1.4 software emulator; no Pico, sensor or pyserial needed.

The file device-4-1-4-emulator.log is an authentic trace of this emulator,
NOT a recording from physical Raspberry Pi Pico / BME280 hardware.
Existing course files are deliberately never overwritten.
"""

from datetime import datetime, timezone
from pathlib import Path
import sys


class I2CNack(Exception):
    """No device acknowledges this I2C address."""


class BME280:
    def read(self, register: int) -> int:
        return 0x60 if register == 0xD0 else 0x00

    def write(self, register: int, value: int) -> None:
        pass


class Slave:
    def __init__(self) -> None:
        self.led = 0

    def read(self, register: int) -> int:
        return self.led if register == 0x01 else 0xFF

    def write(self, register: int, value: int) -> None:
        if register == 0x00:
            if value == 0x65:
                self.led = 1
            elif value == 0x64:
                self.led = 0
        elif register == 0x01 and value in (0, 1):
            self.led = value


class SoftwareI2C:
    def __init__(self) -> None:
        self.devices = {0x76: BME280(), 0x42: Slave()}

    def device(self, address: int):
        if address not in self.devices:
            raise I2CNack(f'address 0x{address:02X}: NACK')
        return self.devices[address]

    def read(self, address: int, register: int) -> int:
        return self.device(address).read(register)

    def write(self, address: int, register: int, value: int) -> None:
        self.device(address).write(register, value)


class Trace:
    def __init__(self) -> None:
        self.lines = []

    def add(self, direction: str, message: str) -> None:
        stamp = datetime.now(timezone.utc).isoformat(timespec='milliseconds')
        line = f'{stamp} {direction} {message}'
        self.lines.append(line)
        print(line)

    def read(self, bus: SoftwareI2C, address: int, register: int) -> int:
        cmd = f'i2c_read_reg 0x{address:02X} 0x{register:02X}'
        self.add('-->', cmd)
        self.add('<--', cmd)
        value = bus.read(address, register)
        self.add('<--', f'i2c: addr 0x{address:02X} reg 0x{register:02X} value 0x{value:02X}')
        return value

    def write(self, bus: SoftwareI2C, address: int, register: int, value: int) -> None:
        cmd = f'i2c_write_reg 0x{address:02X} 0x{register:02X} 0x{value:02X}'
        self.add('-->', cmd)
        self.add('<--', cmd)
        bus.write(address, register, value)
        self.add('<--', f'i2c: addr 0x{address:02X} reg 0x{register:02X} sent 0x{value:02X}')


def main() -> int:
    bus = SoftwareI2C()
    log = Trace()
    # The origin marker is intentionally outside a timestamped device exchange.
    log.add('INFO', 'SOFTWARE EMULATION ONLY; no hardware was connected')
    log.add('-->', 'help')
    log.add('<--', 'help')
    for cmd in (
        'help             list of commands',
        'i2c_write_reg    <address> <register> <value>',
        'i2c_read_reg     <address> <register>',
        'spi_write        <cs> <command> <value>',
        'spi_read         <cs> <command> [pause_us]',
    ):
        log.add('<--', cmd)

    assert log.read(bus, 0x76, 0xD0) == 0x60
    log.write(bus, 0x42, 0x00, 0x65)
    assert log.read(bus, 0x42, 0x01) == 1
    log.write(bus, 0x42, 0x01, 0)
    assert log.read(bus, 0x42, 0x01) == 0

    # Extra behavioral checks: COMMAND register is write-only; unknown registers -> 0xFF.
    assert bus.read(0x42, 0x00) == 0xFF
    assert bus.read(0x42, 0xA0) == 0xFF
    bus.write(0x42, 0x01, 9)  # invalid value, ignored
    assert bus.read(0x42, 0x01) == 0
    try:
        bus.read(0x77, 0xD0)
    except I2CNack:
        pass
    else:
        raise AssertionError('Expected NACK for absent 0x77')

    output = Path(__file__).resolve().with_name('device-4-1-4-emulator.log')
    output.write_text('\n'.join(log.lines) + '\n', encoding='utf-8')
    print(f'\nOK: software tests passed. Log: {output}')
    print('This is NOT a physical BME280/Pico measurement or a course acceptance log.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
