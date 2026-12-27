using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Reflection;
using System.Diagnostics;
public partial class Garage {
 const string Bridge="UltimateVehiclesTequila.dll";
 public static string TequilaHome(string runtime){
 var dir=new DirectoryInfo(Path.GetDirectoryName(runtime));
 if(dir.Name.Equals("native",StringComparison.OrdinalIgnoreCase)&&Path.GetFileName(runtime).Equals("tequila.exe",StringComparison.OrdinalIgnoreCase))dir=dir.Parent;
 return Root(dir.FullName);}
 public static string ModFolder(string pack,string runtime){
 switch(RuntimeName(runtime)){
 case "Tequila":return Safe(TequilaHome(runtime),"mods");
 case "Vodka":case "LarpCity":return String.IsNullOrEmpty(pack)?"":Safe(Root(pack),"vicemods/plugins");
 default:return "";}}
 public static string SetupMods(Config config,string pack,string runtime){
 string name=RuntimeName(runtime);
 if(name==null)return "";
 Check(!ActiveInstall(config,pack),"Wait for installation to finish first.");
 // Resolve and verify the adapter, without starting the game or launcher.
 ForRuntime(config,pack,runtime);
 return name=="Tequila"?"Tequila plugin and session verified. Refresh Mods in Tequila.":"Verified "+name+" adapter and VM6 plugins."; }
 static ProcessStartInfo ConnectTequila(string root,string runtime){
 string host=TequilaHome(runtime),launcher=Safe(host,"tequila-launcher.exe");
 string mods=ModFolder(root,runtime);
 Check(!(host+"\\").StartsWith(root+"\\",StringComparison.OrdinalIgnoreCase),"Keep Tequila outside the game directory.");
 Check(Digest(launcher)=="d4d9155c04c88062fb52b1246ed2aaa2cfcc869fda59bc34b051cce0dc1ccde3"&&File.Exists(Safe(host,"tequila.exe")),"Choose the Tequila 0.7.2 Windows launcher.");
 Check(Digest(Safe(root,"vicemods/loader-support/vm6-runtime/1.0.0/VM6Runtime.dll"))=="dc20e48b2960ddd25735e13179a427022d0f77c278731c3c13190d1ade495505","Unexpected VM6 version.");
 var orig=Json.Deserialize<Dictionary<string,object>>(File.ReadAllText(Safe(root,Registry)));
 string ident=(string)orig["installId"],profile=(string)orig["profileId"];
 Check(System.Text.RegularExpressions.Regex.IsMatch(ident,@"\A[a-zA-Z0-9_-]{1,100}\z")&&((Dictionary<string,object>)orig["game"])["sha256"].ToString()==GameHash,"Wrong session or build.");
 const string syncPath="vicemods/plugins/vicemods/ultimate-vehicle-pack/UltimateVehiclePackClassic.dll";
 byte[] sync;
#if PORTABLE_GARAGE
 // Use the verified plugin installed by the collection, never bundle game-derived tables.
 string existing=Safe(root,syncPath);
 string upstream=Safe(root,"vicemods/plugins/vicemods/ultimate-vehicle-pack/UltimateVehiclePack.dll");
 sync=File.ReadAllBytes(File.Exists(existing)?existing:upstream);
 string digest=Hash(sync);
 Check(digest=="f1a009f69e286f4e9e85e892e2f7236abfaba20279f3c9f75a82c1eae4a54a17" ||
       digest=="50d930621b0acc60c1581fb4c250b6d9f53e2e9aa991cdfb3c317981f9bebf4e","Unexpected local pack plugin.");
#else
 using(var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream("ClassicPack.dll"))
 using(var buf=new MemoryStream()){stream.CopyTo(buf);sync=buf.ToArray();}
 Check(Hash(sync)=="50d930621b0acc60c1581fb4c250b6d9f53e2e9aa991cdfb3c317981f9bebf4e","Classic vehicle plugin damaged.");
#endif
 var plugins=new List<object>();
 string[] hashes={"d8c98a257d59750c9964622ee9fda558fed8d81fa53217cd81af9b9c6bdfb817","7bf77e32dbdedc7649dcd51a1ca6163fc6c326e161c20cbfceeaf1951661a5ea","f1a009f69e286f4e9e85e892e2f7236abfaba20279f3c9f75a82c1eae4a54a17"};
 for(int i=0;i<hashes.Length;i++){
 string rel="vicemods/plugins/vicemods/"+Mods[i]+"/"+Dll[i];
 Check(Digest(Safe(root,rel))==hashes[i],"Unsupported version of "+Dll[i]);
 if(i==2){rel=syncPath;hashes[i]=Hash(sync);}
 plugins.Add(new {package="vicemods/"+Mods[i],version=new[]{"0.4.0","0.3.0","0.1.7"}[i],id="main",path=rel,export="vm6_mod_query",abi=1,sha256=hashes[i],dependsOn=Mods.Take(i).Select(x=>"vicemods/"+x).ToArray()});}
 Func<byte[]> serialize=()=>Bytes(Json.Serialize(new {schemaVersion=1,installId=ident,profileId=profile,game=new{sha256=GameHash,build="1.0.2.1"},plugins=plugins}));
 var registry=serialize();
 // Trainer 0.3.0 checks the container SizeOfImage separately from VM6 title bounds.
 // Native has two extra sections. Keep the original exception-table and title bounds.
 const string nativePath="vicemods/plugins/vicemods/vehicles-trainer/ViceModsVehiclesNative.dll";
 var variant=File.ReadAllBytes(Safe(root,"vicemods/plugins/vicemods/vehicles-trainer/ViceModsVehicles.dll"));
 const int sizeField=0x83f0-0xc00;
 Check(Hash(variant)==hashes[1] && BitConverter.ToInt32(variant,sizeField)==0xb06d000,"Unexpected trainer layout.");
 BitConverter.GetBytes(0xb073000).CopyTo(variant,sizeField);
 Check(Hash(variant)=="aca0328f7b64204245faa0b0facdd68f316bb1b15aa09d0832509715acd58dd0","Native PC trainer mismatch.");
 plugins[1]=new {package="vicemods/"+Mods[1],version="0.3.0",id="main",path=nativePath,export="vm6_mod_query",abi=1,sha256=Hash(variant),dependsOn=Mods.Take(1).Select(x=> "vicemods/"+x).ToArray()};
 var nativeRegistry=serialize();
 byte[] dll;
 using(var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream(Bridge))
 using(var buf=new MemoryStream()){stream.CopyTo(buf);dll=buf.ToArray();}
 Check(Hash(dll)=="0dab15f9dc2144fefafcc29ec94a39a0e6ae0e7836e2921e196b0b5689179330","Damaged Tequila bridge.");
 const string script="vicemods/scripts/vehicles-trainer.json";
 string trainer=Safe(root,script);
 Check(Digest(trainer)=="30ae4857eb1d5e120add1e454b1be7df6d236a5ee6a486dfa822dc92e5f10208","Vehicle Trainer settings missing or modified. Check the pack before connecting.");
 var paths=new List<string>{Safe(root,"vicemods/session/uvp-tequila.json"),Safe(mods,"UVP-Tequila/session.txt")};
 var data=new List<byte[]>{registry,Bytes(root+"\n"+ident+"\n"+Hash(registry)+"\n")};
 paths.Add(Safe(root,syncPath));data.Add(sync);
 paths.Add(Safe(root,nativePath));data.Add(variant);
 paths.Add(Safe(root,"vicemods/session/uvp-native.json"));data.Add(nativeRegistry);
 paths.Add(Safe(mods,"UVP-Tequila/native.txt"));data.Add(Bytes(root+"\n"+ident+"\n"+Hash(nativeRegistry)+"\n"));
 // The native title and launcher have different directories from the pack.
 const string menu="scripts/vicemods/menu/vehicles-trainer.json";
 foreach(string target in new[]{Safe(root,menu),Safe(host,menu),Safe(host,"native/"+menu)}){
 if(!target.Equals(trainer,StringComparison.OrdinalIgnoreCase)){paths.Add(target);data.Add(File.ReadAllBytes(trainer));}}
 paths.Add(Safe(mods,Bridge));data.Add(dll);
 for(int i=0;i<paths.Count;i++)Check(!Directory.Exists(paths[i])&&(!File.Exists(paths[i])||Digest(paths[i])==Hash(data[i])),"Already configured differently. Left unchanged: "+paths[i]);
 Directory.CreateDirectory(Safe(root,"vicemods/diagnostics/tequila"));
 var created=new List<string>();
 try{
 for(int i=0;i<paths.Count;i++){
 if(File.Exists(paths[i]))continue;
 Directory.CreateDirectory(Path.GetDirectoryName(paths[i]));
 using(var f=File.Open(paths[i],FileMode.CreateNew,FileAccess.Write,FileShare.None)){
 created.Add(paths[i]);f.Write(data[i],0,data[i].Length);}}
 for(int i=0;i<paths.Count;i++)Check(Digest(paths[i])==Hash(data[i]),"Installation changed during setup.");
 }catch{foreach(var p in created)File.Delete(p);throw;}
 // Keep VM6 off the D3D12 present queue. Scope this to the child launcher.
 var start=new ProcessStartInfo(launcher){UseShellExecute=false,WorkingDirectory=host};
 start.EnvironmentVariables["VM6_EXTERNAL_WINDOW"]="1";
 // Keep the native title layout stable while Tequila discovers mods.
 start.EnvironmentVariables["LARP_MOD_PE_COMPAT"]="0";
 return start;
 }
}



