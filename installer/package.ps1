param(
    [Parameter(Mandatory)] [string] $ReleaseDirectory,
    [Parameter(Mandatory)] [string] $InnoCompiler,
    [Parameter(Mandatory)] [string] $OutputDirectory,
    [switch] $Candidate,
    [switch] $InstallerTest
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$release = (Resolve-Path -LiteralPath $ReleaseDirectory).Path
$compiler = (Resolve-Path -LiteralPath $InnoCompiler).Path
$out = (New-Item -ItemType Directory -Force -Path $OutputDirectory).FullName
$app = Join-Path $release 'RepoGuard.exe'
$version = (Get-Item -LiteralPath $app).VersionInfo.ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Invalid version resource' }

$name = "RepoGuard-v$version"
if ($Candidate) { $name += '-rc1' }
if ($InstallerTest) { $name += '-InstallerTest' }
$payload = (New-Item -ItemType Directory -Path (Join-Path $out "payload-$([guid]::NewGuid().ToString('N'))")).FullName
$files = @(
    $app
    (Join-Path $release 'rules.tsv')
    (Join-Path $root 'LICENSE')
    (Join-Path $root 'README.md')
    (Join-Path $root 'README.cs.md')
    (Join-Path $PSScriptRoot 'THIRD-PARTY-NOTICES.txt')
)
try {
    foreach ($file in $files) { Copy-Item -LiteralPath $file -Destination $payload }
    $arguments = @(
        "/DPayload=$payload"
        "/DArtifactDir=$out"
        "/DVersion=$version"
        "/DSetupName=$name-Setup-x64"
    )
    if ($InstallerTest) { $arguments += '/DInstallerTest=1' }
    & $compiler @arguments (Join-Path $PSScriptRoot 'RepoGuard.iss')
    if ($LASTEXITCODE -ne 0) { throw 'Installer compilation failed' }
    if ($InstallerTest) { return }
    $zip = Join-Path $out "$name-Portable-x64.zip"
    Compress-Archive -LiteralPath @(Get-ChildItem -LiteralPath $payload -File | ForEach-Object FullName) -DestinationPath $zip -Force
    $setup = Join-Path $out "$name-Setup-x64.exe"
    Get-FileHash -LiteralPath @($setup, $zip) -Algorithm SHA256 |
        ForEach-Object { "$($_.Hash.ToLowerInvariant())  $([IO.Path]::GetFileName($_.Path))" } |
        Set-Content -LiteralPath (Join-Path $out 'SHA256SUMS.txt') -Encoding ascii
} finally {
    # Delete only the individual copies created above in the unique staging directory.
    foreach ($file in $files) {
        $copy = Join-Path $payload ([IO.Path]::GetFileName($file))
        if (Test-Path -LiteralPath $copy -PathType Leaf) { Remove-Item -LiteralPath $copy }
    }
    Remove-Item -LiteralPath $payload
}
