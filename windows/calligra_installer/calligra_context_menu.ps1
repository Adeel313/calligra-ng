param(
    [Parameter(Mandatory)][ValidateSet('Register', 'Local', 'System')][string]$Mode,
    [string]$Document
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
$apps = @(
    @{ Id = 'Words'; Exe = 'calligrawords.exe'; Types = '.odt','.ott','.doc','.dot','.docx','.dotx','.docm','.dotm','.rtf','.txt','.wri','.wps','.wpd' }
    @{ Id = 'Sheets'; Exe = 'calligrasheets.exe'; Types = '.ods','.ots','.xls','.xlsx','.xltx','.xlsm','.xltm','.csv','.ksp','.wb1','.wb2','.wb3' }
    @{ Id = 'Stage'; Exe = 'calligrastage.exe'; Types = '.odp','.otp','.ppt','.pptx','.potx','.pps','.ppsx','.pptm','.potm','.ppsm','.kpr','.kpt' }
    @{ Id = 'Karbon'; Exe = 'karbon.exe'; Types = '.odg','.svg','.svgz','.karbon','.eps','.ps','.wmf','.pdf','.fig' }
)

if ($Mode -eq 'Register') {
    $powershell = Join-Path $PSHOME 'powershell.exe'
    foreach ($app in $apps) {
        foreach ($extension in $app.Types) {
            foreach ($target in 'Local', 'System') {
                $targetLabel = if ($target -eq 'Local') { 'local' } else { 'System' }
                $label = "Calligra $($app.Id) ($targetLabel)"
                $verb = "HKCU:\Software\Classes\SystemFileAssociations\$extension\shell\Calligra$target"
                $command = '"{0}" -NoProfile -WindowStyle Hidden -File "{1}" -Mode {2} -Document "%1"' -f $powershell, $PSCommandPath, $target
                New-Item -Path $verb -Force | Out-Null
                Set-Item -LiteralPath $verb -Value $label
                New-Item -Path (Join-Path $verb 'command') -Force | Out-Null
                Set-Item -LiteralPath (Join-Path $verb 'command') -Value $command
            }
        }
    }
    # Explorer's Open with submenu reads these app registrations separately.
    $classes = 'HKCU:\Software\Classes'
    foreach ($app in $apps) {
        $local = Join-Path $classes "Applications\$($app.Exe)"
        $open = Join-Path $local 'shell\open\command'
        $exe = Join-Path $root "build-win/bin/$($app.Exe)"
        $command = '"{0}" "%1"' -f $exe
        New-Item -Path $open -Force | Out-Null
        Set-Item -LiteralPath $open -Value $command
        if (!(Test-Path -LiteralPath (Join-Path $local 'SupportedTypes'))) {
            $types = Join-Path $local 'SupportedTypes'
            New-Item -Path $types -Force | Out-Null
            foreach ($extension in $app.Types) {
                Set-ItemProperty -LiteralPath $types -Name $extension -Value ''
            }
        }
        Set-ItemProperty -LiteralPath $local -Name FriendlyAppName -Value "Calligra $($app.Id) (local)"

        $progIds = foreach ($extension in $app.Types) {
            $key = Get-Item -LiteralPath "Registry::HKEY_CLASSES_ROOT\$extension\OpenWithProgids" -ErrorAction SilentlyContinue
            if ($key) { $key.GetValueNames() | Where-Object { $_ -like 'AppX*' } }
        }
        foreach ($progId in ($progIds | Sort-Object -Unique)) {
            $registration = Join-Path $classes "$progId\Application"
            $metadata = Get-ItemProperty -LiteralPath $registration -ErrorAction SilentlyContinue
            if ($metadata.AppUserModelID -like "Reverse4k.CalligraNG_*!$($app.Id)") {
                Set-ItemProperty -LiteralPath $registration -Name ApplicationName -Value "Calligra $($app.Id) (System)"
            }
        }
    }

    Add-Type -Namespace Calligra -Name ShellChanges -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("shell32.dll")]
public static extern void SHChangeNotify(int eventId, uint flags, System.IntPtr item1, System.IntPtr item2);
'@
    [Calligra.ShellChanges]::SHChangeNotify(0x08000000, 0x1000, [IntPtr]::Zero, [IntPtr]::Zero)
    return
}

try {
    $file = Get-Item -LiteralPath $Document
    $app = $apps | Where-Object { $_.Types -contains $file.Extension }
    if ($file.PSIsContainer -or !$app) {
        throw 'This file type is not registered with Calligra.'
    }
    $argument = '"{0}"' -f $file.FullName

    if ($Mode -eq 'Local') {
        $bin = Join-Path $root 'build-win/bin'
        $storeBin = Join-Path $root 'build-win/store-payload/bin'
        $craft = if ($env:CRAFT_ROOT) { $env:CRAFT_ROOT } else { 'C:/CraftRoot' }
        $env:PATH = "$bin;$storeBin;$(Join-Path $craft 'bin');$env:PATH"
        $env:QT_PLUGIN_PATH = "$bin;$(Join-Path $storeBin 'plugins');$(Join-Path $craft 'plugins')"
        Start-Process -FilePath (Join-Path $bin $app.Exe) -WorkingDirectory $bin -ArgumentList $argument -WindowStyle Normal
        return
    }

    $packages = Get-AppxPackage -Name Reverse4k.CalligraNG
    $package = $packages | Where-Object PackageFamilyName -eq 'Reverse4k.CalligraNG_3m2yt0qwskv7r' | Select-Object -First 1
    if (!$package) {
        $package = $packages | Where-Object PackageFamilyName -eq 'Reverse4k.CalligraNG_89k086s8myzay' | Select-Object -First 1
    }
    if (!$package) {
        throw 'No system Calligra MSIX is installed for this Windows account.'
    }

    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

namespace Calligra
{
    [ComImport]
    [Guid("2e941141-7f97-4756-ba1d-9decde894a3d")]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IApplicationActivationManager
    {
        void ActivateApplication(
            [MarshalAs(UnmanagedType.LPWStr)] string appId,
            [MarshalAs(UnmanagedType.LPWStr)] string arguments,
            uint options, out uint processId);
    }

    public static class PackageActivation
    {
        public static uint Open(string appId, string arguments)
        {
            var clsid = new Guid("45ba127d-10a8-46ea-8ab7-56ea9078943c");
            var manager = (IApplicationActivationManager)Activator.CreateInstance(Type.GetTypeFromCLSID(clsid));
            uint processId;
            manager.ActivateApplication(appId, arguments, 0, out processId);
            return processId;
        }
    }
}
'@
    [Calligra.PackageActivation]::Open("$($package.PackageFamilyName)!$($app.Id)", $argument)
} catch {
    if ($Host.Name -eq 'ConsoleHost' -and [Environment]::UserInteractive) {
        Add-Type -AssemblyName System.Windows.Forms
        [void][Windows.Forms.MessageBox]::Show($_.Exception.Message, 'Calligra')
    }
    throw
}
