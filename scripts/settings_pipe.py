"""Bounded named-pipe transport for the settings transaction only."""
import ctypes as c
from ctypes import wintypes as w
import os
import struct
import time

PREPARE,COMMIT,ABORT,QUERY=0x8000+40,0x8000+41,0x8000+42,0x8000+43
MAGIC=0x42535231
class Request(c.Structure):
    _pack_=1
    _fields_=[('magic',w.DWORD),('version',w.DWORD),('revision',c.c_uint64),
              ('stage',w.WCHAR*768),('source_hash',c.c_char*65),('compiled_hash',c.c_char*65)]
class Overlapped(c.Structure):
    _fields_=[('internal',c.c_size_t),('high',c.c_size_t),('offset',w.DWORD),('offset_high',w.DWORD),('event',w.HANDLE)]
k=c.WinDLL('kernel32',use_last_error=True)
k.CreateFileW.argtypes=[w.LPCWSTR,w.DWORD,w.DWORD,c.c_void_p,w.DWORD,w.DWORD,w.HANDLE];k.CreateFileW.restype=w.HANDLE
k.CreateEventW.argtypes=[c.c_void_p,w.BOOL,w.BOOL,w.LPCWSTR];k.CreateEventW.restype=w.HANDLE
k.CloseHandle.argtypes=[w.HANDLE]
k.SetNamedPipeHandleState.argtypes=[w.HANDLE,c.POINTER(w.DWORD),c.c_void_p,c.c_void_p]
k.WaitNamedPipeW.argtypes=[w.LPCWSTR,w.DWORD]
k.WaitForSingleObject.argtypes=[w.HANDLE,w.DWORD]
k.GetOverlappedResult.argtypes=[w.HANDLE,c.POINTER(Overlapped),c.POINTER(w.DWORD),w.BOOL]
k.CancelIoEx.argtypes=[w.HANDLE,c.POINTER(Overlapped)]
for name in ['ReadFile','WriteFile']:
    getattr(k,name).argtypes=[w.HANDLE,c.c_void_p,w.DWORD,c.POINTER(w.DWORD),c.POINTER(Overlapped)]

def transact(command,value=0,request=None,timeout=2):
    deadline=time.monotonic()+timeout
    name='\\\\.\\pipe\\'+os.environ['USERNAME']+'\\WeaselNamedPipe'
    while True:
        handle=k.CreateFileW(name,0xc0000000,0,None,3,0x40000000,None)
        if handle!=w.HANDLE(-1).value:break
        error=c.get_last_error()
        if error!=231 or time.monotonic()>=deadline:raise OSError(error,'输入法后台不可用，配置未应用')
        k.WaitNamedPipeW(name,100)
    def io(operation,buffer,size):
        event=k.CreateEventW(None,True,False,None);assert event
        overlapped=Overlapped();overlapped.event=event;count=w.DWORD()
        try:
            if not operation(handle,buffer,size,c.byref(count),c.byref(overlapped)):
                error=c.get_last_error()
                if error!=997:raise OSError(error,'设置通信失败')
                remaining=max(0,int((deadline-time.monotonic())*1000))
                if k.WaitForSingleObject(event,remaining)!=0:
                    k.CancelIoEx(handle,c.byref(overlapped))
                    # Keep the OVERLAPPED and buffer alive until cancellation completes.
                    k.GetOverlappedResult(handle,c.byref(overlapped),c.byref(count),True)
                    raise TimeoutError('输入法后台未及时响应；配置应用结果需核对')
                if not k.GetOverlappedResult(handle,c.byref(overlapped),c.byref(count),False):
                    raise OSError(c.get_last_error(),'设置通信失败')
            return count.value
        finally:k.CloseHandle(event)
    try:
        mode=w.DWORD(2)
        if not k.SetNamedPipeHandleState(handle,c.byref(mode),None,None):raise c.WinError(c.get_last_error())
        body=bytes(request) if request is not None else b''
        message=struct.pack('<III',command,value,0)+body
        buffer=c.create_string_buffer(message)
        assert io(k.WriteFile,buffer,len(message))==len(message)
        response=c.create_string_buffer(64*1024);size=io(k.ReadFile,response,len(response))
        assert size>=4,'Truncated settings response'
        result=struct.unpack_from('<I',response.raw)[0]
        text=response.raw[4:size].decode('utf-16-le').split('\0',1)[0] if size>4 else ''
        return result,text
    finally:k.CloseHandle(handle)
