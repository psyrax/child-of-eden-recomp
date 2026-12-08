# Turn package debug mode on or off for the eden UWP package (IPackageDebugSettings, the API Visual
# Studio uses). While on, the Process Lifetime Manager does not suspend the app when its window is
# not visible (locked or minimized desktop), so runs can be measured over ssh. Revert with -Off.
param([switch]$Off, [string]$Name = 'EdenXbox.Recomp')
$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
[ComImport, Guid("F27C3930-8029-4AD1-94E3-3DBA417810C1"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
public interface IPackageDebugSettings {
  int EnableDebugging([MarshalAs(UnmanagedType.LPWStr)] string packageFullName,
                      [MarshalAs(UnmanagedType.LPWStr)] string debuggerCommandLine, IntPtr environment);
  int DisableDebugging([MarshalAs(UnmanagedType.LPWStr)] string packageFullName);
}
[ComImport, Guid("B1AEC16F-2383-4852-B0E9-8F0B1DC66B4D")]
public class PackageDebugSettings {}
public static class EdenPackageDebug {
  public static int Set(string fullName, bool on) {
    var s = (IPackageDebugSettings)new PackageDebugSettings();
    return on ? s.EnableDebugging(fullName, null, IntPtr.Zero) : s.DisableDebugging(fullName);
  }
}
'@
$pkg = Get-AppxPackage $Name
if (-not $pkg) { throw "package $Name is not registered" }
$hr = [EdenPackageDebug]::Set($pkg.PackageFullName, -not $Off)
"package debug mode $(if ($Off) {'off'} else {'on'}) for $($pkg.PackageFullName): hr=0x{0:X8}" -f $hr
