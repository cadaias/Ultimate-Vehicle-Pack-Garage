using System;
using System.IO;
using System.IO.Compression;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Linq;
using System.Threading;
using System.Collections.Generic;
class BundleTest {
 static string upload;static long sent;static bool drop=true,resumed;
 static void Server(TcpListener listener){
 while(true)using(var client=listener.AcceptTcpClient())using(var s=client.GetStream()){
 var r=new StreamReader(s);string name=r.ReadLine().Split(' ')[1].TrimStart('/');
 string line;int a=0,b=-1;
 while(!String.IsNullOrEmpty(line=r.ReadLine()))if(line.ToLowerInvariant().StartsWith("range:")){
 var nums=line.Split('=')[1].Split('-');a=int.Parse(nums[0]);b=int.Parse(nums[1]);}
 byte[] data=File.ReadAllBytes(upload+"\\"+name);
 bool part=b>=0;
 if(!part)b=data.Length-1;
 string header="HTTP/1.1 "+(part?"206 Partial Content\r\nContent-Range: bytes "+a+"-"+b+"/"+data.Length:"200 OK")+"\r\nContent-Length: "+(b-a+1)+"\r\nConnection: close\r\n\r\n";
 var h=Encoding.ASCII.GetBytes(header);s.Write(h,0,h.Length);
 int n=b-a+1;
 if(part){if(a==32768)resumed=true;if(drop&&n>32768){n=32768;drop=false;}sent+=n;}
 s.Write(data,a,n);}}
 static void Pass(bool ok,string label){Garage.Check(ok,label);Console.WriteLine("PASS  "+label);}
 static void Add(ZipArchive z,string path,string value){
 using(var f=new StreamWriter(z.CreateEntry(path).Open()))f.Write(value);}
 static void Main(){
 string dir=Directory.CreateDirectory("fixture-"+Guid.NewGuid()).FullName;
 string src=Directory.CreateDirectory(dir+"\\source").FullName,root=Directory.CreateDirectory(dir+"\\game").FullName,dest=Directory.CreateDirectory(dir+"\\r2").FullName;
 var l=new TcpListener(IPAddress.Loopback,0);l.Start();
 new Thread(()=>Server(l)){IsBackground=true}.Start();
 var c=new Config{Name="Sample",Url="http://127.0.0.1:"+((IPEndPoint)l.LocalEndpoint).Port,Credits="Test",Link="https://example.org/"};
 byte[] car=new byte[17000000];new Random(13).NextBytes(car);
 foreach(var id in Garage.Mods)using(var file=File.Create(src+"\\"+id+"-1.vmod"))using(var z=new ZipArchive(file,ZipArchiveMode.Create)){
 Add(z,"vicemod.json","{\"id\":\"vicemods/"+id+"\",\"version\":\"1\"}");
 switch(id){
 case "mod-menu": Add(z,"native/ViceModsMenu.dll","menu");break;
 case "vehicles-trainer":Add(z,"native/ViceModsVehicles.dll","train");Add(z,"content/vehicles-trainer.json","{}");break;
 case "ultimate-vehicle-pack":Add(z,"native/UltimateVehiclePack.dll","plugin");Add(z,"native/vehicles.json","{}");
 Add(z,"native/archives/vehicle_metadata.rpf","a");Add(z,"native/archives/vehicles_cars_sport.rpf","b");
 using(var f=z.CreateEntry("native/archives/data.rpf").Open())f.Write(car,0,car.Length);break;
 default:foreach(var name in new[]{"vm6-runtime/1.0.0/VM6Runtime.dll","vodka/VODKA.Bootstrap.exe","cnf-larp/CNF-LARP.Bootstrap.exe"})Add(z,"content/"+name,"stub");break;}}
 Garage.Publish(c,src,"1",dest,dir+"\\private.key");
 upload=dest+"\\Upload";var cfg=Garage.Load(dest+"\\CarLauncher.exe");
 Pass(cfg.Local==null&&cfg.Url==c.Url&&Directory.GetFiles(upload,"*.part").Length==5,"Remote launcher and five compressed parts");
 try{Garage.Run(cfg,root,false);throw new Exception("missing game");}catch(IOException ex){Pass(ex.Message.Contains("1.0.2.1"),"Unsupported build refused");}
 File.WriteAllText(root+"\\game_scarlett_master.exe","");
 string vm=root+"\\vicemods";Directory.CreateDirectory(vm);File.WriteAllText(vm+"\\other","safe");
 try{Garage.Run(cfg,root,false);throw new Exception("conflict");}catch(IOException ex){Pass(ex.Message.Contains("existing ViceMods"),"Refused existing installation");}
 File.Delete(vm+"\\other");
 Garage.Run(cfg,root,false);
 Pass(resumed&&sent==Directory.GetFiles(src).Sum(x=>new FileInfo(x).Length),"Resumed authenticated ZIP blocks without redundant payload");
 string trainer=vm+"\\plugins\\vicemods\\vehicles-trainer\\ViceModsVehicles.dll";
 Pass(File.ReadAllBytes(vm+"\\plugins\\vicemods\\ultimate-vehicle-pack\\archives\\data.rpf").SequenceEqual(car)&&File.ReadAllText(trainer)=="train"&&File.Exists(vm+"\\plugins\\vicemods\\mod-menu\\ViceModsMenu.dll")&&File.Exists(vm+"\\loader-support\\vm6-runtime\\1.0.0\\VM6Runtime.dll")&&File.ReadAllText(vm+"\\session\\native-plugins.json").Contains("vm6_mod_query"),"Four-component extraction, registry and multi-block payload");
 string vodka=root+"\\Vodka\\vodka.exe",larp=root+"\\LarpCity\\larp.exe";
 Directory.CreateDirectory(Path.GetDirectoryName(vodka));Directory.CreateDirectory(Path.GetDirectoryName(larp));
 Pass(Garage.Discover(root,"").Length==0,"No runtime found");
 string teq=Path.Combine(dir,"Tequila","tequila-launcher.exe");
 Directory.CreateDirectory(Path.GetDirectoryName(teq));File.WriteAllText(teq,"not a supported launcher");
 Pass(Garage.Discover(root,teq).Single()==teq&&Garage.ResolveFolder(teq,root)==root,"Tequila external folder and saved selection");
 Pass(Garage.RuntimeName("TEQUILA.EXE")=="Tequila"&&Garage.RuntimeName("tequila-launcher.exe")=="Tequila","Tequila runtime names");
 Pass(!Garage.FullGame(root),"An EXE alone cannot identify the full game");
 File.WriteAllText(Path.Combine(root,"common.rpf"),"fixture");
 File.WriteAllText(Path.Combine(root,"data.rpf"),"fixture");
 string configPath=Path.Combine(dir,"launcher-config.json");
 File.WriteAllText(configPath,new System.Web.Script.Serialization.JavaScriptSerializer().Serialize(new {paths=new {gameDir=root,larpExe=Path.Combine(dir,"Tequila","tequila.exe")}}));
 var found=Garage.DetectTequila(configPath);
 Pass(found[0]==root&&found[1]==teq,"Tequila settings resolve the full game and launcher");
 string split=Path.Combine(dir,"Tequila","VehiclePack");
 Garage.PreparePack(root,split,teq);
 Pass(File.Exists(Path.Combine(split,Garage.TitleExe))&&!Garage.FullGame(split)&&Garage.FindGame(split,found[0])==root,"Separate pack folder prepared without confusing it for the game");
 File.WriteAllText(configPath,"broken");
 Pass(Garage.DetectTequila(configPath).All(x=>x==""),"Invalid launcher settings fall back safely");
 string lockFile=Path.Combine(Directory.GetDirectories(root,".garage-*").Single(),"lock");
 using(File.Open(lockFile,FileMode.Open,FileAccess.ReadWrite,FileShare.None))
 Pass(Garage.ActiveInstall(cfg,root),"Concurrent Garage install detected");
 Pass(!Garage.ActiveInstall(cfg,root),"Released lock permits resume");
 string modDir=Path.Combine(dir,"Tequila","mods");
 Pass(Garage.ModFolder(root,teq)==modDir&&!Directory.Exists(modDir),"Preview missing Tequila mods directory without writing");
 string native=Directory.CreateDirectory(Path.Combine(dir,"Tequila","native")).FullName;
 Pass(Garage.ModFolder(root,Path.Combine(native,"tequila.exe"))==modDir,"Native Tequila uses launcher-level mods");
 string pluginRoot=Path.Combine(root,"vicemods","plugins");
 Pass(Garage.ModFolder(root,vodka)==pluginRoot&&Garage.ModFolder(root,larp)==pluginRoot,"Vodka and LarpCity point to the installed VM6 plugins");
 Pass(Garage.ModFolder(root,"custom.exe")=="","No assumed mods path for unsupported executables");
 bool refusedTequila=false;
 try{Garage.LaunchChoice(cfg,root,teq);}catch(Exception ex){refusedTequila=ex.Message.Contains("0.7.2");}
 Pass(refusedTequila&&!Directory.Exists(Path.Combine(dir,"Tequila","mods")),"Unknown Tequila build rejected before writes");
 File.WriteAllText(vodka,"fixture");
 Pass(Garage.Discover(root,"").Single()==vodka,"Vodka detected");
 File.WriteAllText(larp,"fixture");
 Pass(Garage.Discover(root,larp).Length==2&&Garage.Discover(root,larp).First()==larp,"Both detected with saved LarpCity preferred");
  Pass(Garage.ResolveFolder(vodka,"")==root&&Garage.ResolveFolder(larp,"")==root,"Browse resolves nested launchers");
 string game=Path.Combine(root,Garage.TitleExe),custom=Path.Combine(dir,"Custom Launcher.exe");
 File.WriteAllText(custom,"fake");
 Pass(Garage.ResolveFolder(custom,"")==null&&Garage.ResolveFolder(custom,root)==root,"External launcher prompts for a folder or retains chosen game");
 Pass(Garage.LaunchChoice(cfg,root,game).FileName==game&&Garage.LaunchChoice(cfg,root,custom).WorkingDirectory==dir,"Game EXE and custom EXE direct launch settings");
 try{Garage.LaunchChoice(cfg,root,vm+"\\loader-support\\vodka\\VODKA.Bootstrap.exe");throw new Exception("Unexpected managed EXE");}catch(IOException){Pass(true,"Managed file cannot be selected as direct executable");}
 var a=Garage.LaunchChoice(cfg,root,vodka);var b=Garage.LaunchChoice(cfg,root,larp);
 Pass(!a.UseShellExecute&&a.EnvironmentVariables["BBC_MOD_INTIMACY"]=="0","Fresh Vodka protects the frame counter");
 Pass(b.EnvironmentVariables["BBC_MOD_INTIMACY"]==Environment.GetEnvironmentVariable("BBC_MOD_INTIMACY"),"LarpCity preserves inherited BBC preference");
 Pass(a.FileName.EndsWith("VODKA.Bootstrap.exe")&&a.Arguments.Contains("--execute")&&b.FileName.EndsWith("CNF-LARP.Bootstrap.exe")&&!b.Arguments.Contains("--execute")&&File.Exists(b.EnvironmentVariables["VICEMODS_NATIVE_REGISTRY"]),"Both adapter commands and registry verified");
 // Make an independent third-party game directory with one missing trainer config.
 string other=Directory.CreateDirectory(dir+"\\Imported game").FullName;
 File.Copy(game,other+"\\"+Garage.TitleExe);
 string data=other+"\\vicemods";
 foreach(string file in Directory.GetFiles(vm,"*",SearchOption.AllDirectories)){
 string target=data+file.Substring(vm.Length);
 Directory.CreateDirectory(Path.GetDirectoryName(target));File.Copy(file,target);}
 string reg=data+"\\session\\native-plugins.json";
 string customRegistry=File.ReadAllText(reg).Replace("vehicle-pack-standalone","preserve-this-vodka-id");
 File.WriteAllText(reg,customRegistry);
 string missing=data+"\\scripts\\vehicles-trainer.json";
 File.Delete(missing);
 string extra=data+"\\extra.ini",edited=data+"\\plugins\\vicemods\\ultimate-vehicle-pack\\vehicles.json";
 File.WriteAllText(extra,"custom");File.WriteAllText(edited,"custom car config");
 var untouched=Directory.GetFiles(data,"*",SearchOption.AllDirectories).ToDictionary(x=>x,x=>File.GetLastWriteTimeUtc(x));
 string vodka2=other+"\\vodka.exe";File.WriteAllText(vodka2,"sample");
 sent=0;
 Pass(Garage.Existing(cfg,other)&&!Garage.Imported(cfg,other),"Existing setup detected without modifying it");
 Garage.Import(cfg,other);
 Pass(sent==new FileInfo(src+"\\vehicles-trainer-1.vmod").Length&&File.ReadAllText(missing)=="{}","Only missing trainer configuration fetched, no vehicle data");
 Pass(untouched.All(x=>File.GetLastWriteTimeUtc(x.Key)==x.Value)&&File.ReadAllText(reg)==customRegistry&&File.ReadAllText(edited)=="custom car config","Original files, edits, registry and timestamps preserved");
 var boot=Garage.LaunchChoice(cfg,other,vodka2);
 Pass(boot.EnvironmentVariables["BBC_MOD_INTIMACY"]=="0","Imported Vodka protects the frame counter");
 Pass(boot.EnvironmentVariables["VICEMODS_NATIVE_INSTALL_ID"]=="preserve-this-vodka-id"&&boot.EnvironmentVariables["VICEMODS_NATIVE_REGISTRY"]==reg,"Imported Vodka launch keeps original registry and install ID");
 sent=0;Garage.Import(cfg,other);Pass(sent==0,"Repeated import downloads no payload");
 try{Garage.Run(cfg,other,false);throw new Exception("Unprotected");}catch(IOException ex){Pass(ex.Message.Contains("protected"),"Full repair cannot overwrite imports");}
 Garage.Import(cfg,other,true);
 Pass(!File.Exists(missing)&&untouched.All(x=>File.Exists(x.Key))&&!Garage.Imported(cfg,other),"Undo removes only additions");
 Garage.Import(cfg,other);File.WriteAllText(missing,"user changed");
 Garage.Import(cfg,other,true);
 Pass(File.ReadAllText(missing)=="user changed"&&File.ReadAllText(extra)=="custom","Undo retains edited additions and unrelated mods");

 File.Delete(vodka);Pass(Garage.Discover(root,vodka).Single()==larp,"Missing saved path discarded");
 sent=0;Garage.Run(cfg,root,false);Pass(sent==0,"No unchanged payload");
 File.WriteAllText(trainer,"damage");Garage.Run(cfg,root,false);Pass(sent==new FileInfo(src+"\\vehicles-trainer-1.vmod").Length&&File.ReadAllText(trainer)=="train","Repaired trainer without car download");
 Garage.Run(cfg,root,true);Pass(!File.Exists(trainer)&&!Directory.EnumerateFiles(vm,"*",SearchOption.AllDirectories).Any(),"Removed all installed components");
 cfg.Local=Garage.Index(src,"local");cfg.Url=src;
 Garage.Run(cfg,root,false);Pass(File.ReadAllText(trainer)=="train","Local .vmod installation");
 Garage.Run(cfg,root,true);
 }}





