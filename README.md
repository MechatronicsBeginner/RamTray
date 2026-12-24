# RamTray

RAM usage as a live number in the Windows 11 tray. One small native program in plain C:
no installer, no admin rights, no runtime to install.

> **Tested on one computer.** RamTray runs on the owner's Windows 11 PC and has not been
> tried on any other. It only reads memory counters and writes a few registry values under
> your own user account (listed [below](#what-it-writes)). No warranty; see `LICENSE`.

## Build and set up

There is no prebuilt exe here; you build it from source. You need Windows 11 (64-bit) and
[Python](https://www.python.org/downloads/) with the `py` launcher. The script installs the
C compiler ([Zig](https://ziglang.org/)) through pip.

1. Put this folder where it will stay. Windows ties the tray pin to the exe's full path.
2. In PowerShell, in this folder: `powershell -ExecutionPolicy Bypass -File .\build.ps1`
3. Run `RamTray.exe`. It pins itself next to the clock within about a minute.
4. Right-click the number and tick **Start with Windows** if you want it at logon.

If it stays in the ^ overflow, turn it on in **Settings > Personalization > Taskbar > Other
system tray icons**.

## Use

- White (black on a light taskbar) is normal, orange is 80% and up, red is 90% and up.
- Two digits fill a tray icon, so there is no % sign and 100% shows as 99.
- Hover for GB in use. Left-click opens Task Manager. Right-click for the menu.
- "In use" is total minus available, the same definition Task Manager uses. Cached files
  count as available, because Windows can drop them at any moment.

## How it stays light

One hidden window and one timer. Once a second it asks Windows for the memory counters
(`GlobalMemoryStatusEx`, one call) and compares the result with what is already on screen.
The icon is redrawn only when the number, the taskbar theme or the display scaling changes.

It also handles the tray not being ready at logon and Explorer restarting, both of which
otherwise make a tray icon disappear.

## Change it

The update interval, colour thresholds and font are at the top of `ramtray.c`. Exit RamTray,
edit, then run `build.ps1` again. `build.ps1 -Test` runs the tests, which use a scratch
registry key and leave your real settings alone.

## What it writes

All under `HKEY_CURRENT_USER`:

| Key | Why |
|---|---|
| `Control Panel\NotifyIconSettings\<id>` | `IsPromoted=1` on its own entry, once per exe location, to pin the icon |
| `Software\RamTray` | Remembers that it pinned itself, so unpinning it later sticks |
| `Software\Microsoft\Windows\CurrentVersion\Run` | Only while **Start with Windows** is ticked |
| `...\Explorer\StartupApproved\Run` | Clears its own "disabled" flag when you tick **Start with Windows** |

To remove it: untick **Start with Windows**, choose **Exit**, delete the folder, and
delete `HKCU\Software\RamTray` if you like.

## Who wrote it

The code was written by Claude (Anthropic) at the request of the repository owner, who set
the goal and runs it on their own PC.

## Licence

MIT. See `LICENSE`.
