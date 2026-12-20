"""Generate both download and offline instructions from the actual artifacts."""
from html import escape

guides = {
    'pi400': ('Raspberry Pi 400', 'Connect HDMI before turning on the Pi.'),
    'pizero': ('Raspberry Pi Zero / Zero W', 'Use the original Zero or Zero W. Connect mini HDMI and a USB keyboard through a micro-USB OTG adapter or hub. Power through PWR IN.'),
    'x86': ('32-bit PC', 'Select legacy USB in the one-time boot menu. The system runs in RAM. Changes there disappear at reboot.'),
    'x86-64': ('64-bit PC', 'Select legacy USB in the one-time boot menu (F12 on a Dell). Use a USB keyboard and a VBE-compatible display. This is a standalone preview with a smaller resident command set. Try mdir and mfree.'),
    'esp32': ('Classic ESP32 • Xtensa LX6', 'Use a spare original ESP32 with 4 MiB flash. Back up the board first. Flash the full .bin at offset 0 with esptool. Reset and open a serial terminal at 115200 baud.'),
    'arm64-virt': ('ARM64 in QEMU', 'Use qemu-system-aarch64.'),
    'riscv64': ('RISC-V 64 in QEMU', 'Use qemu-system-riscv64.'),
}


def steps(target, kind):
    item = guides[target][1]
    if kind in ('sd', 'usb', 'live64'):
        medium = 'microSD card' if kind == 'sd' else 'USB stick'
        return [f'Extract the .img.gz file. Write the .img as a disk image to a spare {medium}. This erases the entire destination. Confirm model and capacity before writing.',
                'Verify the write, eject the media and insert it into the powered-off device.',
                item, 'The preview has no Wi-Fi profile or SSH credentials.' if kind == 'sd' else
                'Requires legacy BIOS boot. No SSD installation is needed. Leave internal disks alone. Remove the stick after shutdown to return to your usual boot.']
    if kind == 'qemu':
        return [item+' Install QEMU and the DriveWire server first. Extract the archive in an empty directory.',
                'The launcher binds DriveWire to the local machine. Keep private files out of the shared directory.',
                'Run sh Q9/run.sh from the extracted directory. If drivewire-server is outside PATH, set Q9_SERVER to its full path.',
                'Press Ctrl-A then X to quit.']
    return [item]


def generate(dest, reports, spec):
    title = 'Try Q9 • '+reports[0]['version']+' • '+reports[0]['profile']
    intro = 'Local preview for testing. Redistribution review is pending. Choose your hardware and verify the download against its SHA-256 before writing.'
    md = ['# '+title, intro]
    html = ['''<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<style>body{font:17px/1.55 system-ui;margin:auto;max-width:50rem;padding:1rem;color:#142b34;background:#f3f7f7}section{background:white;border:1px solid #ccdada;border-radius:12px;padding:1rem 1.4rem;margin:1rem 0}h2{margin-top:0}a{color:#00655b;font-weight:650}code{overflow-wrap:anywhere}li{margin:.5rem 0}</style>''',
            '<title>'+escape(title)+'</title><h1>'+escape(title)+'</h1><p>'+intro+'</p>']
    for report in reports:
        target, name = report['target'], report['artifact']
        label = guides[target][0]
        instructions = steps(target, spec['targets'][target]['kind'])
        output = 'guest' if name.endswith('.tar.gz') else ('q9.bin' if name.endswith('.bin') else 'q9.img')
        instructions.insert(0, f'From this folder, run python3 install.py {target} --output {output} to verify and extract the download. Use Python 3.12 or newer. Skip manual extraction if you use this command.')
        if name.endswith('.tar.gz'):
            instructions.append('After using install.py, launch with sh guest/Q9/run.sh.')
        if name.endswith('.img.gz'):
            instructions.insert(1, f'Alternatively, on macOS, python3 install.py {target} --disk /dev/diskN can write a removable disk directly. Replace N with the correct disk number. Check the model and capacity before confirming erasure. This replaces the manual image write and eject steps.')
        instructions.append('At q9$ type setup to see your options. Try mdir to list modules and mfree to check memory.')
        files = report.get('files', {})
        if 'SCRIPTS/games' in files:
            instructions.append('Type games for the catalog, allgames to open the adventures in separate windows, and gamestack to overlap them. Try agi bayou or zmachine beacon to play one game.')
        if 'SYS/WIFI/brcmfmac43456-sdio.bin' in files:
            instructions.append('For optional Wi-Fi, run wifijoin save and enter your network details at the hidden prompts. This stores the derived key on the card. After a restart run wifijoin to reuse it, then ping to test the gateway.')
        if target == 'x86-64':
            instructions.append('This standalone shell keeps preferences only for the session.')
        digest = report['sha256']
        md += ['## '+label, '['+name+']('+name+')', 'SHA-256 `'+digest+'`',
               '\n'.join(f'{i}. {s}' for i,s in enumerate(instructions,1))]
        html += [f'<section><h2>{escape(label)}</h2><a download href="{escape(name)}">Download {escape(name)}</a>',
                 f'<p>SHA-256 <code>{digest}</code></p><ol>',
                 *['<li>'+escape(s)+'</li>' for s in instructions], '</ol></section>']
    (dest/'index.html').write_text('\n'.join(html)+'\n</html>\n')
    (dest/'INSTALL.md').write_text('\n\n'.join(md)+'\n')
