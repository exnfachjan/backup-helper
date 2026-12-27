# Fotografiert nur Fenster des OBS-Prozesses aus testenv
param([string]$Prefix)
$t = Resolve-Path "$PSScriptRoot\..\testenv"
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System; using System.Drawing; using System.Collections.Generic; using System.Runtime.InteropServices;
public static class Shot {
  delegate bool P(IntPtr h, IntPtr l); [StructLayout(LayoutKind.Sequential)] struct R { public int l,t,r,b; }
  [DllImport("user32.dll")] static extern bool EnumWindows(P p, IntPtr l);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out R r);
  [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
  [DllImport("user32.dll")] static extern bool SetProcessDPIAware();
  public static void Run(uint pid, string prefix) { SetProcessDPIAware(); int n=0;
    EnumWindows((h,l)=>{ uint p; GetWindowThreadProcessId(h,out p); R r; if(p==pid&&IsWindowVisible(h)&&GetWindowRect(h,out r)&&r.r-r.l>150&&r.b-r.t>100){
      using(var b=new Bitmap(r.r-r.l,r.b-r.t)) using(var g=Graphics.FromImage(b)){ var dc=g.GetHdc(); PrintWindow(h,dc,2); g.ReleaseHdc(dc); b.Save(prefix+(n++)+".png"); } } return true; }, IntPtr.Zero); } }
'@
$p = Get-Process obs64 | Where-Object { $_.Path -like "$t\*" } | Select-Object -First 1
[Shot]::Run($p.Id, "$t\$Prefix")
