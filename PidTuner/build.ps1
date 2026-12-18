$ErrorActionPreference = 'Stop'

$compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework\v4.0.30319\csc.exe'
if (-not (Test-Path -LiteralPath $compiler)) {
    throw 'The .NET Framework 4.x C# compiler was not found.'
}

$output = Join-Path $PSScriptRoot 'BalanceCarPidTuner-Remote.exe'
$sources = 'PidProtocol.cs', 'PidConnection.cs', 'BluetoothPidConnection.cs', 'RemoteControl.cs', 'PidTuner.cs' |
    ForEach-Object { Join-Path $PSScriptRoot $_ }
& $compiler /nologo /target:winexe /codepage:65001 /optimize+ "/out:$output" `
    /reference:System.Windows.Forms.dll /reference:System.Drawing.dll $sources
if ($LASTEXITCODE -ne 0) {
    throw "C# build failed with exit code $LASTEXITCODE."
}

Write-Output $output
