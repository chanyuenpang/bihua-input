"""Exercise a real backend settings commit while preserving its existing Rime session."""
from pathlib import Path
import argparse
import ctypes as c
import importlib.util
import json
import os
import shutil
import subprocess
import sys
import uuid
import hashlib

ROOT=Path(__file__).resolve().parent.parent

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime',type=Path,required=True)
    parser.add_argument('--server',type=Path,required=True)
    parser.add_argument('--interrupted-publications',type=int,choices=range(6))
    args=parser.parse_args();runtime=args.runtime.resolve()
    user=ROOT/'.verification'/('hot-settings-'+uuid.uuid4().hex)
    shutil.copytree(runtime/'profile',user)
    for path in (ROOT/'rime/lua').glob('*.lua'):shutil.copy2(path,user/'lua'/path.name)
    (user/'.bihua-runtime-probe').write_bytes(b'Bihua isolated runtime settings probe\n')
    spec=importlib.util.spec_from_file_location('abi',ROOT/'packaging/rime_abi.py')
    abi=importlib.util.module_from_spec(spec);spec.loader.exec_module(abi)
    dll=c.CDLL(str(runtime/'rime.dll'))
    def bind(name,result,*types):
        fn=getattr(dll,name);fn.restype=result;fn.argtypes=list(types);return fn
    traits=abi.initialized(abi.Traits);traits.shared_data_dir=str(runtime/'data').encode()
    traits.user_data_dir=str(user).encode();traits.app_name=b'rime.hot_settings_prepare'
    traits.min_log_level=2;traits.log_dir=str(user).encode()
    bind('RimeSetup',None,c.POINTER(abi.Traits))(c.byref(traits))
    bind('RimeInitialize',None,c.POINTER(abi.Traits))(c.byref(traits))
    bind('RimeStartMaintenance',c.c_int,c.c_int)(1)
    bind('RimeJoinMaintenanceThread',None)()
    bind('RimeFinalize',None)()
    spec=importlib.util.spec_from_file_location('panel',ROOT/'scripts/Settings-Panel.py')
    panel=importlib.util.module_from_spec(spec);spec.loader.exec_module(panel)
    service=panel.Settings(user,lambda:None)
    proposed=service.state()['settings'];proposed['letter_style']='custom'
    proposed['letter_keys']=dict(proposed['letter_keys'],h='q')
    proposed['font_size']=proposed['font_size']+1
    proposed['prediction_pages']=4
    proposed['mouse_input']=not proposed['mouse_input']
    preview=service.preview(proposed)
    _,_,changed,_,_,_=service.previews[preview['preview_id']]
    stage=user/'.bihua-settings-stage'/uuid.uuid4().hex;stage.mkdir(parents=True)
    for name,text in zip(['bihua_mvp.custom.yaml','weasel.custom.yaml'],changed):
        (stage/name).write_bytes(text.encode('utf-8'))
    shutil.copy2(user/'bihua_mvp.schema.yaml',stage/'bihua_mvp.schema.yaml')
    shutil.copy2(runtime/'data/weasel.yaml',stage/'weasel.yaml')
    subprocess.run([sys.executable,'-B',str(ROOT/'packaging/compile_settings.py'),str(runtime),str(stage)],check=True,timeout=30)
    if args.interrupted_publications is not None:
        names=['bihua_mvp.custom.yaml','weasel.custom.yaml','build/bihua_mvp.schema.yaml','build/weasel.yaml','.bihua-settings.json']
        source_hash=hashlib.sha256(b'\0'.join((stage/n).read_bytes() for n in names[:2])).hexdigest()
        compiled_hash=hashlib.sha256(b'\0'.join((stage/n).read_bytes() for n in names[2:4])).hexdigest()
        candidate=[(stage/n).read_bytes() for n in names[:4]]+[json.dumps({'revision':1,'source_hash':source_hash,'compiled_hash':compiled_hash}).encode()]
        backup=user/'bihua-settings-backups'/uuid.uuid4().hex;backup.mkdir(parents=True)
        old=[]
        for i,name in enumerate(names):
            data=(user/name).read_bytes() if (user/name).exists() else None
            old.append(hashlib.sha256(data).hexdigest() if data is not None else '')
            if data is not None:(backup/str(i)).write_bytes(data)
            if i<args.interrupted_publications:(user/name).write_bytes(candidate[i])
        (user/'.bihua-settings-transaction.json').write_bytes(json.dumps({'backup':backup.name,'revision':1,'source_hash':source_hash,'compiled_hash':compiled_hash,
            'old_hashes':old,'new_hashes':[hashlib.sha256(x).hexdigest() for x in candidate]}).encode())
    report=user/'runtime-settings-result.json'
    environment=dict(os.environ,PATH=str(runtime)+os.pathsep+os.environ.get('PATH',''))
    process=subprocess.run([str(args.server.resolve()),'/bihua-settings-probe',str(runtime/'data'),str(user),str(stage),str(report)],timeout=30,capture_output=True,env=environment)
    result=json.loads(report.read_text()) if report.is_file() else {'result':'FAIL','exit_code':process.returncode,'stderr':process.stderr.decode(errors='replace')}
    print(json.dumps(result,ensure_ascii=False))
    assert process.returncode==0 and result['result']=='PASS',result
    import settings_runtime
    binding=result['runtime_binding']
    assert binding['binding_version']==1 and binding['view_fingerprint']==settings_runtime.view_fingerprint(user),binding
    assert Path(binding['runtime_root'])==args.server.resolve().parent and Path(binding['user_directory'])==user,binding
    assert not (user/'.bihua-settings-transaction.json').exists(),'Startup left interrupted transaction unresolved'
    result.update(private_profile=str(user),server=str(args.server.resolve()))
    (ROOT/'.verification/hot-settings-backend.json').write_text(json.dumps(result,indent=2),encoding='utf-8')

if __name__=='__main__':main()
