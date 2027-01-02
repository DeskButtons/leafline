# Leafline

A small web browser for Windows with tabs in a sidebar.
Rust handles the logic, and C++ hosts the Microsoft Edge WebView2 engine.

> **Beta.** This is a hobby project. Expect bugs.

## What it has
- **Tabs:** pinned tabs, split view, compact sidebar, reopen closed tab, mute, Ctrl+1 to 9
- **Windows:** extra windows and a separate purple private window
- **Light on memory:** background tabs sleep and load only when opened
- **Privacy:** built-in ad and tracker blocker, click-tracker removal, element hider, delete browsing data
- **Reading and media:** reader mode, zoom per site, darken light pages, floating video
- **Everyday:** history, bookmarks, password saving, downloads, screenshots, open PDFs and pictures
- **Looks:** dark and light themes, a plain new tab page
- **Optional:** uBlock Origin Lite (see below), update check

## What it doesn't have, and why
| Missing | Why |
|---|---|
| Extension store and toolbar buttons | WebView2 has no extension toolbar, so pop-ups can't open for the current tab |
| IDM-style download accelerator | It needs a whole downloader of its own. Leafline only asks Chromium for parallel downloading |
| Blocking every ad, including all YouTube ads | The built-in list is short, and YouTube ads need scripts that must be updated constantly |
| Sync between devices | It needs accounts and servers |
| Its own password manager | A mistake could expose passwords, so it uses WebView2's password saving |
| Spaces and profiles | Too much code for a small browser |
| Mac or Linux version | The app is built on Windows and WebView2 |

## Apps you can use next to it
- **Download managers** (such as IDM or Neat Download Manager): copy the download link and paste it into the app.
- **VPN apps:** a system-wide Windows VPN app also covers Leafline. Choose one whose privacy policy you trust.
- **Password managers:** use their desktop app and copy and paste.

Their browser extensions are not supported.

## Optional: uBlock Origin Lite
Download the Chromium zip from [uBOL-home releases](https://github.com/uBlockOrigin/uBOL-home/releases) and unzip it into a folder named `ubol` next to `leafline.exe`. It is a separate project under the GPL-3.0 licence and is not part of Leafline. It doesn't run in private windows.

## Download
Get `leafline.exe` from the **Releases** page.

You need Windows 10 or 11 (64-bit) and the Microsoft Edge WebView2 Runtime. The app is not code-signed, so Windows may warn you before it runs.

## Build it yourself
Install [Rust](https://rustup.rs) (MSVC toolchain) and Visual Studio Build Tools with **Desktop development with C++**, then run:

```
powershell -ExecutionPolicy Bypass -File build.ps1
```

The program is created at `target\release\leafline.exe`.

## Your data
Settings, history, bookmarks and the profile are stored in `%APPDATA%\Leafline`.
A private window saves no history or tabs, but it does not hide you from websites or your internet provider.

## Licence
MIT. See [LICENSE](LICENSE).
