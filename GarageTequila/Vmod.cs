using System;
using System.IO;
using System.IO.Compression;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Security.Cryptography;
using System.Reflection;

public partial class Garage {
 public static readonly string Source=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"packages");
#if FIXTURE_ONLY
 public const string GameHash="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
#else
 public const string GameHash="e95020b2fa4a721db3df59fdecf75621730ac559d8835252f6c3b658d5a08993";
#endif
 public static readonly string[] Mods={"mod-menu","vehicles-trainer","ultimate-vehicle-pack","vm6-loader-support"};
 static readonly string[] Dll={"ViceModsMenu.dll","ViceModsVehicles.dll","UltimateVehiclePack.dll"};
 public class Info { public string id{get;set;} public string version{get;set;} }
 static string Target(int i,string name){
 string prefix="vicemods/";
 if(name.EndsWith("/"))return null;
 if(name=="LICENSE"||name=="CREDITS.md"||name=="README.md"||name.StartsWith("licenses/",StringComparison.Ordinal))
 return prefix+"notices/"+Mods[i]+"/"+name;
 if(i==3)return name.StartsWith("content/",StringComparison.Ordinal)?prefix+"loader-support/"+name.Substring(8):null;
 if(i==1&&name=="content/vehicles-trainer.json")return prefix+"scripts/vehicles-trainer.json";
 return name.StartsWith("native/",StringComparison.Ordinal)?prefix+"plugins/vicemods/"+Mods[i]+"/"+name.Substring(7):null;}
 public static Release Index(string folder,string version){
 folder=Root(folder);
 var release=new Release{Version=version,Archives=new List<Entry>()};
 var names=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
 var plugins=new List<object>();
 for(int i=0;i<Mods.Length;i++){
 var candidates=Directory.GetFiles(folder,Mods[i]+"-*.vmod");
 Check(candidates.Length==1,"Expected one archive for "+Mods[i]);
 var archive=new Entry{Path=Path.GetFileName(candidates[0]),Component=Mods[i],Size=new FileInfo(candidates[0]).Length};
 release.Archives.Add(archive);
 using(var input=File.OpenRead(Safe(folder,archive.Path)))
 using(var z=new ZipArchive(input,ZipArchiveMode.Read)){
 Info info;
 using(var reader=new StreamReader(z.GetEntry("vicemod.json").Open()))info=Json.Deserialize<Info>(reader.ReadToEnd());
 Check(info.id=="vicemods/"+Mods[i]&&archive.Path==Mods[i]+"-"+info.version+".vmod","Wrong manifest in "+archive.Path);
 archive.Member=info.version;
 int count=0;
 foreach(var item in z.Entries){
 string rel=Target(i,item.FullName);if(rel==null)continue;
 Safe(folder,rel);Check(names.Add(rel),"Duplicate target "+rel);
 var e=new Entry{Path=rel,Component=Mods[i],Member=item.FullName,Size=item.Length};
 Log("Checking "+Mods[i]+"    "+(++count)+" / "+z.Entries.Count);
 using(var f=item.Open())using(var h=SHA256.Create()){
 byte[] buffer=new byte[131072];long n=0;int got;
 while((got=f.Read(buffer,0,buffer.Length))>0){
 n+=got;Check(n<=item.Length,"Invalid ZIP size.");h.TransformBlock(buffer,0,got,null,0);
 if(n%67108864<got)Log(Mods[i]+"    "+(n/1048576)+" MiB");}
 Check(n==item.Length,"Truncated ZIP member.");h.TransformFinalBlock(new byte[0],0,0);e.Hash=Hex(h.Hash);}
 release.Files.Add(e);}
 if(i<3){
 var dll=release.Files.Single(x=>x.Path=="vicemods/plugins/"+info.id+"/"+Dll[i]);
 plugins.Add(new {package=info.id,version=info.version,id="main",path=dll.Path,export="vm6_mod_query",abi=1,sha256=dll.Hash,dependsOn=Mods.Take(i).Select(x=>"vicemods/"+x).ToArray()});}
 }}
 foreach(string path in new[]{"loader-support/vm6-runtime/1.0.0/VM6Runtime.dll","loader-support/vodka/VODKA.Bootstrap.exe","loader-support/cnf-larp/CNF-LARP.Bootstrap.exe","plugins/vicemods/ultimate-vehicle-pack/archives/data.rpf","plugins/vicemods/ultimate-vehicle-pack/archives/vehicle_metadata.rpf","plugins/vicemods/ultimate-vehicle-pack/archives/vehicles_cars_sport.rpf","plugins/vicemods/ultimate-vehicle-pack/vehicles.json","scripts/vehicles-trainer.json"})
 Check(names.Contains("vicemods/"+path),"Missing "+path);
 string registry=Json.Serialize(new {schemaVersion=1,installId="vehicle-pack-standalone",profileId="vehicle-pack",game=new {sha256=GameHash,build="1.0.2.1"},plugins=plugins});
 release.Files.Add(new Entry{Path="vicemods/session/native-plugins.json",Inline=registry,Component="Session",Size=Bytes(registry).Length,Hash=Hash(Bytes(registry))});
 return release;}
}
public partial class Garage {
 public static void Emit(Config c,string exe){
 File.Copy(Assembly.GetExecutingAssembly().Location,exe);
 using(var w=new BinaryWriter(File.Open(exe,FileMode.Append))){
 var cfg=Bytes(Json.Serialize(c));w.Write(cfg);w.Write(cfg.Length);w.Write(Bytes("GARAGE01"));}}
 public static void Publish(Config c,string folder,string version,string dest,string key){
 ValidateUrl(c.Url);ValidateUrl(c.Link);c.Url=c.Url.TrimEnd('/')+"/";c.Local=null;
 Check(new[]{c.Name,version,c.Credits,key}.All(x=>!String.IsNullOrWhiteSpace(x)),"Complete all fields.");
 dest=Root(dest);folder=Root(folder);key=Path.GetFullPath(key);Plain(key);
 Check(!Directory.EnumerateFileSystemEntries(dest).Any(),"Choose a new empty output folder.");
 foreach(var dir in new[]{folder,dest})Check(!key.StartsWith(dir+"\\",StringComparison.OrdinalIgnoreCase),"Store the private key separately.");
 using(var rsa=Rsa()){
 if(File.Exists(key))rsa.FromXmlString(File.ReadAllText(key));
 else using(var f=new FileStream(key,FileMode.CreateNew)){var b=Bytes(rsa.ToXmlString(true));f.Write(b,0,b.Length);f.Flush(true);}
 Check(!rsa.PublicOnly&&rsa.KeySize>=2048,"Choose your original private key.");
 c.Key=rsa.ToXmlString(false);
 var release=Index(folder,version);
 string upload=Directory.CreateDirectory(dest+@"\Upload").FullName;
 long total=release.Archives.Sum(a=>a.Size),done=0;
 byte[] buffer=new byte[Chunk];
 foreach(var a in release.Archives){
 using(var file=File.OpenRead(Safe(folder,a.Path)))using(var h=SHA256.Create()){
 Check(file.Length==a.Size,"Archive changed.");
 for(int n;(n=Read(file,buffer,buffer.Length))>0;){
 string hash=Hex(h.ComputeHash(buffer,0,n)),name=hash+".part";
 string outPath=Path.Combine(upload,name);
 if(!File.Exists(outPath))using(var f=new FileStream(outPath,FileMode.CreateNew))f.Write(buffer,0,n);
 a.Blocks.Add(new Block{Hash=hash,Part=name,Size=n,Offset=0});
 done+=n;Progress(done,total);Log("Preparing R2    "+a.Path);}}}
 byte[] data=Bytes(Json.Serialize(release));
 string sig=Convert.ToBase64String(rsa.SignData(data,"SHA256"));
 File.WriteAllBytes(upload+@"\garage.list",Bytes(sig+"\n").Concat(data).ToArray());
 Emit(c,dest+@"\CarLauncher.exe");}}
 // Map ZIP seeks to authenticated compressed blocks. Reuse partial blocks on retry.
 class Parts:Stream {
 Config c;Entry archive;string state;long pos;
 int current=-1; byte[] bytes;
 // Keep a rolling set of verified ZIP blocks. A seek can fetch an evicted block again.
 readonly Queue<string> recent=new Queue<string>();
 void RememberPiece(string path){
 if(recent.Contains(path))return;
 recent.Enqueue(path);
 if(recent.Count>12){
 string old=recent.Dequeue();
 Plain(old);File.Delete(old);
 }
 }
 public Parts(Config cfg,Entry a,string folder){c=cfg;archive=a;state=folder;}
 public override bool CanRead{get{return true;}}
 public override bool CanSeek{get{return true;}}
 public override bool CanWrite{get{return false;}}
 public override long Length{get{return archive.Size;}}
 public override long Position{get{return pos;}set{Check(value>=0,"Invalid seek.");pos=value;}}
 public override long Seek(long d,SeekOrigin origin){Position=checked(d+(origin==SeekOrigin.Begin?0:origin==SeekOrigin.End?Length:pos));return pos;}
 public override void SetLength(long n){throw new NotSupportedException();}
 public override void Write(byte[] b,int o,int n){throw new NotSupportedException();}
 public override void Flush(){}
 public override int Read(byte[] b,int o,int n){
 if(pos>=Length||n==0)return 0;
 int i=(int)(pos/Chunk),start=(int)(pos%Chunk);
 if(i!=current){
 var block=archive.Blocks[i];
 Check(System.Text.RegularExpressions.Regex.IsMatch(block.Hash,@"^[a-f0-9]{64}$")&&block.Size==Math.Min((long)Chunk,Length-(long)i*Chunk),"Invalid block.");
 string tmp=state+"\\"+block.Hash+".piece";
 Plain(tmp);
 if(Digest(tmp)!=block.Hash){
 var item=new Entry{Hash=block.Hash,Path=archive.Component+"   "+(i+1)+" / "+archive.Blocks.Count};
 item.Blocks.Add(block);Download(c,item,tmp,0,0);}
 bytes=File.ReadAllBytes(tmp);Check(Hash(bytes)==block.Hash,"Invalid cached block.");current=i;RememberPiece(tmp);}
 int count=Math.Min(n,bytes.Length-start);Buffer.BlockCopy(bytes,start,b,o,count);pos+=count;return count;}
 }
 class Reader:IDisposable {
 Config c;Release release;string state,active;
 ZipArchive zip;
 public Reader(Config cfg,Release r,string s){c=cfg;release=r;state=s;}
 public void Dispose(){if(zip!=null)zip.Dispose();}
 public void Extract(Entry e,string tmp,long done,long total){
 if(e.Inline!=null)File.WriteAllBytes(tmp,Bytes(e.Inline));
 else {
 if(active!=e.Component){
 Dispose();var archive=release.Archives.Single(x=>x.Component==e.Component);
 Stream input=c.Local==null?(Stream)new Parts(c,archive,state):File.OpenRead(Safe(Root(c.Url),archive.Path));
 try{zip=new ZipArchive(input,ZipArchiveMode.Read);}catch{input.Dispose();throw;}
 active=e.Component;}
 var member=zip.GetEntry(e.Member);
 Check(member!=null&&member.Length==e.Size,"Wrong archive member: "+e.Member);
 using(var f=member.Open())using(var output=new FileStream(tmp,FileMode.Create,FileAccess.Write)){
 var buf=new byte[131072];int n;long written=0;
 while((n=f.Read(buf,0,buf.Length))>0){
 written+=n;Check(written<=e.Size,"Unexpected archive length.");
 output.Write(buf,0,n);
 if(written%Chunk< n){Progress(done+written,total);Log("Extracting    "+e.Member);}}
 Check(written==e.Size,"Incomplete member.");output.Flush(true);}}
 Check(Digest(tmp)==e.Hash,"File verification failed: "+e.Path);}
 }
 public static void VerifyTarget(string root,string state){
 Check(Digest(Safe(root,"game_scarlett_master.exe"))==GameHash,"Select the game folder for build 1.0.2.1. No files installed.");
 string dir=Safe(root,"vicemods");
 if(Directory.Exists(dir)&&(!File.Exists(state+@"\owned")||!Directory.EnumerateFiles(state,"*.json").Any())&&HasFiles(dir))
 throw new IOException("An existing ViceMods setup was found. Use its mod manager or a separate clean installation.");
 Plain(state+@"\owned");File.WriteAllText(state+@"\owned","vehicle-pack-standalone");}
}



