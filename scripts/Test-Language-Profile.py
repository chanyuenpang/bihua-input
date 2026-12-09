"""Product TIP migration must preserve every unrelated input method and language."""
from pathlib import Path
import sys
sys.path.insert(0,str(Path(__file__).resolve().parent.parent/'packaging'))
from language_profile import CURRENT,OWNED,merge
import json
identity=json.loads((Path(__file__).resolve().parent.parent/'native/bihua-profile-identity.json').read_text())
assert CURRENT=='0804:{'+identity['clsid']+'}{'+identity['profile']+'}'
old=next(t for t in OWNED if t!=CURRENT)
before=[{'tag':'en-US','tips':['0409:00000409']},{'tag':'zh-Hans-CN','tips':['third-a',old,'stock','third-b']}]
expected=[{'tag':'en-US','tips':['0409:00000409']},{'tag':'zh-Hans-CN','tips':['third-a','stock','third-b',CURRENT]}]
assert merge(before)==expected
assert merge(expected)==expected
changed=[{'tag':'en-US','tips':['0409:00000409']},{'tag':'zh-Hans-CN','tips':['third-a','stock','third-b','user-new',CURRENT]}]
restored=merge(changed,before)
assert restored[1]['tips']==['third-a',old,'stock','third-b','user-new']
assert merge([{'tag':'en-US','tips':['0409:00000409']}],before)==[{'tag':'en-US','tips':['0409:00000409']}]
assert merge([{'tag':'en-US','tips':['0409:00000409']}])[1]=={'tag':'zh-Hans-CN','tips':[CURRENT]}
print('PASS: upgrade, deduplication, reinstall, rollback, user edits and removed languages')
