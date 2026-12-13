"""Check the complete ESP32 boot stream reported by ident on either target."""
import re

RESIDENT = ('kernel platform init ioman scf scesp32 term w nuldrv null '
            'rbf rbesp32 f0 pipeman pipe sysgo').split()


def check_boot_inventory(report):
    assert re.findall(r'Header for: +([a-z0-9]+)', report) == RESIDENT, report
    assert report.count('Good CRC') == report.count('Good parity') == len(RESIDENT), report
