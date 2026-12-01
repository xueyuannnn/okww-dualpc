"""Small PE fixtures verify the static audit's intentionally limited checks."""
from pathlib import Path
import struct
import tempfile
import unittest

from tools_release.audit_win7_binaries import audit


def fixture(api='GetTickCount64', machine=0x8664, subsystem=(6, 0)):
    data = bytearray(0x600)
    struct.pack_into('<I', data, 0x3c, 0x80)
    data[0x80:0x84] = b'PE\0\0'
    struct.pack_into('<HH', data, 0x84, machine, 1)
    struct.pack_into('<H', data, 0x94, 240)
    opt = 0x98
    struct.pack_into('<H', data, opt, 0x20b)
    struct.pack_into('<HH', data, opt + 48, *subsystem)
    struct.pack_into('<I', data, opt + 60, 0x200)
    struct.pack_into('<I', data, opt + 108, 16)
    struct.pack_into('<II', data, opt + 120, 0x1000, 40)
    struct.pack_into('<IIII', data, opt + 240 + 8, 0x400, 0x1000, 0x400, 0x200)
    struct.pack_into('<IIIII', data, 0x200, 0x1040, 0, 0, 0x1080, 0x1040)
    struct.pack_into('<QQ', data, 0x240, 0x10a0, 0)
    dll = b'KERNEL32.dll\0'
    data[0x280:0x280+len(dll)] = dll
    name = api.encode('ascii') + b'\0'
    data[0x2a2:0x2a2+len(name)] = name
    return data


class BinaryAuditTests(unittest.TestCase):
    def report(self, **kwargs):
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder)/'test.exe').write_bytes(fixture(**kwargs))
            return audit(Path(folder))

    def test_clean_static_report_does_not_claim_runtime_acceptance(self):
        report = self.report()
        self.assertEqual(report['files_scanned'], 1)
        self.assertEqual(report['failures'], [])
        self.assertFalse(report['runtime_tested_on_win7'])

    def test_new_static_import_is_reported(self):
        report = self.report(api='CreateDXGIFactory2')
        self.assertEqual(report['failures'][0]['blocked_imports'][0]['api'], 'CreateDXGIFactory2')

    def test_wrong_architecture_and_new_subsystem_are_rejected(self):
        self.assertTrue(self.report(machine=0x14c)['failures'])
        self.assertTrue(self.report(subsystem=(10, 0))['failures'])


if __name__ == '__main__':
    unittest.main()
