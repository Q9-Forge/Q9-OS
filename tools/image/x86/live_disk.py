"""Pack a selected desktop tree into the BIOS USB RAM disk."""
from pathlib import Path
from pack_usb import pack
from common.rbf_image import RbfImage
from common.extract_rbf_file import Rbf


def live_disk(work, files):
    disk = RbfImage(4096, 'Q9LIVE')
    dirs = {Path('.'): disk.root_fd}
    for name, data in sorted(files.items()):
        path = Path(name)
        for parent in reversed(path.parents):
            if parent not in dirs:
                dirs[parent] = disk.mkdir(dirs[parent.parent], parent.name)
        disk.add_file(dirs[path.parent], path.name, data)
    disk.save(str(work/'disk.img'))
    print(len(files), 'files, next free sector', disk.next_lsn, 'of 4096')
    check = Rbf(work/'disk.img')
    for name, data in files.items():
        if check.read_path('/dd/'+name) != data:
            raise ValueError('RBF readback failed for '+name)
    pack(work)
