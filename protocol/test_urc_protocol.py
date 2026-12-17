"""Tests for the protocol definition: python3 -m unittest discover -s protocol

- every message has an example, and the examples are valid;
- the checker catches packets that are wrong;
- docs/protocol.md is up to date with the schema;
- every type the URC (C++) and the web URC (JS) send or handle is in the schema;
- every packet the simulator (tools/robot_sim.py) sends matches it;
- Roz's copy, if the Roz repo is checked out beside this one, is identical.
"""

import filecmp
import os
import re
import sys
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, 'tools'))

import urc_protocol as up  # noqa: E402

ROZ_COPY = os.path.join(ROOT, '..', 'Roz', 'python', 'roz')


def sources(*exts):
    for top in ('main', 'components', 'web'):
        for d, _, files in os.walk(os.path.join(ROOT, top)):
            for f in files:
                if f.endswith(exts):
                    with open(os.path.join(d, f), errors='replace') as fh:
                        yield os.path.relpath(os.path.join(d, f), ROOT), fh.read()


class TestSchema(unittest.TestCase):

    def test_examples(self):
        for name in up.messages():
            d = up.definition(name)
            self.assertTrue(d.get('examples'), name + ' has no example')
            for ex in d['examples']:
                self.assertEqual(up.check(ex, d['x-direction']), [], name)

    def test_wrong_packets_are_caught(self):
        self.assertTrue(up.check({'type': 'TORQUE', 'on': 1}))                  # not a boolean
        self.assertTrue(up.check({'type': 'TORQUE'}))                           # no on
        self.assertTrue(up.check({'type': 'sensors', 'rng': [1, 2, 3]}))        # 3 ranges, not 5
        self.assertTrue(up.check({'type': 'WHAT'}))                             # unknown type
        self.assertTrue(up.check({'heading': 1, 'speed': 3}))                   # unknown telemetry key
        self.assertTrue(up.check({'type': 'HELLO'}, 'to_urc'))                  # the wrong way
        self.assertEqual(up.check({'type': 'HELLO', 'urc': '28:84:85:87:ba:74'}, 'to_robot'), [])

    def test_docs_are_current(self):
        with open(os.path.join(ROOT, 'docs', 'protocol.md')) as f:
            self.assertEqual(f.read(), up.docs(),
                             'docs/protocol.md is stale: python3 protocol/urc_protocol.py docs docs/protocol.md')

    def test_log_parsing(self):
        lines = ['I (1) link: -> ROZ {"type":"HELLO"} (16 bytes)', '-> {"type":"busy"}',
                 '<- {"type":"SENSORS-STOP","urc":"web-a"}', 'rx ROZ {"type":"control","you":true}', 'nothing']
        self.assertEqual([(n, d) for n, d, _ in up.packets_in(lines)],
                         [(1, 'to_robot'), (2, 'to_urc'), (3, 'to_robot'), (4, 'to_urc')])


class TestURCSources(unittest.TestCase):
    """The C++ and JS can't be checked at run time, but what they name can."""

    def test_sent_types_are_in_the_schema(self):
        to_robot = set(up.messages('to_robot'))
        pattern = re.compile(r'''send_?[tT]ype\(\s*["']([A-Z_-]+)["']|\\"type\\":\\"([A-Z_-]+)\\"''')
        found = set()
        for path, text in sources('.cpp', '.h', '.js'):
            for m in pattern.finditer(text):
                kind = m.group(1) or m.group(2)
                found.add(kind)
                self.assertIn(kind, to_robot, '{} sends {}'.format(path, kind))
        self.assertIn('HELLO', found)
        self.assertIn('MISSION-STARTED', found)

    def test_handled_types_are_in_the_schema(self):
        to_urc = set(up.messages('to_urc'))
        pattern = re.compile(r'''(?:valuestring,\s*|kind\s*==\s*|p\.type\s*===\s*)["']([a-z][a-z_-]*)["']''')
        found = set()
        for path, text in sources('.cpp', '.h', '.js'):
            for m in pattern.finditer(text):
                if m.group(1) == 'string':      # typeof p.type === 'string'
                    continue
                found.add(m.group(1))
                self.assertIn(m.group(1), to_urc, '{} handles {}'.format(path, m.group(1)))
        self.assertTrue({'control', 'sensors', 'servos'} <= found)


class TestSimulator(unittest.TestCase):

    def test_simulator_packets_match(self):
        import contextlib
        import io
        import robot_sim
        for name in sorted(robot_sim.ROBOTS):
            r = robot_sim.Roz(name) if name == 'roz' else robot_sim.Robot(name)
            out = []
            with contextlib.redirect_stdout(io.StringIO()):
                for kind in up.messages('to_robot'):
                    for ex in up.definition(kind)['examples']:
                        r.handle(dict(ex, urc='web-test'), out.append)
                r.running, r.paused = True, False
                now = time.monotonic()
                for i in range(30):
                    r.step(0.1)
                    out.append(r.telemetry())
                    out += r.mission_packets(now + i)
                if name == 'roz':
                    r.running, r.sensors = False, True
                    for i in range(40):          # 50 ms apart, like the simulator's loop
                        out += r.side_packets(now + 100 + i * 0.05)
            kinds = set()
            for p in out:
                p = getattr(r, 'address', lambda o: o)(p)
                kinds.add(up.message_name(p))
                self.assertEqual(up.check(p, 'to_urc'), [], '{}: {}'.format(name, p))
            self.assertIn('telemetry', kinds)
            if name == 'roz':
                self.assertTrue({'sensors', 'servos', 'shutdown', 'control'} <= kinds, kinds)


@unittest.skipUnless(os.path.isdir(ROZ_COPY), 'the Roz repo is not checked out beside this one')
class TestRozCopy(unittest.TestCase):

    def test_roz_has_the_same_files(self):
        for f in ('urc_protocol.py', 'urc_protocol.schema.json'):
            self.assertTrue(filecmp.cmp(os.path.join(HERE, f), os.path.join(ROZ_COPY, f), shallow=False),
                            '{} differs from Roz\'s copy: copy protocol/{} to Roz/python/roz/'.format(f, f))


if __name__ == '__main__':
    unittest.main()
