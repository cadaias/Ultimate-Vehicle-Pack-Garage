using System;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;
public partial class Garage {
 public static string LaunchStatus(string events,string renderer){
 int start=events.LastIndexOf("Waiting for adapter",StringComparison.Ordinal);
 if(start>=0)events=events.Substring(start);
 bool rejected=events.Contains("Requires Tequila 0.7.2");
 if(renderer.Contains("host GPU device removed")||renderer.Contains("host GPU failure")){
 string code=renderer.Contains("0x887A002B")||renderer.Contains("0x887a002b")?" (0x887A002B)":"";
 return "Native PC lost the GPU device"+code+". "+(rejected?"The fallback renderer cannot run F5.":"Vehicle menu unavailable.");}
 if(events.Contains("Native title layout not restored"))return "Vehicle menu failed to start. Exit Tequila and relaunch from Garage with Native PC selected.";
 if(rejected)return "The running renderer rejected the pack. Use Tequila 0.7.2 Native PC and game build 1.0.2.1.";
 if(events.Contains("configuration is missing"))return "Trainer configuration missing. Close the game and choose Set up mods.";
 if(events.Contains("Classic title TLS index unavailable"))return "Classic did not provide its game thread data. Vehicle Trainer stopped safely.";
 if(events.Contains("Classic title not found"))return "Classic game image unavailable. Check Tequila build 0.7.2 and game 1.0.2.1.";
 if(events.Contains(" [2] "))return "Vehicle plugin failed. Check mods\\UVP-Tequila\\runtime.log.";
 if(Regex.IsMatch(events,@"UCP_MENU_PUBLISHED configured=\d+ available=[1-9]\d* catalog_ready=1"))return "Vehicles registered. Press F5 in story mode.";
 if(events.LastIndexOf("vehicle natives locked",StringComparison.Ordinal)>events.LastIndexOf("vehicle native backend bound",StringComparison.Ordinal))return "Vehicle Trainer could not identify a required game function. F5 opens but cars are unavailable.";
 if(events.Contains("cars=original data=not-accepted"))return "Tequila selected stock data. No pack vehicles can load in this session.";
 if(events.Contains("available=0 catalog_ready=1"))return "Story mode detected. No pack vehicles registered.";
 if(events.Contains("cars=served data=accepted"))return "Pack data accepted. Waiting for the vehicle catalog.";
 if(events.Contains("VM6 ready with three pack components"))return "Three plugins loaded. Waiting for story mode to register vehicles.";
 if(events.Contains("Waiting for adapter"))return "Tequila detected. Starting the vehicle menu.";
 return "";}
}
public partial class Window {
 string sessionLog;
 long baseline,lastBridge=-1,lastNative=-1;
 DateTime launched;
 static string TailLog(string path,long offset){
 using(var f=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)){
 f.Position=Math.Max(f.Length<offset?0:offset,f.Length-131072);
 using(var reader=new StreamReader(f,Encoding.UTF8))return reader.ReadToEnd();}}
 void MonitorStart(string runtime){
 sessionLog=Path.Combine(Garage.ModFolder(folder,runtime),@"UVP-Tequila\runtime.log");
 baseline=File.Exists(sessionLog)?new FileInfo(sessionLog).Length:0;
 lastBridge=lastNative=-1;launched=DateTime.UtcNow;}
 void MonitorTick(){
 if(busy||sessionLog==null)return;
 try{
 var log=new FileInfo(sessionLog);
 var n=new FileInfo(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),@"app.tequila.launcher\logs\tequila-native.log"));
 long b=log.Exists?log.Length:0,r=n.Exists&&n.LastWriteTimeUtc>=launched?n.Length:0;
 if(b==lastBridge&&r==lastNative)return;
 string status=Garage.LaunchStatus(b>0?TailLog(sessionLog,baseline):"",r>0?TailLog(n.FullName,0):"");
 if(status!="")Report(status);
 lastBridge=b;lastNative=r;
 }catch(IOException){}catch(UnauthorizedAccessException){sessionLog=null;}}
}

