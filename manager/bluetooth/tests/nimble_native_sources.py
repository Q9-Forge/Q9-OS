"""Source selection for the pinned upstream NimBLE host runtime test."""
from pathlib import Path

FLAGS = [
    '-DMYNEWT_VAL_BLE_HS_AUTO_START=0',
    '-DMYNEWT_VAL_BLE_STORE_CONFIG_PERSIST=0',
    '-DMYNEWT_VAL_BLE_SM_SC=1',
]

UPSTREAM_DIRS = (
    'porting/nimble/src', 'nimble/host/src', 'nimble/host/util/src',
    'nimble/host/store/config/src', 'nimble/transport/src', 'ext/tinycrypt/src',
)

# The simulated controller has no OS timer, separate RX task, monitor, or
# local console service. Q9 provides the OS primitives itself.
OMIT = {'hal_timer.c', 'os_cputime.c', 'os_cputime_pwr2.c', 'monitor.c',
        'rx_task.c', 'ble_gatts_lcl.c'}

HEADERS = (
    'porting/npl/dummy/include', 'porting/nimble/include', 'nimble/include',
    'nimble/host/include', 'nimble/transport/include', 'nimble/host/util/include',
    'nimble/host/store/config/include', 'ext/tinycrypt/include',
)

TESTS = Path(__file__).resolve().parent
BLUETOOTH = TESTS.parent
ROOT = TESTS.parents[2]


def sources(nimble):
    upstream = [path for directory in UPSTREAM_DIRS
                for path in sorted((nimble / directory).glob('*.c')) if path.name not in OMIT]
    common = ['native_runtime.c', 'nimble_host.c', 'nimble_device.c', 'device.c', 'nimble_worker.c',
              'nimble_usb_worker.c', 'nimble_hci.c', 'nimble_bonds.c', 'nimble_subscribe.c',
              'nimble_hid.c', 'npl/runtime.c', 'bonds.c', 'hog_input.c', 'service.c']
    return [*upstream, *(BLUETOOTH / file for file in common),
            TESTS / 'nimble_native_runtime_test.c', ROOT / 'driver/input/hid.c',
            ROOT / 'driver/bluetooth/usb_hci.c']


def includes(nimble):
    return ['-I' + str(ROOT / 'include'), '-I' + str(BLUETOOTH / 'npl/include'),
            *(arg for dirname in HEADERS for arg in ('-isystem', nimble / dirname))]
