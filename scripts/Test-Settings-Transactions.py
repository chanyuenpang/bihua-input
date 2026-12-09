"""Fault injection for settings publication and ambiguous commit recovery."""
from pathlib import Path
from unittest.mock import patch
import hashlib,json,shutil,tempfile
import settings_runtime as runtime

ROOT=Path(__file__).resolve().parent.parent

def exercise(failure):
    with tempfile.TemporaryDirectory(prefix='settings-transaction-',dir=ROOT/'.verification') as temporary:
        user=Path(temporary);(user/'build').mkdir();app=user/'app';(app/'data').mkdir(parents=True)
        (app/'data/weasel.yaml').write_text('style: {}\n')
        (user/'bihua_mvp.schema.yaml').write_text('schema: {}\n')
        names=['bihua_mvp.custom.yaml','weasel.custom.yaml','build/bihua_mvp.schema.yaml','build/weasel.yaml']
        for name in names:(user/name).write_text('# old '+name+'\n')
        personal=user/'bihua_personal_association_v1.jsonl';personal.write_bytes(b'unchanged personal snapshot')
        before={name:(user/name).read_bytes() for name in names}
        existing=[(user/name).read_bytes().decode('utf-8-sig') for name in names[:2]];changed=['patch:\n  x: 2\n','patch:\n  y: 3\n']
        def compile(command,**_):
            stage=Path(command[-1]);(stage/'build').mkdir()
            (stage/'build/bihua_mvp.schema.yaml').write_text('x: 2\n')
            (stage/'build/weasel.yaml').write_text('y: 3\n')
            return type('Result',(),dict(returncode=1 if failure=='compile' else 0,stdout=b'',stderr=b'compile failure'))()
        calls=[]
        def transport(command,value=0,request=None):
            calls.append(command)
            if command==runtime.PREPARE:return (0,'rejected') if failure=='prepare' else (7,'')
            if command==runtime.COMMIT:
                state=json.loads((user/'.bihua-settings.json').read_text())
                assert state['source_hash']==hashlib.sha256(b'\0'.join((user/n).read_bytes() for n in names[:2])).hexdigest()
                if failure.startswith('timeout'):raise TimeoutError('lost commit acknowledgement')
                if failure=='disconnected_applied':raise OSError('pipe disconnected after commit')
                if failure=='commit':return 0,'rejected'
                return 1,json.dumps(state)
            if command==runtime.QUERY:
                if not (user/'.bihua-settings.json').exists():return 1,json.dumps({'revision':0,'source_hash':''})
                if failure=='timeout_unavailable':raise TimeoutError('backend unavailable')
                if failure in ('timeout_old','commit'):return 1,json.dumps({'revision':0,'source_hash':''})
                return 1,(user/'.bihua-settings.json').read_text()
            return 1,''
        with patch.object(runtime,'runtime_binding',lambda *_:None),patch.object(runtime,'runtime_directory',lambda:app),patch.object(runtime.subprocess,'run',compile),patch.object(runtime,'transact',transport):
            try:result=runtime.apply_settings(user,existing,changed,{'x':2},{'y':3},['x','y'])
            except RuntimeError:
                assert failure in ('compile','prepare','commit','timeout_old','timeout_unavailable'),failure
                if failure=='timeout_unavailable':
                    assert (user/'.bihua-settings-transaction.json').is_file()
                    try:runtime.reconcile_pending(user)
                    except TimeoutError:pass
                    else:raise AssertionError('Unavailable backend resolved an unknown transaction')
                    # A later query confirms publication without modifying the
                    # journal-covered manifest or touching personal data.
                    with patch.object(runtime,'transact',lambda *_:(1,(user/'.bihua-settings.json').read_text())):
                        runtime.reconcile_pending(user)
                    assert not (user/'.bihua-settings-transaction.json').exists()
                else:
                    assert all((user/name).read_bytes()==data for name,data in before.items())
                    assert not (user/'.bihua-settings.json').exists()
                    assert not (user/'.bihua-settings-transaction.json').exists()
            else:
                assert failure in ('success','timeout_applied','disconnected_applied'),failure
                assert result['revision']==json.loads((user/'.bihua-settings.json').read_text())['revision']
                assert not (user/'.bihua-settings-transaction.json').exists()
            assert personal.read_bytes()==b'unchanged personal snapshot'
        return {'case':failure,'personal_data_preserved':True}

if __name__=='__main__':
    print(json.dumps({'result':'PASS','cases':[exercise(f) for f in ['success','compile','prepare','commit','timeout_old','timeout_applied','disconnected_applied','timeout_unavailable']]}))
