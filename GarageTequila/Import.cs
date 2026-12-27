using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.IO.Compression;
using System.Security.Cryptography;

public partial class Garage {
 const string Registry="vicemods/session/native-plugins.json";
 public class PluginInfo {public string path,package,sha256;}
 public class SessionInfo {public string installId;public PluginInfo[] plugins;}
 public static bool Imported(Config c,string root){
 return Directory.Exists(root)&&File.Exists(State(c,root)+@"\import.mode");}
 public static bool Existing(Config c,string root){
 if(!Directory.Exists(root))return false;
 string state=State(c,root);
 if(File.Exists(state+@"\import.mode"))return true;
 if(File.Exists(state+@"\ready")||Directory.Exists(state)&&Directory.EnumerateFiles(state,"*.json").Any())return false;
 string dir=Safe(root,"vicemods");
 return Directory.Exists(dir)&&(File.Exists(ImportPath(root,Registry))||Directory.EnumerateFiles(dir).Any()||Directory.EnumerateDirectories(dir).Any(HasFiles));}
 static bool HasFiles(string dir){
 if((File.GetAttributes(dir)&FileAttributes.ReparsePoint)!=0)return true;
 return Directory.EnumerateFiles(dir).Any()||Directory.EnumerateDirectories(dir).Any(HasFiles);}
 // Existing vehicle streams can live on a second drive. Never write through the junction.
 static string ScanPath(string root,string rel){
 const string prefix="vicemods/plugins/vicemods/ultimate-vehicle-pack/stream/";
 if(!rel.StartsWith(prefix,StringComparison.Ordinal))return ImportPath(root,rel);
 string parent=Safe(root,"vicemods/plugins/vicemods/ultimate-vehicle-pack");
 string path=Safe(Path.Combine(parent,"stream"),rel.Substring(prefix.Length));
 if(File.Exists(path))return path;
 return ImportPath(root,rel);}
 static string ImportPath(string root,string rel){
 Check(rel.StartsWith("vicemods/",StringComparison.Ordinal),"Unexpected import destination.");
 return Safe(root,rel);}
 static void ReadSession(string root,Dictionary<string,string> pins,string[] pending=null){
 string reg=ImportPath(root,Registry);
 var session=Json.Deserialize<SessionInfo>(File.ReadAllText(reg));
 Check(session!=null&&!String.IsNullOrWhiteSpace(session.installId)&&session.plugins!=null,"Keep using your existing mod manager. The registry is incomplete.");
 pins["installId"]=session.installId;
 for(int i=0;i<3;i++){
 string rel="vicemods/plugins/vicemods/"+Mods[i]+"/"+Dll[i];
 Check(pins.ContainsKey(rel)&&session.plugins.Any(p=>p.package=="vicemods/"+Mods[i]&&p.path==rel&&string.Equals(p.sha256,pins[rel],StringComparison.OrdinalIgnoreCase)),
 "Registry mismatch for "+Mods[i]+". Registry preserved. Continue using your existing mod manager.");}
 foreach(var p in session.plugins){
 if(pending!=null&&pending.Contains(p.path)&&pins.ContainsKey(p.path)&&string.Equals(pins[p.path],p.sha256,StringComparison.OrdinalIgnoreCase))continue;
 Check(p.path.StartsWith("vicemods/plugins/",StringComparison.Ordinal)&&!String.IsNullOrEmpty(p.sha256)&&string.Equals(Digest(ImportPath(root,p.path)),p.sha256,StringComparison.OrdinalIgnoreCase),"Existing plugin differs from the registry. Check "+p.package+" in your mod manager.");
 pins[p.path]=p.sha256.ToLowerInvariant();}}
 static Dictionary<string,string> Pins(string state){
 string file=state+@"\import.pins";Plain(file);
 return Json.Deserialize<Dictionary<string,string>>(File.ReadAllText(file));}
 static void ClearImportCache(string state){
 foreach(string f in Directory.GetFiles(state,"*.piece")){
 if(System.Text.RegularExpressions.Regex.IsMatch(Path.GetFileName(f),@"^[a-f0-9]{64}\.piece$")){Plain(f);File.Delete(f);}}
 foreach(string suffix in new[]{"import.tmp","import.pins.new"}){string f=state+"\\"+suffix;Plain(f);File.Delete(f);}}
 static string UndoImport(string root,string state){
 int removed=0,kept=0;
 foreach(string record in Directory.GetFiles(state,"*.added")){
 Plain(record);var rec=Json.Deserialize<Record>(File.ReadAllText(record));
 Check(record==state+"\\"+Id(rec.Path)+".added"&&rec.Installed!=null,"Invalid import record.");
 string dest=ImportPath(root,rec.Path);
 Log("Checking added file    "+rec.Path);
 if(File.Exists(dest)){
 if(Digest(dest)==rec.Installed){File.Delete(dest);removed++;}
 else kept++;}
 File.Delete(record);}
 ClearImportCache(state);
 foreach(string item in new[]{"import.pins","import.mode"}){string file=state+"\\"+item;Plain(file);File.Delete(file);}
 return "Import undone. Removed "+removed+" additions. Kept "+kept+" edited additions and all original files.";}
 // Use a matching local archive when available. Only verified extracted bytes can be installed.
 static bool TryCached(Release release,Entry e,string tmp){
 if(e.Inline!=null)return false;
 string name=release.Archives.Single(a=>a.Component==e.Component).Path;
 if(Path.GetFileName(name)!=name||!name.EndsWith(".vmod",StringComparison.OrdinalIgnoreCase))return false;
 try{
 if(!File.Exists(Path.Combine(Source,name)))return false;
 using(var input=File.OpenRead(Safe(Root(Source),name)))
 using(var zip=new ZipArchive(input,ZipArchiveMode.Read)){
 var member=zip.GetEntry(e.Member);
 if(member==null||member.Length!=e.Size)return false;
 using(var src=member.Open())using(var dst=new FileStream(tmp,FileMode.Create,FileAccess.Write)){
 byte[] buffer=new byte[131072];long left=e.Size;
 while(left>0){int n=src.Read(buffer,0,(int)Math.Min(left,buffer.Length));if(n==0)return false;
 dst.Write(buffer,0,n);left-=n;}
 if(src.ReadByte()!=-1)return false;}}
 return Digest(tmp)==e.Hash;
 }catch(IOException){return false;}catch(InvalidDataException){return false;}catch(UnauthorizedAccessException){return false;}}
 public static string Import(Config c,string folder,bool undo=false){
 string root=Root(folder),state=State(c,root);Plain(state);
 Check(!undo||Imported(c,root),"No import to undo.");
 Directory.CreateDirectory(state);Plain(state+@"\lock");
 using(var guard=new FileStream(state+@"\lock",FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None)){
 string marker=state+@"\ready",mode=state+@"\import.mode",pinFile=state+@"\import.pins",tmp=state+@"\import.tmp";
 foreach(string p in new[]{marker,mode,pinFile,tmp})Plain(p);
 Check(!Directory.EnumerateFiles(state,"*.json").Any(),"This folder is managed by a regular installation.");
 if(undo){File.Delete(marker);return UndoImport(root,state);}
 Check(Existing(c,root),"Select an existing ViceMods setup.");
 Check(Digest(Safe(root,TitleExe))==GameHash,"Select the game folder for build 1.0.2.1.");
 Log("Checking release list");
 Release r=c.Local??Fetch(c);
 Check(r.Archives!=null&&r.Archives.Count==4&&Mods.All(m=>r.Archives.Any(a=>a.Component==m))&&r.Files.Any(e=>e.Path==Registry),"Incomplete release.");
 var pins=new Dictionary<string,string>(StringComparer.OrdinalIgnoreCase);
 var seen=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
 var missing=new List<Entry>();int preserved=0,hits=0,modified=0;
 long total=r.Files.Sum(e=>e.Size),done=0;
 foreach(var e in r.Files){
 Check(seen.Add(e.Path),"Duplicate import destination.");
 string dest=ScanPath(root,e.Path);
 Log("Scanning "+seen.Count+" / "+r.Files.Count+"    "+e.Path);
 string actual=Digest(dest);
 if(actual==null)missing.Add(e);
 else{
 preserved++;done+=e.Size;
 if(actual!=e.Hash)modified++;}
 if(e.Path==Registry)pins[e.Path]=actual??e.Hash;
 else if(e.Path.EndsWith(".dll",StringComparison.OrdinalIgnoreCase)||e.Path.EndsWith(".exe",StringComparison.OrdinalIgnoreCase)){
 Check(actual==null||actual==e.Hash,"Different binary preserved: "+e.Path+". Keep using your existing mod manager.");
 pins[e.Path]=e.Hash;}
 Progress(done,total);}
 Check(!missing.Any(e=>e.Path==Registry),"Existing plugin registry is missing. Use the original mod manager to restore it.");
 ReadSession(root,pins,missing.Select(x=>x.Path).ToArray());
 Check(new DriveInfo(Path.GetPathRoot(root)).AvailableFreeSpace>=missing.Sum(x=>x.Size)+64L*1024*1024,"Insufficient room for missing files.");
 if(!File.Exists(mode))using(File.Create(mode)){}
 File.Delete(state+@"\owned");
 File.Delete(marker);
 using(var reader=new Reader(c,r,state)){
 foreach(var e in missing){
 string path=ImportPath(root,e.Path);
 string record=state+"\\"+Id(e.Path)+".added";Plain(record);
 Log("Adding missing file    "+e.Path);
 if(c.Local==null&&File.Exists(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"use-local-archive-cache"))&&TryCached(r,e,tmp))hits++;
 else reader.Extract(e,tmp,done,total);
 Directory.CreateDirectory(Path.GetDirectoryName(path));ImportPath(root,e.Path);
 // Move without overwrite, even if a mod manager created the file during download.
 File.Move(tmp,path);
 Save(record,new Record{Path=e.Path,Installed=e.Hash});
 done+=e.Size;Progress(done,total);}}
 Check(Digest(ImportPath(root,Registry))==pins[Registry],"Registry changed during import. Scan again.");
 ReadSession(root,pins);
 string staging=pinFile+".new";Plain(staging);File.WriteAllText(staging,Json.Serialize(pins));Commit(staging,pinFile);
 ClearImportCache(state);File.WriteAllText(marker,r.Version);
 return "Kept "+preserved+" existing files ("+modified+" different). Added "+missing.Count+" missing files"+(hits>0?" ("+hits+" from disk)":"")+".";}}
}


