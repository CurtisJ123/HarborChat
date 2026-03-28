<table>
  <tr>
    <td valign="top">
      <h1>HarborChat</h1>
      <p>HarborChat is a Windows desktop app for self-hosted voice and text chat.</p>
      <p>You can host on your own machine or join by IP address and port. Server data stays local under your AppData folder.</p>
    </td>
    <td valign="top" align="right" width="240">
      <img src="docs/branding/harborchat-logo.png" alt="HarborChat logo" width="220">
    </td>
  </tr>
</table>

## Screenshots

| View | Preview |
| --- | --- |
| Home / Join screen | ![Home screen](docs/images/home.png) |
| In-server view | ![Server view](docs/images/server.png) |

## Features

- Windows-first C++20 desktop app with a WebView2 UI
- One app can host a server or join one
- Voice chat plus text channels
- Voice channels and text channels
- Saved hosted server profiles
- Roles, bans, admin controls, and channel read/write permissions
- Server state saved under `%AppData%\HarborChat`

## Build

### Requirements

- Windows
- Visual Studio 2022 Build Tools
- CMake 3.24+
- `C:\vcpkg`
- WebView2 runtime available on the machine

Dependencies are managed with `vcpkg.json` in manifest mode.

### Configure

```powershell
cmake --preset windows-debug
```

### Build

```powershell
cmake --build --preset windows-debug
```

### Run the app

```powershell
& ".\build\windows-debug\bin\Debug\harborchat.exe"
```

There is also a `windows-release` preset:

```powershell
cmake --preset windows-release
cmake --build --preset windows-release
```

## Data Files

HarborChat stores local app data in:

```text
%AppData%\HarborChat
```

Common files:

- `settings.json`
- `servers\<profile-id>\server.json`

## Network Notes

- Remote users connect directly to the host
- Internet hosting usually requires port forwarding
- TCP and UDP both use the selected server port
