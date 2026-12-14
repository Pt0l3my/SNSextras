"""The version is written in three places; this fails when they disagree.

CMakeLists.txt (the DLL), the SkyrimNet plugin manifest, and the plugin's Settings page (settings/SNSextras.yaml,
whose description names the version shown on SkyrimNet's Settings page)."""
import json
import pathlib
import re
import sys

root = pathlib.Path(__file__).resolve().parent.parent
layer = root / 'dist/SKSE/Plugins/SkyrimNet/external/community.snsextras'
cmake = re.search(r'project\(SNSextras VERSION ([0-9.]+)', (root / 'CMakeLists.txt').read_text()).group(1)
manifest = json.loads((layer / 'manifest.json').read_text())['version']
yaml_text = (layer / 'settings/SNSextras.yaml').read_text()
yaml_version = re.search(r'^  version: "([0-9.]+)"', yaml_text, re.M).group(1)
described = re.search(r'description: "SNSextras ([0-9.]+)\.', yaml_text).group(1)
found = {'CMakeLists.txt': cmake, 'manifest.json': manifest, 'SNSextras.yaml version': yaml_version,
         'SNSextras.yaml description': described}
if len(set(found.values())) != 1:
    for k, v in found.items():
        print(f'{k}: {v}')
    sys.exit('version mismatch')
print(f'version {cmake} everywhere')
