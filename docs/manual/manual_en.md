# NetDraft User Manual

NetDraft is a free, cross-platform network diagram editor (Windows, macOS, Linux). You draw the network and keep the information that matters next to each object: configurations, interfaces, IP addresses, files, links and relations. From the drawing you get inventories, IP checks and files for other tools (Visio, draw.io, containerlab, GNS3, NetBox).

You can also open this manual from the app with **Help → User Manual** (`F1`).

## Installation

### Windows

Download the `NetDraft-…-Setup.exe` installer and run it. The installers are not digitally signed yet, so Windows SmartScreen may show "Windows protected your PC". Choose **More info → Run anyway**. There is also a portable `.zip`: extract the folder and start `netdraft.exe`.

### macOS

Open the `.dmg` file and drag NetDraft to Applications. The app is not signed by Apple, so macOS blocks it: try to open the app once, then go to **System Settings → Privacy & Security** and choose **Open Anyway**. After that it opens normally. macOS 13 or later is required. The package runs on both Intel and Apple Silicon Macs.

### Linux

Download the `.AppImage` file, make it executable and start it:

```
chmod +x NetDraft-*.AppImage
./NetDraft-*.AppImage
```

### Interface language

NetDraft starts in the system language when it is available (English or Italian), otherwise in English. To choose it yourself use **View → Language**. The new language applies from the next start: NetDraft offers to restart right away and reopens the current drawing.

## The window

![The main window](images/main_en.png)

- **Menu bar**: File, Edit, Arrange, View, Insert, Page, Format, Data, AI, Help.
- **Toolbar**: undo/redo, the **Select** (`V`), **Connect** (`C`) and **Text** (`T`) tools, zoom, and the most used arrange commands.
- **Shapes** (left): the shape libraries, with search. Drag a shape onto the page to add it.
- **Page** (centre): the current page, with rulers and grid. The page tabs are below it.
- **Properties / Format / Layers** (right): the data of the selected object, its look, and the layers of the page.
- **Notes / Files and Relations** (bottom right): the notes of the selected object, its files, links and relations with other devices.
- **Find**: opens with `Ctrl+F`.

Every panel can be moved, docked side by side, grouped in tabs or floated. To reopen a closed panel use the **View** menu.

### Moving around

- `Ctrl` + mouse wheel: zoom in and out.
- **View → Zoom to Fit** (`Ctrl+0`) shows the whole page. **Actual Size** (`Ctrl+1`) goes back to 100%.
- Middle mouse button, or `Space` + drag: pan the view.

## Your first drawing

1. Drag a **Router** and a **Switch** from the Shapes panel onto the page.
2. Press `C` (the **Connect** tool) and drag from the router to the switch: the link attaches to the connection points of both shapes. Press `V` to go back to **Select**.
3. Select the router: in the **Properties** panel type its label, hostname, vendor, model and management IP.
4. Select the link: type the interfaces at both ends (e.g. `Gi0/1`), the speed and the VLAN. The interface names appear on the page near the ends.
5. Double-click the router to open its **Notes** and paste its configuration.
6. Save with `Ctrl+S`. The file has the `.netd` extension.

Every change can be undone with `Ctrl+Z` and redone with `Ctrl+Y` (`Ctrl+Shift+Z` on Linux, `Cmd+Shift+Z` on macOS).

## Working with shapes

### Selecting and moving

- Click a shape to select it. `Ctrl`+click adds to or removes from the selection. Drag on empty page to select with a rectangle.
- Drag to move. With **Format → Snap to Grid** (`Ctrl+Shift+;`) shapes line up with the grid.
- Arrow keys move the selection by one grid step, `Shift`+arrow by five steps, `Alt`+arrow by one pixel.
- **Dynamic guides** (View → Dynamic Guides) show snap lines to the edges and centres of nearby shapes while you drag.
- **Rulers** and **guides** (View → Rulers, Guides): drag from a ruler onto the page to add a guide. Shapes snap to guides.

### Resizing, rotating, copying

- Drag the handles to resize. Corners keep the proportions; hold `Shift` to resize freely. Over a handle the mouse pointer turns into a resize arrow (or a round arrow on the rotation handle above the shape).
- **Arrange → Rotate or Flip**: rotate 90° right (`Ctrl+R`) or left (`Ctrl+L`), flip horizontal (`Ctrl+H`) or vertical (`Ctrl+J`).
- Cut `Ctrl+X`, copy `Ctrl+C`, paste `Ctrl+V`, **paste in place** `Ctrl+Shift+V`, **duplicate** `Ctrl+D`. Copies keep their notes and fields.
- **Arrange → Lock Position and Size** (`Ctrl+Shift+K`): the shape can no longer be moved by mistake. A padlock appears on the page.

### Right-click menu

Right-click a shape, a link or a text box to open a menu with the main commands: **Edit Notes…** (or **Edit Text…** on a text box), cut, copy, paste, duplicate and delete, **Order**, **Align** (with two or more shapes selected), **Rotate or Flip**, **Group** and **Ungroup**, **Lock Position and Size**, copy and paste format, **Connection Points of Shape…**, **Files and Relations** and **Properties**. Right-clicking an object that is not selected selects it; right-clicking one in the selection keeps the whole selection, so the commands act on all of it.

Right-click an empty spot of the page to paste, select all, add a text box or a callout right there, or zoom.

### Arranging

In the **Arrange** menu and on the toolbar:

- **Align** left, centre, right, top, middle, bottom (`Ctrl+Alt`+arrows for the sides).
- **Distribute** horizontally or vertically with equal gaps.
- **Order**: bring to front (`Ctrl+Shift+F`), bring forward, send backward, send to back (`Ctrl+Shift+B`).
- **Group** (`Ctrl+G`) and **Ungroup** (`Ctrl+Shift+G`). Groups can be nested: the first click selects the group, the second the shape inside it.
- **Same Size**: same width, height or size as the last shape clicked.
- **Spacing…**: puts the selected shapes at an exact distance from each other.
- **Auto Layout** (`Ctrl+Shift+L`): arranges the selection, or the whole page, in tiers: Internet, firewalls, routers, switches, hosts. Then it also tidies the link labels.
- **Arrange Link Labels**: moves the labels and interface names of the selected links (or of the links of the selected devices, or of the whole page) so that they don't cover each other, devices, texts or other lines. A label can end up on the line or beside it; when the devices are so close that the texts don't fit along the line, also above, below or next to the icons. `Ctrl+Z` undoes it.

## Links

- With the **Connect** tool (`C`) drag from one device to another. If you release on a connection point, the link attaches there; otherwise it attaches to the most convenient side.
- To reconnect an end, select the link and drag the end onto another shape or another port.
- In the **Format** panel choose the line type: **right angle** (the default, routes around shapes), **straight** or **curved**. You can change colour, width, pattern (solid, dashed, dotted, dash-dot) and the start and end arrows.
- **Bends**: on right-angle lines drag a segment to move it; on the other types drag the midpoint of a segment to add a bend. Double-click a bend to remove it. **Reset Route** in the Format panel goes back to the automatic route.
- The link label can be dragged where you need it. Its white box fits the text, so long labels are shown in full.
- Interface names sit beside the line, near the ends. **Arrange → Arrange Link Labels** moves them apart when they overlap; **Reset route** puts them back in their default place.
- **View → Line Jumps** draws a small arc where two lines cross.
- **View → Interface Names on Links** shows or hides the interface names near the ends.

## Text, containers and callouts

- **Text box**: the **Text** tool (`T`) and a click on the page, or **Insert → Text Box**. Double-click to edit it.
- **Container** (**Insert → Container**, `Ctrl+Shift+R`): a titled frame for a VLAN, a rack, a site or a zone. With shapes selected it wraps them. Moving the container moves its content too.
- **Callout with Text** (Insert): a highlighted text box to place where you need it.
- From the Notes panel, **Show on Page** puts a callout with the text of a note on the page; it follows the object when you move it.
- In the **Format** panel you set font size, bold, italic, alignment, fill and outline.
- **Format → Copy Format** (`Ctrl+Shift+C`) and **Paste Format** (`Ctrl+Shift+P`) copy the look from one object to another.
- **Format → Theme** recolours the whole page in one step (Slate, Ocean, Forest, Graphite, High contrast).

## Drawing shapes and lines

Besides devices you can draw classic shapes, as in a vector drawing program: to highlight a zone, sketch a diagram or add an arrow.

- **Shape** (`S`, the button with the small arrow in the toolbar): pick the shape from its menu (rectangle, rounded rectangle, ellipse, triangle, right triangle, diamond, parallelogram, trapezoid, pentagon, hexagon, octagon, star, arrow, double arrow, chevron, cross, cylinder, document, cloud) and drag on the page. `Ctrl` makes a square or circle, `Shift` draws from the centre, `Alt` ignores the grid. A plain click places the shape at its default size. Quick keys: `R` rectangle, `E` ellipse.
- **Line** (`L`): drag from one point to another; with `Ctrl` it moves in steps of 15°.
- **Polyline** (`B`): one click per corner; double-click, `Enter` or right-click to finish. Clicking the first corner closes a **polygon**. `Backspace` removes the last corner, `Esc` finishes.
- **Pencil** (`P`): draw freehand; the line is smoothed. Ending where you started closes the shape.
- The same shapes are in **Insert → Shape** and **Insert → Line**.
- Double-click a shape to write text inside it (centred). Lines carry no text.
- On lines and polygons drag a corner to move it (`Ctrl`: steps of 15°); double-click a side to add a corner, double-click a corner to remove it.
- **Arrange → Rotate or Flip** (`Ctrl+R`, `Ctrl+L`, `Ctrl+H`, `Ctrl+J`) works on shapes too, in steps of 90°; the handles resize them.
- **Order**: shapes and devices share one stacking order. **Send to Back** puts a shape behind devices and links: handy to colour a zone under the network.

### Fill and outline

In the **Format** panel, section **Fill and outline**, as in Inkscape:

- **Fill** and **Outline** each have their own colour; **No colour** removes them (an empty shape, or one without border).
- **Fill opacity** and **Outline opacity** (0–100%) make them see-through.
- Outline **Width** and **Pattern** (solid, dashed, dotted, dash-dot).
- For shapes, **Shape** changes the kind (for example rectangle to hexagon) keeping colours and text.
- For lines, **Start** and **End** add an arrow, an open arrow or a dot; **Closed** joins the last point to the first; **Smooth** draws a soft curve through the points.
- The next shape or line takes the look of the last one you formatted.

Fill, outline and opacity also apply to **containers**, text boxes and callouts: select the container (click its frame or title) and change the colours in the Format panel.

Shapes are exported to draw.io (as the matching draw.io shapes) and to Visio (as geometry); opening the file again in NetDraft brings them back unchanged. AI assistants draw them with the `add_shape` and `add_line` tools. With `add_text` they write free text, in a box as wide as it needs or of the width they ask for, and with `update_text` they change the text, position, size and colour of texts, containers and shapes.

## Pages, layers and printing

![Pages and layers](images/pages_en.png)

### Pages

- A file can hold many pages, with tabs below the page. The `+` button adds a page; double-click a tab to rename it; right-click for more options.
- **Page** menu: new page (`Ctrl+Shift+Ins`), rename, delete, move left or right, previous page (`Ctrl+PgUp`) and next page (`Ctrl+PgDown`).
- **Background pages**: a frame, a title block or a logo drawn once and shown behind the pages that use them. Create one with **Page → New Background Page**, then assign it with **Page → Background…**.
- **Off-page Reference** (Insert): an arrow tag that takes you to another page with a double-click. The other page gets a matching tag to come back.
- **Page → Page Setup…**: paper size (A4, A3, Letter, Tabloid or fit to drawing) and orientation.
- **Page → Map Background…**: an OpenStreetMap map under the page, see below.

### Map background (OpenStreetMap)

For a geographic network (WAN, sites, links between towns) you can put an OpenStreetMap map under the drawing. It is optional: it stays off until you turn it on, and without a map NetDraft does not connect to the internet.

1. **Page → Map Background…** and tick **Show an OpenStreetMap map under this page**.
2. Type a place in the search box (a town, an address, "Milan", "10 Downing Street, London") and press **Search**, then pick the right result from the list. You can also type **coordinates**, for example `45.4642, 9.1900`, `45,4642; 9,19`, `45.46N 9.19E` or `45°27'51"N 9°11'24"E`.
3. **Map zoom level**: the scale with the view at 100% (3 shows a continent, 12 a town, 17 a street). The search suggests one from the size of the place.
4. **Map strength**: lower it to fade the map so the network stands out.

The chosen place goes to the centre of the current view. When a page has a map, the **map bar** appears in the bottom-left corner of the canvas: **−**, **+** or the slider set the map zoom while you watch (the map grows or shrinks around the centre of the view, the network stays where it is), **Strength** fades it, and **…** opens the map dialog again.

The map follows the view zoom, and each page has its own (a background page can have one too, shared by the pages that use it). Changes are undone with `Ctrl+Z`.

**View → Online Maps** is the main switch: when it is off no tiles are downloaded, and pages with a map only show a notice in the bottom-right corner. It turns on by itself when you turn a map on in the dialog.

The `.netd` file only keeps the coordinates, zoom, position and strength of the map, not the pictures. Printouts, PDF, PNG and SVG contain the map picture, with "© OpenStreetMap contributors" as the data licence asks. Before printing or exporting, NetDraft waits a few seconds for missing tiles.

Tiles are downloaded only for the area you are looking at, two at a time at most, and are kept in a cache on your computer. OpenStreetMap's servers are run by volunteers, who do not allow bulk downloads or offline use. For heavy use, **Map server (advanced)** lets you set another tile server (an address with `{z}`, `{x}` and `{y}`), its attribution and another Nominatim-compatible search service.

### Layers

In the **Layers** panel each page has its own layers. For each one you decide whether it is visible (**Show**), locked (**Lock**: its shapes can't be selected or moved), printed (**Print**) and whether it is the **Active** one, where new shapes go. **Move Selection Here** puts the selected objects on the highlighted layer.

### Printing and PDF

**File → Print** (`Ctrl+P`) prints all pages. **File → Export → PDF (All Pages)** (`Ctrl+Shift+E`) makes a PDF with one page for each page of the drawing. Layers with **Print** turned off are left out.

## Network data

![Properties, interfaces and search](images/data_en.png)

### Device properties

In the **Properties** panel of a device you find label, hostname, vendor, model and management IP, then:

- **Interfaces**: a table with name, IP address with mask (e.g. `192.168.10.1/24`), VLAN and description.
- **Custom fields**: your own fields, such as serial number, rack or contract. They are searched and exported.

The label can take **more than one line**, for example the name above and the IP address below: in the **Label** field press `Shift+Enter` to start a new line and `Enter` to confirm. Long names then take less room and devices can sit closer together. AI assistants get the same result by putting a line break in the label.

For a link you find label, from interface, to interface, speed and VLAN.

### Find

`Ctrl+F` opens the **Find** panel: it searches labels, fields, interfaces, IPs, notes, files, links and relations on every page. Double-click a result to go to the object.

### Data menu

- **Import from CSV…**: builds a new page from a list of devices exported from Excel or an inventory. The devices file has one row per device, with columns such as `name, type, hostname, vendor, model, ip`; other columns become custom fields. The links file (optional) has the columns `from, to, fromIf, toIf, speed, vlan`, using the device names. The page is laid out automatically.
- **Export Inventory (CSV)…**: devices (with custom fields as columns), links and IP addresses.
- **Check IP Addresses…**: finds duplicate IP addresses, also across pages, and invalid ones.

## Notes, files and relations

### Notes

![Notes in Markdown](images/notes_en.png)

Every device and link can have several titled notes, each in its own tab: configuration, runbook, contacts, serial numbers. Double-click an object, or use **Arrange → Edit Notes…** (`Ctrl+Shift+N`).

- **Add**, **Rename**, **Delete** manage the tabs.
- **Import…** makes a note from a text file, for example a saved running-config. **Export…** saves the note as a file.
- **Preview** (`Ctrl+Shift+M`) shows the note formatted as Markdown: headings (`# Title`), bold (`**text**`), lists (`- item`), tables, links and code blocks. Configurations pasted without Markdown stay readable. The preview loads no pictures from files or the network, and links follow the same rules as attached links.
- **Show on Page** puts the note on the page in a callout.
- On the page, a small sheet icon marks the objects that have notes.

### Files and links

![Files and relations](images/files_en.png)

In the **Files and Relations** panel, **Files & Links** tab:

- **Add File…** keeps a file inside the drawing: a configuration backup, a datasheet, a photo. You can also drag files from the desktop into the panel. For files over 20 MB NetDraft asks first, because they make the drawing heavy.
- **Add Link…** points to a web page or a file on a share.
- Double-click to open a file or a link with its default program. **Save As…** extracts a file.
- For safety (a drawing may come from someone else): web links (`https://`, `http://`, `mailto:`) open at once, others (local files, network shares, other programs) only after you confirm the full address. Programs, scripts, web pages and documents that may hold macros (`.exe`, `.bat`, `.ps1`, `.sh`, `.html`, `.docm`, `.doc`, `.xls`…) do not open with a double-click, nor do binary files of an unknown kind: use **Save As…** and check them first. A text file with no extension or an unknown one (for example `running-config`) opens as a `.txt` copy. Temporary copies of opened files are deleted when NetDraft quits.

### Relations

In the **Relations** tab you link two devices logically, without a cable: "depends on", "protected by", "powered by", "managed by", "backed up to", "redundant with", "hosted on", "part of", or a type you write yourself. Below the table you see the relations that other devices have towards the selected one. On the page, relations are dashed purple arrows; **View → Relations Between Devices** shows or hides them.

## Shape libraries

NetDraft comes with the **Generic network** library: 129 ready-made shapes in groups for network (routers, switches, modems, fibre ONT, load balancers, patch panels…), security, wireless, servers (web, database, DNS, DHCP, mail, directory, backup, virtualization, containers…), storage and data center (NAS, SAN, racks, UPS, PDU…), endpoints (PCs, laptops, smartphones, printers, cameras…), voice and video, cloud and services, IoT and industrial, and places (buildings, branch offices, data centers). The sample drawing `examples/company-network.netd` uses them in a small company network.

### Searching and organising

- The search box of the Shapes panel looks in name, group, keywords, description and metadata. Every word must match. Use `field:value` for metadata, for example `vendor:aruba`, `group:wan` or `lib:aws`.
- The drop-down list picks one library or **All libraries**.
- Shapes are organised in libraries and groups. Drag shapes between groups to reorganise them; right-click to create, rename or delete a group.
- Double-click a shape, or right-click → **Shape Properties…**: name, group, keywords, description and metadata. Metadata is copied into the device's fields when you drop the shape on a page.

### My groups

![My groups in the Shapes panel](images/groups_en.png)

At the top of the Shapes panel is **My groups**: groups you make yourself, with the shapes you use most, taken from any library.

- Make a group with the **+** button next to **Import…**, or drag a shape onto **My groups**: NetDraft asks for the new group's name.
- Drag a shape from a library onto one of your groups to add it. The shape stays in its library too. You can also drag a whole group of a library: it becomes one of your groups, with the same name.
- Drag shapes from one of your groups to another to move them, and groups up or down to change their order.
- Right-click a shape → **Add to My Group** does the same without dragging, also with several shapes selected. On one of your groups, right-click to rename or delete it; **Remove from…** takes a shape out of the group. The shapes always stay in their libraries.
- Your groups are saved on your computer (`personal-groups.json` in NetDraft's data folder) and work for every drawing. In the drop-down list, **My groups** shows only them.

### Adding your own shapes

With **Import…** in the Shapes panel you add:

- **SVG, PNG, JPG, EMF or WMF** pictures: each becomes a shape in the **My shapes** library;
- **Visio stencils** `.vssx` (Visio 2013 and later) and `.vss` (older versions): each master becomes a shape, in a library named after the file. Shapes drawn as EMF/WMF pictures, common in vendor stencils, become vector shapes too.

The shapes used in a drawing are saved inside the `.netd` file, so the drawing opens the same on another computer. User libraries live in NetDraft's data folder, in the `libraries` subfolder.

### Connection points

![Connection points editor](images/ports_en.png)

For a switch or a patch panel you can put a connection point on each port drawn on the shape. Select the device and choose **Arrange → Connection Points of Shape…**, or right-click the shape in the library → **Connection Points…**.

- Click a port in the picture to add a point. Drag to move it (`Shift`: straight), arrows to nudge it, `Delete` to remove it, double-click to name it (e.g. `Gi1/0/1`).
- **Row of Ports…**: place the first and the last port of a row, select both (`Ctrl`+click) and NetDraft fills in the ports between with numbered names (prefix, first number, step; step 2 for odd or even ports).
- **Sort** numbers the points top to bottom, left to right; **Default** goes back to one point in the middle of each side.

Every device with that shape follows. When you connect a cable to a named port, the name becomes the link's interface.

## Import and export

From **File → Export**:

| Format | What it holds |
|---|---|
| Current Page as PNG / SVG (`Ctrl+E`) | A picture of the page |
| All Pages as PNG / SVG | One picture per page, in a folder |
| PDF (All Pages) (`Ctrl+Shift+E`) | A multi-page PDF |
| All Notes as Markdown | Every note of every device and link in one document |
| All Notes as Files | One text file per note, for example one configuration per device |
| draw.io / diagrams.net | Opens in draw.io; fields and notes come back if you import it again into NetDraft |
| Visio (.vsdx) | Devices as pictures with Shape Data, links as glued connectors |
| containerlab Topology | A `.clab.yml` lab with a node per device and a link per cable |
| GNS3 Project | A `.gns3` project with the same topology |
| NetBox Import (CSV) | CSV files for NetBox bulk import: sites, manufacturers, roles, types, devices, interfaces, IPs, cables |

From **File → Import**:

- **draw.io / diagrams.net**: opens a `.drawio` file as a new drawing (compressed files too). It also opens directly with **File → Open**.
- **Visio Drawing…**: opens a Visio drawing as a new NetDraft drawing, both `.vsdx` (Visio 2013 and later) and `.vsd` (Visio 2003–2010). It also opens directly with **File → Open**. Pages, background pages, layers, shapes, text and containers come across; connectors glued to two shapes become links, and Shape Data become the device's fields, interfaces, links and notes. A drawing exported by NetDraft to `.vsdx` comes back with its original shapes. Visio shapes become shapes saved in the drawing; EMF/WMF pictures are not supported yet and are reported at the end of the import.
- **Devices and Links from CSV…**: same as **Data → Import from CSV…**.

Notes on the exports:

- **containerlab**: check kinds and images before deploying.
- **GNS3**: switches, NAT and VPCS are native nodes; other devices become QEMU nodes that need an image in GNS3.
- **NetBox**: import the files in their numbered order (1 to 8) with **Import** in each NetBox list; the `README.txt` file in the folder explains the details.
- **Visio**: the file has been checked with LibreOffice; please report any difference you see in Visio.

## AI assistants (MCP)

![Connecting an AI assistant](images/ai_en.png)

NetDraft speaks MCP (Model Context Protocol): Claude and other AI assistants can draw and change the network, write notes and configurations, add relations, tidy the layout, read the inventory, check IPs and look at the page.

### Inside the open app

1. Turn on **AI → Let AI Assistants Use NetDraft**. The status bar shows "AI: ready on port 47800".
2. Open **AI → Connect an AI Assistant…** and copy the settings for your assistant: Claude Code, Claude Desktop, VS Code, Cursor and others.
3. Ask the assistant, for example: "add two access switches connected to the core and document the VLANs in the notes".

Changes appear live and each one can be undone with `Ctrl+Z`. By default the server only listens on `127.0.0.1`: only programs on this computer can connect. You can change the port in the same window.

### Read only, or changes too

The **Access** section has two tokens:

- **Read-only token**: the assistant can look at the drawing, search, read the inventory, check IPs, see the page and select items, but cannot change anything or write files. Good for an analysis with no risk.
- **Full token**: the assistant can also add, change and delete.

**Settings below give** chooses which token goes into the settings to copy. With **Programs on this computer without a token can only read**, assistants on the same PC are read only too, unless they send the full token. Without the app open, `netdraft-mcp --read-only` works on files read only.

Assistants cannot write files wherever they like: the `export` tool only writes into the **Documents/NetDraft AI** folder (shown in the window), and you save the open file yourself. To let the assistant save it too, turn on **AI → Let Assistants Save the Open File** (off at first): the `save_file` tool saves only that file, only with full access and only if you have already saved it once. Before the assistant's first save your version is copied next to it, with `.bak` added to the name (it replaces an earlier `.bak`); after your own `Ctrl+S` this starts again.

A program that sends no token is accepted only when it calls itself `localhost`/`127.0.0.1` and does not come from a web page: a site open in the browser cannot drive NetDraft.

### From another computer of the network

An assistant or a local LLM running on another PC or on a server of your network can drive NetDraft:

1. In **AI → Connect an AI Assistant…** tick **Let assistants on other computers of the network connect** and close the window.
2. The settings in the tabs now use this computer's address (for example `http://192.168.1.20:47800/mcp`) and the token of the chosen level: copy them to the assistant's computer. Whoever does not send the token (`Authorization: Bearer …`) is refused.
3. For Claude Desktop on the other computer, NetDraft must be installed there too: the bridge is `netdraft-mcp --connect http://192.168.1.20:47800/mcp` with the token in the `NETDRAFT_TOKEN` environment variable (the copied settings already put it in `"env"`; `--token <token>` still works, but shows in the process list).

**Allowed from** limits the addresses that may connect: empty means private addresses (10.x, 172.16–31.x, 192.168.x, Tailscale's 100.64.x) and link-local ones; you can write subnets or addresses separated by commas (`192.168.1.0/24, 10.0.0.5`) or `*` for any address. **New Token** makes the old one stop working. The connection is not encrypted: use it on networks you trust, or through a VPN such as WireGuard or Tailscale. The first time, the system firewall may ask to allow NetDraft.

### Without opening the app

The `netdraft-mcp` program (included in the installers) works directly on `.netd` files, with the same tools plus `open_file`, `save_file` and `new_drawing`. With `netdraft-mcp --connect` it is a bridge to the open app instead, for assistants that can only start a command (such as Claude Desktop). In the AppImage and on macOS use `netdraft --mcp` instead of `netdraft-mcp`. With `--root <folder>` it opens, saves and exports only inside that folder: the settings shown in **AI → Connect an AI Assistant** use **Documents/NetDraft AI**; to work on drawings elsewhere, change the folder. With `--read-only`, the `open_file` tool is only available together with `--root`.

## Keyboard shortcuts

| Keys | Action |
|---|---|
| `Ctrl+N` / `Ctrl+O` / `Ctrl+S` | New, open, save |
| `Ctrl+Z` / `Ctrl+Y` (`Ctrl+Shift+Z`) | Undo, redo |
| `V` / `C` / `T` | Select, Connect, Text tools |
| `S` / `R` / `E` | Shape (the chosen one), rectangle, ellipse |
| `L` / `B` / `P` | Line, polyline, pencil |
| `Ctrl+X` / `Ctrl+C` / `Ctrl+V` | Cut, copy, paste |
| `Ctrl+Shift+V` / `Ctrl+D` | Paste in place, duplicate |
| `Delete` | Delete |
| `Ctrl+A` | Select all |
| Arrows (`Shift`, `Alt`) | Move one step (×5, 1 pixel) |
| `Ctrl+G` / `Ctrl+Shift+G` | Group, ungroup |
| `Ctrl+Shift+F` / `Ctrl+Shift+B` | Bring to front, send to back |
| `Ctrl+Alt`+arrows | Align left, right, top, bottom |
| `Ctrl+R` / `Ctrl+L` | Rotate right, left |
| `Ctrl+H` / `Ctrl+J` | Flip horizontal, vertical |
| `Ctrl+Shift+K` | Lock position and size |
| `Ctrl+Shift+L` | Auto layout |
| `Ctrl+Shift+R` | Container |
| `Ctrl+Shift+C` / `Ctrl+Shift+P` | Copy format, paste format |
| `Ctrl+Shift+;` | Snap to grid |
| `Ctrl+Shift+N` | Edit notes |
| `Ctrl+Shift+M` | Markdown preview of notes |
| `Ctrl+F` | Find |
| `Ctrl+0` / `Ctrl+1` | Zoom to fit, actual size |
| `Ctrl` + wheel | Zoom |
| `Space` + drag | Pan the view |
| `Ctrl+Shift+Ins` | New page |
| `Ctrl+PgUp` / `Ctrl+PgDown` | Previous, next page |
| `Ctrl+E` / `Ctrl+Shift+E` | Export picture, export PDF |
| `Ctrl+P` | Print |
| `F1` | This manual |

On macOS use `Cmd` instead of `Ctrl`.

## The .netd file

A NetDraft drawing is a `.netd` file in readable JSON. It holds pages, layers, devices, links, notes, attached files (encoded in the file) and the shapes that are not part of NetDraft. You can keep it under version control (for example Git) and compare versions. Files made with earlier versions of NetDraft open without problems; a file saved by a newer version may not open in an older one.

## Troubleshooting

- **Windows says "Windows protected your PC"**: the installer is not signed. Choose **More info → Run anyway**.
- **macOS says the app can't be opened**: try to open the app once, then go to **System Settings → Privacy & Security** and choose **Open Anyway**.
- **The AI assistant does not connect**: check that **AI → Let AI Assistants Use NetDraft** is on and that the port in the assistant's settings is the same as in the **Connect an AI Assistant** window. If the port is busy, choose another one. From another computer: check that **Local network** is on, that the token is the current one, that its address is allowed and that the firewall lets the port through.
- **A Visio stencil imports only a few shapes**: the list of skipped shapes, with the reason, appears at the end of the import. Usually they are text-only masters, or pictures in pure EMF+ format, which NetDraft does not draw.
- **The map background does not show**: check that **View → Online Maps** is on and that the computer is connected to the internet. If a company proxy or firewall blocks `tile.openstreetmap.org`, ask for it to be allowed or set another server in **Page → Map Background… → Map server (advanced)**.
- **The drawing has become heavy**: check the attached files in the **Files and Relations** panel and replace the large ones with a link.
