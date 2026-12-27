using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Windows.Forms;
public partial class Garage {
 public static bool FullGame(string dir){
 try{return !String.IsNullOrWhiteSpace(dir)&&Path.IsPathRooted(dir)&&!dir.StartsWith(@"\\")&&new[]{TitleExe,"common.rpf","data.rpf"}.All(x=>File.Exists(Path.Combine(dir,x)));}catch{return false;}}
 public static string[] DetectTequila(string config){
 string game="",exe="";
 try{
 if(File.Exists(config)&&new FileInfo(config).Length<1048576){
 var settings=Json.Deserialize<Dictionary<string,object>>(File.ReadAllText(config));
 object v;
 if(settings.TryGetValue("paths",out v)&&v is Dictionary<string,object>)settings=(Dictionary<string,object>)v;
 if(settings.TryGetValue("gameDir",out v)&&FullGame(v as string))game=Root((string)v);
 if(settings.TryGetValue("larpExe",out v)&&v is string&&Path.IsPathRooted((string)v)&&!((string)v).StartsWith(@"\\")&&RuntimeName((string)v)=="Tequila"){
 var dir=new DirectoryInfo(Path.GetDirectoryName((string)v));
 if(dir.Name.Equals("native",StringComparison.OrdinalIgnoreCase))dir=dir.Parent;
 var path=Safe(Root(dir.FullName),"tequila-launcher.exe");
 if(File.Exists(path))exe=path;}
 }}catch(Exception){}
 return new[]{game,exe};}
 public static string FindGame(string saved,string configured){
 if(FullGame(saved))return saved;
 if(FullGame(configured))return configured;
 var games=new List<string>();
 foreach(var drive in DriveInfo.GetDrives()){
 try{if(drive.DriveType!=DriveType.Fixed||!drive.IsReady)continue;
 foreach(var rel in new[]{@"Games\Grand Theft Auto VI\game",@"Grand Theft Auto VI\game",@"SteamLibrary\steamapps\common\Grand Theft Auto VI\game",@"Program Files (x86)\Steam\steamapps\common\Grand Theft Auto VI\game"}){
 string p=Path.Combine(drive.Name,rel);if(FullGame(p))games.Add(p);}
 }catch(IOException){}catch(UnauthorizedAccessException){}}
 return games.Count==1?games[0]:"";}
 public static bool ActiveInstall(Config config,string path){
 if(!Directory.Exists(path))return false;
 try{string f=Path.Combine(State(config,path),"lock");if(!File.Exists(f))return false;
 using(File.Open(f,FileMode.Open,FileAccess.Read,FileShare.ReadWrite))return false;}
 catch(IOException){return true;}catch(UnauthorizedAccessException){return true;}}
 public static void PreparePack(string game,string pack,string launcher){
 Check(FullGame(game)&&Digest(Safe(Root(game),TitleExe))==GameHash,"Choose the full game folder for build 1.0.2.1.");
 if(String.Equals(game,pack,StringComparison.OrdinalIgnoreCase))return;
 Check(RuntimeName(launcher)=="Tequila"&&File.Exists(launcher),"Separate pack storage requires Tequila.");
 Check(Path.GetFileName(pack).Equals("VehiclePack",StringComparison.OrdinalIgnoreCase),"Select a dedicated VehiclePack folder.");
 string parent=Root(Path.GetDirectoryName(pack));
 string target=Safe(parent,"VehiclePack");
 Directory.CreateDirectory(target);
 string title=Safe(target,TitleExe);
 if(!File.Exists(title))File.Copy(Safe(game,TitleExe),title,false);
 Check(Digest(title)==GameHash,"Different game build already present in VehiclePack.");}
}
public partial class Window {
 string game="",detected="";
 Label gameLabel;
 Button packButton;
 Timer watcher;
 string PackFor(string exe){
 return Path.Combine(Garage.TequilaHome(exe),"VehiclePack");}
 void ShowModPath(){
 try{
 string mods=Garage.ModFolder(folder,selected);
 modPath.Text=mods==""?"Choose Tequila, Vodka or LarpCity":mods;
 modTitle.Text=mods==""?"Mods folder":Directory.Exists(mods)?"Mods folder   /   Found":"Mods folder   /   Create during setup";
 tips.SetToolTip(modPath,mods);
 }catch(Exception err){modTitle.Text="Check mods folder";modPath.Text=err.Message;tips.SetToolTip(modPath,err.Message);}}
 void SetupOnly(){
 string path=folder,app=selected,source=game;
 Work(()=>{Garage.PreparePack(source,path,app);return Garage.SetupMods(c,path,app);});}
 void AutoSelect(){
 string last=File.Exists(prefs)?File.ReadAllText(prefs):"";
 if(!Directory.Exists(last)||last.StartsWith(@"\\")||!Path.IsPathRooted(last))last="";
 var found=Garage.DetectTequila(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),"app.tequila.launcher","launcher-config.json"));
 detected=found[1];
 string prior=File.Exists(prefs+".game")?File.ReadAllText(prefs+".game"):"";
 game=Garage.FindGame(Garage.FullGame(last)?last:prior,found[0]);
 string runtime="";
 if(last!=""){
 folder=last;
 if(File.Exists(GamePref()))runtime=File.ReadAllText(GamePref());
 if(!File.Exists(runtime))runtime="";}
 if(runtime=="")runtime=detected;
 if(runtime==""&&game!=""){
 var candidates=Garage.Discover(game,"");
 if(candidates.Length==1)runtime=candidates[0];}
 bool separate=Garage.RuntimeName(runtime)=="Tequila";
 string dest=separate&&last!=""&&Path.GetFileName(last).Equals("VehiclePack",StringComparison.OrdinalIgnoreCase)?last:
 separate&&last==""?PackFor(runtime):game;
 LoadFolder(dest,runtime,false);}
 void ChooseGame(){
 string path=PickFolder();if(path==null)return;
 bool follows=folder==game||folder=="";
 game=path;LoadFolder(follows?game:folder,selected);}
 void ChoosePack(){
 if(Garage.RuntimeName(selected)!="Tequila"){LoadFolder(game,selected);return;}
 using(var dlg=new FolderBrowserDialog{Description="Choose a parent for VehiclePack, the VehiclePack folder itself, or the full game folder.",SelectedPath=Directory.Exists(folder)?folder:Path.GetDirectoryName(selected)}){
 if(dlg.ShowDialog()!=DialogResult.OK)return;
 string dir=dlg.SelectedPath;
 if(!dir.Equals(game,StringComparison.OrdinalIgnoreCase)&&!Path.GetFileName(dir).Equals("VehiclePack",StringComparison.OrdinalIgnoreCase))dir=Path.Combine(dir,"VehiclePack");
 LoadFolder(dir,selected);}}
 void ChooseLauncher(string path){
 string target=Garage.RuntimeName(path)=="Tequila"?(folder==game||folder==""?PackFor(path):folder):game;
 LoadFolder(target,path);}
 void StartInstall(){
 string path=folder,source=game,app=selected;
 Garage.Check(!Garage.ActiveInstall(c,path),"Another installation is running.");
 Remember();
 if(existing&&!imported&&MessageBox.Show(this,"Check the existing installation and add only missing files?\n\n"+path,"Import existing",MessageBoxButtons.OKCancel)!=DialogResult.OK)return;
 bool useImport=existing;
 Work(()=>{Garage.PreparePack(source,path,app);string result=useImport?Garage.Import(c,path):Garage.Run(c,path,false);
 if(Garage.RuntimeName(app)==null)return result;
 try{return result+" "+Garage.SetupMods(c,path,app);}
 catch(Exception err){throw new IOException("Pack installed. Mod setup needs attention. "+err.Message+" Use Set up mods to retry.");}});}
}

