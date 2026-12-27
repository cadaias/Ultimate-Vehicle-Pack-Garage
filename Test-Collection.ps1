$ErrorActionPreference="Stop"
Add-Type -AssemblyName System.Web.Extensions
[Net.ServicePointManager]::SecurityProtocol=[Net.SecurityProtocolType]::Tls12
$exe="$PSScriptRoot\out\Garage.exe"
$a=[Reflection.Assembly]::LoadFrom($exe)
if($a.GetManifestResourceNames() -contains "ClassicPack.dll"){throw 'Unexpected embedded pack'}
$c=[Garage]::Load($exe)
$r=[Garage].GetMethod('Fetch',[Reflection.BindingFlags]'NonPublic,Static').Invoke($null,@($c))
if($r.Archives.Count -ne 4){throw 'Collection incomplete'}
"Signed list verified: $($r.Version)"
$dir=[IO.Directory]::CreateDirectory("$PSScriptRoot\out\feed-test").FullName
foreach($archive in $r.Archives){
 $s=[Activator]::CreateInstance([Garage].GetNestedType("Parts",[Reflection.BindingFlags]::NonPublic),@($c,$archive,$dir))
 try{
  foreach($off in @(0,($archive.Size-1))){$s.Position=$off;if($s.ReadByte() -lt 0){throw "Missing block"}}
  "Verified first and last blocks: $($archive.Path) ($($archive.Size) bytes)"
 }finally{$s.Dispose()}
}
