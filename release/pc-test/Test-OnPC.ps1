<#
Tries RiptOPL and the emulators in PCSX2. The NES, SNES, GENESIS and ART folders next to pc-test are packed into a disk
image that PCSX2 plugs in as a USB stick. PCSX2 gets its own settings folder here, copied from yours, so
your normal PCSX2 settings are only read.
#>
param(
    [string]$Pcsx2 = (Join-Path $env:ProgramFiles 'PCSX2\pcsx2-qt.exe'),
    [string]$Settings = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'PCSX2'),
    [switch]$NoCovers,
    [switch]$PrepareOnly
)
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$release = Split-Path $here
$work = Join-Path $here 'work'
$image = Join-Path $work 'usb.img'
$sigFile = Join-Path $work 'usb.txt'
$userIni = Join-Path $Settings 'inis\PCSX2.ini'

foreach ($need in $Pcsx2, $userIni) {
    if (-not (Test-Path -LiteralPath $need)) { Write-Host "Not found: $need"; Write-Host 'PCSX2 has to be installed and set up with your BIOS first.'; exit 1 }
}
foreach ($d in "$release\NES", "$release\SNES", "$release\GENESIS", "$release\ART", "$work\opl", "$work\data\PCSX2\inis") { [void][IO.Directory]::CreateDirectory($d) }
Copy-Item -LiteralPath "$release\riptopl-packed.elf" "$work\opl\riptopl.elf" -Force
if (-not (Test-Path "$work\opl\settings_riptopl.cfg")) { [IO.File]::WriteAllText("$work\opl\settings_riptopl.cfg", "usb_mode=2`r`nenable_usb=1`r`n") }

$nes = @([IO.Directory]::GetFiles("$release\NES") | Where-Object { $_ -like '*.nes' })
$snes = @([IO.Directory]::GetFiles("$release\SNES") | Where-Object { $_ -match '\.(sfc|smc)$' })
$gen = @([IO.Directory]::GetFiles("$release\GENESIS") | Where-Object { $_ -match '\.(md|gen|smd|bin)$' })
Write-Host "$($nes.Count) NES, $($snes.Count) SNES and $($gen.Count) Genesis game(s) in $release"
if (-not ($nes.Count + $snes.Count + $gen.Count)) { Write-Host 'Put .nes files in the NES folder, .sfc or .smc files in SNES, or .md, .gen, .smd or .bin files in GENESIS, then start this again.'; exit 1 }
foreach ($need in $(if ($nes.Count) { 'NES\nes.elf' }), $(if ($snes.Count) { 'SNES\snes.elf' }), $(if ($gen.Count) { 'GENESIS\genesis.elf' })) {
    if ($need -and -not (Test-Path -LiteralPath "$release\$need")) { Write-Host "$need is missing from $release"; exit 1 }
}
$art = @($nes | ForEach-Object { [IO.Path]::GetFileNameWithoutExtension($_) }) + @($snes + $gen | ForEach-Object { [IO.Path]::GetFileName($_) })
$bare = @($art | Where-Object { -not (Test-Path -LiteralPath "$release\ART\$($_)_COV.png") })
if (-not $NoCovers -and $bare.Count -and (Read-Host "$($bare.Count) without a cover. Look for covers first? Type Y or N") -match '^\s*y') {
    & powershell -NoProfile -ExecutionPolicy Bypass -File "$release\covers\Get-Covers.ps1" -Drive $release
}

Add-Type @'
using System; using System.Collections.Generic; using System.IO; using System.Text;
public static class UsbImage {
    // A partitioned FAT32 disk holding copies of some of a folder's subfolders, long file names included
    const int SEC = 512, START = 2048, RES = 32;
    static string[] only; static FileStream f; static List<uint> fat; static long data0; static int cl;

    static long Tree(string dir) { // bytes needed, rounded up
        long n = 64 * 1024 + Directory.GetFileSystemEntries(dir).Length * 1024L;
        foreach (string p in Directory.GetFiles(dir)) n += new FileInfo(p).Length + 8192;
        foreach (string p in Directory.GetDirectories(dir)) n += Tree(p);
        return n;
    }
    static uint Alloc(long bytes) {
        int n = (int)Math.Max(1, (bytes + cl - 1) / cl); uint first = (uint)fat.Count;
        for (int i = 0; i < n; i++) fat.Add(i < n - 1 ? first + (uint)i + 1 : 0x0FFFFFFF);
        return first;
    }
    static void Write(uint cluster, byte[] b) { f.Position = data0 + (cluster - 2L) * cl; f.Write(b, 0, b.Length); }
    static void P16(byte[] b, int o, int v) { b[o] = (byte)v; b[o + 1] = (byte)(v >> 8); }
    static void P32(byte[] b, int o, long v) { P16(b, o, (int)(v & 0xFFFF)); P16(b, o + 2, (int)((v >> 16) & 0xFFFF)); }

    static byte[] Short(string name, HashSet<string> used) {
        StringBuilder s = new StringBuilder(), e = new StringBuilder();
        string stem = Path.GetFileNameWithoutExtension(name).ToUpperInvariant(), ext = Path.GetExtension(name).ToUpperInvariant();
        foreach (char c in stem) if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) s.Append(c);
        foreach (char c in ext) if (((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) && e.Length < 3) e.Append(c);
        if (s.Length == 0) s.Append('X');
        string b = s.ToString();
        bool same = b == Path.GetFileNameWithoutExtension(name) && b.Length <= 8;
        for (int k = 1; ; k++) {
            string tail = "~" + k, t = same && k == 1 ? b : b.Substring(0, Math.Min(b.Length, 8 - tail.Length)) + tail;
            string full = t.PadRight(8) + e.ToString().PadRight(3);
            if (used.Add(full)) return Encoding.ASCII.GetBytes(full);
        }
    }
    static byte[] Entry(byte[] sfn, int attr, uint cluster, long size) {
        byte[] b = new byte[32]; Array.Copy(sfn, b, 11); b[11] = (byte)attr;
        DateTime t = DateTime.Now; int date = (t.Year - 1980) << 9 | t.Month << 5 | t.Day;
        P16(b, 16, date); P16(b, 18, date); P16(b, 24, date);
        P16(b, 20, (int)(cluster >> 16)); P16(b, 26, (int)(cluster & 0xFFFF)); P32(b, 28, size);
        return b;
    }
    static void Add(List<byte> dir, string name, HashSet<string> used, int attr, uint cluster, long size) {
        byte[] sfn = Short(name, used); int sum = 0;
        foreach (byte c in sfn) sum = (((sum & 1) << 7) + (sum >> 1) + c) & 255;
        int parts = (name.Length + 12) / 13; int[] at = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
        for (int p = parts; p > 0; p--) {
            byte[] b = new byte[32]; b[0] = (byte)(p | (p == parts ? 0x40 : 0)); b[11] = 0x0F; b[13] = (byte)sum;
            for (int i = 0; i < 13; i++) { int k = (p - 1) * 13 + i; P16(b, at[i], k < name.Length ? name[k] : k == name.Length ? 0 : 0xFFFF); }
            dir.AddRange(b);
        }
        dir.AddRange(Entry(sfn, attr, cluster, size));
    }
    // room: spare entries, for the folders and saves the PS2 adds
    static void Folder(string path, uint me, uint parent, bool root) {
        List<byte> d = new List<byte>(); HashSet<string> used = new HashSet<string>();
        if (!root) { d.AddRange(Entry(Encoding.ASCII.GetBytes(".          "), 16, me, 0)); d.AddRange(Entry(Encoding.ASCII.GetBytes("..         "), 16, parent, 0)); }
        foreach (string p in Directory.GetDirectories(path)) {
            if (root && Array.IndexOf(only, Path.GetFileName(p).ToUpperInvariant()) < 0) continue;
            uint c = Alloc(Size(p)); Folder(p, c, root ? 0 : me, false);
            Add(d, Path.GetFileName(p), used, 16, c, 0);
        }
        foreach (string p in root ? new string[0] : Directory.GetFiles(path)) {
            byte[] b = File.ReadAllBytes(p); uint c = 0;
            if (b.Length > 0) { c = Alloc(b.Length); Write(c, b); }
            Add(d, Path.GetFileName(p), used, 32, c, b.Length);
        }
        Write(me, d.ToArray());
    }
    static long Size(string dir) { long n = 64 * 32; foreach (string p in Directory.GetFileSystemEntries(dir)) n += 32 * (2 + (Path.GetFileName(p).Length + 12) / 13); return n; }

    public static long Make(string folder, string[] subfolders, string file) {
        only = subfolders; long need = 0; foreach (string s in only) need += Tree(Path.Combine(folder, s));
        long bytes = Math.Max(64L << 20, need * 11 / 10 + (32L << 20));
        int spc = bytes >= (300L << 20) ? 8 : 1; cl = spc * SEC;
        long total = bytes / SEC, part = total - START, fatSec = (part - RES) / (128 * spc) + 1, clusters = (part - RES - 2 * fatSec) / spc;
        data0 = (START + RES + 2 * fatSec) * SEC;
        fat = new List<uint> { 0x0FFFFFF8, 0x0FFFFFFF };
        using (f = new FileStream(file, FileMode.Create, FileAccess.ReadWrite)) {
            f.SetLength(total * SEC);
            uint root = Alloc(Size(folder)); Folder(folder, root, 0, true);
            if (fat.Count > clusters) throw new Exception("the image came out too small");
            byte[] b = new byte[fat.Count * 4]; for (int i = 0; i < fat.Count; i++) P32(b, i * 4, fat[i]);
            for (int k = 0; k < 2; k++) { f.Position = (START + RES + k * fatSec) * SEC; f.Write(b, 0, b.Length); }
            byte[] v = new byte[SEC]; v[0] = 0xEB; v[1] = 0x58; v[2] = 0x90; Encoding.ASCII.GetBytes("MSDOS5.0").CopyTo(v, 3);
            P16(v, 11, SEC); v[13] = (byte)spc; P16(v, 14, RES); v[16] = 2; v[21] = 0xF8; P16(v, 24, 63); P16(v, 26, 255);
            P32(v, 28, START); P32(v, 32, part); P32(v, 36, fatSec); P32(v, 44, root); P16(v, 48, 1); P16(v, 50, 6);
            v[64] = 0x80; v[66] = 0x29; P32(v, 67, 0x52455431); Encoding.ASCII.GetBytes("RETROTEST  FAT32   ").CopyTo(v, 71); v[510] = 0x55; v[511] = 0xAA;
            byte[] n = new byte[SEC]; Encoding.ASCII.GetBytes("RRaA").CopyTo(n, 0); Encoding.ASCII.GetBytes("rrAa").CopyTo(n, 484);
            P32(n, 488, clusters + 2 - fat.Count); P32(n, 492, fat.Count); n[510] = 0x55; n[511] = 0xAA;
            foreach (int s in new int[] { 0, 6 }) { f.Position = (START + s) * SEC; f.Write(v, 0, SEC); f.Write(n, 0, SEC); }
            byte[] m = new byte[SEC]; m[446] = 0x80; m[447] = 0xFE; m[448] = m[449] = 0xFF; m[450] = 0x0C; m[451] = 0xFE; m[452] = m[453] = 0xFF;
            P32(m, 454, START); P32(m, 458, part); m[510] = 0x55; m[511] = 0xAA; f.Position = 0; f.Write(m, 0, SEC);
        }
        return bytes;
    }
}
'@

# The image is only rebuilt when the folders changed, because saves made in PCSX2 live inside it
$sig = (Get-ChildItem -LiteralPath "$release\NES", "$release\SNES", "$release\GENESIS", "$release\ART" -Recurse -File | Where-Object { $_.Name -notin 'nes.elf', 'snes.elf', 'genesis.elf' } | ForEach-Object { "$($_.FullName)|$($_.Length)|$($_.LastWriteTimeUtc.Ticks)" }) -join "`n"
foreach ($elf in "$release\NES\nes.elf", "$release\SNES\snes.elf", "$release\GENESIS\genesis.elf") { if (Test-Path -LiteralPath $elf) { $sig += "`n" + (Get-FileHash -LiteralPath $elf).Hash } }
if (-not (Test-Path $image) -or -not (Test-Path $sigFile) -or [IO.File]::ReadAllText($sigFile) -ne $sig) {
    Write-Host 'Packing the NES, SNES, GENESIS and ART folders...'
    if (Test-Path $sigFile) { Remove-Item $sigFile }
    try { [void][UsbImage]::Make($release, @('NES', 'SNES', 'GENESIS', 'ART'), $image) } catch { Write-Host "Could not write the USB image. Is the test already running? ($($_.Exception.GetBaseException().Message))"; exit 1 }
    [IO.File]::WriteAllText($sigFile, $sig)
}

# Your PCSX2 settings (controller, BIOS choice, graphics) with the USB stick added
$set = [ordered]@{
    'UI|SetupWizardIncomplete' = 'false'; 'UI|ConfirmShutdown' = 'false'; 'EmuCore|HostFs' = 'true'
    'USB1|Type' = 'Msd'; 'USB1|Msd_ImagePath' = $image; 'USB1|Msd_ImagePathMsd' = $image
}
$lines = New-Object Collections.Generic.List[string]
$section = ''; $done = @{}; $bios = 'bios'
function Add-Rest { foreach ($k in $set.Keys) { if (-not $done[$k] -and $k.StartsWith("$section|")) { $lines.Add("$($k.Split('|')[1]) = $($set[$k])"); $done[$k] = 1 } } }
foreach ($l in [IO.File]::ReadAllLines($userIni)) {
    if ($l -match '^\[(.+)\]') { Add-Rest; $section = $Matches[1]; $lines.Add($l); continue }
    if ($section -eq 'GameList') { continue }
    if ($l -match '^(\S+)\s*=\s*(.*)$') {
        $k = "$section|$($Matches[1])"
        if ($set.Contains($k)) { if (-not $done[$k]) { $lines.Add("$($Matches[1]) = $($set[$k])"); $done[$k] = 1 }; continue }
        if ($k -eq 'Folders|Bios') { # keep using your own BIOS folder
            $bios = $Matches[2]
            if (-not [IO.Path]::IsPathRooted($bios)) { $bios = Join-Path $Settings $bios }
            $lines.Add("Bios = $bios"); continue
        }
    }
    $lines.Add($l)
}
Add-Rest
foreach ($s in ($set.Keys | ForEach-Object { $_.Split('|')[0] } | Select-Object -Unique)) { if ($set.Keys | Where-Object { $_.StartsWith("$s|") -and -not $done[$_] }) { $section = $s; $lines.Add("[$s]"); Add-Rest } }
[IO.File]::WriteAllLines("$work\data\PCSX2\inis\PCSX2.ini", $lines)

if ($PrepareOnly) { Write-Host 'Ready.'; exit 0 }
Write-Host 'Starting PCSX2...'
Start-Process $Pcsx2 -ArgumentList '-datapath', "`"$work\data`"", '-batch', '-fastboot', '-elf', "`"$work\opl\riptopl.elf`""
