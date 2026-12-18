param(
    [string]$SdkRoot = $env:ANDROID_HOME,
    [string]$JavaHome = $env:JAVA_HOME,
    [string]$BuildToolsVersion = '35.0.0'
)

$ErrorActionPreference = 'Stop'
if (-not $SdkRoot) { $SdkRoot = $env:ANDROID_SDK_ROOT }
if (-not $SdkRoot) { $SdkRoot = Join-Path $env:LOCALAPPDATA 'Android\Sdk' }
if (-not $JavaHome) { throw 'Set JAVA_HOME or pass -JavaHome with a JDK 17 or newer.' }

function Invoke-BuildTool($Executable, [string[]]$ToolArguments) {
    & $Executable @ToolArguments
    if ($LASTEXITCODE -ne 0) { throw "$Executable exited with code $LASTEXITCODE" }
}

$env:JAVA_HOME = $JavaHome
$javaBin = Join-Path $JavaHome 'bin'
$platform = Join-Path $SdkRoot 'platforms\android-35\android.jar'
$tools = Join-Path $SdkRoot "build-tools\$BuildToolsVersion"
$build = Join-Path $PSScriptRoot 'build'
$classes = Join-Path $build 'classes'
$dex = Join-Path $build 'dex'
$resources = Join-Path $build 'compiled-resources.zip'
$manifest = Join-Path $PSScriptRoot 'AndroidManifest.xml'
$unsigned = Join-Path $build 'unsigned.apk'
$aligned = Join-Path $build 'aligned.apk'
$apk = Join-Path $PSScriptRoot 'BalanceCarJoystick.apk'
$jar = Join-Path $build 'classes.jar'
New-Item -ItemType Directory -Force $classes, $dex | Out-Null

$aapt = Join-Path $tools 'aapt2.exe'
Invoke-BuildTool $aapt @('compile', '--dir', (Join-Path $PSScriptRoot 'res'), '-o', $resources)
Invoke-BuildTool $aapt @('link', '-I', $platform, '--manifest', $manifest, '-o', $unsigned, $resources)

$sources = (Get-ChildItem (Join-Path $PSScriptRoot 'src') -Recurse -Filter '*.java').FullName
Invoke-BuildTool (Join-Path $javaBin 'javac.exe') (@(
    '--release', '8', '-encoding', 'UTF-8', '-classpath', $platform, '-d', $classes
) + $sources)
Invoke-BuildTool (Join-Path $javaBin 'jar.exe') @('--create', '--file', $jar, '-C', $classes, '.')
Invoke-BuildTool (Join-Path $tools 'd8.bat') @(
    '--lib', $platform, '--min-api', '23', '--output', $dex, $jar
)

Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::Open($unsigned, [IO.Compression.ZipArchiveMode]::Update)
try {
    [IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
        $archive, (Join-Path $dex 'classes.dex'), 'classes.dex'
    ) | Out-Null
} finally {
    $archive.Dispose()
}
Invoke-BuildTool (Join-Path $tools 'zipalign.exe') @('-f', '4', $unsigned, $aligned)

$keyDirectory = Join-Path ([Environment]::GetFolderPath('UserProfile')) '.android'
$keystore = Join-Path $keyDirectory 'debug.keystore'
if (-not (Test-Path -LiteralPath $keystore)) {
    New-Item -ItemType Directory -Force $keyDirectory | Out-Null
    Invoke-BuildTool (Join-Path $javaBin 'keytool.exe') @(
        '-genkeypair', '-keystore', $keystore, '-storepass', 'android', '-keypass', 'android',
        '-alias', 'androiddebugkey', '-dname', 'CN=Android Debug,O=Android,C=US',
        '-keyalg', 'RSA', '-keysize', '2048', '-validity', '10000'
    )
}
$signer = Join-Path $tools 'apksigner.bat'
Invoke-BuildTool $signer @(
    'sign', '--ks', $keystore, '--ks-key-alias', 'androiddebugkey',
    '--ks-pass', 'pass:android', '--key-pass', 'pass:android', '--v4-signing-enabled', 'false',
    '--out', $apk, $aligned
)
Invoke-BuildTool $signer @('verify', '--verbose', $apk)
Get-Item -LiteralPath $apk
