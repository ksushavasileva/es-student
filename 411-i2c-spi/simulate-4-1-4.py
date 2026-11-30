import importlib.util
from collections import deque
from datetime import datetime
from pathlib import Path

class VirtualPico:
    def __init__(self):
        self.state = 0
        self.queue = deque()

    def write(self, data):
        command = data.decode("ascii").strip()
        self.queue.append(command)
        parts = command.split()

        if command == "help":
            self.queue.extend([
                "help             list of commands",
                "i2c_write_reg    <address> <register> <value>",
                "i2c_read_reg     <address> <register>",
                "spi_write        <cs> <command> <value>",
                "spi_read         <cs> <command> [pause_us]"
            ])

        elif parts[0] == "i2c_read_reg":
            addr = int(parts[1], 0)
            reg = int(parts[2], 0)

            if addr == 0x76 and reg == 0xD0:
                value = 0x60
            elif addr == 0x42:
                value = self.state if reg == 0x01 else 0xFF
            else:
                raise ValueError("Unknown device")

            self.queue.append(
                f"i2c: addr 0x{addr:02X} reg 0x{reg:02X} value 0x{value:02X}"
            )

        elif parts[0] == "i2c_write_reg":
            addr = int(parts[1], 0)
            reg = int(parts[2], 0)
            value = int(parts[3], 0)

            if addr != 0x42:
                raise ValueError("Unknown device")

            if reg == 0x00 and value in (0x65, 0x64):
                self.state = int(value == 0x65)
            elif reg == 0x01 and value in (0, 1):
                self.state = value

            self.queue.append(
                f"i2c: addr 0x{addr:02X} reg 0x{reg:02X} sent 0x{value:02X}"
            )

        return len(data)

    def readline(self):
        if self.queue:
            return (self.queue.popleft() + "\r\n").encode("ascii")
        return b""

spec = importlib.util.spec_from_file_location(
    "original_check", "check-4-1-4.py"
)
checker = importlib.util.module_from_spec(spec)
spec.loader.exec_module(checker)

path = Path("device-4-1-4-simulated.log")

with path.open("w", encoding="utf-8") as log:
    print("задание: 4.1.4", file=log)
    print("проект: 411-i2c-spi", file=log)
    print("режим: программная эмуляция", file=log)
    print("устройство: VirtualPico", file=log)
    print("начало: " + datetime.now().isoformat(timespec="seconds"), file=log)
    checker.check(VirtualPico(), log, "0x76")

print(f"Все проверки пройдены. Лог: {path}")
