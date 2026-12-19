"""Exercise live path reports through a target's serial shell."""
import re


def check_paths(prompt, terminal, root):
    listing = prompt('paths')
    match = re.search(r'^\s*(\d+) +'+re.escape(terminal)+r' +rw +(\d+)', listing, re.M)
    assert match and int(match[2]) >= 3, listing
    system = int(match[1])
    assert f'{system:04x}  {terminal}' in prompt('paths -h')
    report = prompt(f'pd {system}')
    assert 'Device '+terminal in report and 'SCF  Echo ' in report, report
    assert re.search(r'q9sh +0 1 2', report), report
    assert 'EOR $0D' in report, report
    directories = prompt('pd -a')
    assert 'Data: '+root in directories and 'Execution: '+root+'/CMDS' in directories, directories
    named = prompt('paths /dd/CMDS/pd')
    assert 'device='+root+' pos=0' in named and re.search(r'size=[1-9]', named), named
    assert 'Error #000:201' in prompt('pd 64', False)
    prompt('tmode noecho')
    try:
        quiet = prompt(f'pd {system}')
        assert 'SCF  Echo 0 ' in quiet, quiet
    finally:
        prompt('tmode echo')
    assert re.search(r'SCF  Echo [1-9]', prompt(f'pd {system}'))
