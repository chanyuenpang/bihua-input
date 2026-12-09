"""Compile and apply ordinary settings without replacing input sessions."""
from pathlib import Path
import ctypes as c
from ctypes import wintypes as w
import hashlib
import json
import os
import shutil
import subprocess
import time
import uuid
import yaml
from personal_data import atomic_write as _write_text
from settings_pipe import Request,MAGIC,PREPARE,COMMIT,ABORT,QUERY,transact

def _hash(parts):return hashlib.sha256(b'\0'.join(parts)).hexdigest()
def atomic_write(path,value):
    _write_text(path,value.decode('utf-8') if isinstance(value,bytes) else value)
def _get(data,path):
    for name in path.split('/'):
        if not isinstance(data,dict):return None
        data=data.get(name)
    return data

VIEW_FILES=('.bihua-settings.json','bihua_mvp.custom.yaml','weasel.custom.yaml','build/bihua_mvp.schema.yaml','build/weasel.yaml')
class FileInformation(c.Structure):
    _fields_=[('attributes',w.DWORD),('created',w.FILETIME),('accessed',w.FILETIME),('written',w.FILETIME),
              ('volume',w.DWORD),('size_high',w.DWORD),('size_low',w.DWORD),('links',w.DWORD),('index_high',w.DWORD),('index_low',w.DWORD)]
def file_identity(path):
    kernel=c.WinDLL('kernel32',use_last_error=True)
    kernel.CreateFileW.argtypes=[w.LPCWSTR,w.DWORD,w.DWORD,c.c_void_p,w.DWORD,w.DWORD,w.HANDLE];kernel.CreateFileW.restype=w.HANDLE
    kernel.GetFileInformationByHandle.argtypes=[w.HANDLE,c.POINTER(FileInformation)];kernel.CloseHandle.argtypes=[w.HANDLE]
    handle=kernel.CreateFileW(str(path),0x80,7,None,3,0x02000000,None)
    if handle==w.HANDLE(-1).value:
        error=c.get_last_error()
        if error in (2,3):return 'missing'
        raise c.WinError(error)
    try:
        value=FileInformation()
        if not kernel.GetFileInformationByHandle(handle,c.byref(value)):raise c.WinError(c.get_last_error())
        return f'{value.volume}:{value.index_high}:{value.index_low}'
    finally:kernel.CloseHandle(handle)
def view_fingerprint(user):
    user=Path(user).resolve();parts=['bihua-view-v1\n',file_identity(user)+'\n']
    for name in VIEW_FILES:
        path=user/name;identity=file_identity(path)
        digest='' if identity=='missing' else hashlib.sha256(path.read_bytes()).hexdigest()
        parts.append(name+'\t'+identity+'\t'+digest+'\n')
    return hashlib.sha256(''.join(parts).encode('utf-8')).hexdigest()
def package_identity():
    kernel=c.WinDLL('kernel32',use_last_error=True);size=w.DWORD()
    result=kernel.GetCurrentPackageFullName(c.byref(size),None)
    if result==15700:return None
    if result!=122:raise RuntimeError('无法核对设置进程环境')
    value=c.create_unicode_buffer(size.value)
    if kernel.GetCurrentPackageFullName(c.byref(size),value):raise RuntimeError('无法核对设置进程环境')
    return value.value
def runtime_binding(directory=None,runtime=None,transport=None):
    if package_identity():raise RuntimeError('设置进程环境不正确，请通过笔画设置入口重新打开。')
    code,reply=(transport or transact)(QUERY);status=json.loads(reply) if code else {}
    if status.get('binding_version')!=1 or not all(status.get(key) for key in ('runtime_root','user_directory','view_fingerprint')):
        raise RuntimeError('后台尚未提供设置目录确认，请从当前安装的笔画设置入口打开。')
    user=Path(status['user_directory']).resolve()
    if directory is not None and Path(directory).resolve()!=user:raise RuntimeError('设置目录与后台不同，尚未修改配置，请重新打开笔画设置。')
    root=Path(runtime or runtime_directory()).resolve()
    if root!=Path(status['runtime_root']).resolve():raise RuntimeError('设置窗口属于旧安装，请从当前笔画设置入口重新打开。')
    if view_fingerprint(user)!=status['view_fingerprint']:
        raise RuntimeError('设置窗口与后台访问了不同的配置文件视图，尚未修改配置，请重新打开笔画设置。')
    return status

def applied_result(revision,source_hash,status,changed_fields):
    if status.get('revision')!=revision or status.get('source_hash')!=source_hash or status.get('maintenance'):
        raise RuntimeError('后台配置回执与保存内容不一致')
    received=status.get('sessions_received',0)>=status.get('sessions',0)
    legacy=status.get('legacy_sessions',0)>0
    association_pending='association' in changed_fields and status.get('sessions_lua_applied',0)<status.get('sessions',0)
    pending=not received or legacy or association_pending
    message=('设置已保存，正在同步到已打开的应用。' if not received or legacy else
             '设置已保存；联想开关将在当前输入结束后切换。' if association_pending else '设置已保存并应用。')
    return {'message':message,'revision':revision,'runtime':status,'changed_fields':changed_fields,'application_pending':pending}

def runtime_directory():
    root=Path(__file__).resolve().parent.parent
    if (root/'rime.dll').is_file() and (root/'data').is_dir():return root
    receipt=Path(os.environ['LOCALAPPDATA'])/'BihuaWeasel/installation.json'
    data=json.loads(receipt.read_text(encoding='utf-8-sig'))
    runtime=Path(data['directory']).resolve()
    assert data.get('status')=='installed' and runtime.is_relative_to(receipt.parent.resolve())
    assert (runtime/'rime.dll').is_file()
    return runtime

def reconcile_pending(user):
    journal=user/'.bihua-settings-transaction.json'
    if not journal.exists():return
    pending=json.loads(journal.read_text(encoding='utf-8'))
    names=['bihua_mvp.custom.yaml','weasel.custom.yaml','build/bihua_mvp.schema.yaml','build/weasel.yaml','.bihua-settings.json']
    backup_name=pending['backup']
    if len(backup_name)!=32 or any(ch not in '0123456789abcdef' for ch in backup_name):raise RuntimeError('设置事务备份路径无效')
    backup=user/'bihua-settings-backups'/backup_name
    targets=[user/name for name in names]
    actual=[hashlib.sha256(p.read_bytes()).hexdigest() if p.exists() else '' for p in targets]
    if any(value not in (old,new) for value,old,new in zip(actual,pending['old_hashes'],pending['new_hashes'])):
        raise RuntimeError('未完成的设置事务有外部修改，已保留现场和备份')
    code,reply=transact(QUERY);status=json.loads(reply) if code else {}
    if status.get('revision')==pending['revision'] and status.get('source_hash')==pending['source_hash']:
        if actual!=pending['new_hashes']:raise RuntimeError('后台与磁盘设置不一致，已保留设置事务')
        journal.unlink();return
    if status.get('revision')!=pending.get('previous_revision',0) or status.get('source_hash')!=pending.get('previous_source_hash',''):
        raise RuntimeError('后台设置状态未能确认，已保留设置事务')
    original=[]
    for i,old in enumerate(pending['old_hashes']):
        data=(backup/str(i)).read_bytes() if old else None
        if data is not None and hashlib.sha256(data).hexdigest()!=old:raise RuntimeError('设置事务备份校验失败')
        original.append(data)
    for target,data in zip(targets,original):
        if data is None:target.unlink(missing_ok=True)
        else:atomic_write(target,data)
    journal.unlink()

class SettingsWriterLock:
    def __init__(self,user):self.user=user
    def __enter__(self):
        self.k=c.WinDLL('kernel32',use_last_error=True)
        self.k.CreateMutexW.argtypes=[c.c_void_p,w.BOOL,w.LPCWSTR];self.k.CreateMutexW.restype=w.HANDLE
        self.k.WaitForSingleObject.argtypes=[w.HANDLE,w.DWORD]
        self.k.ReleaseMutex.argtypes=[w.HANDLE];self.k.CloseHandle.argtypes=[w.HANDLE]
        name='Local\\BihuaSettings-'+hashlib.sha256(str(self.user.resolve()).lower().encode()).hexdigest()
        self.handle=self.k.CreateMutexW(None,False,name)
        if not self.handle:raise c.WinError(c.get_last_error())
        if self.k.WaitForSingleObject(self.handle,0) not in (0,128):
            self.k.CloseHandle(self.handle);raise RuntimeError('另一项设置保存正在进行，请稍后重试')
        return self
    def __exit__(self,*_):self.k.ReleaseMutex(self.handle);self.k.CloseHandle(self.handle)

def apply_settings(directory,existing,changed,updates,style_updates,changed_fields):
    user=Path(directory).resolve();runtime=runtime_directory()
    paths=[user/'bihua_mvp.custom.yaml',user/'weasel.custom.yaml']
    manifest=user/'.bihua-settings.json'
    helper=Path(__file__).with_name('compile_settings.py')
    if not helper.is_file():helper=Path(__file__).resolve().parent.parent/'packaging/compile_settings.py'
    with SettingsWriterLock(user):
        runtime_binding(user,runtime)
        reconcile_pending(user)
        if [p.read_bytes().decode('utf-8-sig') if p.exists() else '' for p in paths]!=existing:
            raise RuntimeError('配置刚被其他程序修改，请刷新后重试')
        previous=json.loads(manifest.read_text(encoding='utf-8')) if manifest.exists() else {}
        if previous.get('recovery_required'):raise RuntimeError('上次保存未能确认应用结果，需先核对后台配置状态')
        code,reply=transact(QUERY)
        previous_runtime=json.loads(reply) if code else {}
        if not code or previous_runtime.get('maintenance') or 'revision' not in previous_runtime:
            raise RuntimeError('输入法后台尚未就绪，当前配置未改动')
        revision=max(int(previous.get('revision',0))+1,int(previous_runtime['revision'])+1,time.time_ns())
        stage=user/'.bihua-settings-stage'/uuid.uuid4().hex;stage.mkdir(parents=True)
        for path,text in zip(paths,changed):(stage/path.name).write_bytes(text.encode('utf-8'))
        schema=user/'bihua_mvp.schema.yaml'
        if not schema.is_file():schema=runtime/'profile/bihua_mvp.schema.yaml'
        shutil.copy2(schema,stage/'bihua_mvp.schema.yaml')
        shutil.copy2(runtime/'data/weasel.yaml',stage/'weasel.yaml')
        result=subprocess.run([str(runtime/'python/python.exe'),'-X','utf8','-B',str(helper),str(runtime),str(stage)],
                              capture_output=True,timeout=20,creationflags=subprocess.CREATE_NO_WINDOW)
        if result.returncode:
            raise RuntimeError('配置编译失败，未改动当前输入会话：'+(result.stdout+result.stderr).decode('utf-8',errors='replace')[-1800:])
        built=[stage/'build/bihua_mvp.schema.yaml',stage/'build/weasel.yaml']
        compiled=[yaml.safe_load(p.read_text(encoding='utf-8-sig')) for p in built]
        for index,expected in enumerate([updates,style_updates]):
            for key,value in expected.items():
                if not isinstance(value,(str,int,float,bool,list,dict,type(None))):continue
                actual=_get(compiled[index],key)
                if key.endswith('_style') or key in ('style/color_scheme','style/color_scheme_dark'):actual=str(actual)
                if actual!=value:raise RuntimeError('候选配置未加载设置：'+key)
        source_hash=_hash([p.read_bytes() for p in [stage/x.name for x in paths]])
        compiled_hash=_hash([p.read_bytes() for p in built])
        request=Request();request.magic=MAGIC;request.version=1;request.revision=revision
        if len(str(stage))>=768:raise ValueError('设置暂存路径过长')
        request.stage=str(stage);request.source_hash=source_hash.encode();request.compiled_hash=compiled_hash.encode()
        token,details=transact(PREPARE,c.sizeof(Request),request)
        if not token:raise RuntimeError('后台未接受配置；请使用支持热应用的输入法版本。'+details)
        if [p.read_bytes().decode('utf-8-sig') if p.exists() else '' for p in paths]!=existing:
            transact(ABORT,token)
            raise RuntimeError('编译期间配置被其他程序修改，请刷新后重试')
        backup=user/'bihua-settings-backups'/uuid.uuid4().hex;backup.mkdir(parents=True)
        targets=paths+[user/'build'/p.name for p in built]+[manifest]
        original={p:(p.read_bytes() if p.exists() else None) for p in targets}
        for i,(p,data) in enumerate(original.items()):
            if data is not None:(backup/str(i)).write_bytes(data)
        state={'revision':revision,'source_hash':source_hash,'compiled_hash':compiled_hash,'changed_fields':changed_fields}
        manifest_bytes=(json.dumps(state,ensure_ascii=False,sort_keys=True)+'\n').encode('utf-8')
        next_bytes=[text.encode('utf-8') for text in changed]+[p.read_bytes() for p in built]+[manifest_bytes]
        journal=user/'.bihua-settings-transaction.json'
        journal_state={'revision':revision,'source_hash':source_hash,'compiled_hash':compiled_hash,'backup':backup.name,
                       'previous_revision':previous_runtime['revision'],'previous_source_hash':previous_runtime.get('source_hash',''),
                       'old_hashes':[hashlib.sha256(value).hexdigest() if value is not None else '' for value in original.values()],
                       'new_hashes':[hashlib.sha256(value).hexdigest() for value in next_bytes]}
        atomic_write(journal,json.dumps(journal_state,sort_keys=True)+'\n')
        committed=False;commit_attempted=False
        try:
            for path,text in zip(paths,changed):atomic_write(path,text)
            for source,target in zip(built,targets[2:4]):
                # atomic_write preserves bytes when given bytes.
                atomic_write(target,source.read_bytes())
            atomic_write(manifest,manifest_bytes)
            commit_attempted=True
            code,reply=transact(COMMIT,token)
            if not code:
                raise RuntimeError('后台未应用配置：'+reply)
            committed=True
            status=json.loads(reply)
            result=applied_result(revision,source_hash,status,changed_fields)
            journal.unlink()
            return result
        except BaseException as error:
            # A timed-out commit may have succeeded. Reconcile before rollback.
            if commit_attempted:
                try:
                    code,reply=transact(QUERY)
                    status=json.loads(reply) if code else {}
                    if status.get('revision')==revision and status.get('source_hash')==source_hash:
                        journal.unlink(missing_ok=True)
                        return applied_result(revision,source_hash,status,changed_fields)
                    if status.get('revision')!=previous_runtime['revision'] or status.get('source_hash')!=previous_runtime.get('source_hash',''):
                        raise RuntimeError('后台返回了未能核对的设置状态')
                except BaseException:
                    raise RuntimeError('保存结果未能确认，已保留现场；不能继续保存或声称已应用') from error
            rollback_errors=[]
            for path,data in original.items():
                try:
                    if data is None:path.unlink(missing_ok=True)
                    else:atomic_write(path,data)
                except OSError as rollback_error:rollback_errors.append(str(rollback_error))
            if rollback_errors:
                raise RuntimeError('设置回滚未完成：'+'; '.join(rollback_errors)+'；备份：'+str(backup)) from error
            journal.unlink(missing_ok=True)
            try:transact(ABORT,token)
            except OSError:pass  # Abort changes no state; the token expires server-side.
            raise RuntimeError('设置未应用，已恢复原配置：'+str(error)+'；备份：'+str(backup)) from error
