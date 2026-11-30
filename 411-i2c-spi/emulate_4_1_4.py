#!/usr/bin/env python3
"""Software-only model of course task 4.1.4; no hardware used.

Produces a real execution trace of a *simulated* I2C bus, with stateful
register behavior. It is not a hardware measurement or a course checker log.
"""
from pathlib import Path
from datetime import datetime, timezone

class I2CError(Exception):
    pass

class BME280Model:
    ADDRESS = 0x76
    def read(self, register):
        if register == 0xD0:
            return 0x60  # model's documented fixed chip-ID value
        return 0x00
    def write(self, register, value):
        pass

class PicoSlaveModel:
    ADDRESS = 0x42
    def __init__(self):
        self.led_on = False
    def read(self, register):
        return int(self.led_on) if register == 0x01 else 0xFF
    def write(self, register, value):
        if register == 0x00 and value in (0x65, 0x64):
            self.led_on = value == 0x65
        elif register == 0x01 and value in (0, 1):
            self.led_on = bool(value)

class I2CBusModel:
    def __init__(self):
        self.devices = {0x76: BME280Model(), 0x42: PicoSlaveModel()}
    def read(self, address, register):
        if address not in self.devices:
            raise I2CError(f"NACK: no device at 0x{address:02X}")
        return self.devices[address].read(register)
    def write(self, address, register, value):
        if address not in self.devices:
            raise I2CError(f"NACK: no device at 0x{address:02X}")
        self.devices[address].write(register, value)

class Transcript:
    def __init__(self):
        self.lines = []
    def log(self, text):
        self.lines.append(text)
        print(text)
    def exchange(self, cmd, response):
        self.log('--> ' + cmd)
        self.log('<-- ' + cmd)
        self.log('<-- ' + response)

bus = I2CBusModel()
t = Transcript()
t.log('# SOFTWARE EMULATION - no Raspberry Pi Pico or BME280 hardware used')
t.log('# Date UTC: ' + datetime.now(timezone.utc).isoformat(timespec='seconds'))
t.exchange('help', 'help             list of commands')
for syntax in (
    'i2c_write_reg    <address> <register> <value>',
    'i2c_read_reg     <address> <register>',
    'spi_write        <cs> <command> <value>',
    'spi_read         <cs> <command> [pause_us]',
):
    t.log('<-- ' + syntax)

def read(addr, reg):
    cmd = f'i2c_read_reg 0x{addr:02X} 0x{reg:02X}'
    val = bus.read(addr, reg)
    t.exchange(cmd, f'i2c: addr 0x{addr:02X} reg 0x{reg:02X} value 0x{val:02X}')
    return val

def write(addr, reg, val):
    cmd = f'i2c_write_reg 0x{addr:02X} 0x{reg:02X} 0x{val:02X}'
    bus.write(addr, reg, val)
    t.exchange(cmd, f'i2c: addr 0x{addr:02X} reg 0x{reg:02X} sent 0x{val:02X}')

assert read(0x76, 0xD0) == 0x60
write(0x42, 0x00, 0x65)
assert read(0x42, 0x01) == 0x01
write(0x42, 0x01, 0x00)
assert read(0x42, 0x01) == 0x00
out = Path(__file__).with_name('device-4-1-4-emulated.log')
out.write_text('\n'.join(t.lines) + '\n', encoding='utf-8')
print(f'\nSimulation passed; log: {out}')
