from pathlib import Path
import sys

root = Path(__file__).absolute().parents[1]
sys.path.insert(0, str(root/'Tools'))
import isolated as iso

base = root/'Launcher'/'out'/'Preview'
with iso.verified_desktop(base) as (station, name, _):
    iso.launch(station, name, [str(base/'Preview.exe')], base, 15)
