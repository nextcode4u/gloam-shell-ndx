#!/usr/bin/env python3
"""Exercise both linked DSWifi implementations. Requires Unicorn 2 and ARM objdump."""

import argparse
import re
import subprocess
from pathlib import Path

from unicorn import UC_ARCH_ARM, UC_MODE_ARM, Uc
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1

LOCK = 0x10004
RETURN = 0x20000


def routines(elf):
    code = subprocess.check_output(
        ["arm-none-eabi-objdump", "-d", str(elf)], text=True
    )
    result = {}
    for name in ("Acquire", "Release"):
        block = code.split(f"<SLasm_{name}>:\n", 1)[1].split("\n\n", 1)[0]
        words = re.findall(r"^\s*([0-9a-f]+):\s+([0-9a-f]{8})\s+(\w+)", block, re.M)
        address = int(words[0][0], 16)
        data = b"".join(int(word, 16).to_bytes(4, "little") for _, word, _ in words)
        result[name] = (address, data)
        if name == "Acquire":
            result["swap"] = next(int(pc, 16) for pc, _, op in words if op.startswith("swp"))
    return result


def exercise(owner, contender):
    # The two register contexts share the same uncached lock word. Switch
    # immediately before and after the contender's atomic exchange.
    cpu = Uc(UC_ARCH_ARM, UC_MODE_ARM)
    cpu.mem_map(0x10000, 0x20000)
    cpu.mem_write(LOCK - 4, b"AAAA" + bytes(4) + b"BBBB")
    for _, functions in (owner, contender):
        for name in ("Acquire", "Release"):
            pc, data = functions[name]
            for page in range(pc & ~4095, pc + len(data), 4096):
                if not any(lo <= page <= hi for lo, hi, _ in cpu.mem_regions()):
                    cpu.mem_map(page, 4096)
            cpu.mem_write(pc, data)

    def call(core, name, stop=RETURN):
        key, functions = core
        cpu.reg_write(UC_ARM_REG_R0, LOCK)
        cpu.reg_write(UC_ARM_REG_R1, key)
        cpu.reg_write(UC_ARM_REG_LR, RETURN)
        cpu.emu_start(functions[name][0], stop, count=64)
        assert cpu.reg_read(UC_ARM_REG_PC) == stop
        return cpu.reg_read(UC_ARM_REG_R0)

    swap = contender[1]["swap"]
    call(contender, "Acquire", swap)
    paused = cpu.context_save()
    assert call(owner, "Acquire") == 0
    assert call(contender, "Release") == 2
    cpu.context_restore(paused)
    cpu.emu_start(swap, swap + 4, count=1)
    paused = cpu.context_save()
    released = call(owner, "Release")
    cpu.context_restore(paused)
    cpu.emu_start(swap + 4, RETURN, count=64)
    assert cpu.reg_read(UC_ARM_REG_PC) == RETURN
    assert cpu.reg_read(UC_ARM_REG_R0) == 1
    assert released == 0 and cpu.mem_read(LOCK, 4) == bytes(4), "lock stranded after contention"
    for core, other in ((owner, contender), (contender, owner)):
        assert call(core, "Acquire") == 0
        assert call(other, "Acquire") == 1
        assert call(core, "Release") == 0
        assert call(core, "Release") == 2
    assert cpu.mem_read(LOCK - 4, 12) == b"AAAA" + bytes(4) + b"BBBB"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--arm7", type=Path, default="build/frontend-arm7.elf")
    parser.add_argument("--arm9", type=Path, default="build/gloam-shell-ndx.elf")
    args = parser.parse_args()
    seven, nine = (1, routines(args.arm7)), (2, routines(args.arm9))
    exercise(seven, nine)
    exercise(nine, seven)
    print("PASS: ARM7 and ARM9 contention, wrong-owner release, reacquisition and guard words")
