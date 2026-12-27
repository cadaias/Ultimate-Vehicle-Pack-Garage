using System;
using System.IO;
using System.Linq;
using System.Diagnostics;
using System.Collections.Generic;
public partial class Garage {
 public static string RuntimeName(string exe){
 switch(Path.GetFileName(exe??"").ToLowerInvariant()){
 case "vodka.exe":return "Vodka";
 case "larp.exe":return "LarpCity";
 case "tequila-launcher.exe":case "tequila.exe":return "Tequila";
 default:return null;}}
 public static string[] Discover(string folder,string saved){
 var paths=new List<string>();
 if(!Directory.Exists(folder)||folder.StartsWith(@"\\")||!Path.IsPathRooted(folder))return paths.ToArray();
 var root=Root(folder);
 Action<string> add=path=>{
 if(!String.IsNullOrWhiteSpace(path)&&!path.StartsWith(@"\\")&&Path.IsPathRooted(path)&&RuntimeName(path)!=null&&File.Exists(path)&&!paths.Contains(path,StringComparer.OrdinalIgnoreCase))paths.Add(path);};
 add(saved);
#if !FIXTURE_ONLY
 add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory),"tequila-win64","tequila-launcher.exe"));
#endif
 foreach(string sub in new[]{"","Vodka","LarpCity","Larp","cnf-larp","bin","release","runtime","runtimes","launchers","tools","vicemods/plugins/vicemods"}){
 string parent=Path.Combine(root,sub);
 foreach(string child in new[]{"","Vodka","LarpCity","Larp","cnf-larp","bin","release"}){
 string dir=Path.Combine(parent,child);
 if(!Directory.Exists(dir))continue;
 foreach(string file in new[]{"vodka.exe","larp.exe","tequila-launcher.exe"})add(Path.Combine(dir,file));}}
 return paths.ToArray();}
 static string VerifiedPath(Config c,string root,string rel){
 string file=Safe(root,rel),record=State(c,root)+"\\"+Id(rel)+".json";
 if(Imported(c,root)){
 var hashes=Pins(State(c,root));
 Check(hashes.ContainsKey(rel)&&Digest(file)==hashes[rel],"Imported file changed. Check missing files before Play.");
 return file;}
 Check(File.Exists(record),"Missing installation record. Run repair.");
 var rec=Json.Deserialize<Record>(File.ReadAllText(record));
 Check(rec.Path==rel&&rec.Installed!=null&&Digest(file)==rec.Installed,"Run repair before launching. Changed file: "+rel);
 return file;}
 public static ProcessStartInfo ForRuntime(Config c,string folder,string runtime){
 string root=Root(folder);
 Check(Installed(c,root)!="","Finish installation before playing.");
 runtime=Path.GetFullPath(runtime);
 string name=RuntimeName(runtime);
 Check(name!=null&&!runtime.StartsWith(@"\\")&&File.Exists(runtime),"Select a local vodka.exe, larp.exe or tequila-launcher.exe.");
 Plain(runtime);
 string title=Safe(root,"game_scarlett_master.exe");
 Check(Digest(title)==GameHash,"Game build changed. Expected 1.0.2.1.");
 string registry=VerifiedPath(c,root,"vicemods/session/native-plugins.json");
 if(Imported(c,root))ReadSession(root,Pins(State(c,root)));
 for(int i=0;i<3;i++)VerifiedPath(c,root,"vicemods/plugins/vicemods/"+Mods[i]+"/"+Dll[i]);
 if(name=="Tequila"){
 VerifiedPath(c,root,"vicemods/loader-support/vm6-runtime/1.0.0/VM6Runtime.dll");
 return ConnectTequila(root,runtime);}
 bool vodka=name=="Vodka";
 string boot=VerifiedPath(c,root,"vicemods/loader-support/"+(vodka?"vodka/VODKA.Bootstrap.exe":"cnf-larp/CNF-LARP.Bootstrap.exe"));
 string args="--runtime \""+runtime+"\" --title \""+title+"\" --";
 if(vodka)args+=" run \""+title+"\" --execute";
 var p=new ProcessStartInfo(boot,args){UseShellExecute=false,WorkingDirectory=Path.GetDirectoryName(runtime)};
 p.EnvironmentVariables["VICEMODS_PLAY_MODE"]="modded";
 p.EnvironmentVariables["VICEMODS_GAME_ROOT"]=root;
 p.EnvironmentVariables["VICEMODS_NATIVE_INSTALL_ID"]=Imported(c,root)?Pins(State(c,root))["installId"]:"vehicle-pack-standalone";
 p.EnvironmentVariables["VICEMODS_NATIVE_REGISTRY"]=registry;
 p.EnvironmentVariables["VICEMODS_NATIVE_PLUGIN_ROOT"]=Path.Combine(root,@"vicemods\plugins");
 p.EnvironmentVariables["LARP_GAME_DIR"]=root;
 // Keep BBC pause compensation from claiming GET_FRAME_COUNT before Vehicle Trainer.
 if(vodka)p.EnvironmentVariables["BBC_MOD_INTIMACY"]="0";
 return p;}
}



