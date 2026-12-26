<#
Finds box art for the games in the NES, SNES, GENESIS and GB folders of a drive and saves it in <drive>\ART, sized for the PS2:
"Game.nes" gets "Game_COV.png"; the others keep their ending: "Game.sfc" gets "Game.sfc_COV.png", "Game.gb" gets "Game.gb_COV.png".
The pictures come from the libretro thumbnails collection on GitHub.

  Get-Covers.ps1                       asks for what it needs
  Get-Covers.ps1 -Drive E: -Style 3D
  -Replace   also remake covers that are already there
  -List      only show which picture each game would get; nothing is saved
#>
param(
    [string]$Drive,
    [ValidateSet('Flat', '3D')][string]$Style,
    [switch]$Replace,
    [switch]$List,
    [string]$ListUrl = 'https://api.github.com/repos/libretro-thumbnails/{0}/git/trees/master?recursive=1',
    [string]$ImageUrl = 'https://raw.githubusercontent.com/libretro-thumbnails/{0}/master/Named_Boxarts/'
)
$consoles = @(
    @{ Name = 'NES'; Match = '\.nes$'; Art = @('Nintendo_-_Nintendo_Entertainment_System') }
    @{ Name = 'SNES'; Match = '\.(sfc|smc)$'; Art = @('Nintendo_-_Super_Nintendo_Entertainment_System') }
    @{ Name = 'GENESIS'; Match = '\.(md|gen|smd|bin)$'; Art = @('Sega_-_Mega_Drive_-_Genesis') }
    @{ Name = 'GB'; Match = '\.gbc?$'; Art = @('Nintendo_-_Game_Boy', 'Nintendo_-_Game_Boy_Color') }
)
$ErrorActionPreference = 'Stop'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$asked = -not $Drive

if (-not $Drive) {
    $found = @([IO.DriveInfo]::GetDrives() | Where-Object { $d = $_; $d.IsReady -and ($consoles | Where-Object { Test-Path -LiteralPath (Join-Path $d.Name $_.Name) }) } | ForEach-Object { $_.Name })
    if ($found.Count -eq 1) {
        $Drive = $found[0]
        Write-Host "Found your games on $Drive"
    } else {
        $Drive = Read-Host "Which drive has your $($consoles.Name -join ', ') folders (for example E:)"
    }
}
if ($Drive -match '^[A-Za-z]:?$') { $Drive = $Drive.Substring(0, 1) + ':\' }
foreach ($c in $consoles) {
    $folder = Join-Path $Drive $c.Name
    $c.Games = @(if (Test-Path -LiteralPath $folder) { [IO.Directory]::GetFiles($folder) | Where-Object { $_ -match $c.Match } | ForEach-Object { [IO.Path]::GetFileName($_) } | Sort-Object })
}
if (-not ($consoles | Where-Object { $_.Games.Count })) { Write-Host "There are no games in the $($consoles.Name -join ', ') folders of $Drive (.nes; .sfc, .smc; .md, .gen, .smd, .bin; .gb, .gbc)"; exit 1 }

if (-not $Style) {
    $Style = 'Flat'
    if (-not $List -and (Read-Host 'Flat covers or 3D boxes? Type F or 3') -match '3') { $Style = '3D' }
}
if ($asked -and -not $List -and -not $Replace) { $Replace = (Read-Host 'Replace covers that are already there? Type Y or N') -match '^\s*y' }

Add-Type -ReferencedAssemblies System.Drawing @'
using System; using System.Drawing; using System.Drawing.Drawing2D; using System.Drawing.Imaging; using System.IO;
public static class GameCover {
    // At most this big: 256 x 360 with transparency still fits the memory RiptOPL sets aside for one cover
    const int W = 256, H = 360;

    static Graphics Canvas(Bitmap b) {
        Graphics g = Graphics.FromImage(b);
        g.InterpolationMode = InterpolationMode.HighQualityBicubic;
        g.PixelOffsetMode = PixelOffsetMode.HighQuality;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.TextRenderingHint = System.Drawing.Text.TextRenderingHint.AntiAlias;
        return g;
    }
    static void Put(Graphics g, Image src, RectangleF to, RectangleF from, float light) {
        using (ImageAttributes a = new ImageAttributes()) {
            a.SetWrapMode(WrapMode.TileFlipXY); // no faded edges
            ColorMatrix m = new ColorMatrix(); m.Matrix00 = m.Matrix11 = m.Matrix22 = light;
            a.SetColorMatrix(m);
            PointF[] p = { new PointF(to.Left, to.Top), new PointF(to.Right, to.Top), new PointF(to.Left, to.Bottom) };
            g.DrawImage(src, p, from, GraphicsUnit.Pixel, a);
        }
    }
    static Bitmap Flat(Image src, int w, int h, PixelFormat f) {
        Bitmap b = new Bitmap(w, h, f);
        using (Graphics g = Canvas(b)) { g.Clear(Color.Black); Put(g, src, new RectangleF(0, 0, w, h), new RectangleF(0, 0, src.Width, src.Height), 1f); }
        return b;
    }
    // The spine: the cover's left edge colour, darker, with the title reading downwards
    static Bitmap Spine(Bitmap front, string title, int w, int h) {
        long r = 0, gr = 0, bl = 0; int n = 0;
        for (int y = 0; y < front.Height; y += 4) for (int x = 2; x < front.Width / 12; x += 3) { Color c = front.GetPixel(x, y); r += c.R; gr += c.G; bl += c.B; n++; }
        Bitmap b = new Bitmap(w, h, PixelFormat.Format32bppArgb);
        using (Graphics g = Canvas(b)) {
            g.Clear(Color.FromArgb((int)(r * 6 / 10 / n), (int)(gr * 6 / 10 / n), (int)(bl * 6 / 10 / n)));
            g.TranslateTransform(w, 0); g.RotateTransform(90);
            using (StringFormat s = new StringFormat(StringFormat.GenericTypographic)) {
                s.Alignment = StringAlignment.Center; s.LineAlignment = StringAlignment.Center; s.FormatFlags |= StringFormatFlags.NoWrap;
                float size = w * 0.58f;
                while (true) {
                    using (Font f = new Font("Arial", size, FontStyle.Bold, GraphicsUnit.Pixel)) {
                        if (size < w * 0.25f || g.MeasureString(title, f, new PointF(0, 0), s).Width < h * 0.9f) {
                            g.DrawString(title, f, Brushes.White, new RectangleF(0, 0, h, w), s);
                            break;
                        }
                    }
                    size *= 0.92f;
                }
            }
        }
        return b;
    }
    // One side of the box, a column at a time: its height runs from h0 at the left to h1 at the right
    static void Side(Graphics g, Bitmap src, int x0, int x1, float h0, float h1, int height, float light0, float light1) {
        for (int x = x0; x < x1; x++) {
            float t = (x + 0.5f - x0) / (x1 - x0), h = h0 + (h1 - h0) * t;
            float u = t * h0 / (h1 + (h0 - h1) * t); // farther columns are closer together
            float step = Math.Max(1f, (float)src.Width / (x1 - x0));
            float at = Math.Max(0, Math.Min(src.Width - step, u * src.Width - step / 2));
            Put(g, src, new RectangleF(x, (height - h) / 2, 1, h), new RectangleF(at, 0, step, src.Height), light0 + (light1 - light0) * t);
        }
    }
    // SNES boxes are mostly wider than high and Game Boy ones about square. RiptOPL draws them in a square: the rest of it is left clear
    static byte[] Save(Bitmap b, bool square) {
        using (MemoryStream result = new MemoryStream()) {
            if (!square) b.Save(result, ImageFormat.Png);
            else using (Bitmap s = new Bitmap(W, W, PixelFormat.Format32bppArgb)) {
                using (Graphics g = Graphics.FromImage(s)) g.DrawImage(b, new Rectangle((W - b.Width) / 2, (W - b.Height) / 2, b.Width, b.Height), 0, 0, b.Width, b.Height, GraphicsUnit.Pixel);
                s.Save(result, ImageFormat.Png);
            }
            return result.ToArray();
        }
    }
    public static byte[] Make(byte[] data, bool box, string title, bool square) {
        using (MemoryStream ms = new MemoryStream(data))
        using (Image src = Image.FromStream(ms)) {
            int maxH = square ? W : H;
            if (!box) {
                double k = Math.Min(1.0, Math.Min((double)W / src.Width, (double)maxH / src.Height));
                using (Bitmap b = Flat(src, Math.Max(1, (int)Math.Round(src.Width * k)), Math.Max(1, (int)Math.Round(src.Height * k)), PixelFormat.Format24bppRgb))
                    return Save(b, square);
            }
            int w = W, h = H, edge = 62;
            if (square) { // the box keeps the picture's shape, wide or tall
                double k = Math.Min((double)(W - edge / 2) / src.Width, (double)W / src.Height);
                w = (int)Math.Round(src.Width * k) + edge / 2; h = (int)Math.Round(src.Height * k);
            }
            int cw = w * 2, ch = h * 2; // drawn at twice the size, then reduced
            using (Bitmap front = Flat(src, cw - edge, ch, PixelFormat.Format32bppArgb))
            using (Bitmap spine = Spine(front, title, edge * 2, ch * 2))
            using (Bitmap big = new Bitmap(cw, ch, PixelFormat.Format32bppArgb)) {
                using (Graphics g = Canvas(big)) {
                    g.InterpolationMode = InterpolationMode.HighQualityBilinear;
                    g.SmoothingMode = SmoothingMode.None;
                    Side(g, spine, 2, edge, ch * 0.93f, ch - 4f, ch, 0.55f, 0.9f);
                    Side(g, front, edge, cw - 2, ch - 4f, ch * 0.93f, ch, 1f, 0.95f);
                }
                using (Bitmap b = new Bitmap(w, h, PixelFormat.Format32bppArgb)) {
                    using (Graphics g = Canvas(b)) Put(g, big, new RectangleF(0, 0, w, h), new RectangleF(0, 0, cw, ch), 1f);
                    return Save(b, square);
                }
            }
        }
    }
}
'@

# "The Legend of Zelda (USA) [!]" and "Legend of Zelda, The (USA)" both become "legendofzelda"
function Get-Title([string]$name) { ($name -replace '[\(\[].*$', '').Trim() }
function Get-Key([string]$name) {
    $t = (Get-Title $name).ToLowerInvariant().Normalize([Text.NormalizationForm]::FormD) -replace '\p{Mn}', ''
    $t = $t -replace '&', ' and ' -replace '_', ' ' -replace ',\s*(the|a|an)\b', '' -replace '^\s*(the|a|an)\s+', ''
    $t -replace '[^a-z0-9]', ''
}
function Get-Region([string]$name) {
    if ($name -match '\(([^()]*, )?(U|USA|US)[,\)]') { 'USA' } elseif ($name -match '\(([^()]*, )?(W|World|UE|JUE)[,\)]') { 'World' }
    elseif ($name -match '\(([^()]*, )?(E|Europe)[,\)]') { 'Europe' } elseif ($name -match '\(([^()]*, )?(J|Japan|JP)[,\)]') { 'Japan' } else { '' }
}
# Lower is better: the game's own region first, then USA, World, Europe, Japan; plain releases before odd ones
function Get-Rank([string]$art, [string]$region) {
    $own = Get-Region $art
    $rank = @{ USA = 1; World = 2; Europe = 3; Japan = 4; '' = 5 }[$own]
    if ($region -and $own -eq $region) { $rank = 0 }
    if ($art -match '\((Beta|Proto|Pirate|Unl|Sample|Demo|Aftermarket|Virtual Console|.*Edition|.*Collection)') { $rank += 20 }
    if ($art.Contains('[')) { $rank += 50 }
    $rank * 1000 + $art.Length
}

$artDir = Join-Path $Drive 'ART'
if (-not $List) { [void][IO.Directory]::CreateDirectory($artDir) }
$made = 0; $kept = 0; $missing = @(); $failed = @()
$web = New-Object Net.WebClient
$web.Encoding = [Text.Encoding]::UTF8

$indexes = @{}
function Get-Index([string]$collection) {
    if ($indexes[$collection]) { return $indexes[$collection] }
    Write-Host "Reading the list of $($collection -replace '^.*_-_' -replace '_', ' ') covers..."
    $web.Headers['User-Agent'] = 'covers'
    try { $json = $web.DownloadString(($ListUrl -f $collection)) } catch { Write-Host "Could not reach the cover collection: $($_.Exception.GetBaseException().Message)"; exit 1 }
    $exact = @{}
    $byKey = @{}
    foreach ($m in [regex]::Matches($json, '"path"\s*:\s*"Named_Boxarts/((?:[^"\\]|\\.)+)\.png"')) {
        $art = [regex]::Unescape($m.Groups[1].Value)
        $exact[$art] = $art
        if ($art -match '\[(h|t|p|b)\d*\b') { continue } # hacks and bad dumps only count for an exact name
        $key = Get-Key $art
        if ($key) { if (-not $byKey.ContainsKey($key)) { $byKey[$key] = New-Object Collections.ArrayList }; [void]$byKey[$key].Add($art) }
    }
    if (-not $exact.Count) { Write-Host 'The cover collection sent no list. Try again later.'; exit 1 }
    $indexes[$collection] = @{ Exact = $exact; ByKey = $byKey }
    $indexes[$collection]
}

foreach ($c in $consoles) {
    foreach ($file in $c.Games) {
        $game = [IO.Path]::GetFileNameWithoutExtension($file)
        $out = Join-Path $artDir ($(if ($c.Name -eq 'NES') { $game } else { $file }) + '_COV.png')
        if (-not $Replace -and -not $List -and [IO.File]::Exists($out)) { $kept++; continue }

        $region = Get-Region $game
        $collections = $c.Art
        if ($file -like '*.gbc') { [array]::Reverse(($collections = @($c.Art))) } # Color games are mostly in the second one
        foreach ($collection in $collections) {
            $index = Get-Index $collection
            $art = $index.Exact[($game -replace '[&*/:`<>?\\|"]', '_')]
            if (-not $art) { $art = $index.ByKey[(Get-Key $game)] | Sort-Object { Get-Rank $_ $region } | Select-Object -First 1 }
            if ($art) { break }
        }
        if (-not $art) { $missing += $game; continue }
        if ($List) { Write-Host "$game  ->  $art"; continue }
        try {
            $picture = $art + '.png'
            for ($hop = 0; ; $hop++) {
                $web.Headers['User-Agent'] = 'covers'
                $data = $web.DownloadData(($ImageUrl -f $collection) + [Uri]::EscapeDataString($picture))
                if ($data.Length -gt 8 -and $data[0] -eq 0x89 -and $data[1] -eq 0x50) { break }
                if ($hop -ge 3 -or $data.Length -gt 300) { throw 'the file is not a picture' }
                $picture = ([Text.Encoding]::UTF8.GetString($data).Trim() -split '/')[-1] # an entry that names another one
            }
            $png = [GameCover]::Make($data, $Style -eq '3D', (Get-Title $game), ($c.Name -in 'SNES', 'GB'))
            [IO.File]::WriteAllBytes($out + '.tmp', $png)
            if ([IO.File]::Exists($out)) { [IO.File]::Delete($out) }
            [IO.File]::Move($out + '.tmp', $out)
            $made++
            Write-Host "$game"
        } catch { $failed += "$game ($($_.Exception.GetBaseException().Message))" }
    }
}
Write-Host ''
if (-not $List) { Write-Host "$made saved, $kept already there." }
if ($failed.Count) { Write-Host "$($failed.Count) could not be fetched; run this again to retry:"; $failed | ForEach-Object { Write-Host "  $_" } }
if ($missing.Count) {
    Write-Host "$($missing.Count) not found. Rename the game to its full title, or add the picture yourself:"
    $missing | ForEach-Object { Write-Host "  $_" }
}
