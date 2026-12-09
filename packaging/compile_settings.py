"""Compile only candidate configuration in an isolated directory, without a server."""
from pathlib import Path
import ctypes as c
import sys
from rime_abi import Traits, initialized

def main():
    runtime=Path(sys.argv[1]).resolve();stage=Path(sys.argv[2]).resolve()
    assert stage.parent.name=='.bihua-settings-stage'
    dll=c.CDLL(str(runtime/'rime.dll'))
    def bind(name,result,*types):
        fn=getattr(dll,name);fn.restype=result;fn.argtypes=list(types);return fn
    traits=initialized(Traits);traits.shared_data_dir=str(runtime/'data').encode()
    traits.user_data_dir=str(stage).encode();traits.app_name=b'rime.bihua_settings_compiler'
    traits.min_log_level=2;traits.log_dir=str(stage).encode()
    bind('RimeSetup',None,c.POINTER(Traits))(c.byref(traits))
    bind('RimeDeployerInitialize',None,c.POINTER(Traits))(None)
    compile_config=bind('RimeDeployConfigFile',c.c_int,c.c_char_p,c.c_char_p)
    for name,version in [('bihua_mvp.schema.yaml','schema/version'),('weasel.yaml','config_version')]:
        assert compile_config(name.encode(),version.encode()),'Configuration compile failed: '+name
        assert (stage/'build'/name).is_file(),name
    print('PASS: scoped configuration compiled; no production server or personal files opened')

if __name__=='__main__':main()
