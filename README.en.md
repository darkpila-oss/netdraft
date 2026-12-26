<p align="center"><img src="resources/icons/netdraft-128.png" width="128" alt="NetDraft"></p>

<h1 align="center">NetDraft</h1>

<p align="center"><b>Draw the network. Keep what you need to run it next to every object.</b><br>
A free, native, cross-platform network diagram editor (Windows, macOS, Linux).</p>

<p align="center"><a href="README.md">Italiano</a> · <a href="docs/manual/manual_en.md">Manual</a> · <a href="docs/ROADMAP.md">Roadmap</a> (Italian)</p>

![NetDraft](docs/manual/images/main_en.png)

## What it is

NetDraft starts from a simple problem: for network design you either pay a lot (Visio, SmartDraw)
or use generic drawing tools that know nothing about networks. NetDraft is a diagram editor with
the ease of Dia and the depth of Visio, made for people who design and document networks:
students, sysadmins, consultants, MSPs.

A drawing is more than a picture. Every device and link carries its data: hostname, model,
management IP, interfaces, VLANs, custom fields, notes (Markdown too), configurations, attached
files, links to documentation and relations with other devices. From that NetDraft builds
inventories, IP address checks and files for the tools you already use: Visio, draw.io,
containerlab, GNS3, NetBox.

And an AI assistant can drive it: through MCP (Model Context Protocol) Claude or another
assistant draws, documents and tidies the network while you watch, and every change can be undone.

- **Free**: GPL-3.0-or-later, no subscription.
- **Native**: C++20 and Qt 6, no browser or runtime to install; installers for Windows, macOS
  (Intel and Apple Silicon) and Linux (AppImage).
- **Open**: the `.netd` file is readable JSON, Git friendly; shape libraries are SVG.
- **English and Italian**, with the manual in both languages.

## Features

### Visio-style drawing

- Shape libraries as a tree (library → group → shape), search by name and metadata; personal groups ("My groups") filled by dragging shapes from any library
  (`vendor:aruba`, `group:wan`), drag onto the page.
- Selection, moving with grid snap, dynamic guides, rulers and guides.
- Resize, rotate, flip; cut, copy, paste, paste in place, duplicate.
- Arrange: align, distribute, order, nested groups, same size, spacing, lock.
- Right-angle links that route around shapes, straight or curved; bends, reconnecting ends,
  colours, widths, dash patterns, arrows, line jumps, interface names at the ends.
- Free text, containers for VLANs/racks/sites that carry their content, callouts, text and box
  formatting, copy/paste format, themes.
- Many pages per file, background pages (frame, title block), off-page references, layers with
  show/lock/print, paper setup, printing and PDF.
- Optional OpenStreetMap map under the page (for WANs), found by place name or coordinates;
  off by default, only the coordinates in the file, the picture in printouts and PDF.
- Auto layout in tiers: Internet, firewalls, routers, switches, hosts.
- Undo and redo for every change.

### Information on objects

- Network properties: hostname, vendor, model, management IP; interface table (name, IP/mask,
  VLAN, description); speed, VLAN and interfaces of links.
- Custom fields (serial number, rack, contract…), searched and exported.
- Several titled notes per object, with Markdown preview and callouts on the page.
- Files kept inside the drawing (configuration backups, datasheets, photos) and links to
  external documentation.
- Relations between devices ("depends on", "protected by", "powered by"…), shown on the page.
- Search across the whole drawing: labels, fields, interfaces, IPs, notes, files, links, relations.
- CSV inventory, duplicate and invalid IP check, building a page from CSV.

### Shapes

- 129 bundled network shapes (CC0) in 10 groups: network, security, wireless, servers, storage and
  data center, endpoints, voice and video, cloud and services, IoT and industrial, places.
- Import SVG, PNG, JPG, EMF and WMF pictures as shapes, no stencil writing needed.
- Import Visio `.vssx` and `.vss` stencils (each master becomes a shape), including vendor
  stencils drawn as EMF/WMF pictures, which become vector shapes.
- Connection points placed by hand on the ports of switches and patch panels, with the port name
  becoming the link's interface.
- Shapes in use travel inside the `.netd` file: the drawing opens the same on another computer.

### Import and export

| Format | Export | Import |
|---|---|---|
| NetDraft `.netd` (JSON) | ✔ | ✔ |
| PNG, SVG (current page or all pages) | ✔ | |
| Multi-page PDF, printing | ✔ | |
| draw.io / diagrams.net `.drawio` | ✔ | ✔ |
| Visio `.vsdx` (drawing) | ✔ | ✔ |
| Visio `.vsd` (drawing, Visio 2003–2010) | | ✔ |
| Visio `.vssx`, `.vss` (stencil) | | ✔ |
| containerlab `.clab.yml` | ✔ | |
| GNS3 `.gns3` | ✔ | |
| NetBox (CSV for bulk import) | ✔ | |
| Notes (one Markdown file or one file per note) | ✔ | |
| CSV inventory / devices and links from CSV | ✔ | ✔ |

### AI assistants (MCP)

- **Inside the open app**: **AI → Let AI Assistants Use NetDraft**. Changes appear live and each
  one can be undone with `Ctrl+Z`. **AI → Connect an AI Assistant…** shows the settings to copy for
  Claude Code, Claude Desktop, VS Code, Cursor, LM Studio. HTTP server on `127.0.0.1` (port 47800,
  configurable).
- **From another computer of the network** (for example a local LLM on a server): turn on
  **Local network** in the same window. It needs a token (`Authorization: Bearer …`), only
  private or chosen addresses are allowed, and it is off by default. The connection is not
  encrypted: on networks you do not trust, go through a VPN.
- **Two access levels**: a read-only token (look, search, check) and a full token (changes too).
  Local programs can be made read only as well; `netdraft-mcp --read-only` for files.
- **Without opening the app**: `netdraft-mcp [drawing.netd]` works on files (stdio), with the same
  tools plus `open_file`, `save_file`, `new_drawing`. `netdraft-mcp --connect` is a bridge to the
  open app. In the AppImage and on macOS use `netdraft --mcp`.

Tools: `get_overview`, `list_shapes`, `list_items`, `get_item`, `add_device`, `update_device`,
`connect`, `update_link`, `delete`, `set_note`, `delete_note`, `add_relation`, `remove_relation`,
`attach`, `add_text`, `update_text`, `add_container`, `add_page`, `auto_layout`, `arrange_labels`, `search`, `inventory`,
`check_ips`, `render_page`, `export`, and in the app `get_selection`, `select` and `save_file` (only the open file, if you allow it).

## Installing

Installers are in the [`releases`](releases) folder, one subfolder per version:

- **Windows**: `NetDraft-<version>-Windows-Setup.exe` or `NetDraft-<version>-Windows-portable.zip`.
- **macOS** 13 or later: `NetDraft-<version>-macOS.dmg` (universal, Intel and Apple Silicon).
- **Linux**: `NetDraft-<version>-x86_64.AppImage` (`chmod +x`, then run it).

The installers are not signed yet: on Windows choose **More info → Run anyway**, on macOS
**System Settings → Privacy & Security → Open Anyway**. Details are in the [manual](docs/manual/manual_en.md).

## Languages and manual

- Interface in **English** and **Italian**: it starts in the system language, or choose it with
  **View → Language**.
- The **user manual**, in [English](docs/manual/manual_en.md) and [Italian](docs/manual/manual_it.md),
  also opens inside the app with **Help → User Manual** (`F1`).
- Interface texts are English in the code (`tr("…")`); translations live in
  `translations/netdraft_<lang>.ts` (Qt Linguist XML) and are compiled into the app.
  `scripts/update-translations.sh` collects new texts after a code change. To add a language,
  copy `netdraft_it.ts` to `netdraft_<code>.ts`, change `language="…"`, translate it with Qt
  Linguist and, if you like, add `docs/manual/manual_<code>.md`.

## Building

You need CMake ≥ 3.21, a C++20 compiler and Qt ≥ 6.4 (Widgets, Svg, Xml, Network, PrintSupport,
Linguist Tools).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
scripts/fetch-test-files.sh   # optional: a .vsd test drawing that is not ours to distribute
ctest --test-dir build --output-on-failure
./build/netdraft examples/small-office.netd
```

On Debian/Ubuntu:

```sh
sudo apt install cmake g++ qt6-base-dev qt6-svg-dev qt6-tools-dev qt6-l10n-tools \
                 qt6-translations-l10n libgl1-mesa-dev \
                 libvisio-dev librevenge-dev   # or: libboost-dev libxml2-dev zlib1g-dev
```

`.vsd` drawings and `.vss` stencils go through libvisio: CMake uses the system one when present,
otherwise it builds the copy in `3rdparty/` (needs Boost headers, libxml2 and zlib). On Windows the
CI takes Boost, libxml2 and zlib from vcpkg, on macOS Boost from Homebrew. Without libvisio NetDraft
still builds and opens `.vsdx` only.

CI (GitHub Actions) builds and tests on Ubuntu, Windows and macOS with Qt 6.10 and makes the
installers. A `v*` tag publishes a Release with the installers attached.

## Layout

| Folder | Contents |
|---|---|
| `src/core` | Document model, `.netd` files, geometry (align, distribute, routing), network data, CSV, auto layout, import/export (draw.io, Visio, containerlab, GNS3, NetBox), MCP engine. Qt Core only, tested |
| `src/canvas` | Scene, view, devices, links, text, containers, undo commands |
| `src/stencils` | Shape libraries, shapes panel, picture and Visio stencil import, connection point editor |
| `src/app` | Main window, menus, panels (properties, format, layers, notes, files and relations, find), in-app MCP server, language and manual |
| `src/mcp` | `netdraft-mcp`, the command-line MCP server |
| `resources` | Icon and the bundled shape library (CC0) |
| `translations` | Interface translations (Qt `.ts`) |
| `docs/manual` | User manual in English and Italian (Markdown, also shown in the app) |
| `examples` | Sample drawings and CSV files |
| `tests` | Unit tests (Qt Test) |
| `licenses` | Licences of the third-party software in the packages |
| `packaging` | Windows installer script (Inno Setup) |
| `AGENTS.md`, `CLAUDE.md`, `.ai/` | Rules for (AI) development agents, project state, open tasks, review findings (in Italian) |
| `docs/ARCHITECTURE.md`, `docs/DESIGN_DECISIONS.md` | Code architecture and design decisions (in Italian) |

## Shape library format

A library is a folder with one SVG file per shape and a `library.json`:

```json
{
  "id": "generic",
  "name": "Generic network",
  "defaultPorts": [[0.5, 0.0], [1.0, 0.5], [0.5, 1.0], [0.0, 0.5]],
  "stencils": [
    {"id": "router", "name": "Router", "file": "router.svg", "category": "Network", "keywords": ["l3"]}
  ]
}
```

Ports are connection points in relative coordinates (0..1), with optional names (`portNames`).
Pictures and Visio stencils imported from the Shapes panel are converted to this format, in the
user's data folder.

## Status and roadmap

Version 0.5.0. The seven phases of the plan (arrange and annotate, shapes, connectors, text and
containers, pages and layers, network data, libraries and Visio stencils) are complete, together
with object information, exports, MCP, languages and the manual. Feature details and known
limits are in the [roadmap](docs/ROADMAP.md).

Vendor stencils (Cisco, Juniper, Fortinet…) usually can't be redistributed: NetDraft imports them
from `.vssx`, but does not ship them.

## License

Code: GPL-3.0-or-later (see `LICENSE`). Shapes in `resources/stencils/generic`: CC0-1.0.
Third party: [miniz](https://github.com/richgel999/miniz) 3.0.2 (MIT, `3rdparty/miniz`) for Visio
ZIP packages (`.vssx`, `.vsdx`) and compressed draw.io files;
[libvisio](https://gitlab.freedesktop.org/libreoffice/libvisio) 0.1.8 and
[librevenge](https://sourceforge.net/projects/libwpd/) 0.0.7 (MPL-2.0, `3rdparty/libvisio`,
`3rdparty/librevenge`) for `.vsd` drawings and `.vss` stencils.
Full list and licence texts: [`licenses/THIRD-PARTY-NOTICES.md`](licenses/THIRD-PARTY-NOTICES.md)
(also inside the installers).
