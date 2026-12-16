Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$hostName = 'com.ddc_monitor_control.host'
$dest = Join-Path $env:LOCALAPPDATA 'DDCMonitorControl'
$exe = Join-Path $dest 'ddc-host.exe'

# Remove the helper first. While a browser runs it Windows refuses, and then nothing else
# has been touched, so running this again later finishes the job.
if (Test-Path -LiteralPath $exe) {
    try {
        Remove-Item -LiteralPath $exe -Force
    } catch {
        throw "Cannot remove $exe because it is in use. Quit every browser that uses the helper, then run this again. $_"
    }
}

foreach ($vendor in 'Google\Chrome', 'Chromium', 'Microsoft\Edge', 'BraveSoftware\Brave-Browser', 'Vivaldi') {
    $path = "Software\$vendor\NativeMessagingHosts\$hostName"
    [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKeyTree($path, $false)
}

if (Test-Path -LiteralPath $dest) {
    Remove-Item -LiteralPath $dest -Recurse -Force
}
