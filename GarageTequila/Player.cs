using System;
using System.IO;
using System.Linq;
using System.Drawing;
using System.Text;
using System.Windows.Forms;
using System.Diagnostics;
using System.Reflection;
public partial class Window {
 string folder="",selected="";
 Label modPath,modTitle;
 Button setup;
 Label destination,exeName,exePath,version;
 Button choices,uninstall,location; bool existing,imported;
 ToolTip tips=new ToolTip();
 Bitmap banner;
 string GamePref(){return prefs+"."+Garage.Hash(Encoding.UTF8.GetBytes(Path.GetFullPath(folder).TrimEnd('\\').ToUpperInvariant()))+".runtime";}
 void Remember(){
 Directory.CreateDirectory(Path.GetDirectoryName(prefs));
 File.WriteAllText(prefs+".game",game);
 if(folder!=""){File.WriteAllText(prefs,folder);File.WriteAllText(GamePref(),selected);}}
 void LoadFolder(string dir,string exe,bool save=true){
 sessionLog=null;folder=dir;selected=exe??"";
 gameLabel.Text=game==""?"Choose the full game folder":game;
 tips.SetToolTip(gameLabel,game);
 destination.Text=folder==""?"Select a folder":folder;tips.SetToolTip(destination,folder);
 exeName.Text=selected==""?"Launcher":Garage.DisplayName(selected);
 exePath.Text=selected==""?"Choose a detected launcher or browse for an EXE.":selected;
 tips.SetToolTip(exePath,selected);RefreshState();
 if(save)Remember();
 if(Garage.ActiveInstall(c,folder)){Report("Installation running in another Garage window. Keep that window open.");return;}
 if(game==""){Report("Choose the full game folder. The pack can be stored separately for Tequila.");return;}
 Report(existing?"Existing ViceMods setup. Import adds missing files only and keeps your registry.":selected==""?"Several launchers found. Choose one from the list.":Garage.RuntimeName(selected)==null?"Direct launch selected. Choose a supported launcher for VM6.":Garage.RuntimeName(selected)=="Tequila"?"Tequila 0.7.2 supports Classic and Native PC startup. Keep the full game folder selected in Tequila.":"Play will use the "+Garage.RuntimeName(selected)+" adapter.");}
 string PickFolder(){
 using(var dialog=new FolderBrowserDialog{Description="Select the game folder containing "+Garage.TitleExe,SelectedPath=game,ShowNewFolderButton=false}){
 if(dialog.ShowDialog(this)!=DialogResult.OK)return null;
 Garage.Check(Garage.FullGame(dialog.SelectedPath),"Select the full game folder with the game EXE, common.rpf and data.rpf.");
 return dialog.SelectedPath;}}
 void Browse(){
 using(var d=new OpenFileDialog{Title="Select a runtime or Tequila launcher",Filter="Supported launchers|vodka.exe;larp.exe;tequila-launcher.exe;tequila.exe|All executables (*.exe)|*.exe",RestoreDirectory=true,CheckFileExists=true}){
 if(Directory.Exists(folder))d.InitialDirectory=folder;
 if(d.ShowDialog(this)!=DialogResult.OK)return;
 ChooseLauncher(d.FileName);}}
 void ShowChoices(){
 var menu=new ContextMenuStrip{ShowImageMargin=false,Font=Font};
 var paths=Garage.Discover(game,selected).ToList();
 if(File.Exists(detected)&&!paths.Contains(detected,StringComparer.OrdinalIgnoreCase))paths.Add(detected); if(Garage.FullGame(game))paths.Add(Path.Combine(game,Garage.TitleExe));
 if(File.Exists(selected)&&!paths.Contains(selected,StringComparer.OrdinalIgnoreCase))paths.Add(selected);
 foreach(string path in paths){
 string chosen=path;
 menu.Items.Add(Garage.DisplayName(path)+"    "+path.Replace("&","&&"),null,(s,e)=>{try{ChooseLauncher(chosen);}catch(Exception err){Report(err.Message);}});}
 menu.Closed+=(s,e)=>menu.Dispose();menu.Show(choices,0,choices.Height);}
 void Play(){
 string path=selected,dir=folder,source=game;
 Garage.Check(File.Exists(path),"Use Choose EXE to select your launcher.");
 string pref=GamePref();
 if(Garage.RuntimeName(path)==null||!File.Exists(pref)||File.ReadAllText(pref)!=path){
 string question=Garage.RuntimeName(path)=="Tequila"?"Connect the pack and launch the game through Tequila? This adds a plugin and session file to Tequila's mods folder. Existing files are preserved.":Garage.RuntimeName(path)==null?"Open this EXE directly? Garage will skip the VM6 adapter.":"Use this launcher for Play?";
 if(MessageBox.Show(this,question+"\n\n"+path+"\n\nOnly continue if you trust this executable.","Confirm launch",MessageBoxButtons.YesNo,MessageBoxIcon.Question)!=DialogResult.Yes)return;
 Remember();}
 if(Garage.RuntimeName(path)=="Tequila")MonitorStart(path);
 Work(()=>{
 Garage.PreparePack(source,dir,path);
 var start=Garage.LaunchChoice(c,dir,path);
 Report("Starting "+Garage.DisplayName(path));
 if(Garage.RuntimeName(path)=="Tequila")return Garage.PlayTequila(start,source,false,dir);
 Process.Start(start);return "Started "+Garage.DisplayName(path)+".";});}
 void RefreshState(){
 if(c==null||busy)return;
 bool exists=Directory.Exists(folder);
 string v=exists?Garage.Installed(c,folder):"";
 existing=exists&&Garage.Existing(c,folder);imported=exists&&Garage.Imported(c,folder);
 bool locked=Garage.ActiveInstall(c,folder);
 ShowModPath();
 choices.Enabled=game!=""||File.Exists(detected);uninstall.Enabled=!locked&&(imported||v!="");
 packButton.Enabled=Garage.RuntimeName(selected)=="Tequila";
 play.Text=Garage.RuntimeName(selected??"")=="Tequila"?"Play with Tequila":"▶    Play";
 uninstall.Text=imported?"Undo import":"Uninstall";play.Enabled=!locked&&game!=""&&v!=""&&File.Exists(selected);
 setup.Enabled=play.Enabled&&Garage.RuntimeName(selected)!=null;
 install.Enabled=!locked&&game!=""&&folder!=""&&(folder==game||Garage.RuntimeName(selected)=="Tequila");version.Text=v==""?"":("Installed   /   v"+v);
 play.BackColor=play.Enabled?lime:surface;play.ForeColor=BackColor;
 install.BackColor=play.Enabled?surface:lime;install.ForeColor=play.Enabled?Color.White:BackColor;
 install.Text=locked?"Installing elsewhere":existing?(imported?"Check missing":"Import existing"):v!=""?"Update && repair":"Install all four";
 if(imported)version.Text=v==""?"Import pending":"Imported";
 if(v!=""){Progress(1,1);}else{Progress(0,1);percent.Text="";}}
 void Player(){
 prefs=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"GarageMods",Garage.Hash(Encoding.UTF8.GetBytes(c.Key))+".txt");
 Title(c.Local==null?"G A R A G E     /     C O L L E C T I O N":"G A R A G E     /     L O C A L",36,22,420,24,9,lime,true);
 Title(c.Name=="Ultimate Vehicle Pack"?"Ultimate\nVehicle Pack":c.Name,30,43,455,124,32,Color.White,true);
 Title("Build 1.0.2.1     •     "+(c.Local==null?"23 GiB for a fresh install":"22 GiB for a fresh install"),36,172,427,24,10,Color.Gainsboro);
 var blue=Color.FromArgb(119,203,255);
 Title("01    INSTALL LOCATION",56,245,236,22,9,lime,true);
 version=Title("",281,245,158,22,9,lime,true);version.TextAlign=ContentAlignment.TopRight;
 Title("Game folder",55,272,195,21,10,Color.White,true);
 gameLabel=Title("",55,296,386,23,9,Color.Gainsboro);
 Title("Vehicle pack folder",55,322,220,21,10,Color.White,true);
 destination=Title("",55,346,386,23,9,Color.Gainsboro);
 location=Btn("Change game",56,374,174,ChooseGame,true,37);
 packButton=Btn("Change pack",240,374,179,ChoosePack,false,37);
 Title("02    PLAY WITH",500,245,372,22,9,blue,true);
 exeName=Title("Launcher",499,269,380,24,11,Color.White,true);
 exePath=Title("No executable selected",500,296,386,23,9,Color.Gainsboro);
 modTitle=Title("Mods folder",500,322,386,21,10,Color.White,true);
 modPath=Title("",500,346,386,23,9,Color.Gainsboro);
 var browse=Btn("Choose EXE",500,374,158,Browse,false,37);
 browse.BackColor=blue;browse.ForeColor=BackColor;browse.FlatAppearance.MouseOverBackColor=Color.FromArgb(157,220,255);
 choices=Btn("Detected   ▼",670,374,149,ShowChoices,false,37);
 choices.AccessibleName="Choose a detected launcher";
 Title("INCLUDED",36,449,100,22,9,muted,true);
 Title("Vehicle pack      /      Vehicle trainer      /      Mod menu      /      VM6 loader support",146,447,755,25,10,Color.Gainsboro);
 install=Btn("Install all four",36,540,218,StartInstall,true,52);
 play=Btn("▶    Play",268,540,164,Play,false,52);
 setup=Btn("Set up mods",446,540,158,SetupOnly,false,52);
 uninstall=Btn("Uninstall",758,540,146,()=>{
 string p=folder;Garage.Check(Directory.Exists(p),"Select the game folder first.");
 if(imported){if(MessageBox.Show(this,"Remove only unchanged files added by import? Your original setup and edited files will stay in place.","Undo import",MessageBoxButtons.YesNo)==DialogResult.Yes)Work(()=>Garage.Import(c,p,true));return;}
 if(MessageBox.Show(this,"Remove the four components and restore originals in\n"+p+"?","Uninstall",MessageBoxButtons.YesNo,MessageBoxIcon.Question)==DialogResult.Yes)Work(()=>Garage.Run(c,p,true));},false,52);
 var credit=Title(c.Credits,36,634,680,26,9,muted);credit.Cursor=Cursors.Hand;credit.Click+=(o,e)=>MessageBox.Show(this,c.Credits,"Credits");
 Btn("Original mod   ↗",758,625,146,()=>{Garage.ValidateUrl(c.Link);Process.Start(c.Link);},false,36);
 try{AutoSelect();}catch(Exception ex){Report(ex.Message);}
 watcher=new Timer{Interval=3000};
 watcher.Tick+=(o,e)=>{MonitorTick();if(!busy&&install.Text=="Installing elsewhere"&&!Garage.ActiveInstall(c,folder)){RefreshState();Report(play.Enabled?"Installation complete. Select Set up mods to verify the connection.":"Installation stopped. Select Install to resume.");}};
 watcher.Start();FormClosed+=(o,e)=>watcher.Dispose();
}
 void Background(Graphics g){
 if(banner==null)return;
 g.InterpolationMode=System.Drawing.Drawing2D.InterpolationMode.HighQualityBicubic;
 g.DrawImage(banner,0,-50,940,313);
 using(var shade=new System.Drawing.Drawing2D.LinearGradientBrush(new Rectangle(0,0,520,208),Color.FromArgb(155,6,13,23),Color.Transparent,0f))g.FillRectangle(shade,0,0,520,208);
 using(var ink=new SolidBrush(BackColor))g.FillRectangle(ink,0,208,940,472);
 using(var fill=new SolidBrush(Color.FromArgb(26,34,46))){
 g.FillRectangle(fill,36,227,424,203);g.FillRectangle(fill,480,227,424,203);}
 using(var accent=new SolidBrush(lime))g.FillRectangle(accent,36,227,424,3);
 using(var accent=new SolidBrush(Color.FromArgb(119,203,255)))g.FillRectangle(accent,480,227,424,3);
 using(var p=new Pen(Color.FromArgb(47,57,70)))g.DrawLine(p,36,611,904,611);}
}






