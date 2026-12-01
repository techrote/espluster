#!/usr/bin/env python3
"""Execute checked-in PIO source with idealized DMA and two-cycle input delay.
Structural bit-order/count/ACK test only: no hardware timing or SI claim.
"""
from collections import deque
from pathlib import Path
import random
import re

def programs(path):
    code, labels, current = {}, {}, None
    for raw in path.read_text().splitlines():
        text = raw.split(";", 1)[0].strip()
        if text.startswith(".program "):
            current = text.split()[1]
            code[current], labels[current] = [], {}
        elif not text or text.startswith("."):
            continue
        elif text.endswith(":"):
            labels[current][text[:-1]] = len(code[current])
        else:
            code[current].append(text)
    return {name: (body, labels[name]) for name, body in code.items()}

class Machine:
    def __init__(self, program, payload):
        self.code, self.labels = program
        self.pc = self.x = self.osr = self.isr = self.out_count = self.in_count = 0
        self.delay = self.clock = self.data = 0
        self.tx = deque([len(payload)*8-1] + [x*0x01010101 for x in payload])
        self.rx, self.irqs = bytearray(), set()
        self.inputs, self.sampled = deque([(0, 0)]*2), (0, 0)
    def sample(self, clock, data):
        self.inputs.append((clock, data))
        self.sampled = self.inputs.popleft()
    def step(self):
        if self.delay:
            self.delay -= 1
            return
        instruction = self.code[self.pc]
        side = re.search(r"\bside (\d)", instruction)
        if side:
            self.clock = int(side[1])
        delay = re.search(r"\[(\d+)\]", instruction)
        t = re.sub(r"\bside \d|\[\d+\]", "", instruction).replace(",", "").split()
        advance = True
        if t[0] == "pull":
            if not self.tx:
                advance = False
            else:
                self.osr, self.out_count = self.tx.popleft(), 0
        elif t[0] == "mov":
            assert t[1:] == ["x", "osr"]
            self.x = self.osr
        elif t[0] == "out":
            assert t[1:] == ["pins", "1"]
            if self.out_count == 8:
                if not self.tx:
                    return
                self.osr, self.out_count = self.tx.popleft(), 0
            self.data = self.osr >> 31
            self.osr = (self.osr << 1) & 0xffffffff
            self.out_count += 1
        elif t[0] == "in":
            assert t[1:] == ["pins", "1"]
            self.isr = (self.isr << 1) | self.sampled[1]
            self.in_count += 1
            if self.in_count == 8:
                self.rx.append(self.isr & 255)
                self.in_count = self.isr = 0
        elif t[0] == "jmp":
            if len(t) == 2:
                self.pc = self.labels[t[1]]
            else:
                assert t[1] == "x--"
                jump = self.x != 0
                self.x = (self.x - 1) & 0xffffffff
                self.pc = self.labels[t[2]] if jump else self.pc+1
            advance = False
        elif t[0] == "irq":
            self.irqs.add(int(t[1]))
        elif t[0] == "wait":
            assert t[2:] == ["gpio", "22"]
            advance = self.sampled[0] == int(t[1])
        else:
            raise AssertionError(instruction)
        if advance:
            self.pc += 1
        self.delay = int(delay[1]) if delay and advance else 0

def exercise(code, size, divider, master_poll, slave_poll, seed):
    rng = random.Random(seed)
    a, b = (bytes(rng.randrange(256) for _ in range(size)) for _ in range(2))
    master = Machine(code["cm_spi_slot"], a)
    slave = Machine(code["cm_peer_slot_slave"], b)
    ready = started = released = acknowledged = False
    phase, ack_until, rises, previous = "waiting", 0, 0, 0
    for cycle in range(size*8*divider*8+10000):
        clock = master.clock
        master.sample(clock, slave.data)
        slave.sample(clock, master.data)
        slave.step()
        if not ready and not released and slave.pc == 4:
            ready = True
        if not started and ready and cycle % master_poll == 0:
            started, phase = True, "dma"
        if started and phase == "dma" and cycle % divider == 0:
            master.step()
        if cycle % slave_poll == 0 and 0 in slave.irqs and not released:
            assert len(slave.rx) == size
            ready, released = False, True
        if cycle % master_poll == 0:
            if phase == "dma" and 0 in master.irqs:
                assert len(master.rx) == size
                phase = "release"
            elif phase == "release" and not ready:
                phase, master.clock, ack_until = "ack", 1, cycle+10
        if phase == "ack" and cycle >= ack_until:
            master.clock, phase = 0, "done"
        if not previous and master.clock:
            rises += 1
        previous = master.clock
        if 4 in slave.irqs:
            acknowledged = True
            break
    assert acknowledged
    assert master.rx == b and slave.rx == a
    assert rises == size*8+1
    assert not master.tx and not slave.tx
    return cycle

def main():
    code = programs(Path(__file__).resolve().parents[1]/"pico/cm_spi_slot.pio")
    assert len(code["cm_spi_slot"][0]) == 8
    assert len(code["cm_peer_slot_slave"][0]) == 13
    cases = [(64,8,7,11),(64,16,31,7),(64,30,997,11),(64,30,7,997),(1024,30,31,47)]
    cycles = sum(exercise(code,*case,seed=i+91) for i,case in enumerate(cases))
    print(f"PIO source model PASS: {len(cases)} cases, {cycles} synthetic cycles; exact bytes/count/ACK; no physical timing claim")
if __name__ == "__main__":
    main()
