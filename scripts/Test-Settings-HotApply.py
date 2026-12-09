"""Ordinary settings saves must not redeploy or rebuild unrelated input state."""
from pathlib import Path
import importlib.util
import tempfile
import yaml

ROOT=Path(__file__).resolve().parent.parent
spec=importlib.util.spec_from_file_location('settings_panel',ROOT/'scripts/Settings-Panel.py')
panel=importlib.util.module_from_spec(spec);spec.loader.exec_module(panel)

with tempfile.TemporaryDirectory(prefix='settings-hot-',dir=ROOT/'.verification') as temporary:
    user=Path(temporary);(user/'build').mkdir()
    (user/'build/bihua_mvp.schema.yaml').write_text(yaml.safe_dump({'schema':{'version':'test'},'bihua_matcher':{'personal_association':True},'key_binder':{'bindings':[]}}),encoding='utf-8')
    (user/'build/weasel.yaml').write_text(yaml.safe_dump({'style':{'color_scheme':'ink'},'preset_color_schemes':{'ink':{'name':'Ink'}}}),encoding='utf-8')
    (user/'bihua_mvp.custom.yaml').write_text('# preserve\npatch:\n  unrelated/value: 1\n',encoding='utf-8')
    (user/'weasel.custom.yaml').write_text('# preserve style\npatch:\n  unrelated/value: 2\n',encoding='utf-8')
    calls=[]
    def forbidden_deploy():
        calls.append('deploy')
        raise AssertionError('No-op save called global deploy')
    service=panel.Settings(user,forbidden_deploy)
    before=[p.read_bytes() for p in service.paths]
    result=service.apply(service.preview(service.state()['settings'])['preview_id'])
    assert not calls,'No-op save redeployed Rime'
    assert before==[p.read_bytes() for p in service.paths],'No-op save rewrote configuration'
    assert result.get('unchanged') is True,result
print('PASS: unchanged settings do not write files, redeploy or reload personal data')
