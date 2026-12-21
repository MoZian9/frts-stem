# Strict VST3 check: does the factory actually create an instance?
#
# Loading a module and getting a factory pointer is not enough. A host asks the
# factory for the processor class and calls createInstance; a factory that answers
# with a pointer but cannot build a component is exactly the "Reactivating the
# plug-in failed" case. This reads the class id from moduleinfo.json, counts the
# classes, and creates and releases one instance through the raw vtable, with no
# search path help, the way a scanner does it.

param([Parameter(Mandatory=$true)][string]$Module, [string]$ModuleInfo, [int]$PumpSeconds = 0)

$ErrorActionPreference = "Stop"

Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class Vst3 {
  [DllImport("kernel32", SetLastError=true, CharSet=CharSet.Unicode)]
  public static extern IntPtr LoadLibraryW(string p);
  [DllImport("kernel32", SetLastError=true)]
  public static extern IntPtr GetProcAddress(IntPtr h, string n);
  [DllImport("kernel32")] public static extern bool FreeLibrary(IntPtr h);
  [DllImport("kernel32")] public static extern uint GetLastError();
}
public delegate bool InitDllFn();
public delegate bool ExitDllFn();
public delegate IntPtr GetFactoryFn();
public delegate int CountClassesFn(IntPtr self);
public delegate int CreateInstanceFn(IntPtr self, IntPtr cid, IntPtr iid, out IntPtr obj);
public delegate int GetClassInfoFn(IntPtr self, int index, IntPtr info);
public delegate uint ReleaseFn(IntPtr self);
"@

if (-not $ModuleInfo) { $ModuleInfo = Join-Path (Split-Path (Split-Path $Module -Parent) -Parent) "Resources\moduleinfo.json" }

$env:PATH = "$env:SystemRoot\system32;$env:SystemRoot"

$h = [Vst3]::LoadLibraryW($Module)
if ($h -eq [IntPtr]::Zero) { throw "LoadLibrary failed with error $([Vst3]::GetLastError())" }

try {
  $init = [Vst3]::GetProcAddress($h, "InitDll")
  $exit = [Vst3]::GetProcAddress($h, "ExitDll")
  $gp   = [Vst3]::GetProcAddress($h, "GetPluginFactory")
  foreach ($pair in @(@("InitDll",$init), @("ExitDll",$exit), @("GetPluginFactory",$gp))) {
    if ($pair[1] -eq [IntPtr]::Zero) { throw "missing export $($pair[0])" }
  }

  $initFn = [System.Runtime.InteropServices.Marshal]::GetDelegateForFunctionPointer($init, [InitDllFn])
  if (-not $initFn.Invoke()) { throw "InitDll returned false" }

  $gpFn = [System.Runtime.InteropServices.Marshal]::GetDelegateForFunctionPointer($gp, [GetFactoryFn])
  $factory = $gpFn.Invoke()
  if ($factory -eq [IntPtr]::Zero) { throw "GetPluginFactory returned null" }

  $vtbl = [System.Runtime.InteropServices.Marshal]::ReadIntPtr($factory)
  $countClasses = [System.Runtime.InteropServices.Marshal]::GetDelegateForFunctionPointer(
      [System.Runtime.InteropServices.Marshal]::ReadIntPtr($vtbl, 4 * [IntPtr]::Size), [CountClassesFn])
  $createInstance = [System.Runtime.InteropServices.Marshal]::GetDelegateForFunctionPointer(
      [System.Runtime.InteropServices.Marshal]::ReadIntPtr($vtbl, 6 * [IntPtr]::Size), [CreateInstanceFn])

  $classes = $countClasses.Invoke($factory)
  Write-Host "factory class count: $classes"
  if ($classes -lt 1) { throw "the factory registers no classes" }

  if (-not (Test-Path $ModuleInfo)) { throw "no moduleinfo.json at $ModuleInfo, cannot read the class id" }
  $info = Get-Content $ModuleInfo -Raw | ConvertFrom-Json
  $cidText = $info.classes[0].cid
  if (-not $cidText) { throw "moduleinfo.json carries no class id" }
  Write-Host "class: $($info.classes[0].name) $cidText"

  # Ask the factory for its own class list and use the class id it reports, then
  # create an instance through the raw vtable. Going by moduleinfo.json alone
  # means guessing a byte order; this reads the id the module itself registers.
  function New-Bytes([byte[]]$bytes) {
    $mem = [System.Runtime.InteropServices.Marshal]::AllocHGlobal($bytes.Length + 1)
    [System.Runtime.InteropServices.Marshal]::Copy($bytes, 0, $mem, $bytes.Length)
    [System.Runtime.InteropServices.Marshal]::WriteByte($mem, $bytes.Length, 0)
    return $mem
  }

  $getClassInfo = [System.Runtime.InteropServices.Marshal]::GetDelegateForFunctionPointer(
      [System.Runtime.InteropServices.Marshal]::ReadIntPtr($vtbl, 5 * [IntPtr]::Size), [GetClassInfoFn])

  $rawIid = [byte[]](0x31,0xFF,0x31,0xE8,0x35,0xF4,0xD2,0x11,0xB1,0x1B,0x00,0xC0,0x4F,0x8E,0xBA,0x04)  # IComponent
  $iidPtr = New-Bytes $rawIid

  $buf = [System.Runtime.InteropServices.Marshal]::AllocHGlobal(1024)
  $obj = [IntPtr]::Zero
  $result = -1

  try {
    for ($i = 0; $i -lt $classes; $i++) {
      $gr = $getClassInfo.Invoke($factory, $i, $buf)
      if ($gr -ne 0) { Write-Host "getClassInfo($i) -> $gr"; continue }

      $cidBytes = New-Object byte[] 16
      [System.Runtime.InteropServices.Marshal]::Copy($buf, $cidBytes, 0, 16)
      $hex = ($cidBytes | ForEach-Object { $_.ToString('x2') }) -join ''
      $category = [System.Runtime.InteropServices.Marshal]::PtrToStringAnsi([IntPtr]::Add($buf, 20), 32)
      $name = [System.Runtime.InteropServices.Marshal]::PtrToStringAnsi([IntPtr]::Add($buf, 52), 64)
      Write-Host ("class {0}: cid {1} category '{2}' name '{3}'" -f $i, $hex, $category, $name)

      if ($result -eq 0) { continue }

      $cidPtr = New-Bytes $cidBytes
      $o = [IntPtr]::Zero
      $r = $createInstance.Invoke($factory, $cidPtr, $iidPtr, [ref]$o)
      Write-Host ("  createInstance -> {0}, object {1}" -f $r, $o)
      if ($r -eq 0 -and $o -ne [IntPtr]::Zero) { $result = $r; $obj = $o; $className = $name }
      [System.Runtime.InteropServices.Marshal]::FreeHGlobal($cidPtr)
    }
  }
  finally {
    [System.Runtime.InteropServices.Marshal]::FreeHGlobal($iidPtr)
    [System.Runtime.InteropServices.Marshal]::FreeHGlobal($buf)
  }

  if ($result -ne 0) { throw "createInstance returned $result (0 is kResultOk)" }
  if ($obj -eq [IntPtr]::Zero) { throw "createInstance reported success but returned no object" }

  # keep the instance alive so background work inside it (an update check, a
  # download) has a real chance to run, the way it would in a host
  if ($PumpSeconds -gt 0) {
    Write-Host "holding the instance for $PumpSeconds seconds"
    Start-Sleep -Seconds $PumpSeconds
  }

  $objVtbl = [System.Runtime.InteropServices.Marshal]::ReadIntPtr($obj)
  $release = [System.Runtime.InteropServices.Marshal]::GetDelegateForFunctionPointer(
      [System.Runtime.InteropServices.Marshal]::ReadIntPtr($objVtbl, 2 * [IntPtr]::Size), [ReleaseFn])
  $left = $release.Invoke($obj)
  Write-Host "released, refcount left: $left"


  $exitFn = [System.Runtime.InteropServices.Marshal]::GetDelegateForFunctionPointer($exit, [ExitDllFn])
  $exitFn.Invoke() | Out-Null

  Write-Host "PASS: module loads without help, factory registers $classes class(es), and creates an instance"
}
finally {
  [Vst3]::FreeLibrary($h) | Out-Null
}
