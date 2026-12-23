# Fills release\pack-source.txt for the pixel art download (docs/orch/DOWNLOAD.md section 9). Start it with set-source.cmd.
# It asks for the Google Drive link, the MediaFire page and the zip; downloads the Drive file without signing in, by the game's own rules; compares it,
# and a copy from the MediaFire page, with the zip; and writes the five values only when everything is right. It uploads, commits and pushes nothing.
$ErrorActionPreference = 'Stop'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12   # old Windows PowerShell does not choose it by itself
Add-Type -AssemblyName System.Net.Http, System.IO.Compression
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$target = Join-Path $repoRoot 'release\pack-source.txt'
$testBase = $env:FFD_TEST_SET_SOURCE   # tests only: a server on this machine in place of Google Drive; nothing is written then

function Stop-Here([string]$why) { Write-Host ''; Write-Host "STOPPED: $why" -ForegroundColor Red; Write-Host 'Nothing was written.'; exit 1 }
function Read-Path([string]$ask) {
    $answer = (Read-Host $ask).Trim().Trim('"')   # "Copy as path" puts quotes around it
    if (-not $answer -or -not (Test-Path -LiteralPath $answer -PathType Leaf)) { Stop-Here "There is no such file: $answer" }
    (Get-Item -LiteralPath $answer).FullName
}
function Get-Sha([byte[]]$bytes) { $h = [Security.Cryptography.SHA256]::Create(); try { -join ($h.ComputeHash($bytes) | ForEach-Object { $_.ToString('x2') }) } finally { $h.Dispose() } }

Write-Host 'Pixel art download: the addresses for the release'
Write-Host "This checkout: $repoRoot"
$branch = 'unknown'   # so that a run in the wrong checkout is seen; read from git's own files, git itself may not be installed
try {
    $gitDir = Join-Path $repoRoot '.git'
    if (Test-Path -LiteralPath $gitDir -PathType Leaf) {   # a second checkout (worktree): a file that names the folder
        $gitDir = ((Get-Content -LiteralPath $gitDir -TotalCount 1) -replace '^gitdir:\s*', '').Trim()
        if ($gitDir.StartsWith('/') -and $repoRoot -match '^(\\\\[^\\]+\\[^\\]+)\\') { $gitDir = $Matches[1] + $gitDir.Replace('/', '\') }   # inside WSL
    }
    $head = (Get-Content -LiteralPath (Join-Path $gitDir 'HEAD') -TotalCount 1).Trim()
    $branch = if ($head.StartsWith('ref: refs/heads/')) { $head.Substring(16) } else { "none, commit $head" }
} catch { }
Write-Host "Branch:        $branch"
if (-not (Test-Path -LiteralPath $target)) { Stop-Here "release\pack-source.txt is not in this folder's repository." }
Write-Host ''

# 1. the zip
$zipPath = Read-Path 'The zip you uploaded (full path)'
$size = (Get-Item -LiteralPath $zipPath).Length
if ($size -lt 1000000 -or $size -gt 200000000) { Stop-Here "The zip has $size bytes. The game takes 1 MB to 200 MB." }
$zipBytes = [IO.File]::ReadAllBytes($zipPath)
$zipSha = Get-Sha $zipBytes
$listSha = $null
try {
    $archive = New-Object IO.Compression.ZipArchive((New-Object IO.MemoryStream(,$zipBytes)), [IO.Compression.ZipArchiveMode]::Read)
    $entry = $archive.GetEntry('Pack.txt')
    if ($entry) { $copy = New-Object IO.MemoryStream; $stream = $entry.Open(); $stream.CopyTo($copy); $stream.Dispose(); $listSha = Get-Sha $copy.ToArray() }
    $archive.Dispose()
} catch { Stop-Here "The zip cannot be read: $($_.Exception.Message)" }
if (-not $listSha) { Stop-Here 'There is no Pack.txt at the top of the zip. Is it the pixel art pack?' }
Write-Host "  $size bytes, SHA-256 $zipSha"

# 2. Google Drive: only the file's id is taken from the link
$link = (Read-Host 'Google Drive link of the file (Share, Copy link)').Trim()
if ($link -match '/folders/') { Stop-Here 'This is the link of a folder. Open the folder, right-click the zip, Share, Copy link.' }
if ($link -notmatch '^https://(drive|drive\.usercontent)\.google\.com/' -or $link -notmatch '(?:/file/d/|[?&]id=)([A-Za-z0-9_-]{10,100})(?![A-Za-z0-9_-])') { Stop-Here 'This is not the link of a file on Google Drive.' }
$drive = "https://drive.usercontent.google.com/download?id=$($Matches[1])&export=download&confirm=t"

# 3. MediaFire
$page = (Read-Host 'MediaFire page of the file').Trim()
$page = $page -replace '^http://', 'https://' -replace '^https://mediafire\.com/', 'https://www.mediafire.com/'
if ($page -notmatch '^https://www\.mediafire\.com/file/[A-Za-z0-9_./-]+$' -or $page -match '\.\.' -or $page.Substring(8) -match '//') { Stop-Here 'This is not the page of a file on MediaFire (https://www.mediafire.com/file/...).' }

# 4. the Drive file, as the game gets it: not signed in, two hosts, at most five redirects, no web page, the exact size
Write-Host ''
Write-Host 'Downloading from Google Drive (not signed in) ...'
$handler = New-Object Net.Http.HttpClientHandler
$handler.AllowAutoRedirect = $false; $handler.UseCookies = $false; $handler.UseDefaultCredentials = $false
$client = New-Object Net.Http.HttpClient($handler)
$client.Timeout = [TimeSpan]::FromMinutes(20)
$client.DefaultRequestHeaders.UserAgent.ParseAdd('FFDimensions')
$url = $drive
if ($testBase -match '^http://127\.0\.0\.1:\d{1,5}/') { $url = $testBase }
$got = $null
for ($hop = 0; ; $hop++) {
    if ($hop -gt 5) { Stop-Here 'Google Drive sent more than five redirects.' }
    if (-not ($url.StartsWith('https://drive.google.com/') -or $url.StartsWith('https://drive.usercontent.google.com/') -or ($testBase -and $url.StartsWith('http://127.0.0.1:')))) {
        Stop-Here 'Google Drive sends this download to another address, so the file is probably not public. Set it to "Anyone with the link".' }
    try { $answer = $client.GetAsync($url, [Net.Http.HttpCompletionOption]::ResponseHeadersRead).Result } catch { Stop-Here "No connection: $($_.Exception.GetBaseException().Message)" }
    $code = [int]$answer.StatusCode
    if ($code -in 301, 302, 303, 307, 308) { if (-not $answer.Headers.Location) { Stop-Here 'A redirect without an address.' }; $url = $answer.Headers.Location.OriginalString; continue }
    if ($code -ne 200) { Stop-Here "Google Drive answered with error $code. Is the file public (Anyone with the link)?" }
    $type = "$($answer.Content.Headers.ContentType)"
    if ($type.StartsWith('text/html')) { Stop-Here 'Google Drive sent a web page, not the file. It is not public, or too many people downloaded it today.' }
    $length = $answer.Content.Headers.ContentLength
    if ($null -ne $length -and $length -ne $size) { Stop-Here "The file on Google Drive has $length bytes, your zip has $size. It is another file." }
    try { $got = $answer.Content.ReadAsByteArrayAsync().Result } catch { Stop-Here "The download broke off: $($_.Exception.GetBaseException().Message)" }
    break
}
if ($got.Length -ne $size -or (Get-Sha $got) -ne $zipSha) { Stop-Here 'The file on Google Drive is not the same as your zip.' }
Write-Host '  The same file as your zip.' -ForegroundColor Green

# 5. the MediaFire file: this script cannot see what that page gives out
Write-Host ''
Write-Host 'Now open the MediaFire page in a private browser window (not signed in) and download the zip there.'
$second = Read-Path 'That downloaded copy (full path)'
if ($second -eq $zipPath) { Stop-Here 'That is your own zip again. Choose the copy from MediaFire.' }
if ((Get-Item -LiteralPath $second).Length -ne $size -or (Get-Sha ([IO.File]::ReadAllBytes($second))) -ne $zipSha) { Stop-Here 'The file from MediaFire is not the same as your zip.' }
Write-Host '  The same file as your zip.' -ForegroundColor Green

# 6. the values
$text = "drive=$drive`npage=$page`nsize=$size`nsha256=$zipSha`nlist=$listSha`n"
Write-Host ''
if ($testBase) { Write-Host '(test) not written:'; Write-Host $text; exit 0 }
[IO.File]::WriteAllText($target, $text, (New-Object Text.ASCIIEncoding))
Write-Host "Written: $target" -ForegroundColor Green
Write-Host $text
Write-Host 'Not checked with the game: import the zip there once, if you have not yet.'
Write-Host "This shows the file is public and the same as your zip. It does not show that the game's button works. That is the release test."
