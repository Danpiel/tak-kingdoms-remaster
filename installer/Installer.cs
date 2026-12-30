// Installs TAK Remaster into a copy of Total Annihilation: Kingdoms (GOG 2.1.0.23), fetches the finished 4x textures, and takes everything back out.
//
// The files it brings along are a zip appended to the program (see build.py). The copy of the program in the game folder has none of them and only removes.
// Nothing of the game itself is changed: files are added beside it and listed in takremaster\installed.json before the first one is copied.
// The textures come from the internet, or from files next to this program, in blocks that are written into takremaster\build. That can be interrupted and goes on when the installer is started again.
//
// Without a window: --install <game> [--no-textures] [--again] [--no-shortcuts], --remove <game>
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Web.Script.Serialization;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyTitle("TAK Remaster")]
[assembly: AssemblyProduct("TAK Remaster")]
[assembly: AssemblyVersion("1.5.1.0")]

/// <summary>Texts in two languages: Russian for everyone who has it anywhere in Windows, also as a keyboard only.</summary>
static class L
{
	public static readonly bool IsRussian = Environment.GetEnvironmentVariable("TAKR_LANGUAGE") != "en" && new[] { CultureInfo.CurrentUICulture, CultureInfo.CurrentCulture }
		.Concat(InputLanguage.InstalledInputLanguages.Cast<InputLanguage>().Select(l => l.Culture)).Any(c => c.TwoLetterISOLanguageName == "ru");
	public static string T(string russian, string english) { return IsRussian ? russian : english; }
}

/// <summary>A problem the user can understand and solve. The text is shown as it is.</summary>
class SetupException : Exception { public SetupException(string message, Exception inner = null) : base(message, inner) { } }
class CancelledException : Exception { }

/// <summary>What the installer brings along: files of the parts "core", "ru", "en" and "set" (what the textures consist of, see TextureSet).</summary>
class Payload : IDisposable
{
	public class Item { public string Part, Path, Hash; public long Size; }
	public readonly List<Item> Items = new List<Item>();
	readonly ZipArchive zip;
	static readonly byte[] Mark = Encoding.ASCII.GetBytes("TAKREMAS");	// An appended zip is followed by its start and this mark

	/// <summary>Length of the program without the appended files.</summary>
	public static long ProgramLength(string program)
	{
		using (var file = File.OpenRead(program))
		{
			var end = new byte[16];
			file.Seek(-end.Length, SeekOrigin.End);
			for (int read = 0; read < end.Length;) { int part = file.Read(end, read, end.Length - read); if (part == 0) throw new EndOfStreamException(); read += part; }
			long start = BitConverter.ToInt64(end, 0);
			return end.Skip(8).SequenceEqual(Mark) && start > 0 && start < file.Length ? start : file.Length;
		}
	}

	/// <summary>The files for this program, or null.</summary>
	public static Payload Find(string program)
	{
		long start = ProgramLength(program), length = new FileInfo(program).Length;
		return start < length ? new Payload(new Part(File.OpenRead(program), start, length - start - 16)) : null;
	}

	Payload(Stream file)
	{
		zip = new ZipArchive(file, ZipArchiveMode.Read);
		using (var reader = new StreamReader(zip.GetEntry("files.txt").Open()))
			for (string line; (line = reader.ReadLine()) != null;) { var f = line.Split('\t'); Items.Add(new Item { Part = f[0], Hash = f[1], Size = long.Parse(f[2]), Path = f[3] }); }
	}
	public long SizeOf(string part) { return Items.Where(i => i.Part == part).Sum(i => i.Size); }
	public Stream Read(Item item) { return zip.GetEntry(item.Part + "/" + item.Path.Replace('\\', '/')).Open(); }
	public byte[] ReadAll(string part, string path) { using (var from = Read(Items.Single(i => i.Part == part && i.Path == path))) using (var to = new MemoryStream()) { from.CopyTo(to); return to.ToArray(); } }
	TextureSet textures; public TextureSet Textures { get { return textures ?? (textures = new TextureSet(Encoding.UTF8.GetString(ReadAll("set", "set.txt")))); } }
	public void Dispose() { zip.Dispose(); }

	/// <summary>A part of a file as a stream of its own.</summary>
	class Part : Stream
	{
		readonly Stream file; readonly long start, length; long position;
		public Part(Stream file, long start, long length) { this.file = file; this.start = start; this.length = length; }
		public override bool CanRead { get { return true; } }
		public override bool CanSeek { get { return true; } }
		public override bool CanWrite { get { return false; } }
		public override long Length { get { return length; } }
		public override long Position { get { return position; } set { position = value; } }
		public override long Seek(long offset, SeekOrigin origin) { return position = offset + (origin == SeekOrigin.Begin ? 0 : origin == SeekOrigin.End ? length : position); }
		public override int Read(byte[] buffer, int offset, int count)
		{
			file.Position = start + position;
			int read = file.Read(buffer, offset, (int)Math.Max(0, Math.Min(count, length - position)));
			position += read;
			return read;
		}
		public override void Flush() { }
		public override void SetLength(long value) { throw new NotSupportedException(); }
		public override void Write(byte[] buffer, int offset, int count) { throw new NotSupportedException(); }
		protected override void Dispose(bool disposing) { if (disposing) file.Dispose(); base.Dispose(disposing); }
	}
}

/// <summary>The finished 4x textures. They are too large for one program, so they lie in files of their own, in blocks that can be fetched one by one.
/// Their key is made of files of the game: without the game they cannot be read. installer/textures.py packs them.</summary>
class TextureSet
{
	public class Block { public string Name, File, Hash; public long Offset, Start; public int Size, Packed, Volume; }
	public readonly List<Block> Blocks = new List<Block>(); public readonly string Id; readonly string check;
	public TextureSet(string text)
	{
		foreach (var line in text.Split('\n'))
		{
			var f = line.Split('\t'); if (f[0] == "key") check = f[1];
			if (f.Length == 7) Blocks.Add(new Block { Name = f[0] + " " + f[1], File = f[0], Offset = long.Parse(f[1]), Size = int.Parse(f[2]), Volume = int.Parse(f[3]), Start = long.Parse(f[4]), Packed = int.Parse(f[5]), Hash = f[6] });
		}
		Id = Hash(Encoding.UTF8.GetBytes(text)).Substring(0, 12);
	}
	public long Size { get { return Blocks.Sum(b => (long)b.Size); } }
	public long Packed { get { return Blocks.Sum(b => (long)b.Packed); } }
	public static string FileName(int volume) { return "TAK-Remaster-textures-" + volume + ".bin"; }
	static string Hex(byte[] b) { return BitConverter.ToString(b).Replace("-", "").ToLowerInvariant(); }
	public static string Hash(byte[] b) { using (var sha = new SHA256CryptoServiceProvider()) return Hex(sha.ComputeHash(b)); }

	/// <summary>The key, or null when the folder holds another edition of the game.</summary>
	public byte[] KeyOf(string game)
	{
		using (var sha = new SHA256CryptoServiceProvider())
		{
			using (var all = new CryptoStream(Stream.Null, sha, CryptoStreamMode.Write))
			{
				var salt = Encoding.ASCII.GetBytes("TAK Remaster textures\n"); all.Write(salt, 0, salt.Length);
				foreach (var f in new[] { "data.hpi", "terrain.hpi" }) { string file = Path.Combine(game, f); if (!File.Exists(file)) return null; using (var s = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite)) s.CopyTo(all, 1 << 20); }
			}
			return Hash(sha.Hash.Concat(Encoding.ASCII.GetBytes("check")).ToArray()) == check ? sha.Hash : null;
		}
	}
	public static byte[] Decrypt(byte[] b, byte[] key, string name)
	{
		using (var sha = new SHA256CryptoServiceProvider()) using (var aes = new AesCryptoServiceProvider { Key = key, IV = sha.ComputeHash(Encoding.UTF8.GetBytes(name)).Take(16).ToArray() }) using (var d = aes.CreateDecryptor()) return d.TransformFinalBlock(b, 0, b.Length);
	}
	// LZMS, a part of Windows since version 8
	[DllImport("cabinet.dll", SetLastError = true)] static extern bool CreateDecompressor(uint method, IntPtr memory, out IntPtr handle);
	[DllImport("cabinet.dll", SetLastError = true)] static extern bool Decompress(IntPtr handle, byte[] from, IntPtr fromSize, byte[] to, IntPtr toSize, out IntPtr size);
	[DllImport("cabinet.dll")] static extern bool CloseDecompressor(IntPtr handle);
	public static byte[] Unpack(byte[] b, int size)
	{
		IntPtr handle, n; var to = new byte[size];
		if (!CreateDecompressor(5, IntPtr.Zero, out handle)) throw new Win32Exception();
		try { if (!Decompress(handle, b, (IntPtr)b.Length, to, (IntPtr)size, out n)) throw new Win32Exception(); } finally { CloseDecompressor(handle); }
		if ((long)n != size) throw new InvalidDataException(); return to;
	}
}

class Options { public string Game; public bool Textures = true, Again, Shortcuts = true; }

/// <summary>takremaster\installed.json. The launcher reads "renderer" from it.</summary>
class Record
{
	public string Version = ""; public List<string> Files = new List<string>(), Shortcuts = new List<string>(); public int? Renderer; public int Textures;
	public static string PathIn(string game) { return Path.Combine(game, @"takremaster\installed.json"); }
	public static Record Load(string game)
	{
		string file = PathIn(game);
		if (!File.Exists(file)) return null;
		try
		{
			var d = (Dictionary<string, object>)new JavaScriptSerializer().DeserializeObject(File.ReadAllText(file)); var r = new Record();
			Func<string, List<string>> list = k => d.ContainsKey(k) && d[k] is object[] ? ((object[])d[k]).Select(o => (string)o).ToList() : new List<string>();
			r.Files = list("files"); r.Shortcuts = list("shortcuts"); r.Version = d.ContainsKey("version") ? "" + d["version"] : ""; r.Renderer = d.ContainsKey("renderer") ? d["renderer"] as int? : null;
			// 1.3 brought ready-made textures that are the same as those of this version
			r.Textures = d.ContainsKey("textures") ? (int)d["textures"] : r.Version.StartsWith("1.3") ? Setup.TexturesVersion : 0;
			return r;
		}
		catch (Exception e) { if (e is IOException || e is UnauthorizedAccessException) throw; return Known(game); }
	}
	/// <summary>The file is damaged, by a power cut for example: what this installer puts there is known without it.</summary>
	static Record Known(string game)
	{
		string dir = Path.Combine(game, "takremaster"), licenses = Path.Combine(dir, "licenses");
		var files = new[] { "glide3x.dll", "TAK Remaster.exe", "takremaster.ini", "takremaster-readme.txt", @"takremaster\Uninstall.exe" }.Concat(new[] { "d3d11.dll", "dxgi.dll", "LICENSE" }.Select(f => @"takremaster\dxvk\" + f)).Concat(Setup.Packs.Select(f => @"takremaster\" + f)).Concat(Setup.OldFiles.Where(f => f.StartsWith("takremaster")));      // (install.cmd could be somebody else's)
		if (Directory.Exists(licenses)) files = files.Concat(Directory.GetFiles(licenses).Select(f => @"takremaster\licenses\" + Path.GetFileName(f)));
		// Renderer 4: stays as it is, what was chosen before is not known any more
		return new Record { Files = files.ToList(), Shortcuts = new List<string> { Setup.Shortcut }, Renderer = 4, Textures = Setup.HasTextures(game) && !Setup.IsUnfinished(game) ? Setup.TexturesVersion : 0 };
	}
	public void Save(string game)
	{
		string file = PathIn(game), text = new JavaScriptSerializer().Serialize(new Dictionary<string, object> { { "version", Version }, { "textures", Textures }, { "renderer", Renderer }, { "files", Files }, { "shortcuts", Shortcuts } });
		File.WriteAllText(file + ".new", text.Replace(",\"", ",\n\"") + "\n", new UTF8Encoding(false));
		if (File.Exists(file)) File.Replace(file + ".new", file, null); else File.Move(file + ".new", file);
	}
}

class Setup
{
	public const string Version = "1.5.1"; public const int TexturesVersion = 1;
	const string RendererKey = @"Software\Cavedog Entertainment\Kingdoms\RendererOptions";
	public static readonly string[] Packs = { "terrain.idx", "terrain.det", "terrain.bin", "sprites.idx", "sprites.pic", "sprites.bin", "effects.idx", "effects.bin", "units.bin" };
	// Belonged to earlier versions
	public static readonly string[] OldFiles = { "takremaster-settings.cmd", @"takremaster\settings.ps1", "takremaster-uninstall.cmd", @"takremaster\common.ps1", @"takremaster\install.ps1", @"takremaster\uninstall.ps1", "install.cmd" };
	// The programs of GOG 2.1.0.23
	static readonly Dictionary<string, string> Known = new Dictionary<string, string> { @KNOWN@ };

	public Action<string, double> Report = delegate { };
	public readonly List<string> Notes = new List<string>();
	volatile bool cancelled, failed; readonly List<HttpWebRequest> requests = new List<HttpWebRequest>();
	public void Reset() { cancelled = false; Notes.Clear(); HasFailed = false; }

	/// <summary>Stops the work. What is ready stays, the installer can go on later.</summary>
	public void Cancel() { cancelled = true; AbortRequests(); }
	void AbortRequests() { HttpWebRequest[] all; lock (requests) all = requests.ToArray(); foreach (var r in all) r.Abort(); }
	void CheckCancelled() { if (cancelled) throw new CancelledException(); }

	// --- The game

	public static bool IsGame(string d) { return File.Exists(Path.Combine(d, "Kingdoms.exe")) && (File.Exists(Path.Combine(d, "ironplague.icd")) || File.Exists(Path.Combine(d, "KINGDOMS.icd"))) && File.Exists(Path.Combine(d, "data.hpi")); }
	public static bool IsInstalled(string d) { return File.Exists(Record.PathIn(d)); }
	public static bool IsKnown(string d)
	{
		using (var sha = SHA256.Create())
			return Known.All(k => { string f = Path.Combine(d, k.Key); if (!File.Exists(f)) return false; using (var s = File.OpenRead(f)) return BitConverter.ToString(sha.ComputeHash(s)).Replace("-", "").ToLowerInvariant() == k.Value; });
	}
	public static bool HasTextures(string d) { return Packs.All(p => File.Exists(Path.Combine(d, "takremaster", p))); }
	public static bool IsUnfinished(string d) { return Directory.Exists(Path.Combine(d, @"takremaster\build")); }

	/// <summary>Why nothing can be installed here, or null.</summary>
	public static string Problem(string folder)
	{
		if (folder == "") return L.T("Укажите папку игры: в ней лежит Kingdoms.exe.", "Choose the folder of the game, the one with Kingdoms.exe.");
		try { if (!Path.IsPathRooted(folder) || !Directory.Exists(folder)) return L.T("Такой папки нет.", "There is no such folder."); } catch (ArgumentException) { return L.T("Неверный путь к папке.", "The path of the folder is not valid."); }
		return IsGame(folder) ? null : L.T("Это не папка Total Annihilation: Kingdoms (нет Kingdoms.exe или файлов игры).", "This is not the folder of Total Annihilation: Kingdoms (no Kingdoms.exe or no game files).");
	}
	public static string FindGame()
	{
		var list = new List<string> { Path.GetDirectoryName(Application.ExecutablePath) };
		foreach (var k in new[] { @"SOFTWARE\WOW6432Node\GOG.com\Games\1207658912", @"SOFTWARE\GOG.com\Games\1207658912" }) using (var key = Registry.LocalMachine.OpenSubKey(k)) if (key != null) list.Add(key.GetValue("path") as string);
		foreach (var d in DriveInfo.GetDrives().Where(d => d.DriveType == DriveType.Fixed)) foreach (var p in new[] { "GOG Games", @"Program Files (x86)\GOG Galaxy\Games", "Games", "" }) list.Add(Path.Combine(d.Name, p, "Total Annihilation Kingdoms"));
		return list.FirstOrDefault(d => !string.IsNullOrEmpty(d) && Directory.Exists(d) && IsGame(d)) ?? "";
	}
	public static bool CanWrite(string folder)
	{
		try { string f = Path.Combine(folder, "takremaster-" + Guid.NewGuid().ToString("N")); using (File.Create(f, 1, FileOptions.DeleteOnClose)) { } return true; } catch (UnauthorizedAccessException) { return false; } catch (IOException) { return false; }
	}
	static void CheckNotRunning(string game)
	{
		foreach (var p in Process.GetProcesses())
			using (p)
			{
				string file = null; try { file = p.MainModule.FileName; } catch (Win32Exception) { } catch (InvalidOperationException) { } catch (NotSupportedException) { }
				if (file != null && file.StartsWith(game + "\\", StringComparison.OrdinalIgnoreCase) && !file.StartsWith(Path.Combine(game, "takremaster") + "\\Uninstall", StringComparison.OrdinalIgnoreCase) && p.Id != Process.GetCurrentProcess().Id)
					throw new SetupException(L.T("Закройте игру и лаунчер, потом повторите: работает ", "Close the game and the launcher, then try again. Still running: ") + Path.GetFileName(file));
			}
	}
	static bool IsOurs(string dll) { try { return ("" + FileVersionInfo.GetVersionInfo(dll).FileDescription).StartsWith("TAK Remaster"); } catch (FileNotFoundException) { return false; } }
	static int? GetRenderer() { using (var k = Registry.CurrentUser.OpenSubKey(RendererKey)) return k == null ? null : k.GetValue("RendererType") as int?; }
	static void SetRenderer(int? value)
	{
		using (var k = Registry.CurrentUser.CreateSubKey(RendererKey)) if (value == null) k.DeleteValue("RendererType", false); else k.SetValue("RendererType", value.Value, RegistryValueKind.DWord);
	}
	public static long FreeSpace(string folder) { return new DriveInfo(Path.GetPathRoot(Path.GetFullPath(folder))).AvailableFreeSpace; }
	public static string SizeText(long n) { return n >= 1L << 30 ? (n / (double)(1L << 30)).ToString("0.#") + L.T(" ГБ", " GB") : Math.Max(1, n >> 20) + L.T(" МБ", " MB"); }
	/// <summary>Space that has to be free: textures that are there already are replaced one after the other.</summary>
	public static long Needed(Payload payload, Options o)
	{
		long n = payload.SizeOf("core");
		if (o.Textures) { n += payload.Textures.Size; string w = Path.Combine(o.Game, @"takremaster\build"); if (Directory.Exists(w)) n -= new DirectoryInfo(w).EnumerateFiles("*", SearchOption.AllDirectories).Sum(f => f.Length); }
		return Math.Max(n, 100L << 20);
	}

	// --- Installing

	public void Install(Payload payload, Options o)
	{
		string game = Path.GetFullPath(o.Game).TrimEnd('\\'), dir = Path.Combine(game, "takremaster"), work = Path.Combine(dir, "build"), problem = Problem(game);
		if (problem != null) throw new SetupException(problem);
		Report(L.T("Проверяю папку игры…", "Checking the folder of the game…"), 0);
		CheckNotRunning(game);
		long needed = Needed(payload, o), free = FreeSpace(game);
		if (needed > free) throw new SetupException(L.T("Не хватает места: нужно ", "Not enough space: needed are ") + SizeText(needed) + L.T(", свободно ", ", free are ") + SizeText(free) + ".");
		try
		{
			var old = Record.Load(game); var record = old ?? new Record { Renderer = GetRenderer() };
			Directory.CreateDirectory(dir);
			var items = payload.Items.Where(i => i.Part == "core" || i.Part == (L.IsRussian ? "ru" : "en")).ToList();
			record.Version = Version; record.Files = record.Files.Union(items.Select(i => i.Path)).Union(new[] { @"takremaster\Uninstall.exe" }).ToList(); record.Save(game);

			foreach (var i in items) { CheckCancelled(); if (i.Path != "takremaster.ini" || !File.Exists(Path.Combine(game, i.Path))) Unpack(payload, i, game); }
			CopyProgram(Path.Combine(dir, "Uninstall.exe"));
			foreach (var f in OldFiles.Where(record.Files.Contains).ToList()) { File.Delete(Path.Combine(game, f)); record.Files.Remove(f); }
			if (GetRenderer() != 4) SetRenderer(4);
			record.Save(game);

			bool textures = o.Textures && (o.Again || record.Textures != TexturesVersion || !HasTextures(game)), pictures = !File.Exists(Path.Combine(dir, @"launcher\menu.jpg"));
			// Written down before they are there: then they are removed too when something goes wrong later
			if (textures) { record.Textures = 0; record.Files = record.Files.Union(Packs.Select(p => @"takremaster\" + p)).ToList(); record.Save(game); }
			byte[] key = null;
			if (textures || pictures) { Report(L.T("Проверяю файлы игры…", "Checking the files of the game…"), 0); key = payload.Textures.KeyOf(game); }
			if (pictures && key != null) MakePictures(payload, dir, key);
			if (textures) FetchTextures(payload.Textures, key, dir, work, o.Again, record);
			else if (record.Textures == TexturesVersion) DeleteFolder(work);
			MakeShortcuts(game, record, o.Shortcuts); record.Save(game);
		}
		catch (IOException e) { throw new SetupException(L.T("Установка не закончена: ", "The installation is not finished: ") + e.Message, e); }
		catch (UnauthorizedAccessException e) { throw new SetupException(L.T("Установка не закончена: ", "The installation is not finished: ") + e.Message, e); }
		Report(L.T("Готово.", "Done."), 1);
	}

	/// <summary>Writes a file next to its place, checks it and then puts it there.</summary>
	void Unpack(Payload payload, Payload.Item item, string folder)
	{
		string to = Path.Combine(folder, item.Path), fresh = to + ".new"; Directory.CreateDirectory(Path.GetDirectoryName(to));
		using (var sha = SHA256.Create())
		{
			using (var from = payload.Read(item)) using (var file = File.Create(fresh)) using (var both = new CryptoStream(file, sha, CryptoStreamMode.Write)) from.CopyTo(both, 1 << 20);
			if (BitConverter.ToString(sha.Hash).Replace("-", "").ToLowerInvariant() != item.Hash) { File.Delete(fresh); throw new SetupException(L.T("Установщик повреждён, скачайте его ещё раз: ", "The installer is damaged, download it again: ") + item.Path); }
		}
		if (item.Path == "glide3x.dll" && File.Exists(to) && !IsOurs(to)) PutAside(folder, to);
		if (File.Exists(to)) File.Delete(to);
		File.Move(fresh, to);
	}
	/// <summary>Another wrapper for Glide comes back when the remaster is removed. One that is aside already gets another name and stays.</summary>
	static void PutAside(string game, string dll)
	{
		string aside = Path.Combine(game, @"takremaster\backup\glide3x.dll"), older = aside; Directory.CreateDirectory(Path.GetDirectoryName(aside));
		for (int i = 1; File.Exists(older); i++) older = Path.ChangeExtension(aside, i + ".dll");
		if (older != aside) File.Move(aside, older);
		File.Move(dll, aside);
	}
	static void CopyProgram(string to)
	{
		string own = Application.ExecutablePath; if (string.Equals(own, to, StringComparison.OrdinalIgnoreCase)) return;
		long left = Payload.ProgramLength(own); var b = new byte[1 << 16];
		using (var from = File.OpenRead(own)) using (var file = File.Create(to)) for (int n; left > 0 && (n = from.Read(b, 0, (int)Math.Min(b.Length, left))) > 0; left -= n) file.Write(b, 0, n);
	}

	/// <summary>The pictures of the launcher. Without them it draws plain shapes.</summary>
	static void MakePictures(Payload payload, string dir, byte[] key)
	{
		string to = Path.Combine(dir, "launcher"); Directory.CreateDirectory(to);
		using (var zip = new ZipArchive(new MemoryStream(TextureSet.Decrypt(payload.ReadAll("set", "launcher.bin"), key, "launcher"))))
			foreach (var e in zip.Entries.OrderBy(e => e.Name == "menu.jpg")) using (var from = e.Open()) using (var file = File.Create(Path.Combine(to, e.Name))) from.CopyTo(file);      // (menu.jpg last: it says that all are there)
	}

	/// <summary>Brings the finished textures: from files next to this program, or else from the internet. A failure does not undo the rest: the remaster works without them too.</summary>
	void FetchTextures(TextureSet set, byte[] key, string dir, string work, bool again, Record record)
	{
		if (key == null) { Notes.Add(L.T("Текстуры 4x подходят только к версии GOG: здесь другие data.hpi или terrain.hpi. Всё остальное установлено.", "The 4x textures only fit the GOG version: data.hpi or terrain.hpi are different here. Everything else is installed.")); HasFailed = true; return; }
		string list = Path.Combine(work, "done-" + set.Id + ".txt");
		if (again || !File.Exists(list)) DeleteFolder(work);      // (earlier versions have left their tools there)
		Directory.CreateDirectory(work); if (!File.Exists(list)) File.WriteAllText(list, "");
		var done = new HashSet<string>(File.ReadAllLines(list)); var rest = new Queue<TextureSet.Block>();
		foreach (var f in set.Blocks.GroupBy(b => b.File))
			using (var file = new FileStream(Path.Combine(work, f.Key), FileMode.OpenOrCreate)) { long size = f.Sum(b => (long)b.Size); bool whole = file.Length == size; if (!whole) file.SetLength(size); foreach (var b in f) if (!whole || !done.Contains(b.Name + " ok")) rest.Enqueue(b); }
		long all = set.Packed, before = all - rest.Sum(b => (long)b.Packed); Exception problem = null; failed = false; received = before;
		bool local = set.Blocks.Select(b => b.Volume).Distinct().All(v => File.Exists(BesideMe(v))); var clock = Stopwatch.StartNew();
		ServicePointManager.SecurityProtocol |= (SecurityProtocolType)3072; ServicePointManager.DefaultConnectionLimit = 16;      // TLS 1.2
		using (var log = new FileStream(list, FileMode.Append))
		{
			var threads = Enumerable.Range(0, Math.Max(2, Math.Min(6, Environment.ProcessorCount))).Select(n => new Thread(() =>
			{
				try
				{
					for (;;)
					{
						TextureSet.Block b; lock (rest) { if (cancelled || failed || rest.Count == 0) return; b = rest.Dequeue(); }
						var data = TextureSet.Unpack(TextureSet.Decrypt(Get(b), key, b.Name), b.Size);
						using (var file = new FileStream(Path.Combine(work, b.File), FileMode.Open, FileAccess.Write, FileShare.ReadWrite)) { file.Position = b.Offset; file.Write(data, 0, data.Length); file.Flush(true); }
						var line = Encoding.UTF8.GetBytes(b.Name + " ok\n"); lock (log) { log.Write(line, 0, line.Length); log.Flush(true); }
					}
				}
				catch (Exception e) { lock (rest) if (!cancelled && problem == null && !(e is CancelledException)) problem = e; failed = true; AbortRequests(); }
			}) { IsBackground = true }).ToList();
			threads.ForEach(t => t.Start());
			while (!threads.All(t => t.Join(100)))
			{
				long now = Interlocked.Read(ref received); double spent = clock.Elapsed.TotalMinutes; string left = "";
				if (now - before > all / 100 && spent > .15) left = L.T(", осталось примерно ", ", about ") + (int)Math.Ceiling(spent / (now - before) * (all - now)) + L.T(" мин", " min left");
				Report((local ? L.T("Распаковываю текстуры, ", "Unpacking the textures, ") : L.T("Скачиваю текстуры, ", "Downloading the textures, ")) + SizeText(now) + L.T(" из ", " of ") + SizeText(all) + left, .99 * now / all);
			}
		}
		if (cancelled) { Notes.Add(L.T("Игра уже работает, но текстуры не докачаны. Нажмите «Продолжить» или запустите установщик позже: он начнёт с того же места.", "The game works already, but the textures are not complete. Press Go on, or start the installer later: it goes on where it stopped.")); return; }
		if (problem is DownloadException) { Notes.Add(L.T("Текстуры не докачаны: ", "The textures are not complete: ") + problem.Message + L.T("\nВсё остальное установлено. Нажмите «Продолжить», когда интернет заработает: скачанное сохранилось.", "\nEverything else is installed. Press Go on when the connection works again: what was downloaded is kept.")); HasFailed = true; return; }
		if (problem is IOException || problem is UnauthorizedAccessException) throw problem;
		if (problem != null) throw new SetupException(problem.ToString(), problem);

		Report(L.T("Кладу текстуры в папку игры…", "Putting the textures into the folder of the game…"), .99);
		// A running game keeps the old ones open: then nothing is replaced yet
		foreach (var f in Packs.Select(p => Path.Combine(dir, p)).Where(File.Exists)) using (new FileStream(f, FileMode.Open, FileAccess.ReadWrite, FileShare.None)) { }
		foreach (var f in Packs) { string to = Path.Combine(dir, f); File.Delete(to); File.Move(Path.Combine(work, f), to); }
		record.Textures = TexturesVersion; record.Save(Path.GetDirectoryName(dir)); DeleteFolder(work);
	}

	class DownloadException : Exception { public DownloadException(string message, Exception inner) : base(message, inner) { } }
	long received;
	static string BesideMe(int volume) { return Path.Combine(Path.GetDirectoryName(Application.ExecutablePath), TextureSet.FileName(volume)); }

	byte[] Get(TextureSet.Block b)
	{
		string file = BesideMe(b.Volume);
		if (File.Exists(file)) using (var from = File.OpenRead(file)) { from.Position = b.Start; var data = Read(from, b.Packed); if (data != null && TextureSet.Hash(data) == b.Hash) { Interlocked.Add(ref received, b.Packed); return data; } }
		for (int i = 0; ; i++)
		{
			long had = 0; string problem; Exception inner = null;
			try { var data = Download(b, ref had); if (data != null && TextureSet.Hash(data) == b.Hash) return data; problem = L.T("данные пришли с ошибками", "the data arrived damaged"); }
			catch (WebException e) { problem = e.Message; inner = e; var a = e.Response as HttpWebResponse; if (a != null) { if (a.StatusCode == HttpStatusCode.NotFound) i = 99; a.Close(); } }
			catch (IOException e) { problem = e.Message; inner = e; }
			Interlocked.Add(ref received, -had);
			for (int w = 0; w < 10 << i && i < 5; w++) { if (cancelled || failed) throw new CancelledException(); Thread.Sleep(100); }      // 1, 2, 4, 8, 16 seconds
			if (cancelled || failed) throw new CancelledException();
			if (i >= 5) throw new DownloadException(problem, inner);
		}
	}
	// They lie beside Setup.exe in the release of the same version. TAKR_TEXTURES: another address, for the tests
	static readonly string Site = Environment.GetEnvironmentVariable("TAKR_TEXTURES") ?? "https://github.com/Danpiel/tak-kingdoms-remaster/releases/download/v" + typeof(Setup).Assembly.GetName().Version.ToString(3) + "/";
	byte[] Download(TextureSet.Block b, ref long had)
	{
		var request = (HttpWebRequest)WebRequest.Create(Site + TextureSet.FileName(b.Volume)); request.UserAgent = "TAK-Remaster-Setup"; request.Timeout = request.ReadWriteTimeout = 30000; request.AddRange(b.Start, b.Start + b.Packed - 1);
		lock (requests) requests.Add(request);
		try
		{
			if (cancelled || failed) throw new CancelledException();
			using (var answer = (HttpWebResponse)request.GetResponse()) using (var from = answer.GetResponseStream())
			{
				if (answer.StatusCode != HttpStatusCode.PartialContent) throw new IOException("HTTP " + (int)answer.StatusCode);
				var data = new byte[b.Packed]; int at = 0;
				for (int n; at < data.Length && (n = from.Read(data, at, Math.Min(1 << 16, data.Length - at))) > 0; at += n) { had += n; Interlocked.Add(ref received, n); }
				return at == data.Length ? data : null;
			}
		}
		finally { lock (requests) requests.Remove(request); }
	}
	static byte[] Read(Stream from, int size) { var data = new byte[size]; int at = 0; for (int n; at < size && (n = from.Read(data, at, size - at)) > 0;) at += n; return at == size ? data : null; }
	public bool HasFailed;
	// What is only half there; when something holds one of the files, the rest goes and the next start tries again
	static void DeleteFolder(string folder) { try { if (!Directory.Exists(folder)) return; foreach (var f in Directory.GetFiles(folder, "done-*")) File.Delete(f); Directory.Delete(folder, true); } catch (IOException) { } catch (UnauthorizedAccessException) { } }

	// --- Shortcuts

	// TAKR_DESKTOP: another folder instead of the desktop, for installer/test.py
	public static string Shortcut { get { return Path.Combine(Environment.GetEnvironmentVariable("TAKR_DESKTOP") ?? Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), "TAK Remaster.lnk"); } }
	static void MakeShortcuts(string game, Record record, bool onDesktop)
	{
		if (!onDesktop) return;
		string file = Shortcut, exe = Path.Combine(game, "TAK Remaster.exe"), icon = Path.Combine(game, @"takremaster\launcher\launcher.ico");
		if (!record.Shortcuts.Contains(file)) record.Shortcuts.Add(file);
		record.Save(game);
		var link = (IShellLink)new ShellLink();
		link.SetPath(exe); link.SetWorkingDirectory(game); link.SetIconLocation(File.Exists(icon) ? icon : exe, 0);
		((IPersistFile)link).Save(file, true); Marshal.FinalReleaseComObject(link);
	}
	/// <summary>Another copy of the game may have taken over the shortcut since: that one, or one that cannot be read, is not ours to delete.</summary>
	static bool LeadsTo(string file, string game)
	{
		if (!file.EndsWith(".lnk", StringComparison.OrdinalIgnoreCase) || !File.Exists(file)) return false;
		var link = (IShellLink)new ShellLink(); var target = new StringBuilder(1024);
		try { ((IPersistFile)link).Load(file, 0); link.GetPath(target, target.Capacity, IntPtr.Zero, 0); return Path.GetFullPath(target.ToString()).Equals(Path.Combine(game, "TAK Remaster.exe"), StringComparison.OrdinalIgnoreCase); }
		catch (Exception e) { if (e is COMException || e is IOException || e is UnauthorizedAccessException || e is ArgumentException || e is NotSupportedException) return false; throw; }
		finally { Marshal.FinalReleaseComObject(link); }
	}
	// The script object of Windows (WScript.Shell) loses Russian letters on some systems, this one doesn't
	[ComImport, Guid("000214F9-0000-0000-C000-000000000046"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
	interface IShellLink
	{
		void GetPath([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder file, int size, IntPtr data, uint flags);
		void GetIDList(out IntPtr list); void SetIDList(IntPtr list);
		void GetDescription(IntPtr text, int size); void SetDescription([MarshalAs(UnmanagedType.LPWStr)] string text);
		void GetWorkingDirectory(IntPtr folder, int size); void SetWorkingDirectory([MarshalAs(UnmanagedType.LPWStr)] string folder);
		void GetArguments(IntPtr text, int size); void SetArguments([MarshalAs(UnmanagedType.LPWStr)] string text);
		void GetHotkey(out short key); void SetHotkey(short key);
		void GetShowCmd(out int show); void SetShowCmd(int show);
		void GetIconLocation(IntPtr file, int size, out int index); void SetIconLocation([MarshalAs(UnmanagedType.LPWStr)] string file, int index);
		void SetRelativePath([MarshalAs(UnmanagedType.LPWStr)] string file, uint reserved);
		void Resolve(IntPtr window, uint flags);
		void SetPath([MarshalAs(UnmanagedType.LPWStr)] string file);
	}
	[ComImport, Guid("00021401-0000-0000-C000-000000000046")] class ShellLink { }

	// --- Removing: only what was added. An interrupted removal can be repeated.

	public void Remove(string folder)
	{
		string game = Path.GetFullPath(folder).TrimEnd('\\'), dir = Path.Combine(game, "takremaster"); var record = Record.Load(game);      // (the game itself may be gone already)
		if (record == null) throw new SetupException(L.T("В этой папке нет ремастера: ", "There is no remaster in this folder: ") + game);
		CheckNotRunning(game);
		Report(L.T("Удаляю ремастер…", "Removing the remaster…"), 0);
		try
		{
			string dll = Path.Combine(game, "glide3x.dll"), aside = Path.Combine(dir, @"backup\glide3x.dll");
			if (File.Exists(dll) && IsOurs(dll)) File.Delete(dll);
			if (File.Exists(aside) && !File.Exists(dll)) File.Move(aside, dll);
			if (GetRenderer() == 4 && record.Renderer != 4) SetRenderer(record.Renderer);
			foreach (var s in record.Shortcuts.Where(s => LeadsTo(s, game))) File.Delete(s);
			foreach (var f in record.Files.Concat(Packs.Select(p => @"takremaster\" + p + ".new")).Concat(new[] { "takremaster.log" }).Where(f => f != "glide3x.dll" && f != @"takremaster\Uninstall.exe"))
			{
				string p = Path.GetFullPath(Path.Combine(game, f));
				if (p.StartsWith(game + "\\", StringComparison.OrdinalIgnoreCase) && File.Exists(p)) File.Delete(p);
			}
			// These two folders are made by the installer and hold nothing else
			foreach (var d in new[] { "build", "launcher" }) if (Directory.Exists(Path.Combine(dir, d))) Directory.Delete(Path.Combine(dir, d), true);
			string own = Path.Combine(dir, "Uninstall.exe");
			for (int i = 0; ; i++) try { File.Delete(own); break; } catch (UnauthorizedAccessException) { if (i == 50) throw; Thread.Sleep(100); }      // it may be just closing, see StartCopy
			File.Delete(Record.PathIn(game));
			// Folders only when they are empty: what others have put there stays
			foreach (var d in new[] { @"dxvk", "backup", "licenses", "" }) { string p = Path.Combine(dir, d).TrimEnd('\\'); if (Directory.Exists(p) && !Directory.EnumerateFileSystemEntries(p).Any()) try { Directory.Delete(p); } catch (IOException) { } }
		}
		catch (IOException e) { throw new SetupException(L.T("Удаление не закончено: ", "The removal is not finished: ") + e.Message + L.T(" Запустите его ещё раз.", " Run it again."), e); }
		catch (UnauthorizedAccessException e) { throw new SetupException(L.T("Удаление не закончено: ", "The removal is not finished: ") + e.Message + L.T(" Запустите его ещё раз.", " Run it again."), e); }
		Report(L.T("Ремастер удалён, игра такая же, как до него.", "The remaster is removed, the game is as it was before."), 1);
	}
}

class SetupWindow : Form
{
	readonly Payload payload; readonly Setup setup = new Setup();
	readonly TextBox game = new TextBox();
	readonly Button browse = new Button(), install = new Button(), remove = new Button(), close = new Button(), play = new Button();
	readonly Label state = new Label(), note = new Label(), space = new Label(), progress = new Label();
	readonly CheckBox textures = new CheckBox(), shortcuts = new CheckBox();
	readonly ProgressBar bar = new ProgressBar();
	readonly FlowLayoutPanel panel = new FlowLayoutPanel();
	bool isBusy, isValid, closeWhenDone, isCancelling; string checkedFolder; bool isKnown = true;
	const int Wide = 560;

	/// <summary>Without a payload the window only removes.</summary>
	public SetupWindow(Payload payload, string folder)
	{
		this.payload = payload;
		Text = "TAK Remaster " + Setup.Version; Font = new Font("Segoe UI", 10);
		AutoScaleDimensions = new SizeF(96, 96); AutoScaleMode = AutoScaleMode.Dpi;
		FormBorderStyle = FormBorderStyle.FixedDialog; MaximizeBox = false; StartPosition = FormStartPosition.CenterScreen; AutoSize = true; AutoSizeMode = AutoSizeMode.GrowAndShrink;
		Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
		panel.FlowDirection = FlowDirection.TopDown; panel.WrapContents = false; panel.AutoSize = true; panel.Padding = new Padding(16); Controls.Add(panel);

		AddLabel(L.T("Папка игры Total Annihilation: Kingdoms", "Folder of Total Annihilation: Kingdoms"));
		var row = new FlowLayoutPanel { AutoSize = true, WrapContents = false, Margin = new Padding(0) };
		game.Width = Wide - 100; browse.Text = L.T("Обзор…", "Browse…"); browse.AutoSize = true; row.Controls.Add(game); row.Controls.Add(browse); panel.Controls.Add(row);
		AddText(state, 3);
		if (payload != null)
		{
			AddLabel(L.T("Что поставить", "What to install"));
			var core = new CheckBox { Checked = true, Enabled = false }; core.CheckState = CheckState.Checked; AddChoice(core, L.T("Ремастер и лаунчер: высокое разрешение, масштаб, исправления", "Remaster and launcher: high resolution, scale, fixes"));
			AddChoice(textures, L.T("Текстуры 4x", "4x textures")); textures.Checked = true;
			AddText(note, 21); AddChoice(shortcuts, L.T("Ярлык на рабочем столе", "Shortcut on the desktop")); shortcuts.Checked = true;
			AddText(space, 3);
		}
		bar.Width = Wide; bar.Height = 18; bar.Maximum = 1000; bar.Margin = new Padding(3, 12, 3, 0); panel.Controls.Add(bar);
		progress.AutoSize = true; progress.MinimumSize = progress.MaximumSize = new Size(Wide, 0); panel.Controls.Add(progress);
		var buttons = new FlowLayoutPanel { AutoSize = true, Margin = new Padding(0, 8, 0, 0) };
		foreach (var b in new[] { install, play, remove, close }) { b.AutoSize = true; b.Padding = new Padding(8, 2, 8, 2); buttons.Controls.Add(b); }
		panel.Controls.Add(buttons);
		play.Text = L.T("Открыть лаунчер", "Open the launcher"); remove.Text = L.T("Удалить", "Remove"); close.Text = L.T("Закрыть", "Close"); ShowButtons(false);

		game.TextChanged += delegate { FolderChanged(); };
		textures.CheckedChanged += delegate { ShowState(); };
		browse.Click += delegate { using (var d = new FolderBrowserDialog { SelectedPath = Directory.Exists(game.Text) ? game.Text : "", ShowNewFolderButton = false }) if (d.ShowDialog(this) == DialogResult.OK) game.Text = d.SelectedPath; };
		install.Click += delegate { StartInstall(); };
		remove.Click += delegate { StartRemove(); };
		close.Click += delegate { if (!isBusy) Close(); else Cancel(); };
		play.Click += delegate { try { Process.Start(new ProcessStartInfo(Path.Combine(Folder, "TAK Remaster.exe")) { WorkingDirectory = Folder }); Close(); } catch (Win32Exception e) { progress.Text = e.Message; } };
		game.Text = folder; if (folder == "") FolderChanged();
	}

	void AddLabel(string text) { panel.Controls.Add(new Label { Text = text, AutoSize = true, Margin = new Padding(3, 10, 3, 2), Font = new Font(Font, FontStyle.Bold) }); }
	void AddText(Label label, int left) { label.AutoSize = true; label.MaximumSize = new Size(Wide - left, 0); label.Margin = new Padding(left, 0, 3, 3); panel.Controls.Add(label); }
	void AddChoice(ButtonBase choice, string text) { choice.Text = text; choice.AutoSize = true; panel.Controls.Add(choice); }
	// Windows puts a button that is shown later in front of the others
	void ShowButtons(bool isDone) { install.Visible = payload != null && !isDone; play.Visible = isDone; foreach (var b in new[] { close, remove, play, install }) b.Parent.Controls.SetChildIndex(b, 0); }
	string Folder { get { return game.Text.Trim().TrimEnd('\\'); } }

	void FolderChanged()
	{
		string problem = null; bool installed = false, unfinished = false, ready = false, isGame = true;
		try { problem = Setup.Problem(Folder); isGame = problem == null; if (isGame || Path.IsPathRooted(Folder) && Directory.Exists(Folder) && Setup.IsInstalled(Folder)) { var r = Record.Load(Folder); installed = r != null; ready = installed && r.Textures == Setup.TexturesVersion && Setup.HasTextures(Folder); unfinished = installed && !ready && Setup.IsUnfinished(Folder); if (Folder != checkedFolder) { isKnown = Setup.IsKnown(Folder); checkedFolder = Folder; } } }
		catch (ArgumentException) { } catch (IOException e) { problem = e.Message; } catch (UnauthorizedAccessException e) { problem = e.Message; } catch (SetupException e) { problem = e.Message; }
		isValid = problem == null;
		if (!isGame && installed) problem = L.T("Самой игры здесь уже нет, а ремастер остался: его можно удалить.", "The game itself is gone, but the remaster is still here: it can be removed.");
		state.Text = problem ?? (unfinished ? L.T("Ремастер стоит, но текстуры не докачаны. Установка продолжится с того же места.", "The remaster is here, but its textures are not complete. The installation will go on where it stopped.") : installed ? L.T("Ремастер здесь уже стоит: его можно обновить или удалить.", "The remaster is here already: it can be updated or removed.")
			: payload == null ? L.T("В этой папке нет ремастера.", "There is no remaster in this folder.") : isKnown ? L.T("Игра найдена, версия подходит.", "The game was found, its version fits.") : L.T("Игра найдена, но это не версия GOG 2.1.0.23, на которой ремастер проверен. Он может не заработать, тогда его можно удалить.", "The game was found, but it is not GOG 2.1.0.23, the version the remaster was tested with. It may not work; then it can be removed."));
		state.ForeColor = isValid ? (isKnown || installed ? SystemColors.ControlText : Color.DarkGoldenrod) : Color.Firebrick;
		remove.Visible = installed || payload == null; remove.Enabled = installed && !isBusy;
		install.Text = unfinished ? L.T("Продолжить", "Go on") : installed ? L.T("Обновить", "Update") : L.T("Установить", "Install");
		if (payload != null) note.Text = ready ? L.T("Уже есть, заново качать не нужно.", "They are here already and need not be downloaded again.") : L.T("Готовые, скачиваются из интернета: ", "Finished ones from the internet, a download of ") + Setup.SizeText(payload.Textures.Packed) + L.T(".\nМожно прервать и продолжить позже.", ".\nThis can be interrupted and continued later.");
		hasReady = ready; ShowState();
	}
	bool hasReady;
	Options Chosen() { return new Options { Game = Folder, Textures = textures.Checked && !hasReady, Shortcuts = shortcuts.Checked }; }
	void ShowState()
	{
		if (payload == null) return;
		textures.Enabled = !isBusy && !hasReady; install.Enabled = isValid && !isBusy; space.Text = ""; if (!isValid) return;
		try { long n = Setup.Needed(payload, Chosen()), free = Setup.FreeSpace(Folder); space.Text = L.T("Нужно места: ", "Space needed: ") + Setup.SizeText(n) + L.T(", свободно: ", ", free: ") + Setup.SizeText(free) + (textures.Checked && !hasReady ? L.T(". После установки останется занято ", ". After the installation it takes ") + Setup.SizeText(payload.Textures.Size) : ""); space.ForeColor = n > free ? Color.Firebrick : SystemColors.ControlText; }
		catch (Exception e) { if (!(e is ArgumentException || e is IOException || e is UnauthorizedAccessException)) throw; }
	}

	void StartInstall()
	{
		var o = Chosen();
		if (!Setup.CanWrite(o.Game)) { if (MessageBox.Show(this, L.T("В эту папку можно писать только с правами администратора. Перезапустить установщик с ними?", "Writing into this folder needs administrator rights. Restart the installer with them?"), Text, MessageBoxButtons.YesNo) == DialogResult.Yes) Restart(o.Game); return; }
		Run(() => { setup.Install(payload, o); return () => { FolderChanged(); progress.Text = string.Join("\n", new[] { setup.Notes.Count == 0 ? L.T("Готово.", "Done.") : null }.Concat(setup.Notes).Where(t => t != null)); ShowButtons(setup.Notes.Count == 0); }; });
	}
	void StartRemove()
	{
		string folder = Folder;
		if (MessageBox.Show(this, L.T("Удалить ремастер?\nФайлы самой игры и сохранения останутся, текстуры 4x удалятся.\n\n", "Remove the remaster?\nThe game and its saved games stay, the 4x textures are deleted.\n\n") + folder, Text, MessageBoxButtons.YesNo) != DialogResult.Yes) return;
		if (!Setup.CanWrite(folder)) { Restart(folder); return; }
		Run(() => { setup.Remove(folder); return () => { FolderChanged(); ShowButtons(false); progress.Text = L.T("Ремастер удалён, игра такая же, как до него.", "The remaster is removed, the game is as it was before."); }; });
	}
	void Restart(string folder)
	{
		try { Process.Start(new ProcessStartInfo(Application.ExecutablePath, "--folder \"" + folder + "\"") { Verb = "runas", UseShellExecute = true }); Close(); }
		catch (Win32Exception) { progress.Text = L.T("Без прав администратора в эту папку не записать.", "This folder can't be written without administrator rights."); }
	}

	/// <summary>Runs the work beside the window, then what it returns in the window.</summary>
	void Run(Func<Action> work)
	{
		SetBusy(true); isCancelling = false; setup.Reset(); string text = ""; double part = 0; setup.Report = (t, p) => { text = t; part = p; };
		var timer = new System.Windows.Forms.Timer { Interval = 200 }; timer.Tick += delegate { progress.Text = isCancelling ? L.T("Останавливаю…", "Stopping…") : text; bar.Value = (int)(part * 1000); }; timer.Start();
		NoSleep(true);
		var thread = new Thread(() =>
		{
			Action after = null; string error = null;
			try { after = work(); } catch (CancelledException) { error = L.T("Остановлено.", "Stopped."); } catch (Exception e) { error = e is SetupException ? e.Message : e.ToString(); }
			BeginInvoke(new Action(() => { timer.Dispose(); NoSleep(false); SetBusy(false); bar.Value = error == null && setup.Notes.Count == 0 ? 1000 : 0; if (error == null) after(); else { FolderChanged(); progress.Text = error; } if (closeWhenDone) Close(); }));
		});
		thread.SetApartmentState(ApartmentState.STA); thread.Start();	// STA: for the shortcut
	}
	// The computer must not fall asleep over the textures
	[DllImport("kernel32.dll")] static extern uint SetThreadExecutionState(uint flags);
	static void NoSleep(bool on) { SetThreadExecutionState(on ? 0x80000001 : 0x80000000); }

	void Cancel()
	{
		if (isCancelling) return;
		isCancelling = true; close.Enabled = false; ThreadPool.QueueUserWorkItem(delegate { setup.Cancel(); });
	}
	void SetBusy(bool busy)
	{
		isBusy = busy; game.Enabled = browse.Enabled = shortcuts.Enabled = install.Enabled = remove.Enabled = play.Enabled = !busy; textures.Enabled = !busy && !hasReady;
		close.Text = busy ? L.T("Остановить", "Stop") : L.T("Закрыть", "Close"); close.Enabled = true;
	}
	protected override void OnFormClosing(FormClosingEventArgs e)
	{
		if (isBusy) { e.Cancel = closeWhenDone = true; Cancel(); }
		base.OnFormClosing(e);
	}
	/// <summary>For the guide and for checks: a picture of the window that never comes to the front.</summary>
	protected override bool ShowWithoutActivation { get { return Picture != null; } }
	public string Picture;
	protected override void OnShown(EventArgs e)
	{
		base.OnShown(e); if (Picture == null) return;
		using (var b = new Bitmap(Width, Height)) { DrawToBitmap(b, new Rectangle(0, 0, Width, Height)); b.Save(Picture, System.Drawing.Imaging.ImageFormat.Png); }
		Close();
	}
}

static class Program
{
	[STAThread]
	static int Main(string[] args)
	{
		string own = Application.ExecutablePath, problem = null; Payload payload = null;
		try { payload = Payload.Find(own); } catch (InvalidDataException) { problem = L.T("Установщик повреждён или скачан не полностью.", "The installer is damaged or was not downloaded completely."); } catch (IOException e) { problem = e.Message; }
		using (payload)
		{
			if (args.Length > 1 && args[0] == "--remove" && own.StartsWith(Path.GetFullPath(args[1]).TrimEnd('\\') + "\\", StringComparison.OrdinalIgnoreCase)) { StartCopy(own, "--remove", args[1]); return 0; }
			if (args.Length > 1 && (args[0] == "--install" || args[0] == "--remove")) return RunQuietly(payload, args);
			Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false);
			string folder = args.Length >= 2 && args[0] == "--folder" ? args[1] : null;
			if (payload == null && folder == null)
			{
				folder = Path.GetDirectoryName(Path.GetDirectoryName(own)) ?? "";
				if (problem == null && !Setup.IsInstalled(folder)) problem = L.T("В установщике нет файлов ремастера: он скачан не полностью.", "The installer has no files of the remaster: it was not downloaded completely.");
				if (problem != null) { MessageBox.Show(problem, "TAK Remaster"); return 1; }
				StartCopy(own, "--folder", folder); return 0;
			}
			var window = new SetupWindow(payload, folder ?? Setup.FindGame());
			if (args.Length == 4 && args[2] == "--picture") { window.Picture = args[3]; window.StartPosition = FormStartPosition.Manual; window.Location = new Point(-32000, -32000); window.ShowInTaskbar = false; }
			Application.Run(window); return 0;
		}
	}

	// Started in the game folder: go on from a copy, so that this file can be deleted too
	static void StartCopy(string own, string what, string folder)
	{
		string copy = Path.Combine(Path.GetTempPath(), "TAKRemasterUninstall.exe"); File.Copy(own, copy, true);
		Process.Start(new ProcessStartInfo(copy, what + " \"" + folder.TrimEnd('\\') + "\"") { UseShellExecute = false });
	}

	static int RunQuietly(Payload payload, string[] args)
	{
		var setup = new Setup(); string last = null; int percent = -1;
		var output = new StreamWriter(Console.OpenStandardOutput(), new UTF8Encoding(false)) { AutoFlush = true, NewLine = "\n" };
		setup.Report = (text, part) => { int p = (int)(part * 20) * 5; if (text.Split(',')[0] == last && p == percent) return; last = text.Split(',')[0]; percent = p; output.WriteLine("{0,3}% {1}", p, text); };
		try
		{
			if (args[0] == "--remove") setup.Remove(args[1]);
			else
			{
				if (payload == null) throw new SetupException(L.T("Этот файл умеет только удалять.", "This file can only remove the remaster."));
				setup.Install(payload, new Options { Game = args[1], Textures = !args.Contains("--no-textures"), Again = args.Contains("--again"), Shortcuts = !args.Contains("--no-shortcuts") });
			}
			foreach (var note in setup.Notes) output.WriteLine(note);
			return setup.HasFailed ? 2 : 0;
		}
		catch (SetupException e) { output.WriteLine(e.Message); return 1; }
	}
}
