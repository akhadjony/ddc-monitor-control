Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$hostName = 'com.ddc_monitor_control.host'
foreach ($vendor in 'Google\Chrome', 'Chromium', 'Microsoft\Edge', 'BraveSoftware\Brave-Browser', 'Vivaldi') {
    $path = "Software\$vendor\NativeMessagingHosts\$hostName"
    [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKeyTree($path, $false)
}

$dest = Join-Path $env:LOCALAPPDATA 'DDCMonitorControl'
if (Test-Path -LiteralPath $dest) {
    Remove-Item -LiteralPath $dest -Recurse -Force
}
