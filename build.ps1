param([string]$Dependencies="$PSScriptRoot/private",[switch]$TestsOnly,[string]$Collection,[switch]$Portable)
$ErrorActionPreference="Stop"
Set-Location $PSScriptRoot
function Get-BuildDigest([string]$File){
 $sha=[Security.Cryptography.SHA256]::Create()
 try{return [BitConverter]::ToString($sha.ComputeHash([IO.File]::ReadAllBytes($File))).Replace('-','').ToLowerInvariant()}finally{$sha.Dispose()}
}
$out=[IO.Directory]::CreateDirectory("$PSScriptRoot/out").FullName
$fx="$env:windir/Microsoft.NET/Framework64/v4.0.30319"
$refs=@('/nologo','/codepage:65001','/r:System.Web.Extensions.dll','/r:System.IO.Compression.dll')
foreach($a in 'UIAutomationClient','UIAutomationTypes','WindowsBase'){$refs+="/r:$fx/WPF/$a.dll"}
$cs=@(Get-ChildItem GarageTequila/*.cs -Exclude BundleTest.cs|ForEach-Object FullName)
& "$fx/csc.exe" @refs /define:FIXTURE_ONLY /main:BundleTest "/out:$out/BundleTest.exe" @cs GarageTequila\BundleTest.cs
if($LASTEXITCODE){throw 'Test compilation failed'}
& "$out/BundleTest.exe"
if($LASTEXITCODE){throw 'Fixture suite failed'}
if($TestsOnly){return}
$deps=(Resolve-Path $Dependencies).Path
if(!(Test-Path "$deps/sdk/include/vm6/loader_api.h")){throw 'Missing VM6 SDK'}
if(!$Portable){
foreach($f in 'pins/identity_data_pin.hpp'){
 if(!(Test-Path "$deps/$f")){throw "Missing dependency $f"}
}
cmake -S PackSource -B "$out/pack" -G 'Visual Studio 17 2022' -A x64 "-DPINS=$deps/pins" "-DSDK=$deps/sdk/include"
if($LASTEXITCODE){throw 'Configure failed'}
cmake --build "$out/pack" --config Release --target UltimateVehiclePack
if($LASTEXITCODE){throw 'Pack build failed'}
$pack="$out/pack/Release/UltimateVehiclePack.dll"
}
$bridge="$out/UltimateVehiclesTequila.dll"
Push-Location $out
try{
 foreach($test in 'TestLayout','TestArchiveStartup'){
  cl /nologo /std:c++20 /MT /EHsc "..\GarageTequila\$test.cpp"
  if($LASTEXITCODE){throw $test}
  & "./$test.exe"
  if($LASTEXITCODE){throw $test}
 }
 $flags=@()
 if(Test-Path ..\GarageTequila\TrainerChecks.inc){$flags+='/DGARAGE_TRAINER_DIAGNOSTICS'}
 cl /nologo /std:c++17 /O2 /MT /EHsc /LD @flags "/I$deps/sdk/include" ..\GarageTequila\TequilaPack.cpp /link "/OUT:$bridge"
 if($LASTEXITCODE){throw 'Bridge compilation failed'}
}finally{Pop-Location}
$src=[IO.File]::ReadAllText("$PWD/GarageTequila/Tequila.cs")
$pins=@{dll=$bridge}
$resources=@('/define:PORTABLE_GARAGE')
if(!$Portable){$pins.sync=$pack;$resources=@("/resource:$pack,ClassicPack.dll")}
foreach($item in $pins.GetEnumerator()){
 $hash=Get-BuildDigest $item.Value
 $pattern='Hash\('+$item.Key+'\)=="[0-9a-f]{64}"'
 if([regex]::Matches($src,$pattern).Count -ne 1){throw 'Missing resource pin'}
 $src=$src -replace $pattern,('Hash('+$item.Key+')=="'+$hash+'"')
}
[IO.File]::WriteAllText("$out\Tequila.cs",$src)
$cs=@($cs|Where-Object {$_ -notlike '*\Tequila.cs'})+"$out\Tequila.cs"
$exe="$out/GarageStudio.exe"
& "$fx/csc.exe" @refs /target:winexe /optimize+ "/out:$exe" @cs @resources "/resource:$bridge,UltimateVehiclesTequila.dll" /resource:GarageTequila\hero.png,hero.png
if($LASTEXITCODE){throw 'Garage build failed'}
if($Collection){
 $cfg=[IO.File]::ReadAllBytes((Resolve-Path $Collection).Path)
 $json=[Text.Encoding]::UTF8.GetString($cfg)|ConvertFrom-Json
 if($json.Url -notmatch '^https://' -or !$json.Key -or $json.Key -match '<(D|P|Q)>'){throw 'Use a public collection config'}
 Copy-Item $exe "$out/Garage.exe" -Force
 $writer=[IO.BinaryWriter]::new([IO.File]::OpenWrite("$out/Garage.exe"))
 try{$writer.BaseStream.Position=$writer.BaseStream.Length;$writer.Write($cfg);$writer.Write([int]$cfg.Length);$writer.Write([Text.Encoding]::ASCII.GetBytes("GARAGE01"))}finally{$writer.Dispose()}
}
Get-BuildDigest $exe



