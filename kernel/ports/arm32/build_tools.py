"""Cross-build the shared Q9-Tools parameter-block catalog for ARM1176."""
import os, sys
from pathlib import Path
from program_builder import ProgramBuilder
from q9build.bom import expand
from q9build.module_format import ARM32_MODULE_SYNC

root = Path(__file__).resolve().parents[3]
out = Path(sys.argv[1])
tools = Path(sys.argv[2]).resolve()
common = tools/'ports/common'
sys.path.insert(0,str(common))
from q9_commands import commands, data_size, warnings, programs
catalog = commands(native=False)
apps = {k:v for k,v in programs('graphical','shared').items() if k in expand('pizero', 'zero_graphics')}
catalog.update({k:dict(source=v) for k,v in apps.items()})
builder = ProgramBuilder(out, tools)
for name in sys.argv[3:] or catalog:
    item = catalog[name]
    builder.build(name, [tools/item['source']], warnings(item,'gcc'), name in apps, data_size(item))

if not sys.argv[3:]:
    sys.path.insert(0,str(root/'tools/image/common'))
    from distribution import desktop, manifest, stage
    from procedures import startup, module_loads
    from q9build.module_format import check_command
    modules = expand('pizero','modules')
    names = expand('pizero', 'commands', tools=catalog)
    for name in names:
        check_command('ARM32',name,(out/(name+'.mod')).read_bytes(),ARM32_MODULE_SYNC)
    files = desktop(names)
    files['startup'] = startup(font=False,serial=False,
                               before=module_loads('MODULES/'+n for n in expand('pizero','deferred')))
    staged = manifest(files.items(),(('CMDS/'+n,out/(n+'.mod')) for n in names),
                      (('MODULES/'+n,out/(n+'.mod')) for n in modules),
                      boot=[('q9boot',out/'q9boot'),('q9zero.img',out/'kernel.img')])
    if subdir := os.environ.get('Q9_DD_SUBDIR'):
        staged = {name if name == 'q9zero.img' else f'{subdir}/{name}': source
                  for name, source in staged.items()}
    stage(out/'rootfs/DD',staged)
    print(f'ARM32 distribution: {len(names)} commands, {len(staged)} files')
