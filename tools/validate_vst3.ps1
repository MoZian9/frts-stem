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

  # The class id in moduleinfo.json is the TUID written as hex, in memory order.
  # Parsing it as a Guid would byte-swap the first three fields and ask the factory
  # for a class that does not exist, which comes back as E_NOINTERFACE and looks
  # like a broken plugin. The IComponent iid is a COM GUID, so that one goes
  # through Guid.ToByteArray(), which is the same memory order.
  if ($cidText -match '^[0-9a-fA-F]{32}$') {
    $cid = [Convert]::FromHexString($cidText)
  } else {
    $cid = ([Guid]::Parse($cidText)).ToByteArray()
  }

  $iid = ([Guid]::Parse("E831FF31-F435-11D2-B11B-00C04F8EBA04")).ToByteArray()

  $cidPtr = [System.Runtime.InteropServices.Marshal]::AllocHGlobal($cid.Length)
  $iidPtr = [System.Runtime.InteropServices.Marshal]::AllocHGlobal($iid.Length)
  [System.Runtime.InteropServices.Marshal]::Copy($cid, 0, $cidPtr, $cid.Length)
  [System.Runtime.InteropServices.Marshal]::Copy($iid, 0, $iidPtr, $iid.Length)

  $obj = [IntPtr]::Zero
  $result = $createInstance.Invoke($factory, $cidPtr, $iidPtr, [ref]$obj)
  Write-Host "createInstance result: $result, object at $obj"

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

  [System.Runtime.InteropServices.Marshal]::FreeHGlobal($cidPtr)
  [System.Runtime.InteropServices.Marshal]::FreeHGlobal($iidPtr)

  $exitFn = [System.Runtime.InteropServices.Marshal]::GetDelegateForFunctionPointer($exit, [ExitDllFn])
  $exitFn.Invoke() | Out-Null

  Write-Host "PASS: module loads without help, factory registers $classes class(es), and creates an instance"
}
finally {
  [Vst3]::FreeLibrary($h) | Out-Null
}
