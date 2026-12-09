"""Real Rime menu regression: a single h keeps 一 ahead of learned continuations."""
from pathlib import Path
import argparse,ctypes as c,importlib.util,json,shutil,uuid

ROOT=Path(__file__).resolve().parent.parent

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime',type=Path,required=True)
    args=parser.parse_args();runtime=args.runtime.resolve()
    user=ROOT/'.verification'/('horizontal-priority-'+uuid.uuid4().hex)
    shutil.copytree(runtime/'profile',user)
    for path in (ROOT/'rime/lua').glob('*.lua'):shutil.copy2(path,user/'lua'/path.name)
    # Use real translators, filters, simplification and menus. Inject high usage
    # and an already captured continuation episode without changing user data.
    shutil.copy2(user/'lua/bihua_matcher.lua',user/'lua/priority_matcher.lua')
    (user/'lua/bihua_matcher.lua').write_bytes('''local M=require('priority_matcher')
local init,func=M.init,M.func
function M.init(env)
  init(env)
  env.character_usage={['二']=100000,['三']=99999}
end
function M.func(input,segment,env)
  local mode=env.engine.context:get_property('priority_case')
  if mode=='carry' then
    env.association_carry={rows={},prefix='h',pool={
      {text='三',row={suffix='三'}},{text='二',row={suffix='二'}}},active={}}
  else env.association_carry=nil end
  return func(input,segment,env)
end
return M
'''.encode('utf-8'))
    spec=importlib.util.spec_from_file_location('abi',ROOT/'packaging/rime_abi.py')
    abi=importlib.util.module_from_spec(spec);spec.loader.exec_module(abi)
    dll=c.CDLL(str(runtime/'rime.dll'))
    def bind(name,result,*types):
        fn=getattr(dll,name);fn.restype=result;fn.argtypes=list(types);return fn
    traits=abi.initialized(abi.Traits);traits.shared_data_dir=str(runtime/'data').encode()
    traits.user_data_dir=str(user).encode();traits.app_name=b'rime.horizontal_priority_test'
    traits.min_log_level=2;traits.log_dir=str(user).encode()
    bind('RimeSetup',None,c.POINTER(abi.Traits))(c.byref(traits))
    bind('RimeInitialize',None,c.POINTER(abi.Traits))(c.byref(traits))
    finish=bind('RimeFinalize',None)
    try:
        bind('RimeStartMaintenance',c.c_int,c.c_int)(1);bind('RimeJoinMaintenanceThread',None)()
        create=bind('RimeCreateSession',c.c_size_t);destroy=bind('RimeDestroySession',c.c_int,c.c_size_t)
        select=bind('RimeSelectSchema',c.c_int,c.c_size_t,c.c_char_p)
        prop=bind('RimeSetProperty',None,c.c_size_t,c.c_char_p,c.c_char_p)
        key=bind('RimeProcessKey',c.c_int,c.c_size_t,c.c_int,c.c_int)
        get=bind('RimeGetContext',c.c_int,c.c_size_t,c.POINTER(abi.Context));free=bind('RimeFreeContext',None,c.POINTER(abi.Context))
        cases={}
        for mode,code in [('learned','h'),('carry','h'),('learned','hh'),('carry','hh')]:
            session=create();assert select(session,b'bihua_mvp')
            prop(session,b'priority_case',mode.encode())
            for char in code:key(session,ord(char),0)
            value=abi.initialized(abi.Context);assert get(session,c.byref(value))
            try:rows=[abi.text(value.menu.candidates[i].text) for i in range(value.menu.num_candidates)]
            finally:free(c.byref(value))
            cases[mode+'_'+code]=rows
            assert len(rows)==len(set(rows)) and rows,rows
            if code=='h':
                assert rows[0]=='一',rows
                if mode=='carry':assert rows[1:3]==['三','二'],rows
                else:assert rows.index('二')<rows.index('三'),rows
            else:
                assert '一' not in rows,rows
                if mode=='carry':assert rows[:2]==['三','二'],rows
            destroy(session)
        report={'result':'PASS','cases':cases,'production_data_changed':False}
        (ROOT/'.verification/horizontal-priority.json').write_bytes((json.dumps(report,ensure_ascii=False,indent=2)+'\n').encode())
        print(json.dumps(report,ensure_ascii=False))
    finally:finish()

if __name__=='__main__':main()
