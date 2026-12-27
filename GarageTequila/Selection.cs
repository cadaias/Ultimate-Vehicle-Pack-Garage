using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
public partial class Garage {
 public const string TitleExe="game_scarlett_master.exe";
 public static string ResolveFolder(string exe,string previous){
 Check(File.Exists(exe)&&Path.IsPathRooted(exe)&&!exe.StartsWith(@"\\")&&String.Equals(Path.GetExtension(exe),".exe",StringComparison.OrdinalIgnoreCase),"Choose an existing local .exe file.");
 exe=Path.GetFullPath(exe);Plain(exe);
 Check(!String.Equals(exe,Assembly.GetExecutingAssembly().Location,StringComparison.OrdinalIgnoreCase),"Choose the game or your own launcher.");
 var dir=new DirectoryInfo(Path.GetDirectoryName(exe));
 for(int i=0;i<5&&dir!=null&&dir.Parent!=null;i++,dir=dir.Parent){
 if(File.Exists(Path.Combine(dir.FullName,TitleExe)))return Root(dir.FullName);}
 return Directory.Exists(previous)&&File.Exists(Path.Combine(previous,TitleExe))?Root(previous):null;}
 public static string DisplayName(string exe){
 if(String.IsNullOrEmpty(exe))return "Choose an executable";
 return RuntimeName(exe)??(Path.GetFileName(exe).Equals(TitleExe,StringComparison.OrdinalIgnoreCase)?"Game EXE":Path.GetFileName(exe));}
 public static ProcessStartInfo LaunchChoice(Config c,string folder,string exe){
 string root=Root(folder);
 Check(Installed(c,root)!="","Complete installation before playing.");
 Check(String.Equals(ResolveFolder(exe,root),root,StringComparison.OrdinalIgnoreCase),"Select the launcher again for this game folder.");
 string path=Path.GetFullPath(exe);
 if(path.StartsWith(root+"\\",StringComparison.OrdinalIgnoreCase))Game(c,root,path);
 if(RuntimeName(path)!=null)return ForRuntime(c,root,path);
 Check(Digest(Safe(root,TitleExe))==GameHash,"Expected game build 1.0.2.1.");
 return new ProcessStartInfo(path){UseShellExecute=false,WorkingDirectory=Path.GetDirectoryName(path)};}
}
