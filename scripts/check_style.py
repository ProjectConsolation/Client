"""Checks the rules of CLAUDE.md that a compiler does not: python scripts/check_style.py

1. No anonymous namespaces.
2. No "using namespace" in a header.
3. Code in src/<module> and src/database/zone is in namespace qos (or one inside it).
4. No type with the same name in two .cpp files of namespace qos: the linker would mix them up without a word.
5. No folders "qos" or "engine": src is the source of QoS, and code goes in its module.
"""
import collections
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent / 'src'
# The base from SUSH1: the script engine, dvars, commands, files, memory. It has no namespace.
BASE = ('script/', 'universal/', 'stringed/', 'qcommon/cmd', 'qcommon/com_fileaccess', 'qcommon/com_playerprofile',
        'qcommon/common', 'qcommon/dvar_cmds', 'qcommon/files', 'qcommon/mem_track', 'qcommon/qcommon.h', 'qcommon/threads',
        'qcommon/buildnumber', 'client/con_channels', 'win32/win_main', 'win32/win_local', 'win32/win_configure',
        'win32/win_shared', 'win32/snd_', 'ui/gfx/gfx_render_d3d_shaders')
COMMENT = re.compile(r'/\*.*?\*/|//[^\n]*', re.S)
TYPE = re.compile(r'^(?:struct|class|union|enum(?: class)?)\s+(\w+)\b(?!::)[^;{()]*\{', re.M)

problems = []
types = collections.defaultdict(set)
for path in sorted(ROOT.rglob('*')):
    if path.suffix not in ('.cpp', '.h', '.hpp'):
        continue
    name = path.relative_to(ROOT).as_posix()
    text = COMMENT.sub('', path.read_text(encoding='utf-8', errors='replace'))
    is_check = path.stem.endswith('_check')
    if re.search(r'\bnamespace\s*\{', text):
        problems.append(f'{name}: anonymous namespace')
    if path.suffix != '.cpp' and re.search(r'^\s*using namespace\b', text, re.M):
        problems.append(f'{name}: using namespace in a header')
    is_ours = not name.startswith(BASE)
    if is_ours and re.search(r'^\w', text, re.M) and not re.search(r'^\s*namespace (qos|gfx)\b', text, re.M):
        problems.append(f'{name}: not in namespace qos')
    if re.search(r'^namespace qos\b', text, re.M) and not is_check:
        for match in TYPE.finditer(text):
            types[match[1]].add(name)
    if name.startswith('engine/') or '/qos/' in name:
        problems.append(f'{name}: belongs in its module')
for type_name, files in sorted(types.items()):
    if len(files) > 1:
        problems.append(f'{type_name}: defined in {", ".join(sorted(files))}')

print('\n'.join(problems) or 'style: no problems')
sys.exit(1 if problems else 0)
