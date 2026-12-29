# Leafline

A small, lightweight web browser for Windows with a sidebar of tabs.
Rust handles the logic, and C++ hosts the Microsoft Edge WebView2 engine.

> This is an early hobby project. Expect bugs.

## Features
- **Tabs:** sidebar, compact mode, pinned tabs, private tabs, split view, reopen closed tab
- **Low memory use:** background tabs sleep and load only when you open them
- **Privacy:** built-in ad and tracker blocker, click-tracker removal, element hider
- **Reading:** reader mode, zoom per site, optional darkening of light pages
- **Extras:** history, bookmarks, floating video, screenshots, password saving, light and dark themes

The blocker uses a short built-in list, so it will not catch every ad.

## Download
Get `leafline.exe` from the **Releases** page of this repository.

You need Windows 10 or 11 (64-bit) and the Microsoft Edge WebView2 Runtime.
The app is not code-signed, so Windows may show a warning before it runs.

## Build it yourself
1. Install [Rust](https://rustup.rs) (MSVC toolchain) and Visual Studio Build Tools with **Desktop development with C++**.
2. In PowerShell, run:

```
powershell -ExecutionPolicy Bypass -File build.ps1
```

The program is created at `target\release\leafline.exe`.

## Shortcuts
| Keys | Action |
|---|---|
| Ctrl+T / Ctrl+W | New tab / close tab |
| Ctrl+Shift+N | New private tab |
| Ctrl+Shift+T | Reopen closed tab |
| Ctrl+1 to 9 | Go to a tab |
| Ctrl+L / Ctrl+F | Address bar / find on page |
| Ctrl+D | Bookmark the page |
| Ctrl+S | Compact sidebar |
| Ctrl+Alt+N | Split view |
| Ctrl+Shift+R | Reader mode |
| Ctrl+Shift+H | Hide an element |
| Ctrl+Shift+S | Screenshot |
| Ctrl+Shift+P | Float video |
| Ctrl + / - / 0 | Zoom |
| Ctrl+, | Settings |

## Your data
Settings, history and bookmarks are stored on your PC in `%APPDATA%\Leafline`.

## Licence
MIT. See [LICENSE](LICENSE).
