import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class FramePacing(unittest.TestCase):
    def test_qos_swap_wait(self):
        # QoS PC 1.1, 103B3825 through the first instruction after Sleep.
        base = 0x103B3825
        stock = bytes.fromhex('85c074146818b04d11ff1554604710803df161a711007508'
                              '6a10ff15406247108b0d3c71e210')
        source = (ROOT / 'src/component/engine/patches/patches.cpp').read_text()
        edits = re.findall(r'hook::set<std::uint8_t>\(game::game_offset\((0x103B38\w\w)\), (\d+)\)', source)
        self.assertEqual(len(edits), 1)
        address, value = edits[0]
        patched = bytearray(stock)
        patched[int(address, 16) - base] = int(value)
        self.assertEqual(patched, stock.replace(b'\x6a\x10', b'\x6a\x00'))
        # Failed TryEnter jumps to the yield. Successful lock + ready DB skips it.
        self.assertEqual(base + 4 + patched[3], 0x103B383D)
        self.assertEqual(base + 24 + patched[23], 0x103B3845)
