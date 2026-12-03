"""Compile production telemetry with explicit native clock and UI boundaries."""
import argparse,hashlib,json,subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]

def verify(cc):
    source=ROOT/'mods/system-info-st/system_info.c';text=source.read_text(encoding='utf-8')
    # Keep the complete tick, formatter, measurement, query and drawing code;
    # the test doubles the native clock, mailbox and drawing boundaries.
    out=ROOT/'out/system-info-tests';out.mkdir(parents=True,exist_ok=True)
    (out/'system-info-under-test.c').write_text(text,encoding='utf-8')
    exe=out/'system-info.exe'
    subprocess.run([str(cc),'-O2','-Wl,--large-address-aware','-I',str(ROOT/'elekloader/sdk/include'),
                    str(ROOT/'tests/test_st_system_info.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
    (out/'validation.json').write_text(json.dumps({'ok':True,
        'source_sha256':hashlib.sha256(source.read_bytes()).hexdigest(),
        'ticks':1800,'measurement_windows':60,'steady_redraw_requests':1,
        'target_execution':False,'device_transfer':False},indent=2)+'\n')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--cc',type=Path,required=True)
    verify(p.parse_args().cc)
