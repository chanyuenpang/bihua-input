"""Real Rime keypad initial navigation, repeats, reset, symbols and hot toggle."""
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
        cases=[]
        clear=bind('RimeClearComposition',None,c.c_size_t)
        def index(session):
            value=abi.initialized(abi.Context);assert get(session,c.byref(value))
            try:return value.menu.highlighted_candidate_index,value.menu.num_candidates
            finally:free(c.byref(value))
        for enabled in [False,True]:
            for mode in ['strokes','symbols']:
                for first,expected in [(0xffaf,3),(0xffaa,4)]:
                    session=create();assert select(session,b'bihua_mvp')
                    projection={'revision':str(len(cases)+1),'association':True,'pages':5,'keypad_center_start':enabled,'page_keypad':True,'letter_style':'standard','letter':{'h':'h','s':'s','p':'p','n':'d','z':'z','wildcard':'t','separator':'f'},'keypad':{'h':'KP_7','s':'KP_8','p':'KP_9','n':'KP_4','z':'KP_5','wildcard':'KP_6','separator':'KP_Decimal'},'paging':[],'symbol_toggle':'Num_Lock'}
                    prop(session,b'bihua_runtime_settings',json.dumps(projection).encode())
                    key(session,ord('h'),0)
                    if mode=='symbols':prop(session,b'bihua_mouse_action',b'symbol_toggle');key(session,0xffd5,0)
                    start,count=index(session);assert count>=5,(mode,count)
                    key(session,first,0);one,_=index(session)
                    wanted=expected if enabled else (0 if first==0xffaf else 1)
                    assert one==wanted,(enabled,mode,hex(first),one,wanted)
                    key(session,first,1<<30);assert index(session)[0]==one
                    # The server reports visible candidates with internal F24 before
                    # each real key, even in keyboard-only mode.
                    prop(session,b'bihua_mouse_action',b'expose')
                    prop(session,b'bihua_mouse_expose_first',b'0')
                    prop(session,b'bihua_mouse_expose_count',str(count).encode())
                    key(session,0xffd5,0)
                    key(session,first,0);two,_=index(session)
                    assert two==max(0,one+(-1 if first==0xffaf else 1)),(one,two)
                    # Changing direction continues from the current item.
                    opposite=0xffaa if first==0xffaf else 0xffaf
                    key(session,opposite,0);three,_=index(session)
                    assert three==two+(1 if opposite==0xffaa else -1),(one,two,three)
                    # A non-operator event starts a new navigation gesture.
                    key(session,0xff51,0);key(session,first,0)
                    if enabled:assert index(session)[0]==expected,index(session)
                    cases.append({'enabled':enabled,'mode':mode,'first':hex(first),'first_index':one,'repeat_index':two})
                    destroy(session)
        print(json.dumps({'result':'PASS','cases':cases,'production_data_changed':False},ensure_ascii=False))
    finally:bind('RimeFinalize',None)()

if __name__=='__main__':main()
