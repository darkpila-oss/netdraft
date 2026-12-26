# Architettura di NetDraft

Panoramica tecnica per chi sviluppa (persone e agenti). Le regole di lavoro sono in
[AGENTS.md](../AGENTS.md), le decisioni e il loro perché in [DESIGN_DECISIONS.md](DESIGN_DECISIONS.md).
Aggiorna questo file quando aggiungi un modulo, cambi il formato dei file o un flusso descritto qui.

## In una riga

Applicazione desktop C++20 / Qt 6 (Widgets + Graphics View), compilata con CMake, divisa in
librerie statiche a strati; un modello dati senza GUI (`netd_core`) serializzato in JSON (`.netd`),
una scena grafica sopra (`netd_canvas`) e la finestra principale (`netdraft`). Un secondo
eseguibile (`netdraft-mcp`) espone lo stesso motore MCP su stdio.

## Moduli e dipendenze

```
            netdraft (src/app)            netdraft-mcp (src/mcp/main.cpp)
                 │                                   │
                 ▼                                   │
     netd_canvas (src/canvas, src/stencils,          │
                  src/mcp/McpSupport)  ◄─────────────┘
                 │
                 ▼
     netd_core (src/core)  ── Qt Core + Network, miniz
                 ▲
     libvisio + librevenge (facoltative, 3rdparty/, cmake/LibVisio.cmake)
```

Le frecce vanno solo verso il basso: `core` non conosce la GUI, `canvas`/`stencils` non conoscono
`app`. I test (`tests/`) si collegano a `netd_core` o `netd_canvas`.

| Cartella | Target | Contenuto |
|---|---|---|
| `src/core` | `netd_core` | `Document.*` (modello: pagine, nodi, collegamenti, annotazioni, gruppi, livelli, guide, impostazioni pagina, mappa; `Drawing` = file multi-pagina), `NetworkData.*` (interfacce, allegati, relazioni, ricerca, controllo IP), `Arrange.*` (allinea/distribuisci), `Routing.*` (percorsi ad angolo retto attorno alle forme), `Layout.*` (disposizione automatica a livelli), `LabelLayout.*` (posizione delle etichette senza sovrapposizioni), `Csv.*`, `Geo.*` (Mercatore, coordinate), `DrawShapes.*` (geometria delle forme da disegno e delle linee libere, annotazioni `shape`/`path`), `Exchange.*` + `Vsdx.cpp` (draw.io, Visio, containerlab, GNS3, NetBox, note), `McpEngine.*` (strumenti MCP condivisi) |
| `src/canvas` | `netd_canvas` | `DiagramScene` (scena di una pagina, conversione da/verso `Document`), `DiagramView` (zoom, righelli), item grafici (`NodeItem`, `LinkItem`, `AnnotationItem` per testi/contenitori/callout/forme da disegno/linee, `GuideItem`, `RelationsItem`, `MapLayer`), `Commands.*` (comandi di annulla) |
| `src/stencils` | `netd_canvas` | `StencilLibrary` (librerie incluse e dell'utente, gruppi, metadati, "I miei gruppi"), `StencilPanel` (pannello Forme), `PortEditor` (punti di connessione), `VisioImport.cpp` (`.vsdx`/`.vssx`, codice nostro), `VisioBinary.cpp` (`.vsd`/`.vss` via libvisio), `Metafile.*` (EMF/WMF → QPainter → SVG) |
| `src/mcp` | `netd_canvas` / `netdraft-mcp` | `McpSupport.*` (pezzi comuni: porta predefinita 47800, token…), `main.cpp` (server stdio, `--connect` verso l'app, `--root`, `--token`) |
| `src/app` | `netdraft` | `MainWindow*.cpp` (divisa per area: AI, menu contestuale, import/export, aiuto, mappa), pannelli (`PropertiesPanel`, `FormatPanel`, `LayersPanel`, `NotesPanel`, `AttachmentsPanel`, `FindPanel`), `McpServer` (HTTP nell'app), `Language`, `MapDialog`, `ArrangeIcons` |
| `resources` | | Icone (master `icons/netdraft.svg`), libreria inclusa `stencils/generic` (SVG + `library.json`, CC0), compilate nelle risorse Qt |
| `translations` | | `netdraft_it.ts` (completo), `netdraft_en.ts` (solo plurali) |
| `docs/manual` | | Manuale IT/EN in Markdown, mostrato anche nell'app (`F1`) |
| `3rdparty` | | miniz, libvisio 0.1.8, librevenge 0.0.7, `icu-shim` (sostituisce ICU) |
| `packaging`, `.github/workflows/ci.yml` | | Installer Windows (Inno Setup); CI (oggi solo macOS) con i passi di pacchetto per tutti i sistemi |

## Modello dati e file `.netd`

- `netd::Drawing` = titolo + lista di `Document` (una per pagina) + forme dell'utente incorporate
  (`stencils`: id, nome, dimensione, porte, SVG in chiaro), così il disegno si apre uguale altrove.
- `netd::Document` = una pagina: identità, `PageSetup`, `MapBackground`, livelli, `nodes`, `links`,
  `groups`, `guides`, `annotations`, `DocSettings`. Ogni oggetto ha un id stabile (`Document::newId`).
- Dati estesi di nodi e collegamenti in mappe di proprietà (`props`): interfacce, campi
  personalizzati, allegati (`attachments`), relazioni (`relations`); note multiple con titolo.
- File = JSON leggibile, `Document::kFormatVersion = 2`; si leggono anche i file v1 a pagina
  singola. Campi nuovi: facoltativi, con default, senza rompere i file vecchi.

## Pagine, scena e annulla/ripeti

- `MainWindow` tiene una lista di pagine; ogni pagina ha la sua `DiagramScene` e il suo
  `QUndoStack`, raccolti in un `QUndoGroup` (l'Annulla segue la pagina visibile).
- Ogni modifica passa da un comando in `Commands.*` (o `FunctionCommand` per i casi generici):
  niente modifiche dirette agli item senza un comando, altrimenti l'Annulla si rompe.
- `DiagramScene::toDocument()` / `loadDocument()` convertono scena ↔ modello;
  `applyDocument(target, text)` porta la scena a un nuovo `Document` come **un solo passo di
  Annulla**: lo usano MCP e le operazioni in blocco.

## MCP (assistenti AI)

- `core/McpEngine` implementa JSON-RPC MCP e gli strumenti (aggiungi dispositivi, collega,
  disponi, esporta…) su un `Drawing`; l'ambiente lo fornisce con `McpHost` (callback per forme,
  pagina corrente, rendering, export, selezione, apri/salva, `fileRoot`).
- **Nell'app**: `app/McpServer` (Streamable HTTP su 127.0.0.1:47800/mcp, facoltativo in LAN con
  token sola lettura/completo e allowlist); ogni chiamata che cambia il disegno diventa un passo di
  Annulla (`MainWindow::applyAiChange` → `applyDocument`).
  `save_file` nell'app passa da `McpHost::saveOpenFile` (`MainWindow::saveForAi`): solo il file
  aperto, senza finestre di dialogo, se l'utente lo consente nel menu AI, con copia `.bak`.
- **Da riga di comando**: `netdraft-mcp` su stdio lavora su file `.netd`/`.drawio`, oppure
  `--connect` inoltra all'app aperta. `netdraft --mcp` (AppImage/macOS) forza la piattaforma Qt
  `offscreen`.
- Strumenti che hanno bisogno di misurare il testo passano da `McpHost`: `arrange_labels` con
  `arrangeLabels` (dato da `McpSupport` con una `DiagramScene` fuori schermo), `add_text` e
  `update_text` con `textSize` (`AnnotationItem::textBoxSize`).
- Strumenti tutto-o-niente; export limitati a `fileRoot` (vedi regole in `AGENTS.md`).

## Librerie di forme

- Libreria = cartella con SVG + `library.json` (id, nome, `defaultPorts`, forme con categoria,
  parole chiave, `portNames`, metadati). Inclusa: `resources/stencils/generic` (129 forme in 10
  gruppi; i nomi tradotti stanno in `kBuiltinStrings` di `StencilLibrary.cpp`, da tenere allineati
  a `library.json` e a `netdraft_it.ts`).
- Librerie dell'utente nella cartella dati (`…/NetDraft/libraries`); modifiche alle librerie
  incluse in `stencil-overrides.json`; "I miei gruppi" in `personal-groups.json`.
- Import: immagini SVG/PNG/JPG/EMF/WMF, stencil `.vssx` (nostro), `.vss` (libvisio); ogni master
  diventa un SVG con le sue porte.

## Interfaccia e lingue

- Testi in inglese nel codice con `tr()`; `scripts/update-translations.sh` aggiorna i `.ts`;
  `qt_add_lrelease` li compila nell'app con le traduzioni Qt standard. View → Language con riavvio.
- Il manuale `docs/manual/manual_{it,en}.md` è compilato nelle risorse e aperto con `F1`.

## Mappa sotto la pagina

- `core/Geo` (proiezione), `canvas/MapLayer` (tile, cache su disco, disegno, `fetchAndWait` per la
  stampa), `app/MapDialog` + `MainWindowMap.cpp`. Nel file solo la chiave `map` della pagina
  (`enabled, lat, lon, zoom, x, y, opacity, place`). Rete spenta di default (QSettings
  `map/online`); server configurabili; rispetto delle regole OSM (User-Agent, max 2 download, Nominatim
  solo su richiesta e max 1/s, attribuzione).

## Test

- Qt Test, un eseguibile per area (`test_document`, `test_arrange`, `test_labels`, `test_properties`, `test_routing`, `test_geo`,
  `test_scene`, `test_map`, `test_network`, `test_exchange`, `test_mcp`, `test_mcpserver`,
  `test_stencils`, `test_metafile`, `test_drawing`), registrati con `add_test` in `CMakeLists.txt`.
- Senza schermo: `QT_QPA_PLATFORM=offscreen`. `test_map` usa un server di tile locale
  (`QTcpServer`). Il disegno `.vsd` di prova non è nel repository: lo scarica `scripts/fetch-test-files.sh`.
- Prove della GUI a mano o con Xvfb + xdotool (trascinamenti reali) su Linux.
