$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot
if (-not (Test-Path webview2)) {
    Invoke-WebRequest "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.2792.45" -OutFile wv2.zip
    Expand-Archive wv2.zip webview2
    Remove-Item wv2.zip
}
cargo build --release
if ($LASTEXITCODE -eq 0) { Write-Host "Built: target\release\leafline.exe" }
