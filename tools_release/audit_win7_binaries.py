"""Conservative PE import audit, not a Windows 7 runtime certification."""
from __future__ import annotations
import argparse, json, struct
from pathlib import Path

NEW_APIS = {
    'CreateDXGIFactory2','SetThreadDescription','GetThreadDescription','WaitOnAddress',
    'WakeByAddressAll','WakeByAddressSingle','GetSystemTimePreciseAsFileTime',
    'GetDpiForWindow','GetDpiForSystem','SetThreadDpiAwarenessContext',
    'SetProcessDpiAwarenessContext','GetCurrentThreadStackLimits','CreateFile2',
    'GetOverlappedResultEx','IsWow64Process2','GetSystemCpuSetInformation',
    'DiscardVirtualMemory','OfferVirtualMemory','ReclaimVirtualMemory','VirtualAlloc2',
    'GetTempPath2W','GetTempPath2A','RoInitialize','RoGetActivationFactory',
}
NEW_DLLS={'combase.dll','shcore.dll','dcomp.dll','d3d12.dll','dxcore.dll'}

def inspect(path:Path):
    data=path.read_bytes()
    def u16(i):return struct.unpack_from('<H',data,i)[0]
    def u32(i):return struct.unpack_from('<I',data,i)[0]
    nt=u32(0x3c)
    if data[nt:nt+4]!=b'PE\0\0':raise ValueError('Invalid PE signature')
    opt=nt+24; magic=u16(opt); is64=magic==0x20b
    if magic not in {0x10b,0x20b}:raise ValueError('Unsupported PE optional header')
    sections=[];table=opt+u16(nt+20)
    for n in range(u16(nt+6)):
        off=table+n*40
        sections.append((u32(off+12),max(u32(off+8),u32(off+16)),u32(off+20)))
    def rva(value):
        for address,size,offset in sections:
            if address<=value<address+size:return offset+value-address
        if value<u32(opt+60):return value
        raise ValueError('Unmapped PE RVA')
    def string(value):
        off=rva(value);end=data.find(b'\0',off)
        if end<0:raise ValueError('Unterminated PE name')
        return data[off:end].decode('ascii')
    directories=opt+(112 if is64 else 96)
    imports=[]
    location=u32(directories+8)
    if location:
        pos=rva(location)
        while any(data[pos:pos+20]):
            orig,_,_,name,thunk=struct.unpack_from('<IIIII',data,pos)
            dll=string(name);start=rva(orig or thunk);step=8 if is64 else 4
            while True:
                val=struct.unpack_from('<Q' if is64 else '<I',data,start)[0]
                if not val:break
                if not val & (1<<(63 if is64 else 31)):imports.append((dll,string(val+2)))
                start+=step
            pos+=20
    return dict(machine=hex(u16(nt+4)),subsystem=[u16(opt+48),u16(opt+50)],imports=imports)

def audit(root:Path):
    rows=[]
    for p in sorted(root.rglob('*')):
        if p.suffix.lower() not in {'.dll','.exe','.pyd'} or not p.is_file():continue
        d=inspect(p)
        blocked=[dict(dll=dll,api=api) for dll,api in d.pop('imports') if api in NEW_APIS or dll.lower() in NEW_DLLS]
        rows.append(dict(path=p.relative_to(root).as_posix(),**d,blocked_imports=blocked))
    failures=[r for r in rows if r['machine']!='0x8664' or r['subsystem']>[6,1] or r['blocked_imports']]
    return dict(scope='Known immediate imports and PE architecture only; runtime and delayed/dynamic API behavior still need Win7 acceptance',
        runtime_tested_on_win7=False,files_scanned=len(rows),failures=failures,files=rows)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('directory',type=Path);p.add_argument('--output',type=Path,required=True)
    a=p.parse_args();report=audit(a.directory)
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(report,indent=2),encoding='utf-8')
    print(json.dumps(dict(files_scanned=report['files_scanned'],failures=report['failures']),ensure_ascii=False))
    raise SystemExit(bool(report['failures']))
