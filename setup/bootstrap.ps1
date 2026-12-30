# Started by Setup.cmd. Puts a private Python in setup-work\python (no installer, no admin, nothing outside
# this folder) and opens the setup window with it. Windows PowerShell 5.1; keep this file plain ASCII.
# The download-check-unpack steps follow tools\fetch_tools.ps1 of infamous2-port, MIT, (c) 2026 Sami Enazi.
#   -FetchOnly  for launchers: stop before opening the window, and show progress as they read it
param([switch]$FetchOnly)
$ErrorActionPreference = "Stop"

$url = "https://github.com/astral-sh/python-build-standalone/releases/download/20261026/cpython-3.12.16%2B20261026-x86_64-pc-windows-msvc-install_only.tar.gz"
$sha256 = "590DFCBE3A34C07301E6332E13E2188B98655CD072B08AFA45A7998DC4C22BC5"
$root = Split-Path -Parent $PSScriptRoot
$work = Join-Path $root "setup-work"
$python = Join-Path $work "python"
$ready = Join-Path $python ".ready"

function Get-Checked($from, $to) {
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $request = [Net.WebRequest]::Create($from)
    $request.UserAgent = "setup"
    $request.Timeout = 60000
    $response = $request.GetResponse()
    try {
        $total = $response.ContentLength
        $in = $response.GetResponseStream()
        $out = [IO.File]::Create($to)
        try {
            $buffer = New-Object byte[] 1048576
            $done = 0; $next = 0
            while (($n = $in.Read($buffer, 0, $buffer.Length)) -gt 0) {
                $out.Write($buffer, 0, $n)
                $done += $n
                if ($total -gt 0 -and 100 * $done / $total -ge $next) {
                    $text = "{0,3:0}% of {1:0} MB" -f (100 * $done / $total), ($total / 1MB)
                    if ($FetchOnly) { Write-Host "progress 0 Getting Python, which setup runs on: $($text.Trim())" }
                    else { Write-Host "  $text" }
                    $next += 10
                }
            }
        } finally { $out.Close() }
    } finally { $response.Close() }
    if ((Get-FileHash -LiteralPath $to -Algorithm SHA256).Hash -ne $sha256) {
        Remove-Item -LiteralPath $to -Force
        throw "The download arrived damaged. Start Setup.cmd again."
    }
}

try {
    if (-not (Test-Path -LiteralPath $ready)) {
        if (-not [Environment]::Is64BitOperatingSystem) { throw "This game needs 64-bit Windows 10 or 11." }
        $tar = Join-Path $env:SystemRoot "System32\tar.exe"
        if (-not (Test-Path -LiteralPath $tar)) { throw "Windows is too old: update to Windows 10 version 1803 or newer." }
        try { New-Item -ItemType Directory -Force -Path $work | Out-Null }
        catch { throw "Setup cannot write in this folder. Move the whole folder somewhere of your own, like Documents." }

        $new = Join-Path $work "python-new"
        foreach ($old in $new, $python) { if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old -Recurse -Force } }
        New-Item -ItemType Directory -Path $new | Out-Null
        Write-Host "Getting Python, which setup runs on. This happens once."
        try { Get-Checked $url (Join-Path $new "python.tar.gz") }
        catch {
            if ($_.Exception.Message -match "damaged") { throw }
            throw "The download failed. Check your internet connection and free space, then start Setup.cmd again. ($($_.Exception.Message))"
        }
        Write-Host "Unpacking it..."
        # Short names from inside the folder: tar.exe cannot take every folder name as an argument.
        Push-Location -LiteralPath $new
        try { & $tar -xzf python.tar.gz; $code = $LASTEXITCODE } finally { Pop-Location }
        if ($code) { throw "Unpacking Python failed. Check the free space and that the folder's path is not very long." }
        Move-Item -LiteralPath (Join-Path $new "python") -Destination $python
        Remove-Item -LiteralPath $new -Recurse -Force
        Set-Content -LiteralPath $ready -Value "CPython 3.12.16"
    }

    $exe = Join-Path $python "python.exe"
    & $exe -I -c "import tkinter"
    if ($LASTEXITCODE) {
        Remove-Item -LiteralPath $ready -Force
        throw "Python in setup-work is damaged. Start Setup.cmd again and it is downloaded anew."
    }
    if ($FetchOnly) { exit 0 }
    Write-Host "Opening the setup window..."
    $window = Join-Path $PSScriptRoot "setup_window.py"
    Start-Process -FilePath (Join-Path $python "pythonw.exe") -ArgumentList "-I", "`"$window`""
} catch {
    Write-Host ""
    Write-Host "Setup could not start."
    Write-Host $_.Exception.Message
    exit 1
}
