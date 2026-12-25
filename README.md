# Leafline
A small Windows browser with sidebar tabs. Rust holds the logic, C++ hosts Edge WebView2.

## Build (Windows 10/11, x64)
1. Install Rust (MSVC toolchain) and Visual Studio Build Tools with "Desktop development with C++".
2. In PowerShell: `powershell -ExecutionPolicy Bypass -File build.ps1`
3. Run `target\release\leafline.exe`

Needs the WebView2 Runtime (preinstalled on Windows 11).

Shortcuts: Ctrl+T new tab, Ctrl+W close tab, Ctrl+L address bar.
