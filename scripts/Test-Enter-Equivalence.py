"""Both Enter keys pass to the application without selecting or learning."""
from pathlib import Path
import argparse,ctypes as c,importlib.util,json,shutil,uuid
ROOT=Path(__file__).resolve().parent.parent

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--runtime',type=Path,required=True)
    parser.add_argument('--packaged',action='store_true');args=parser.parse_args();runtime=args.runtime.resolve()
    user=ROOT/'.verification'/('enter-equivalence-'+uuid.uuid4().hex);shutil.copytree(runtime/'profile',user)
    if not args.packaged:
        for path in (ROOT/'rime/lua').glob('*.lua'):shutil.copy2(path,user/'lua'/path.name)
    spec=importlib.util.spec_from_file_location('abi',ROOT/'packaging/rime_abi.py');abi=importlib.util.module_from_spec(spec);spec.loader.exec_module(abi)
    dll=c.CDLL(str(runtime/'rime.dll'))
    def bind(name,result,*types):
        fn=getattr(dll,name);fn.restype=result;fn.argtypes=list(types);return fn
    traits=abi.initialized(abi.Traits);traits.shared_data_dir=str(runtime/'data').encode();traits.user_data_dir=str(user).encode()
    traits.app_name=b'rime.enter_equivalence_test';traits.min_log_level=2;traits.log_dir=str(user).encode()
    bind('RimeSetup',None,c.POINTER(abi.Traits))(c.byref(traits));bind('RimeInitialize',None,c.POINTER(abi.Traits))(c.byref(traits))
    try:
        bind('RimeStartMaintenance',c.c_int,c.c_int)(1);bind('RimeJoinMaintenanceThread',None)()
        create=bind('RimeCreateSession',c.c_size_t);select=bind('RimeSelectSchema',c.c_int,c.c_size_t,c.c_char_p)
        destroy=bind('RimeDestroySession',c.c_int,c.c_size_t);key=bind('RimeProcessKey',c.c_int,c.c_size_t,c.c_int,c.c_int)
        get=bind('RimeGetContext',c.c_int,c.c_size_t,c.POINTER(abi.Context));free=bind('RimeFreeContext',None,c.POINTER(abi.Context))
        get_commit=bind('RimeGetCommit',c.c_int,c.c_size_t,c.POINTER(abi.Commit));free_commit=bind('RimeFreeCommit',None,c.POINTER(abi.Commit))
        prop=bind('RimeSetProperty',None,c.c_size_t,c.c_char_p,c.c_char_p)
        def snapshot(session):
            value=abi.initialized(abi.Context);assert get(session,c.byref(value))
            try:return [abi.text(value.composition.preedit),[abi.text(value.menu.candidates[i].text) for i in range(value.menu.num_candidates)]]
            finally:free(c.byref(value))
        failures=[];cases=0
        for mode in ['empty','strokes','symbols']:
            for code in [0xff0d,0xff8d]:
                for modifiers in [0,1,4,8]:
                    session=create();assert select(session,b'bihua_mvp')
                    if mode!='empty':key(session,ord('h'),0)
                    if mode=='symbols':prop(session,b'bihua_mouse_action',b'symbol_toggle');key(session,0xffd5,0)
                    before=snapshot(session);history=user/'bihua_personal_association_v1.jsonl'
                    saved=history.read_bytes() if history.exists() else None
                    down=key(session,code,modifiers);up=key(session,code,modifiers|(1<<30))
                    commit=abi.initialized(abi.Commit);committed=''
                    if get_commit(session,c.byref(commit)):
                        committed=abi.text(commit.text);free_commit(c.byref(commit))
                    after=snapshot(session);unchanged=(history.read_bytes() if history.exists() else None)==saved
                    if down or up or committed or after!=before or not unchanged:failures.append(dict(mode=mode,code=hex(code),modifiers=modifiers,down=down,up=up,commit=committed))
                    destroy(session);cases+=1
        report={'result':'FAIL' if failures else 'PASS','real_rime_cases':cases,'failures':failures,'production_data_changed':False}
        print(json.dumps(report,ensure_ascii=False));assert not failures,report
    finally:bind('RimeFinalize',None)()

if __name__=='__main__':main()
