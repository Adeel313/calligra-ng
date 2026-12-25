# Builds an unsigned x64 MSIX for Microsoft Store submission.
param(
    [Parameter(Mandatory)][string]$Runtime,
    [Parameter(Mandatory)][string]$MakeAppx,
    [Parameter(Mandatory)][string]$IdentityName,
    [Parameter(Mandatory)][string]$Publisher,
    [Parameter(Mandatory)][string]$PublisherDisplayName,
    [Parameter(Mandatory)][ValidatePattern('^\d+\.\d+\.\d+\.0$')][string]$Version,
    [Parameter(Mandatory)][string]$Output
)

$ErrorActionPreference = 'Stop'
$runtimePath = (Resolve-Path -LiteralPath $Runtime).Path
$sdkTool = (Resolve-Path -LiteralPath $MakeAppx).Path
$outputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if ([IO.Path]::GetExtension($outputPath) -ne '.msix' -or (Test-Path -LiteralPath $outputPath)) {
    throw 'Output must be a new .msix file.'
}

$apps = @(
    @{ Id = 'Words'; Name = 'Calligra Words'; Exe = 'calligrawords.exe'; Icon = 'words/pics/256-apps-calligrawords.png'; Types = @('.odt', '.ott', '.doc', '.docx', '.rtf') }
    @{ Id = 'Stage'; Name = 'Calligra Stage'; Exe = 'calligrastage.exe'; Icon = 'stage/pics/256-apps-calligrastage.png'; Types = @('.odp', '.otp', '.ppt', '.pptx') }
    @{ Id = 'Sheets'; Name = 'Calligra Sheets'; Exe = 'calligrasheets.exe'; Icon = 'sheets/data/pics/256-apps-calligrasheets.png'; Types = @('.ods', '.ots', '.xls', '.xlsx', '.csv') }
    @{ Id = 'Karbon'; Name = 'Karbon'; Exe = 'karbon.exe'; Icon = 'karbon/pics/app/256-apps-calligrakarbon.png'; Types = @('.odg', '.svg') }
)
foreach ($file in @('Qt6Core.dll', 'qt.conf', 'plugins/platforms/qwindows.dll') + $apps.Exe) {
    if (!(Test-Path -LiteralPath (Join-Path $runtimePath "bin/$file") -PathType Leaf)) {
        throw "Missing runtime file bin/$file"
    }
}

Add-Type -AssemblyName System.Drawing
function Write-Logo($Source, $Destination, $Size) {
    $original = [Drawing.Image]::FromFile($Source)
    try {
        $bitmap = [Drawing.Bitmap]::new($Size, $Size)
        try {
            $graphics = [Drawing.Graphics]::FromImage($bitmap)
            try {
                $graphics.InterpolationMode = [Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
                $graphics.DrawImage($original, 0, 0, $Size, $Size)
            } finally { $graphics.Dispose() }
            $bitmap.Save($Destination, [Drawing.Imaging.ImageFormat]::Png)
        } finally { $bitmap.Dispose() }
    } finally { $original.Dispose() }
}

$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$aiPath = Join-Path $repo 'ai'
$llamaPath = Join-Path $aiPath 'llama'
# Runtime files from the llama.cpp b11960 Windows x64 CPU release.
$aiFiles = @('words-lfm3-q4_k_m.gguf', 'companion\CalligraAiCompanion.exe', 'companion\LICENSE.txt')
$aiFiles += @(
    'llama-server.exe', 'llama-server-impl.dll', 'llama-common.dll',
    'llama.dll', 'mtmd.dll', 'ggml.dll', 'ggml-base.dll', 'ggml-rpc.dll',
    'libomp.dll', 'ggml-cpu-x64.dll', 'LICENSE-llama.cpp', 'LICENSE-LLVM-OpenMP'
) | ForEach-Object { "llama\$_" }
foreach ($file in $aiFiles) {
    if (!(Test-Path -LiteralPath (Join-Path $aiPath $file) -PathType Leaf)) {
        throw "Missing Store AI asset: ai\$file"
    }
}
$aiFiles += Get-ChildItem -LiteralPath $llamaPath -File -Filter 'ggml-cpu-*.dll' |
    Where-Object Name -NE 'ggml-cpu-x64.dll' |
    ForEach-Object { "llama\$($_.Name)" }

$work = Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString())
$assets = Join-Path $work 'Assets'
$null = New-Item -ItemType Directory -Path $assets
try {
    $mapping = [Collections.Generic.List[string]]::new()
    $mapping.Add('[Files]')
    foreach ($file in Get-ChildItem -LiteralPath $runtimePath -File -Recurse -Force) {
        $relative = $file.FullName.Substring($runtimePath.TrimEnd('\').Length + 1)
        if ($relative -ne 'bin\calligralauncher.exe' -and $relative -notlike 'ai\*') {
            $mapping.Add(('"{0}" "{1}"' -f $file.FullName, $relative))
        }
    }
    foreach ($file in $aiFiles) {
        $mapping.Add(('"{0}" "ai\{1}"' -f (Join-Path $aiPath $file), $file))
    }
    foreach ($file in @('LFM-LICENSE.txt', 'FINE-TUNE-NOTICE.txt')) {
        $notice = Join-Path $PSScriptRoot "ai-notices/$file"
        if (!(Test-Path -LiteralPath $notice -PathType Leaf)) {
            throw "Missing Store model notice: $notice"
        }
        $mapping.Add(('"{0}" "ai\{1}"' -f $notice, $file))
    }

    $applications = foreach ($app in $apps) {
        $id = $app.Id
        foreach ($size in @(44, 150)) {
            Write-Logo (Join-Path $repo $app.Icon) (Join-Path $assets "$id-$size.png") $size
        }
        $types = ($app.Types | ForEach-Object { "<uap:FileType>$_</uap:FileType>" }) -join ''
        @"
    <Application Id="$id" Executable="bin\$($app.Exe)" EntryPoint="Windows.FullTrustApplication">
      <uap:VisualElements DisplayName="$($app.Name)" Description="$($app.Name)"
        Square44x44Logo="Assets\$id-44.png" Square150x150Logo="Assets\$id-150.png" BackgroundColor="transparent" />
      <Extensions>
        <uap:Extension Category="windows.fileTypeAssociation">
          <uap:FileTypeAssociation Name="$($id.ToLowerInvariant())">
            <uap:SupportedFileTypes>$types</uap:SupportedFileTypes>
          </uap:FileTypeAssociation>
        </uap:Extension>
      </Extensions>
    </Application>
"@
    }
    Write-Logo (Join-Path $repo 'libs/flake/tests/logo-calligra-big.png') (Join-Path $assets 'StoreLogo.png') 50
    foreach ($file in Get-ChildItem -LiteralPath $assets -File) {
        $mapping.Add(('"{0}" "Assets\{1}"' -f $file.FullName, $file.Name))
    }

    $manifest = Join-Path $work 'AppxManifest.xml'
    $mapping.Add(('"{0}" "AppxManifest.xml"' -f $manifest))
    $nameXml = [Security.SecurityElement]::Escape($IdentityName)
    $publisherXml = [Security.SecurityElement]::Escape($Publisher)
    $publisherDisplayXml = [Security.SecurityElement]::Escape($PublisherDisplayName)
    @"
<?xml version="1.0" encoding="utf-8"?>
<Package xmlns="http://schemas.microsoft.com/appx/manifest/foundation/windows10"
  xmlns:uap="http://schemas.microsoft.com/appx/manifest/uap/windows10"
  xmlns:rescap="http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities"
  IgnorableNamespaces="uap rescap">
  <Identity Name="$nameXml" Publisher="$publisherXml" Version="$Version" ProcessorArchitecture="x64" />
  <Properties>
    <DisplayName>Calligra NG</DisplayName>
    <PublisherDisplayName>$publisherDisplayXml</PublisherDisplayName>
    <Logo>Assets\StoreLogo.png</Logo>
  </Properties>
  <Dependencies>
    <TargetDeviceFamily Name="Windows.Desktop" MinVersion="10.0.17763.0" MaxVersionTested="10.0.26100.0" />
  </Dependencies>
  <Resources><Resource Language="en-US" /></Resources>
  <Applications>
$($applications -join "`n")
  </Applications>
  <Capabilities><rescap:Capability Name="runFullTrust" /></Capabilities>
</Package>
"@ | Set-Content -LiteralPath $manifest -Encoding UTF8
    $mapPath = Join-Path $work 'mapping.txt'
    $mapping | Set-Content -LiteralPath $mapPath -Encoding Unicode
    $packLog = Join-Path $work 'makeappx.log'
    & $sdkTool pack /f $mapPath /p $outputPath /h SHA256 /no > $packLog
    $packResult = $LASTEXITCODE
    if ($packResult -ne 0) {
        Get-Content -LiteralPath $packLog -Tail 20
        throw "MakeAppx failed with exit code $packResult."
    }
    Write-Output $outputPath
} finally {
    # The directory was created for this invocation under the system temp folder.
    $tempRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\') + '\'
    $resolvedWork = (Resolve-Path -LiteralPath $work).Path
    if ($resolvedWork.StartsWith($tempRoot, [StringComparison]::OrdinalIgnoreCase)) {
        Remove-Item -LiteralPath $resolvedWork -Recurse -Force
    }
}
