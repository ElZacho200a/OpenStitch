[CmdletBinding()]
param(
    [Parameter(Mandatory, Position=0)]
    [ValidateNotNullOrEmpty()]
    [string]$Symbol,
    [switch]$Refresh
)

$ErrorActionPreference = 'Stop'
$previousUtf8 = $env:PYTHONUTF8
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    $env:PYTHONUTF8 = '1'
    $tool = @('--python', '3.12', '--from', 'graphifyy==0.9.130', 'graphify')
    if ($Refresh -or !(Test-Path 'graphify-out/graph.json')) {
        & uvx @tool update .
        if ($LASTEXITCODE -ne 0) { throw 'Graphify update failed' }
    }
    & uvx @tool query $Symbol --budget 600
    if ($LASTEXITCODE -ne 0) { throw 'Graphify query failed' }
} finally {
    $env:PYTHONUTF8 = $previousUtf8
    Pop-Location
}
