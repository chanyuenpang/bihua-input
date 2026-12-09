"""Settings binding rejects copied/redirected file views before any writes."""
from pathlib import Path
from unittest.mock import patch
import json,shutil,tempfile
import settings_runtime as runtime
ROOT=Path(__file__).resolve().parent.parent

def main():
 with tempfile.TemporaryDirectory(prefix='settings-binding-',dir=ROOT/'.verification') as temporary:
  base=Path(temporary);user=base/'user';app=base/'app';user.mkdir();app.mkdir()
  for name in runtime.VIEW_FILES:
   p=user/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(b'{}\n')
  clone=base/'copy';shutil.copytree(user,clone)
  good={'revision':0,'source_hash':'','binding_version':1,'runtime_root':str(app),'user_directory':str(user),'view_fingerprint':runtime.view_fingerprint(user)}
  assert runtime.view_fingerprint(clone)!=good['view_fingerprint'],'Byte-identical copies were accepted as the same physical view'
  before={str(p.relative_to(user)):p.read_bytes() for p in user.rglob('*') if p.is_file()}
  def status(value):return lambda *_:(1,json.dumps(value))
  with patch.object(runtime,'transact',status(good)):
   assert runtime.runtime_binding(user,app)['view_fingerprint']==good['view_fingerprint']
  cases=[]
  for name,binding,package in [
   ('different physical view',dict(good,view_fingerprint=runtime.view_fingerprint(clone)),None),
   ('missing binding',{'revision':0,'source_hash':''},None),
   ('old runtime',dict(good,runtime_root=str(base/'old-app')),None),
   ('other user directory',dict(good,user_directory=str(clone)),None),
   ('packaged worker',good,'OpenAI.Codex.test')]:
   with patch.object(runtime,'runtime_directory',lambda:app),patch.object(runtime,'transact',status(binding)),patch.object(runtime,'package_identity',lambda:package),patch.object(runtime.subprocess,'run') as compiler:
    try:runtime.apply_settings(user,['{}\n','{}\n'],['patch: {}\n','patch: {}\n'],{},{},['keypad_center_start'])
    except RuntimeError:pass
    else:raise AssertionError(name)
    compiler.assert_not_called()
   assert before=={str(p.relative_to(user)):p.read_bytes() for p in user.rglob('*') if p.is_file()},name
   assert not (user/'.bihua-settings-stage').exists() and not (user/'bihua-settings-backups').exists(),name
   assert not (user/'.bihua-settings-transaction.json').exists(),name
   cases.append({'case':name,'rejected_before_write':True})
  print(json.dumps({'result':'PASS','correct_view_accepted':True,'identical_bytes_different_files_rejected':True,'cases':cases}))
if __name__=='__main__':main()
