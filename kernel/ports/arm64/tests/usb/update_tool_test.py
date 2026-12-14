#!/usr/bin/env python3
import importlib.util
from pathlib import Path
import unittest
from unittest.mock import patch
p = Path(__file__).resolve().parents[2] / 'pi400/native/update_tool.py'
spec = importlib.util.spec_from_file_location('update_tool', p)
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)

class Receiver:
    def __init__(self, fail=None):
        self.writes = []
        self.fail = fail
        self.responses = []
    def expect(self, expected, timeout=15):
        self.responses.append(expected)
        if expected == self.fail:
            raise ValueError('receiver rejected transfer')
    def write(self, data):
        self.writes.append(bytes(data))

class UpdateTests(unittest.TestCase):
    def setUp(self):
        self.image = b'\xdf\x4f\x03\xd5' + bytes(range(256))*33
        self.packet = tool.package(self.image)
    def test_roundtrip_and_commit(self):
        r = Receiver()
        tool.transfer(r, self.packet)
        self.assertEqual(b''.join(r.writes[:-1]), self.packet)
        self.assertEqual(r.writes[-1], b'BOOT\n')
        self.assertEqual(r.responses.count(b'Q9UPDATE NEXT'), 3)
    def test_rejection_never_commits(self):
        for step in (b'Q9UPDATE READY 1', b'Q9UPDATE SEND', b'Q9UPDATE NEXT', b'Q9UPDATE VERIFIED'):
            r = Receiver(step)
            with self.assertRaises(ValueError): tool.transfer(r, self.packet)
            self.assertNotIn(b'BOOT\n', r.writes)
    def test_bad_packet_never_opens_transfer(self):
        for packet in (self.packet[:-1], self.packet+b'x', self.packet[:12]+b'xxxx'+self.packet[16:], self.packet[:-1]+b'x'):
            r = Receiver()
            with self.assertRaises(ValueError): tool.transfer(r, packet)
            self.assertFalse(r.writes)
    def test_discovery_uses_identity_not_display_name(self):
        text='+-o Some Mac Name@08310000  <class IOUSBHostDevice, id 1>\n  | {\n  | "idVendor" = 51966\n  | "idProduct" = 16393\n  | }\n  +-o CDC child <class IOSerialBSDClient, id 3>\n      "IOCalloutDevice" = "/dev/cu.usbmodemQ9"\n+-o GPS@03140000 <class IOUSBHostDevice, id 2>\n  | "idVendor" = 5446\n  | "idProduct" = 423\n  +-o Serial <class IOSerialBSDClient, id 4>\n      "IOCalloutDevice" = "/dev/cu.usbmodem31401"\n'
        with patch.object(tool.sys,'platform','darwin'), patch.object(tool.subprocess,'check_output',return_value=text):
            self.assertEqual(tool.usb_port(),'/dev/cu.usbmodemQ9')
        with patch.object(tool.sys,'platform','darwin'), patch.object(tool.subprocess,'check_output',return_value=text.replace('51966','5446')):
            with self.assertRaises(ValueError): tool.usb_port()
    def test_nested_usb_hub(self):
        tree = '\n'.join([
            '+-o Hub <class IOUSBHostDevice, id 1>',
            '  | "idVendor" = 1452', '  | "idProduct" = 32777',
            '  +-o Q9 <class IOUSBHostDevice, id 2>',
            '    | "idVendor" = 51966', '    | "idProduct" = 16393',
            '    +-o CDC <class IOSerialBSDClient, id 3>',
            '        "IOCalloutDevice" = "/dev/cu.usbmodemQ9PI4001"',
            '  +-o GPS <class IOUSBHostDevice, id 4>',
            '    | "idVendor" = 5446', '    | "idProduct" = 423',
            '    +-o CDC <class IOSerialBSDClient, id 5>',
            '        "IOCalloutDevice" = "/dev/cu.usbmodem31401"'])
        self.assertEqual(tool.ports_from_ioreg(tree), {'/dev/cu.usbmodemQ9PI4001'})

    def test_zero_and_pi400_together(self):
        tree = ''.join(f'+-o Pi <class IOUSBHostDevice, id 1>\n'
                       f'  "idVendor" = 51966\n  "idProduct" = 16393\n'
                       f'  "USB Serial Number" = "{serial}"\n'
                       f'  +-o CDC <class IOSerialBSDClient, id 2>\n'
                       f'    "IOCalloutDevice" = "/dev/cu.usbmodem{serial}1"\n'
                       for serial in ('Q9ZERO', 'Q9PI400'))
        self.assertEqual(tool.ports_from_ioreg(tree, 0), {'/dev/cu.usbmodemQ9ZERO1'})
        self.assertEqual(tool.ports_from_ioreg(tree), {'/dev/cu.usbmodemQ9PI4001'})
        with self.assertRaises(ValueError):
            tool.package(self.image, 0)

    def test_bounds(self):
        for image in (b'', b'\xdf\x4f\x03\xd5'+bytes(59), b'\xdf\x4f\x03\xd5'+bytes(tool.LIMIT)):
            with self.assertRaises(ValueError): tool.package(image)
        self.assertEqual(len(tool.validate(tool.package(b'\xdf\x4f\x03\xd5'+bytes(tool.LIMIT-4)))), tool.LIMIT)

if __name__ == '__main__': unittest.main()
