#Requires -Version 5.1
<## Prepare x64 MSVC satdump_core import library. FY4 has no FFTW dependency. ##>
[CmdletBinding()]
param(
  [string]$SdkRoot = (Join-Path $PSScriptRoot '../build/ci-sdk'),
  [string]$Python = '', [string]$Dumpbin = '', [string]$LibExe = '', [switch]$SkipDownload
)
$ErrorActionPreference = 'Stop'; Set-StrictMode -Version Latest
$SdkRoot = [IO.Path]::GetFullPath($SdkRoot)
if (-not $Python) { $c = Get-Command py.exe -ErrorAction SilentlyContinue; if (-not $c) { $c = Get-Command python.exe -ErrorAction Stop }; $Python = $c.Source }
$pyArgs = @(); if ([IO.Path]::GetFileNameWithoutExtension($Python) -eq 'py') { $pyArgs = @('-3') }
if (-not $Dumpbin) { $c = Get-Command dumpbin.exe -ErrorAction SilentlyContinue; if ($c) {$Dumpbin=$c.Source} }
if (-not $LibExe) { $c = Get-Command lib.exe -ErrorAction SilentlyContinue; if ($c) {$LibExe=$c.Source} }
if (-not $Dumpbin -or -not $LibExe) {
  $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
  if (Test-Path -LiteralPath $vswhere) {
    $vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($LASTEXITCODE -eq 0 -and $vs) {
      $tools = Get-ChildItem (Join-Path $vs 'VC/Tools/MSVC') -Directory | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
      if ($tools) {
        $toolDir = Join-Path $tools.FullName 'bin/Hostx64/x64'
        if (-not $Dumpbin) { $Dumpbin = Join-Path $toolDir 'dumpbin.exe' }
        if (-not $LibExe) { $LibExe = Join-Path $toolDir 'lib.exe' }
      }
    }
  }
}
if (-not (Test-Path -LiteralPath $Dumpbin -PathType Leaf) -or -not (Test-Path -LiteralPath $LibExe -PathType Leaf)) { throw 'MSVC dumpbin.exe and lib.exe are required (use Developer PowerShell or pass paths).' }
if (-not $SkipDownload) { & $Python @pyArgs (Join-Path $PSScriptRoot 'prepare-ci-sdk.py') windows --output $SdkRoot; if ($LASTEXITCODE) { throw 'SDK download failed.' } }
$script = @'
import pathlib, struct, subprocess, sys, hashlib, json, re
root=pathlib.Path(sys.argv[1]); dumpbin=sys.argv[2]; librarian=sys.argv[3]
dlls=list(root.rglob('satdump_core.dll'))
if len(dlls)!=1: raise RuntimeError(f'expected one satdump_core.dll, found {len(dlls)}')
image=dlls[0].read_bytes(); u16=lambda o:struct.unpack_from('<H',image,o)[0]; u32=lambda o:struct.unpack_from('<I',image,o)[0]
if image[:2]!=b'MZ': raise RuntimeError('not PE')
pe=u32(0x3c)
if image[pe:pe+4]!=b'PE\0\0' or u16(pe+4)!=0x8664: raise RuntimeError('satdump_core.dll is not AMD64')
opt=pe+24; nsec=u16(pe+6); sh=opt+u16(pe+20); secs=[]
for i in range(nsec):
 s=sh+i*40; secs.append((u32(s+12),u32(s+8),u32(s+16),u32(s+20),u32(s+36)))
def off(r):
 for va,vs,rs,ro,fl in secs:
  if va<=r<va+max(vs,rs): return ro+r-va
 raise RuntimeError(f'unmapped RVA {r:x}')
def cstr(r):
 o=off(r); return image[o:image.index(b'\0',o)].decode('ascii')
e=off(u32(opt+112)); base,nf,nn=u32(e+16),u32(e+20),u32(e+24); funcs=off(u32(e+28)); names={}
if nn:
 nt,ot=off(u32(e+32)),off(u32(e+36))
 for i in range(nn): names.setdefault(u16(ot+2*i),[]).append(cstr(u32(nt+4*i)))
exports=[]
for i in range(nf):
 r=u32(funcs+4*i)
 if not r: continue
 sec=next((x for x in secs if x[0]<=r<x[0]+max(x[1],x[2])),None)
 if not sec: raise RuntimeError('export section missing')
 for name in names.get(i,[None]): exports.append((name,base+i,not bool(sec[4]&0x20000000)))
if not exports: raise RuntimeError('empty export table')
out=root/'lib'; out.mkdir(exist_ok=True)
subprocess.run([dumpbin,'/nologo','/exports',str(dlls[0])],check=True,stdout=(out/'satdump_core.exports.txt').open('wb'))
defn=out/'satdump_core.def'; defn.write_text('LIBRARY "satdump_core.dll"\nEXPORTS\n'+'\n'.join(f'    {n} @{o}'+(' DATA' if d else '') for n,o,d in exports if n)+'\n',encoding='ascii')
lib=out/'satdump_core.lib'; subprocess.run([librarian,'/nologo','/machine:x64',f'/def:{defn}',f'/out:{lib}'],check=True)
(root/'windows-sdk.json').write_text(json.dumps({'dll':str(dlls[0]),'dll_sha256':hashlib.sha256(image).hexdigest(),'exports':len(exports),'library':str(lib)},indent=2)+'\n')
'@
$script | & $Python @pyArgs - $SdkRoot $Dumpbin $LibExe
if ($LASTEXITCODE) { throw 'Import library generation failed.' }
Write-Host "Windows SDK ready: $SdkRoot"
