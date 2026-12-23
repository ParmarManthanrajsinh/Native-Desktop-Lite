# Native Desktop Lite

**A lightweight, native C++ desktop environment mod for Windows, powered by [Windhawk](https://windhawk.net/).**

Native Desktop Lite combines the core ideas of [GlazeWM](https://github.com/glzr-io/glazewm) and [Zebar](https://github.com/glzr-io/zebar) into one simple, native Windows mod — with no WebView or heavyweight UI frameworks.

![Status bar preview](https://raw.githubusercontent.com/ParmarManthanrajsinh/Native-Desktop-Lite/main/bar-preview.png)

## Why I Built This

[GlazeWM](https://github.com/glzr-io/glazewm) (keyboard-driven tiling and workspaces) and [Zebar](https://github.com/glzr-io/zebar) (customizable status bar) are both great tools. However, I wanted something that starts faster, uses less memory, and doesn't need a WebView runtime just to draw a status bar.

After seeing how responsive native C++ [Windhawk](https://windhawk.net/) mods can be, I decided to combine the essentials of both tools into a single lightweight mod.

## Features

### Status Bar
A transparent bar with rounded widgets showing:
- **Workspaces** (click or scroll to switch)
- **Focused window title**
- **System info:** date & time, network, battery, CPU, and RAM
- **Layout direction** (click to toggle)
- **Mode badge** (shows when in resize or paused mode)

### Performance-Oriented Design
- Written in native C++ with Windows APIs
- No Electron, WebView, or browser-based rendering
- Event-driven window tracking
- Lightweight native rendering and fast startup

## Keyboard Shortcuts (GlazeWM Defaults)

### Focus & Movement
| Shortcut | Action |
|---|---|
| `Alt + H/J/K/L` or `Arrow Keys` | Focus window left / down / up / right |
| `Alt + Shift + H/J/K/L` or `Arrow Keys` | Move window |
| `Alt + Space` | Cycle focus (tiled, floating, fullscreen) |

### Resizing & Layout
| Shortcut | Action |
|---|---|
| `Alt + U` / `Alt + P` | Make window narrower / wider |
| `Alt + I` / `Alt + O` | Make window shorter / taller |
| `Alt + R` | Enter resize mode (`H/J/K/L` or arrows; `Esc` or `Enter` to exit) |
| `Alt + V` | Toggle layout direction |
| `Alt + Shift + Space` | Toggle floating |
| `Alt + T` | Toggle tiling |
| `Alt + F` | Toggle fullscreen |

### Windows & Apps
| Shortcut | Action |
|---|---|
| `Alt + M` | Minimize window |
| `Alt + Shift + Q` | Close window |
| `Alt + Enter` | Open terminal |
| `Win + Q` | Close window *(replaces Windows Search)* |
| `Win + B` | Open browser *(replaces system tray focus)* |

### Workspaces
| Shortcut | Action |
|---|---|
| `Alt + 1–9` | Switch workspace |
| `Alt + Shift + 1–9` | Move window to workspace and follow it |
| `Alt + A` / `Alt + S` | Previous / next occupied workspace |
| `Alt + D` | Switch to last used workspace |

### Mod Controls
| Shortcut | Action |
|---|---|
| `Alt + Shift + P` | Pause (temporarily releases all other shortcuts) |
| `Alt + Shift + R` | Reload settings |
| `Alt + Shift + W` | Redraw windows |
| `Alt + Shift + E` | Exit (toggle the mod off/on to restart) |

## Installation

1. Install [Windhawk](https://windhawk.net/).
2. Download the `.wh.cpp` source file from this repository.
3. Open Windhawk and create a new mod.
4. Paste the source code into the editor.
5. Compile and enable the mod.

## Limitations

- Primary monitor only.
- Elevated (administrator) windows are ignored.
- Focus borders require Windows 11.
- Workspaces hide and show windows rather than using native Windows virtual desktops.

## Acknowledgements

Inspired by three great projects:
- [GlazeWM](https://github.com/glzr-io/glazewm) — keyboard-driven window management
- [Zebar](https://github.com/glzr-io/zebar) — customizable desktop bar and widgets
- [Windhawk](https://windhawk.net/) — native Windows customization platform

**Built with C++ because native performance still matters.**
