param(
    [string]$HostExe,
    [ValidateSet('Chrome', 'Chromium', 'Edge', 'Brave', 'Vivaldi')]
    [string[]]$Browsers = @('Chrome', 'Chromium', 'Edge', 'Brave', 'Vivaldi')
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$hostName = 'com.ddc_monitor_control.host'
$dest = Join-Path $env:LOCALAPPDATA 'DDCMonitorControl'
$installed = Join-Path $dest 'ddc-host.exe'
$manifest = Join-Path $dest "$hostName.json"
$vendors = @{
    Chrome = 'Google\Chrome'
    Chromium = 'Chromium'
    Edge = 'Microsoft\Edge'
    Brave = 'BraveSoftware\Brave-Browser'
    Vivaldi = 'Vivaldi'
}

$extension = Get-Content -LiteralPath (Join-Path $root 'extension\manifest.json') -Raw | ConvertFrom-Json
$sha = [Security.Cryptography.SHA256]::Create()
try {
    $digest = $sha.ComputeHash([Convert]::FromBase64String($extension.key))
} finally {
    $sha.Dispose()
}
$id = -join $(foreach ($byte in $digest[0..15]) {
    [char](97 + ($byte -shr 4))
    [char](97 + ($byte -band 15))
})

function Get-ReleaseHelper([string]$Directory) {
    $base = 'https://github.com/akhadjony/ddc-monitor-control/releases/latest/download'
    $asset = 'ddc-host-windows-x64.exe'
    $exe = Join-Path $Directory $asset
    $sums = Join-Path $Directory 'SHA256SUMS'
    try {
        Invoke-WebRequest -UseBasicParsing -Uri "$base/$asset" -OutFile $exe
        Invoke-WebRequest -UseBasicParsing -Uri "$base/SHA256SUMS" -OutFile $sums
    } catch {
        throw "Download failed. A Windows release may not exist yet. Run 'make' in MSYS2 UCRT64 with make and gcc installed, then run this script again. $_"
    }
    $checksum = Get-Content -LiteralPath $sums -Raw
    if ($checksum -notmatch '(?m)^([a-fA-F0-9]{64})[ \t]+\*?ddc-host-windows-x64\.exe\r?$' -or
        (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -ne $Matches[1]) {
        throw "SHA-256 mismatch or missing checksum for $asset. The helper was not installed."
    }
    return $exe
}

$temp = $null
try {
    if (-not $PSBoundParameters.ContainsKey('HostExe')) {
        $HostExe = Join-Path $root 'native\build\ddc-host.exe'
        if (-not (Test-Path -LiteralPath $HostExe -PathType Leaf)) {
            $temp = Join-Path ([IO.Path]::GetTempPath()) ([IO.Path]::GetRandomFileName())
            [void][IO.Directory]::CreateDirectory($temp)
            $HostExe = Get-ReleaseHelper $temp
        }
    }
    $source = (Get-Item -LiteralPath $HostExe).FullName
    [void][IO.Directory]::CreateDirectory($dest)
    if ($source -ne $installed) {
        try {
            Copy-Item -LiteralPath $source -Destination $installed -Force
        } catch {
            # Chrome keeps the helper running while the extension is open, and Windows locks it.
            throw "Cannot replace $installed because it is in use. Quit every browser that uses the helper, then run this again. $_"
        }
    }
} finally {
    if ($temp -and (Test-Path -LiteralPath $temp)) {
        Remove-Item -LiteralPath $temp -Recurse -Force
    }
}

$json = @{
    name = $hostName
    description = 'DDC Monitor Control helper'
    path = $installed
    type = 'stdio'
    allowed_origins = @("chrome-extension://$id/")
} | ConvertTo-Json
# Windows PowerShell's Out-File defaults to UTF-16. Chrome expects UTF-8.
[IO.File]::WriteAllText($manifest, $json, [Text.UTF8Encoding]::new($false))

foreach ($browser in $Browsers) {
    $path = "Software\$($vendors[$browser])\NativeMessagingHosts\$hostName"
    $key = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey($path)
    try {
        $key.SetValue('', $manifest)
    } finally {
        $key.Dispose()
    }
    Write-Output "Registered helper for $browser"
}

$result = & $installed --cli detect
if ($LASTEXITCODE -ne 0) { throw 'The installed helper failed to detect displays.' }
$detected = ($result -join [Environment]::NewLine) | ConvertFrom-Json
foreach ($display in $detected.result.displays) {
    Write-Output "$($display.name) (DDC/CI: $($display.ddc))"
}

Write-Output @"

Done. Extension ID: $id

Next, add the extension to Chrome if you haven't already:
  https://chromewebstore.google.com/detail/ddc-monitor-control/$id
Then click its icon in the toolbar. If the popup is already open, click "Try again".

Working on the extension itself? See "Loading the extension unpacked" in the README.
"@
