# Stato attuale di NetDraft

> Stato effettivo del progetto, condiviso da tutti gli agenti (protocollo in [AGENTS.md](../AGENTS.md)).
> Aggiorna solo le sezioni che riguardano il tuo lavoro, nella stessa PR del codice. Date
> AAAA-MM-GG. Tienilo corto: la storia completa sta in git e in [docs/ROADMAP.md](../docs/ROADMAP.md).
> Le attività aperte e chi le fa sono in [TASKS.md](TASKS.md), i bug in [REVIEW_FINDINGS.md](REVIEW_FINDINGS.md).

## In breve

- **Versione**: 0.5.0 (`CMakeLists.txt`), installer ancora da fare. Ultimi installer in `releases/0.4.3/`: Windows
  Setup + zip portabile (da ARBORSTONE) e AppImage Linux. Dmg Mac universale da GitHub Actions (macOS 13+).
- **Repository**: `darkpila-oss/netdraft`, pubblico dal 2026-12-22 con una cronologia che riparte dalla 0.4.2.
  I numeri di PR e i commit citati prima di allora sono dell'archivio privato. Licenza
  GPL-3.0-or-later.
- **Funzioni**: le 7 fasi del piano sono complete, più informazioni sugli oggetti (file, link,
  relazioni, note Markdown), export (PDF, PNG/SVG, draw.io, Visio, containerlab, GNS3, NetBox),
  MCP nell'app e `netdraft-mcp`, lingue IT/EN con manuale, import Visio `.vsdx`/`.vsd`/`.vss`,
  immagini EMF/WMF, libreria di 129 forme, "I miei gruppi", mappa OSM sotto la pagina, forme da
  disegno con riempimento e contorno.
- **Test**: programmi Qt Test in `tests/` (15 con `test_properties`), tutti verdi su Linux
  (container cloud, 2026-12-23, 15/15); verdi anche su Windows (ARBORSTONE, 2026-12-23, 15/15, offscreen con i font di sistema, `R-026`).
- **PR aperte**: nessuna al 2026-12-23.

## Ambienti di build

| Piattaforma | Stato | Note |
|---|---|---|
| Windows | ✔ ARBORSTONE, `build-netdraft.ps1` | Qt 6.10, vcpkg, Inno Setup 6, VS 2026 Build Tools |
| Linux | ✔ ARBORSTONE in WSL Ubuntu-24.04 (anche container cloud) | AppImage richiede glibc ≥ 2.38 |
| macOS | ✔ GitHub Actions | A ogni push o PR senza `[skip ci]` |
| Build notturna | ✔ `nightly.ps1` su ARBORSTONE, ~03:10 | Windows + Linux + test di `main`; avvisa solo se fallisce; funziona solo con l'app Claude aperta |

## Bloccato / in attesa

| Cosa | In attesa di | Da quando |
|---|---|---|
| Prova della mappa OSM con i server veri | prova su ARBORSTONE/Windows: il cloud non raggiunge tile.openstreetmap.org e Nominatim | 2026-12-19 |
| Export `.vsdx` verificato solo in LibreOffice | qualcuno con Microsoft Visio | 2026-12-18 |

## Fatto di recente

Le ultime 10 al massimo; le più vecchie si tolgono.

| Data | PR / commit | Cosa |
|---|---|---|
| 2026-12-26 | PR #4 | Versione 0.5.0. Etichette e linee leggibili tra icone vicine (`R-030`, `R-031`), `delete` via MCP dice cosa ha eliminato (`R-032`), `save_file` nell'app con opzione nel menu AI e copia `.bak` |
| 2026-12-23 | PR #3 | Release 0.4.3. Etichette dei dispositivi su più righe, anche dal pannello Proprietà con `Shift+Invio` (issue #2, `R-028`) |
| 2026-12-22 | 0.4.2 | Pulizia per la pubblicazione: licenze negli installer (`licenses/`), schermate senza marchi, `.vsd` di prova scaricato a parte, Actions in sola lettura |
| 2026-12-22 | `releases/0.4.1/` | Release 0.4.1: installer Windows, zip portabile e AppImage |
| 2026-12-22 | PR #16 | I collegamenti si agganciano ai punti in basso anche quando il dispositivo ha un nome (`R-027`) |
| 2026-12-22 | PR #15 | Simulazione di rete tolta da roadmap, README e attività (solo documenti) |
| 2026-12-22 | `releases/0.4.0/` | Release 0.4.0: installer Windows, zip portabile e AppImage |
| 2026-12-22 | PR #14 | Testi via MCP: `add_text` con dimensioni e riquadro adattato al testo, nuovo `update_text` per testi, contenitori, forme e linee |
| 2026-12-21 | PR #13 | Disposizione automatica delle etichette dei collegamenti (menu Disponi, MCP `arrange_labels`, anche dopo la disposizione automatica); etichette lunghe non più tagliate |
| 2026-12-20 | `releases/0.3.0/` | Release 0.3.0: installer Windows, zip portabile e AppImage |

## Decisioni recenti

Ultime decisioni di Andrea; il registro completo è [docs/DESIGN_DECISIONS.md](../docs/DESIGN_DECISIONS.md).

- 2026-12-26: gli assistenti possono salvare il file aperto nell'app solo se l'utente lo consente nel menu AI (spento all'inizio), con copia `.bak`.
- 2026-12-22: NetDraft si pubblica con una cronologia nuova; il repository vecchio resta come archivio.
- 2026-12-22: niente simulazione di rete in NetDraft; semmai sarà un progetto separato.
- 2026-12-20: struttura condivisa per più agenti: `AGENTS.md`, `CLAUDE.md`, `.ai/` (stato,
  attività, bug di revisione), architettura e decisioni in `docs/`.
- 2026-12-19: lavorare il più possibile su ARBORSTONE invece che in cloud; anche Linux lì (WSL).
- 2026-12-19: Windows e Linux si compilano sempre in locale; GitHub Actions solo per macOS.
- 2026-12-19: installer nel repo in `releases/<versione>/`, non come GitHub Release.
