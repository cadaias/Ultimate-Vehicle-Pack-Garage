using System;
using System.IO;
using System.Linq;
using System.Net;
using System.Text;
using System.Drawing;
using System.Diagnostics;
using System.Collections.Generic;
using System.Security.Cryptography;
using System.Web.Script.Serialization;
using System.Windows.Forms;
using System.Threading.Tasks;
using System.Reflection;

public class Config {
 public Release Local; public string Name,Url,Key,Credits,Link;
}
public class Release {
 public List<Entry> Archives; public string Version;
 public List<Entry> Files=new List<Entry>();
}
public class Entry {
 public string Path,Hash,Component,Inline,Member; public long Size;
 public List<Block> Blocks=new List<Block>();
}
public class Block {
 public string Part,Hash;
 public int Offset,Size;
}
public class Record {
 public string Path,Original,Installed,Pending;
}
public partial class Garage {
 public static Action<string> Log=s=>{};
 static JavaScriptSerializer Json {get{return new JavaScriptSerializer{MaxJsonLength=67108864};}}
 static byte[] Bytes(string s){return Encoding.UTF8.GetBytes(s);}
 static string Hex(byte[] b){return BitConverter.ToString(b).Replace("-","").ToLowerInvariant();}
 public static string Hash(byte[] b){using(var h=SHA256.Create())return Hex(h.ComputeHash(b));}
 static string Digest(string p){
 if(!File.Exists(p)){Check(!Directory.Exists(p),"Expected a file at "+p);return null;}
 using(var h=SHA256.Create())using(var f=File.OpenRead(p))return Hex(h.ComputeHash(f));}
 public static void Check(bool b,string s){if(!b)throw new IOException(s);}
 static void Plain(string p){
 try{Check((File.GetAttributes(p)&FileAttributes.ReparsePoint)==0,"Links and junctions are unsupported: "+p);}
 catch(FileNotFoundException){}catch(DirectoryNotFoundException){}}
 static string Root(string p){
 Check(!String.IsNullOrWhiteSpace(p),"Choose a folder.");
 p=Path.GetFullPath(p).TrimEnd('\\');
 Check(p.Length>2&&!p.StartsWith(@"\\")&&Directory.Exists(p),"Choose an existing local folder below the drive root.");
 for(var d=new DirectoryInfo(p);d!=null;d=d.Parent)Plain(d.FullName);
 return p;}
 static string Safe(string root,string rel){
 Check(!String.IsNullOrEmpty(rel)&&!rel.StartsWith(".garage-",StringComparison.OrdinalIgnoreCase),"Reserved or empty path.");
 foreach(string n in rel.Split('/')){
 Check(n.Length>0&&n.TrimEnd(' ','.')==n&&n.IndexOfAny(Path.GetInvalidFileNameChars())<0&&
 !System.Text.RegularExpressions.Regex.IsMatch(n,@"^(CON|PRN|AUX|NUL|COM[0-9¹²³]|LPT[0-9¹²³]) *(\.|$)",System.Text.RegularExpressions.RegexOptions.IgnoreCase|System.Text.RegularExpressions.RegexOptions.CultureInvariant),"Unsafe path: "+rel);
 root=Path.Combine(root,n);Plain(root);}
 return root;}
 public static IEnumerable<string> Scan(string dir){
 foreach(string p in Directory.EnumerateFileSystemEntries(dir)){
 Plain(p);
 if(Directory.Exists(p)){foreach(string f in Scan(p))yield return f;}
 else yield return p;}}
 public static bool Suspect(string p){
 string s=p.Replace('\\','/').ToLowerInvariant();
 return new[]{".rpf",".exe",".dll",".asi",".pak",".bin",".bat",".cmd",".ps1",".msi",".key",".pem",".pfx","/update/","/x64/","/original/","gta6","gtavi","playgtav","socialclub","/common/data/"}.Any(x=>s.Contains(x));}
 public static void ValidateUrl(string s){
 Uri u;
 Check(Uri.TryCreate(s,UriKind.Absolute,out u)&&(u.Scheme=="https"||(u.Scheme=="http"&&u.IsLoopback))&&u.UserInfo==""&&u.Query==""&&u.Fragment=="","Use an HTTPS address without query parameters.");}
 static RSACryptoServiceProvider Rsa(){
 var r=new RSACryptoServiceProvider(3072,new CspParameters(24){Flags=CspProviderFlags.CreateEphemeralKey});r.PersistKeyInCsp=false;return r;}
 const int Chunk=16*1024*1024;
 const int Limit=512*1024*1024;
 static int Read(Stream f,byte[] b,int count){
 int i=0,n;while(i<count&&(n=f.Read(b,i,count-i))>0)i+=n;return i;}
 public static void Pack(Config c,string version,string src,string trainer,string carPrefix,string trainerPrefix,string dest,string key,Func<string[],bool> approve,int partLimit=Limit){
 Check(partLimit>=Chunk&&partLimit<=Limit,"Invalid part size.");
 src=Root(src);dest=Root(dest);key=Path.GetFullPath(key);
 ValidateUrl(c.Url);ValidateUrl(c.Link);c.Url=c.Url.TrimEnd('/')+"/";
 Check(new[]{c.Name,version,c.Credits}.All(x=>!String.IsNullOrWhiteSpace(x)),"Enter name, version and credits.");
 Check(!Directory.EnumerateFileSystemEntries(dest).Any(),"Choose an empty output folder.");
 trainer=Root(trainer);
 var names=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
 var files=new List<Tuple<string,Entry>>();
 foreach(string dir in new[]{src,trainer,dest})
 Check(!key.StartsWith(dir+"\\",StringComparison.OrdinalIgnoreCase),"Keep the private key outside both sources and output.");
 Check(!(src+"\\").StartsWith(trainer+"\\",StringComparison.OrdinalIgnoreCase)&&!(trainer+"\\").StartsWith(src+"\\",StringComparison.OrdinalIgnoreCase),"Choose separate source folders.");
 foreach(bool cars in new[]{true,false}){
 string folder=cars?src:trainer, component=cars?"Car pack":"Trainer";
 string prefix=(cars?carPrefix:trainerPrefix).Trim().Replace('\\','/');
 Check(!prefix.StartsWith("/"),"Use relative destinations.");
 prefix=prefix.TrimEnd('/');
 Check(!dest.StartsWith(folder+"\\",StringComparison.OrdinalIgnoreCase),"Output must be outside both sources.");
 int before=files.Count;
 foreach(string file in Scan(folder).OrderBy(x=>x,StringComparer.OrdinalIgnoreCase)){
 Check(!new[]{".key",".pfx",".pem"}.Contains(Path.GetExtension(file).ToLowerInvariant()),"Remove key files from your source.");
 string rel=(prefix==""?"":prefix+"/")+file.Substring(folder.Length+1).Replace('\\','/');
 Safe(dest,rel);
 Check(names.Add(rel),"Both components target "+rel);
 files.Add(Tuple.Create(file,new Entry{Path=rel,Component=component}));}
 Check(files.Count>before,component+" folder is empty.");}
 foreach(string rel in names){
 for(int j=rel.IndexOf('/');j>=0;j=rel.IndexOf('/',j+1))
 Check(!names.Contains(rel.Substring(0,j)),"File and folder conflict at "+rel);}
 var warnings=files.Where(x=>Suspect("/"+x.Item2.Path)).Select(x=>x.Item2.Component+"   "+x.Item2.Path).ToArray();
 if(warnings.Length>0&&!approve(warnings))throw new OperationCanceledException();
 using(var rsa=Rsa()){
 if(File.Exists(key))rsa.FromXmlString(File.ReadAllText(key));
 else using(var f=new FileStream(key,FileMode.CreateNew)){var bytes=Bytes(rsa.ToXmlString(true));f.Write(bytes,0,bytes.Length);f.Flush(true);}
 Check(!rsa.PublicOnly&&rsa.KeySize>=2048,"Choose the original private signing key.");
 c.Key=rsa.ToXmlString(false);
 var release=new Release{Version=version};
 string upload=Directory.CreateDirectory(dest+@"\Upload").FullName;
 long packed=0,packSize=files.Sum(x=>new FileInfo(x.Item1).Length);
 var buffer=new byte[Chunk];
 FileStream part=null;
 var blocks=new List<Block>();
 Action finish=()=>{
 if(part==null)return;
 string tmp=part.Name;part.Dispose();part=null;
 string name=Digest(tmp)+".part";
 if(File.Exists(upload+"\\"+name))File.Delete(tmp);else File.Move(tmp,upload+"\\"+name);
 foreach(var b in blocks)b.Part=name;blocks.Clear();};
 try{
 foreach(var pair in files){
 string path=pair.Item1;
 var e=pair.Item2;
 Log(e.Component+"    "+(release.Files.Count+1)+" / "+files.Count+"    "+e.Path);
 using(var f=File.OpenRead(path))using(var h=SHA256.Create())using(var bh=SHA256.Create()){
 int n;
 while((n=Read(f,buffer,Chunk))>0){
 if(f.Length>Chunk)Log(e.Path+"    "+(f.Position/1048576)+" / "+(f.Length/1048576)+" MiB");
 if(part!=null&&part.Length+n>partLimit)finish();
 if(part==null)part=new FileStream(upload+@"\building.tmp",FileMode.CreateNew);
 var b=new Block{Offset=(int)part.Position,Size=n,Hash=Hex(bh.ComputeHash(buffer,0,n))};
 h.TransformBlock(buffer,0,n,null,0);part.Write(buffer,0,n);packed+=n;Progress(packed,packSize);
 blocks.Add(b);e.Blocks.Add(b);}
 h.TransformFinalBlock(new byte[0],0,0);e.Hash=Hex(h.Hash);}
 release.Files.Add(e);}
 finish();}
 finally{if(part!=null)part.Dispose();}
 byte[] data=Bytes(Json.Serialize(release));
 Check(data.Length<63000000,"File list too large.");
 string sig=Convert.ToBase64String(rsa.SignData(data,"SHA256"));
 File.WriteAllBytes(upload+@"\garage.list",Bytes(sig+"\n").Concat(data).ToArray());
 string exe=dest+@"\CarLauncher.exe";
 File.Copy(Assembly.GetExecutingAssembly().Location,exe);
 using(var writer=new BinaryWriter(File.Open(exe,FileMode.Append))){
 var cfg=Bytes(Json.Serialize(c));writer.Write(cfg);writer.Write(cfg.Length);writer.Write(Bytes("GARAGE01"));}
 }}
 public static Config Load(string path){
 using(var r=new BinaryReader(File.OpenRead(path))){
 r.BaseStream.Seek(-12,SeekOrigin.End);int n=r.ReadInt32();
 if(Encoding.ASCII.GetString(r.ReadBytes(8))!="GARAGE01")return null;
 r.BaseStream.Seek(-12-n,SeekOrigin.End);return Json.Deserialize<Config>(Encoding.UTF8.GetString(r.ReadBytes(n)));}}

 static HttpWebResponse Get(string url,long start,long end){
 var q=(HttpWebRequest)WebRequest.Create(url);
 q.Timeout=30000;q.ReadWriteTimeout=30000;q.UserAgent="Garage/1.0";
 q.CachePolicy=new System.Net.Cache.RequestCachePolicy(System.Net.Cache.RequestCacheLevel.NoCacheNoStore);
 if(end>=0)q.AddRange(start,end);
 HttpWebResponse r;
 try{r=(HttpWebResponse)q.GetResponse();}catch(WebException ex){if(ex.Response!=null)ex.Response.Close();throw;}
 if(r.ResponseUri.Scheme!="https"&&!r.ResponseUri.IsLoopback){r.Close();throw new IOException("Insecure redirect.");}
 return r;}
 static Release Fetch(Config c){
 ValidateUrl(c.Url);
 using(var r=Get(c.Url+"garage.list",-1,-1))using(var s=r.GetResponseStream())using(var m=new MemoryStream()){
 byte[] buf=new byte[65536];int n;
 while((n=s.Read(buf,0,buf.Length))>0){m.Write(buf,0,n);Check(m.Length<64000000,"Oversize list.");}
 var raw=m.ToArray();int i=Array.IndexOf(raw,(byte)10);
 Check(i>0&&i<4096,"Invalid release list.");
 var data=new byte[raw.Length-i-1];Buffer.BlockCopy(raw,i+1,data,0,data.Length);
 using(var rsa=Rsa()){
 rsa.FromXmlString(c.Key);
 Check(rsa.VerifyData(data,"SHA256",Convert.FromBase64String(Encoding.ASCII.GetString(raw,0,i))),"Release signature rejected.");}
 return Json.Deserialize<Release>(Encoding.UTF8.GetString(data));}}
 static void Download(Config c,Entry e,string tmp,long done,long size){
 Plain(tmp);
 using(var f=new FileStream(tmp,FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None)){
 byte[] buf=new byte[Math.Min(Chunk,Math.Max(0,e.Blocks.Select(x=>x.Size).DefaultIfEmpty().Max()))];long pos=0;
 long total=e.Blocks.Sum(x=>(long)x.Size);
 using(var h=SHA256.Create()){
 foreach(var b in e.Blocks){
 Check(b.Size>0&&b.Size<=Chunk&&b.Offset>=0&&b.Offset<=Limit-b.Size&&System.Text.RegularExpressions.Regex.IsMatch(b.Part,@"^[0-9a-f]{64}\.part$"),"Invalid block.");
 bool ok=false;
 for(int t=0;t<4;t++){
 f.Position=pos;int got=Read(f,buf,b.Size);
 if(got==b.Size){
 if(Hex(h.ComputeHash(buf,0,got))==b.Hash){ok=true;break;}
 f.SetLength(pos);f.Position=pos;got=0;}
 if(t==3)break;
 try{
 long start=b.Offset+got;
 using(var r=Get(c.Url+b.Part,start,b.Offset+b.Size-1))using(var s=r.GetResponseStream()){
 if(r.StatusCode==HttpStatusCode.PartialContent){
 Check((r.Headers["Content-Range"]??"").StartsWith("bytes "+start+"-"),"Wrong download range.");}
 else Check(start==0&&r.StatusCode==HttpStatusCode.OK,"Hosting must support HTTP byte ranges.");
 while(got<b.Size){
 int n=s.Read(buf,0,Math.Min(65536,b.Size-got));
 if(n==0)throw new EndOfStreamException("Download interrupted.");
 f.Write(buf,0,n);got+=n;}}}
 catch(Exception ex){
 if(!(ex is IOException||ex is WebException)||t==2)throw;
 Log("Retrying    "+e.Path);System.Threading.Thread.Sleep(400*(t+1));}}
 Check(ok,"Damaged download. Retry to resume.");pos+=b.Size;if(size>0)Progress(done+pos,size);
 Log(e.Path+"    "+(pos/1048576)+" / "+(total/1048576)+" MiB");}
 f.SetLength(pos);f.Flush(true);}}
 Check(Digest(tmp)==e.Hash,"File verification failed: "+e.Path);}
 static void Commit(string tmp,string target){
 Plain(target);
 if(File.Exists(target))File.Replace(tmp,target,null);else File.Move(tmp,target);}
 static void Save(string path,Record rec){
 string tmp=path+".new";Plain(tmp);
 using(var f=new FileStream(tmp,FileMode.Create,FileAccess.Write)){
 var b=Bytes(Json.Serialize(rec));f.Write(b,0,b.Length);f.Flush(true);}
 Commit(tmp,path);}
 static string Id(string path){return Hash(Bytes(path.ToUpperInvariant()));}
 public static Action<long,long> Progress=(a,b)=>{};
 static string State(Config c,string root){return Root(root)+@"\.garage-"+Id(c.Key).Substring(0,16);}
 public static string Installed(Config c,string root){
 try{
 string marker=State(c,root)+@"\ready";
 return File.Exists(marker)?File.ReadAllText(marker):"";
 }catch{return "";}}
 public static ProcessStartInfo Game(Config c,string root,string exe){
 root=Root(root);
 Check(Installed(c,root)!="","Install or repair both components before playing.");
 exe=Path.GetFullPath(exe);
 Check(exe.StartsWith(root+"\\",StringComparison.OrdinalIgnoreCase)&&exe.EndsWith(".exe",StringComparison.OrdinalIgnoreCase),"Select the original game EXE inside the game folder.");
 string rel=exe.Substring(root.Length+1).Replace('\\','/');
 Check(File.Exists(Safe(root,rel))&&!File.Exists(State(c,root)+"\\"+Id(rel)+".json")&&!String.Equals(exe,Assembly.GetExecutingAssembly().Location,StringComparison.OrdinalIgnoreCase),"Choose the existing game executable, outside the mod files.");
 return new ProcessStartInfo(exe){UseShellExecute=false,WorkingDirectory=Path.GetDirectoryName(exe)};}
 public static string Run(Config c,string root,bool remove){
 root=Root(root);
 string state=root+@"\.garage-"+Id(c.Key).Substring(0,16);
 Plain(state);
 if(remove&&!Directory.Exists(state))return "No installation found in this folder.";
 Directory.CreateDirectory(state);Plain(state+@"\lock");
 using(var locker=new FileStream(state+@"\lock",FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None)){
 Check(!Imported(c,root),"Imported setup protected. Use Check missing or Undo import.");
 Log(remove?"Reading backups":"Verifying signed release");
 var release=remove?new Release():(c.Local??Fetch(c));
 bool bundle=release.Archives!=null;
 if(bundle){
 Check(Mods.All(x=>release.Files.Any(e=>e.Component==x))&&release.Archives.Count==4,"Incomplete four-component release.");
 VerifyTarget(root,state);
 long missing=release.Files.Where(x=>!File.Exists(Safe(root,x.Path))).Sum(x=>x.Size);
 long reserve=missing+1073741824L+(c.Local==null?release.Archives.Sum(x=>Math.Min(x.Size,13L*Chunk)):0);
 if(missing>0&&!Directory.EnumerateFiles(state,"*.piece").Any())Check(new DriveInfo(Path.GetPathRoot(root)).AvailableFreeSpace>=reserve,"Allow at least "+Math.Ceiling(reserve/1073741824d)+" GiB free on the game drive.");}
 using(var reader=new Reader(c,release,state)){
 var wanted=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
 foreach(var e in release.Files){
 Safe(root,e.Path);Check(wanted.Add(e.Path),"Duplicate path.");}
 if(!remove&&!bundle)Check(release.Files.Any(x=>x.Component=="Trainer")&&release.Files.Any(x=>x.Component=="Car pack"),"This release needs both the car pack and trainer.");
 string marker=state+@"\ready";Plain(marker);File.Delete(marker);
 long done=0,total=bundle?release.Files.Sum(e=>e.Size):release.Files.Sum(e=>e.Blocks.Sum(b=>(long)b.Size));
 Progress(0,total);
 int count=0,changed=0,restored=0;
 foreach(var e in release.Files){
 string path=Safe(root,e.Path),baseName=state+"\\"+Id(e.Path),meta=baseName+".json",bak=baseName+".bak",tmp=baseName+".download";
 Plain(meta);Plain(bak);Plain(tmp);
 Log(e.Component+"    "+(++count)+" / "+wanted.Count+"    "+e.Path);
 string actual=Digest(path);
 Record rec=File.Exists(meta)?Json.Deserialize<Record>(File.ReadAllText(meta)):null;
 if(rec==null){
 rec=new Record{Path=e.Path,Original=actual};
 if(actual!=null){
 if(File.Exists(bak))Check(Digest(bak)==actual,"Unexpected backup for "+e.Path);
 else{
 string staging=bak+".new";Plain(staging);
 File.Copy(path,staging,true);Check(Digest(staging)==actual,"Backup failed.");File.Move(staging,bak);}}
 Save(meta,rec);}
 Check(String.Equals(rec.Path,e.Path,StringComparison.OrdinalIgnoreCase)&&Digest(bak)==rec.Original,"Backup missing or damaged: "+e.Path);
 if(actual!=e.Hash){
 if(bundle)reader.Extract(e,tmp,done,total);else Download(c,e,tmp,done,total);
 Directory.CreateDirectory(Path.GetDirectoryName(path));Safe(root,e.Path);
 Check(Digest(path)==actual,"File changed during download. Retry.");
 rec.Pending=e.Hash;Save(meta,rec);Commit(tmp,path);changed++;}
 else if(File.Exists(tmp))File.Delete(tmp);
 if(rec.Installed!=e.Hash||rec.Pending!=null){rec.Installed=e.Hash;rec.Pending=null;Save(meta,rec);}
 done+=bundle?e.Size:e.Blocks.Sum(b=>(long)b.Size);Progress(done,total);
 }
 foreach(string meta in Directory.GetFiles(state,"*.json")){
 Plain(meta);var rec=Json.Deserialize<Record>(File.ReadAllText(meta));
 if(wanted.Contains(rec.Path))continue;
 string path=Safe(root,rec.Path),baseName=state+"\\"+Id(rec.Path),bak=baseName+".bak",tmp=baseName+".download";
 Check(baseName+".json"==meta,"Unexpected installation record.");Plain(bak);Plain(tmp);
 Log("Restoring    "+rec.Path);
 string now=Digest(path);
 if(now!=rec.Original){
 if(now!=null&&now!=rec.Installed&&now!=rec.Pending){
 string saved=state+@"\Recovered";Plain(saved);Directory.CreateDirectory(saved);
 File.Copy(path,saved+"\\"+Guid.NewGuid().ToString("N")+"-"+Path.GetFileName(path));}
 if(rec.Original==null)File.Delete(path);
 else{
 Check(Digest(bak)==rec.Original,"Backup missing or damaged: "+rec.Path);
 Directory.CreateDirectory(Path.GetDirectoryName(path));File.Copy(bak,tmp,true);
 Check(Digest(tmp)==rec.Original,"Recovery copy failed.");Commit(tmp,path);}
 restored++;}
 File.Delete(tmp);File.Delete(meta);File.Delete(bak);}
 foreach(var piece in Directory.GetFiles(state,"*.piece")){
 Plain(piece);if(System.Text.RegularExpressions.Regex.IsMatch(Path.GetFileName(piece),@"^[a-f0-9]{64}\.piece$"))File.Delete(piece);}
 if(remove)File.Delete(state+@"\owned");
 if(!remove)File.WriteAllText(marker,release.Version);
 string result=remove?"Uninstalled. Restored or removed "+restored+" files.":"Version "+release.Version+" verified. "+changed+" files installed or repaired.";
 if(Directory.Exists(state+@"\Recovered"))result+=" Modified files saved in "+state+@"\Recovered";
 return result;}}}
}


class ActionButton:Button {
 protected override void OnPaint(PaintEventArgs e){
 if(Enabled){base.OnPaint(e);return;}
 e.Graphics.Clear(Color.FromArgb(39,48,62));
 TextRenderer.DrawText(e.Graphics,Text,Font,ClientRectangle,Color.FromArgb(145,157,171),TextFormatFlags.HorizontalCenter|TextFormatFlags.VerticalCenter);}
}
public partial class Window:Form {
 readonly Color lime=Color.FromArgb(255,147,64), surface=Color.FromArgb(39,48,62), muted=Color.FromArgb(168,180,191);
 Label status,percent;
 Panel line;
 Button play,install,stop;

 Config c;
 string prefs;
 bool busy;
 volatile bool cancel;
 List<Control> inputs=new List<Control>();
 T Put<T>(T item,int x,int y,int w,int h) where T:Control {
 item.SetBounds(x,y,w,h); Controls.Add(item);return item;}
 Label Title(string s,int x,int y,int w,int h,float size,Color color,bool bold=false){
 return Put(new Label{UseMnemonic=false,AutoEllipsis=true,Text=s,Font=new Font("Segoe UI",size,bold?FontStyle.Bold:FontStyle.Regular),ForeColor=color,BackColor=Color.Transparent},x,y,w,h);}
 Button Btn(string text,int x,int y,int w,Action click,bool bright=false,int h=40){
 var b=Put(new ActionButton{FlatStyle=FlatStyle.Flat,Text=text,Font=new Font("Segoe UI",10,FontStyle.Bold),BackColor=bright?lime:surface,ForeColor=bright?BackColor:Color.White,Cursor=Cursors.Hand},x,y,w,h);
 b.FlatAppearance.BorderSize=0;b.FlatAppearance.MouseOverBackColor=bright?Color.FromArgb(255,179,107):Color.FromArgb(55,63,73);
 b.Click+=(o,e)=>{try{click();}catch(Exception ex){Report(ex.Message);}};
 inputs.Add(b);return b;}
 TextBox Field(string label,int x,int y,int w,int browse=0){
 Title(label,x,y,w,23,9,muted,true);
 var t=Put(new TextBox{Font=new Font("Segoe UI",11),BackColor=surface,ForeColor=Color.White,BorderStyle=BorderStyle.FixedSingle},x,y+24,w-(browse==0?0:93),30);inputs.Add(t);
 if(browse!=0)Btn("Browse",x+w-85,y+22,85,()=>{
 if(browse==1){using(var d=new FolderBrowserDialog{Description=label,SelectedPath=t.Text})if(d.ShowDialog()==DialogResult.OK)t.Text=d.SelectedPath;}
 else using(var d=new SaveFileDialog{Title="Select an existing key or name a new key",Filter="Private key|*.key",OverwritePrompt=false,FileName="cars.key"})if(d.ShowDialog()==DialogResult.OK)t.Text=d.FileName;},false,31);
 return t;}
 void Report(string s){
 if(InvokeRequired){if(cancel)throw new OperationCanceledException();BeginInvoke(new Action<string>(Report),s);return;}
 status.Text=s;}
 void Progress(long n,long total){
 if(InvokeRequired){BeginInvoke(new Action<long,long>(Progress),n,total);return;}
 int p=total<=0?0:(int)(100.0*n/total);
 percent.Text=p+"%";line.Width=(c==null?748:868)*p/100;}
 async void Work(Func<string> action){
 cancel=false;busy=true;foreach(var i in inputs)i.Enabled=false;
 stop.Visible=true;stop.Enabled=true;Progress(0,1);
 try{Report(await Task.Run(action));Progress(1,1);}
 catch(OperationCanceledException){Report(c==null?"Build stopped. Choose a fresh output folder to retry.":"Stopped. Install again to resume.");}
 catch(Exception ex){Report(ex.Message);MessageBox.Show(this,ex.Message,"Could not finish",MessageBoxButtons.OK,MessageBoxIcon.Warning);}
 finally{busy=false;stop.Visible=false;foreach(var i in inputs)i.Enabled=true;RefreshState();}}
 bool Warn(string[] files){
 return (bool)Invoke(new Func<bool>(()=>MessageBox.Show(this,"Review "+files.Length+" possible game, executable or sensitive files. Include only trusted, redistributable mod files.\n\n"+String.Join("\n",files.Take(15))+(files.Length>15?"\n… and "+(files.Length-15)+" more":"")+"\n\nInclude these files?",
 "Review both components",MessageBoxButtons.YesNo,MessageBoxIcon.Warning,MessageBoxDefaultButton.Button2)==DialogResult.Yes));}
 void Creator(){
 var name=Field("Collection name",36,118,493);
 var ver=Field("Release version",549,118,235);
 name.Text="Ultimate Vehicle Pack";ver.Text="0.1.7";
 var src=Field("Package folder   /   Four compressed .vmod files",36,180,748,1);
 src.Text=Garage.Source;
 Title("01   Vehicle pack       02   Trainer       03   Mod menu       04   Loader support",36,257,748,36,11,lime,true);
 var dest=Field("Empty output folder",36,304,364,1);
 var key=Field("Private signing key  ·  reuse for updates",420,304,364,2);
 var url=Field("Cloudflare R2   /   Public HTTPS folder URL",36,366,748);
 var credits=Field("Credits",36,428,364);
 var link=Field("Original mod URL",420,428,364);
 credits.Text="Vice Mods and vehicle contributors · See installed notices";link.Text="https://vicemods6.com/";
 Btn("Build for R2",36,504,214,()=>{
 var cfg=new Config{Name=name.Text.Trim(),Credits=credits.Text.Trim(),Link=link.Text.Trim(),Url=url.Text.Trim()};
 string v=ver.Text.Trim(),s=src.Text,d=dest.Text,k=key.Text;
 if(k==""){Report("Choose a private key path.");return;}
 if(MessageBox.Show(this,"The packages contain native code, game-derived data and proprietary assets. Check distribution rights before uploading. Build local files only?","Review packages",MessageBoxButtons.YesNo)!=DialogResult.Yes)return;
 Work(()=>{Garage.Publish(cfg,s,v,d,k);return "Built CarLauncher.exe and Upload in "+d;});},true,46);
 Title("Signed release    /    16 MiB parts    /    No automatic upload",272,517,508,26,10,muted);}
 public Window(Config cfg){
 c=cfg;bool pack=c==null;
 Text=pack?"Garage  /  Release builder":c.Name+"  /  Garage";
 Font=new Font("Segoe UI",10);BackColor=Color.FromArgb(14,20,29);ForeColor=Color.White;
 AutoScaleMode=AutoScaleMode.None;AutoScroll=true;StartPosition=FormStartPosition.CenterScreen;
 ClientSize=pack?new Size(820,660):new Size(940,680);FormBorderStyle=FormBorderStyle.FixedSingle;MaximizeBox=false;DoubleBuffered=true;
 if(pack)Title("G A R A G E      /      "+(pack?"S T U D I O":c.Local!=null?"L O C A L":"C O L L E C T I O N"),36,23,400,23,9,lime,true);
 if(pack)Title(pack?"Build a release":c.Name,33,49,pack?520:413,pack?56:101,pack?24:26,Color.White,true);
 int y=pack?575:482;
 Put(new Panel{BackColor=surface},36,y,pack?748:868,5);
 line=Put(new Panel{BackColor=lime},36,y,0,5);line.BringToFront();
 status=Title(pack?"Keep the private key outside the output and package folders.":"Close the game before installing. Repair replaces local edits.",36,y+16,pack?540:640,43,10,muted);
 percent=Title("",pack?587:707,y+16,197,30,10,lime,true);percent.TextAlign=ContentAlignment.TopRight;
 stop=Btn("Stop",pack?588:702,y+10,88,()=>{cancel=true;stop.Enabled=false;Report("Stopping after this operation…");},false,33);stop.Visible=false;stop.BringToFront();
 using(var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream("hero.png"))
 using(var art=Image.FromStream(stream))banner=new Bitmap(art);
 FormClosed+=(s,e)=>{banner.Dispose();tips.Dispose();};
 if(pack)Creator();else Player();
 RefreshState();
 Garage.Log=Report;Garage.Progress=Progress;
 FormClosing+=(o,e)=>{if(busy){e.Cancel=true;cancel=true;Report("Stopping after the current operation…");}};}

 protected override void OnPaintBackground(PaintEventArgs e){
 base.OnPaintBackground(e);
 var g=e.Graphics;
 if(c!=null){Background(g);return;}
 if(banner!=null){
 g.SetClip(new Rectangle(0,0,820,106));
 g.InterpolationMode=System.Drawing.Drawing2D.InterpolationMode.HighQualityBicubic;
 g.DrawImage(banner,255,-43,565,188);
 using(var brush=new System.Drawing.Drawing2D.LinearGradientBrush(new Rectangle(254,0,250,106),BackColor,Color.Transparent,0f))g.FillRectangle(brush,254,0,250,106);
 g.ResetClip();}}
 [STAThread] static void Main(){
 Application.EnableVisualStyles();ServicePointManager.SecurityProtocol=SecurityProtocolType.Tls12;
 Application.Run(new Window(Garage.Load(Assembly.GetExecutingAssembly().Location)));}
}










