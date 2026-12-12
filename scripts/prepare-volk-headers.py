"""Generate platform-neutral public VOLK 3.1.2 headers (requires Mako)."""
import argparse
import pathlib
import shutil
import subprocess
import sys

p = argparse.ArgumentParser()
p.add_argument('source', type=pathlib.Path)
p.add_argument('include', type=pathlib.Path)
a = p.parse_args()
out = a.include / 'volk'
out.mkdir(parents=True, exist_ok=True)
for header in (a.source / 'include/volk').glob('*.h'):
    shutil.copy2(header, out / header.name)
for name in ('volk', 'volk_typedefs', 'volk_config_fixed'):
    subprocess.run([sys.executable, str(a.source / 'gen/volk_tmpl_utils.py'),
                    '--input', str(a.source / f'tmpl/{name}.tmpl.h'),
                    '--output', str(out / f'{name}.h')], check=True)
text = (a.source / 'include/volk/volk_version.h.in').read_text()
for key, value in {'VERSION_INFO_MAJOR_VERSION': 3, 'VERSION_INFO_MINOR_VERSION': 1,
                   'VERSION_INFO_MAINT_VERSION': 2, 'VOLK_VERSION_DECIMAL': 30102}.items():
    text = text.replace(f'@{key}@', str(value))
(out / 'volk_version.h').write_text(text)
