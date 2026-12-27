using System;
using System.IO;
using System.Threading;
using System.Diagnostics;
using System.Windows.Automation;
using System.Collections.Generic;
public partial class Garage {
 // Read before Play, outside the short interval between mod loading and the first archive request.
 // Use normal buffered reads. SequentialScan can evict the pages we want the game to reuse.
 public static long PrepareClassicArchives(string pack){
 Check(!String.IsNullOrWhiteSpace(pack),"Choose the installed vehicle pack first.");
 byte[] buffer=new byte[1024*1024];
 long total=0;
 total+=PrepareArchive(pack,"vehicle_metadata.rpf",80837184L,"e066d8d1d8fdc45417fc6aaf36dde5a766735cef33e9d4100319534e24890557",buffer);
 total+=PrepareArchive(pack,"vehicles_cars_sport.rpf",148430320L,"815240c7cad1c069c601a176d8a0ef7ae2783ec767d969efdcb7f2dfaaedbd61",buffer);
 total+=PrepareArchive(pack,"data.rpf",906682448L,"800b984ea576c19e13e32a916bfb1ffd42619a498a866ff466b58d507d0acaaf",buffer);
 return total;}
 static long PrepareArchive(string root,string name,long size,string hash,byte[] buffer){
 string path=Safe(root,"vicemods/plugins/vicemods/ultimate-vehicle-pack/archives/"+name);
 using(var f=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read,65536,FileOptions.None))
 using(var sha=new System.Security.Cryptography.SHA256Cng()){
 Check(f.Length==size,"Incorrect pack archive size: "+name);
 int n;
 while((n=f.Read(buffer,0,buffer.Length))>0)sha.TransformBlock(buffer,0,n,null,0);
 sha.TransformFinalBlock(buffer,0,0);
 Check(f.Position==size&&BitConverter.ToString(sha.Hash).Replace("-","").Equals(hash,StringComparison.OrdinalIgnoreCase),"Archive verification failed: "+name);
 return size;}}
 static Process RunningAt(string exe){
 foreach(var p in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(exe))){
 try{if(String.Equals(p.MainModule.FileName,exe,StringComparison.OrdinalIgnoreCase))return p;}
 catch(InvalidOperationException){}catch(System.ComponentModel.Win32Exception){}
 p.Dispose();}
 return null;}
 public static bool CheckNativeSelection(string cfg,string game){
 var found=DetectTequila(cfg);
 Check(FullGame(game)&&String.Equals(found[0],Root(game),StringComparison.OrdinalIgnoreCase),"Select the same full game folder in Garage and Tequila.");
 var settings=Json.Deserialize<Dictionary<string,object>>(File.ReadAllText(cfg));
 object launch,engine=null;
 Check(settings.TryGetValue("launch",out launch)&&launch is Dictionary<string,object> &&
 ((Dictionary<string,object>)launch).TryGetValue("engine",out engine)&&("native".Equals(engine)||"classic".Equals(engine)),
 "Select Classic or Native PC in Tequila.");return "classic".Equals(engine);}
 static AutomationElement FindPlay(Process app){
 app.Refresh();
 if(app.HasExited)return null;
 var windows=AutomationElement.RootElement.FindAll(TreeScope.Children,new AndCondition(
 new PropertyCondition(AutomationElement.ProcessIdProperty,app.Id),
 new PropertyCondition(AutomationElement.NameProperty,"TEQUILA")));
 if(windows.Count!=1)return null;
 var window=windows[0];
 if(window==null||window.Current.ProcessId!=app.Id)return null;
 var button=window.FindFirst(TreeScope.Descendants,new AndCondition(
 new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.Button),
 new PropertyCondition(AutomationElement.AutomationIdProperty,"topbar-launch")));
 if(button==null||!button.Current.IsEnabled||!String.Equals(button.Current.Name.Trim(),"Play",StringComparison.OrdinalIgnoreCase))return null;
 return button;}
 public static void CheckPreparedNative(string path){
 Check(Digest(path)=="bb4c1baa52d57f73a6fb9b33044c17c56529d716809ab54d94c2be384b7826e2","Unexpected Native PC build. Check Tequila 0.7.2 before launching.");
 }
 public static string PlayTequila(ProcessStartInfo start,string game,bool probe=false,string pack=null){
 string cfg=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),"app.tequila.launcher","launcher-config.json");
 bool classic=CheckNativeSelection(cfg,game);
 if(classic){
 start.EnvironmentVariables["UVP_TEQUILA_CLASSIC"]="1";
 start.EnvironmentVariables["LARP_TLS_KEEP_INDEX"]="1";
 start.EnvironmentVariables.Remove("LARP_MOD_PE_COMPAT");
 }else start.EnvironmentVariables.Remove("UVP_TEQUILA_CLASSIC");
 string native=Path.Combine(start.WorkingDirectory,@"native\tequila.exe");
 string host=Path.Combine(start.WorkingDirectory,"tequila.exe");
 if(!classic && File.Exists(native))CheckPreparedNative(native);
 Check(RunningAt(native)==null&&RunningAt(host)==null,"Tequila is already running the game. No second game started.");
 using(var existing=RunningAt(start.FileName)){
 Check(probe||existing==null,"Exit Tequila completely, then press Play here to apply mod settings.");}
 using(var app=probe?RunningAt(start.FileName):Process.Start(start)){
 Check(app!=null,"Tequila launcher not found.");
 if(classic&&!probe){
 Log("Preparing Classic vehicle archives before Play...");
 PrepareClassicArchives(pack);}
 var timer=Stopwatch.StartNew();
 while(timer.Elapsed.TotalSeconds<30){
 AutomationElement button=null;
 try{button=FindPlay(app);}catch(ElementNotAvailableException){}catch(InvalidOperationException){}
 object invoker;
 if(button!=null&&button.TryGetCurrentPattern(InvokePattern.Pattern,out invoker)){
 if(probe)return "Found Tequila Play. No game launched.";
 Check(CheckNativeSelection(cfg,game)==classic,"Tequila renderer changed. Reopen Tequila from Garage.");
 Check(RunningAt(native)==null&&RunningAt(host)==null,"Tequila has already started.");
 ((InvokePattern)invoker).Invoke();
 Log("Play sent. Waiting for Tequila to start...");
 timer.Restart();
 while(timer.Elapsed.TotalSeconds<90){
 using(var p=RunningAt(classic?host:native)){if(p!=null)return (classic?"Classic":"Native PC")+" started. Waiting for the vehicle menu.";}
 Thread.Sleep(500);}
 throw new IOException("Play sent once. Tequila has not started yet. Check the Tequila console before retrying.");}
 Thread.Sleep(400);}
 throw new IOException("Tequila's Play button is unavailable. Check for a dialog or update in Tequila.");}}
}

