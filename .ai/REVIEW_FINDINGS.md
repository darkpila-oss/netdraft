# Bug trovati nelle revisioni

> Bug e problemi trovati durante revisioni del codice, audit o test, anche da chi stava facendo
> altro. Chiunque può aggiungere una voce; chi la corregge la segna `chiuso` con la PR. Le
> limitazioni note e volute (non bug) stanno in [docs/ROADMAP.md](../docs/ROADMAP.md) e in
> [TASKS.md](TASKS.md).

Gravità: `alta` (perdita di dati, sicurezza, crash) · `media` (funzione sbagliata) · `bassa`
(estetica, casi rari). Stato: `aperto` · `in correzione` (con chi/branch) · `chiuso` (con PR) ·
`non è un bug` (con motivo).

## Aperti

| ID | Trovato | Da | Gravità | Dove | Descrizione e come riprodurlo | Stato |
|---|---|---|---|---|---|---|
| — | | | | | Nessuno al 2026-12-23 | |

## Chiusi di recente

| ID | Trovato | Gravità | Dove | Descrizione | PR |
|---|---|---|---|---|---|
| R-032 | 2026-12-26 | bassa | `McpEngine.cpp` | `delete` via MCP rispondeva "Deleted:" senza altro per linee e forme senza testo, e anche senza nessun id. Ora elenca tipo, nome e id; senza id è un errore | #4 |
| R-031 | 2026-12-26 | media | `Routing.cpp` | Collegamento ad angolo retto tra due icone a pochi pixel: i tratti diritti in uscita dalle porte (16 px) si superavano e la linea girava attorno alle icone | #4 |
| R-030 | 2026-12-26 | media | `DiagramScene.cpp`, `LinkItem.cpp` | Tra due icone vicine i nomi delle interfacce finivano sotto le icone, anche dopo "Disponi etichette": potevano scorrere solo lungo la linea | #4 |
| R-029 | 2026-12-23 | bassa | `PropertiesPanel.cpp` | Se il pannello Proprietà veniva distrutto con il cursore in un campo, il campo confermava quando il pannello era già in parte distrutto (uso di memoria liberata). Il distruttore ora scollega i campi | #3 |
| R-028 | 2026-12-23 | media | `NodeItem.cpp` | Etichetta di un dispositivo con `\n` (da MCP o dal file): il riquadro era alto una riga e il resto veniva tagliato, sulla pagina e negli export; la larghezza era quella di tutto il testo su una riga. Segnalato da R2Cptp (issue #2) | #3 |
| R-027 | 2026-12-22 | media | `DiagramScene.cpp`, `NodeItem.cpp` | Trascinando l'estremo di un collegamento sul punto in basso di un dispositivo con nome, l'aggancio si perdeva: il punto è disegnato sotto il nome, proprio sul bordo dell'area sensibile, e il bordo dell'icona era troppo lontano dal punto. Ora conta la distanza dal punto (12 px, anche fuori dalla forma) e tutto il tratto tra icona e punto vale come punto | #16 |
| R-026 | 2026-12-21 | bassa | `CMakeLists.txt`, `tests/test_map.cpp` | Su Windows l'offscreen di Qt non trovava font (misure del testo sbagliate nei test); con i font `test_map::printoutHasMapAndCredit` contava i pixel chiari su una riga che attraversa il testo. Ora i test offscreen su Windows hanno `QT_QPA_FONTDIR` e il test misura il margine del riquadro | `claude/project-thread-2x35iz` |
| R-025 | 2026-12-21 | bassa | `McpEngine.cpp` | `serverInfo.version` di MCP era fisso a "0.1.0": ora è la versione di `CMakeLists.txt` | `claude/project-thread-2x35iz` |
| R-014 | 2026-12-20 | alta | `MapLayer.cpp`, `Document.cpp` | Tessere contate come `double` prima di passare a `int`; `boundGeometry()` riporta coordinate, misure e stili letti da un file entro limiti sensati (±1e6) | `claude/fix-audit-r014-r018` |
| R-015 | 2026-12-20 | alta | `Metafile.cpp`, `VisioImport.cpp` | Posti liberi WMF con heap e tetto, controlli `r.has()`, limite ai pixel decodificati, immagini nulle; limiti per l'intero pacchetto Visio (byte scompattati, immagini ripetute, copie dei master) e numeri `NaN`/`Inf` scartati | `claude/fix-audit-r014-r018` |
| R-016 | 2026-12-20 | alta | `DiagramScene.cpp`, `Ruler.cpp`, `Routing.cpp` | Griglia e righelli con un numero di passi contato prima; ostacoli del routing calcolati una volta per griglia (percorsi identici su 20.000 casi casuali), coordinate assurde scartate | `claude/fix-audit-r014-r018` |
| R-017 | 2026-12-20 | media | `MainWindow*.cpp`, `LayersPanel.cpp`, `FormatPanel.cpp`, `NotesPanel.cpp` | Nessun indice fuori dai limiti (via MCP le pagine si aggiungono soltanto), ma se l'AI mostrava un'altra pagina con una finestra di dialogo aperta la modifica finiva sulla pagina sbagliata. Le finestre ricordano la loro pagina | `claude/fix-audit-r014-r018` |
| R-018 | 2026-12-20 | media | vari | Verificati uno per uno. Corretti: formule CSV con spazi iniziali, attributi XML doppi in draw.io/Visio, limite totale draw.io, `rdp()` ricorsivo, adatta allo schermo con le guide, zoom oltre i limiti, gruppi e livelli incollati, annulla dell'AI sulle forme, errori di scrittura PDF/SVG/CSV, "Salva con nome" fallito, "Nessun colore" con la finestra di sistema, nomi Unicode da riga di comando, sessioni MCP dei client in sola lettura, `ai/enabled` con porta occupata, nomi file delle librerie, IP abbreviati, coordinate `-45 S`. Non erano problemi: `exportDrawio` con percorso vuoto, `vc_redist` (le DLL sono accanto all'exe), `registerEmbedded` | `claude/fix-audit-r014-r018` |
| R-019 | 2026-12-20 | alta | `Exchange.cpp`, `AttachmentsPanel.cpp` | Allegato `<96 caratteri>.bat.txt`: il controllo vedeva `.txt`, poi il taglio a 100 caratteri scriveva e apriva `.bat` (introdotto da R-011/R-013). Ora `safeFileName` conserva l'estensione e si controlla il nome scritto davvero (`attachmentOpenName`) | `claude/fix-regressioni-sprint` |
| R-020 | 2026-12-20 | media | `DiagramScene.cpp` | Modifica dell'AI durante uno spostamento o ridimensionamento: la modifica dell'utente non si poteva più annullare (introdotto da R-003). Il trascinamento continua se l'AI tocca altro; altrimenti si chiude come passo annullabile | `claude/fix-regressioni-sprint` |
| R-021 | 2026-12-20 | media | `McpSupport.cpp`, `DiagramScene.cpp` | Immagini ed export chiesti via MCP senza mappa OSM (introdotto da R-002): di nuovo aspettano le tessere | `claude/fix-regressioni-sprint` |
| R-022 | 2026-12-20 | bassa | `AttachmentsPanel.cpp`, `LinkItem.cpp` | `.docx`, `.vsdx` e file senza estensione bloccati come "programma"; nei suggerimenti dei collegamenti "R&D" appariva come `R&amp;D` | `claude/fix-regressioni-sprint` |
| R-023 | 2026-12-20 | alta | `McpServer.cpp` | R-002 chiuso solo in parte: il socket veniva distrutto dentro il proprio segnale `readyRead` (crash di `nestedEventLoopDisconnectSafe` su Linux). Ora si distrugge solo a elaborazione finita | `claude/fix-regressioni-sprint` |
| R-024 | 2026-12-20 | bassa | `tests/test_exchange.cpp` | Test rosso con Qt 6.4: `readNextStartElement()` legge oltre la fine del documento | `claude/fix-regressioni-sprint` |
| R-008 | 2026-12-20 | alta | `McpServer.cpp` | Parsing stretto `Origin`/`Host` (no suffissi `]`, no `userinfo@`, solo `http`/`https`), rifiuto header duplicati e `Authorization` malformati | `antigravity/security-sprint-2` |
| R-009 | 2026-12-20 | alta | `McpEngine.*`, `MainWindowAi.cpp` | Risoluzione iterativa symlink pendenti in `confinePath`, `createRoot=false` in `open_file`, `--root` di default nello snippet e blocco `open_file` non confinato in `--read-only` | `antigravity/security-sprint-2` |
| R-010 | 2026-12-20 | alta | `McpServer.*`, `McpSupport.cpp` | Cap letture/buffer HTTP, deadline anti-Slowloris, abort timer su 400/413/503, `Connection: close`, `ManualRedirectPolicy` e timeout su `--connect` | `antigravity/security-sprint-2` |
| R-011 | 2026-12-20 | alta | `AttachmentsPanel.cpp`, `McpEngine.cpp` | Allowlist estensioni passive, blocco NUL/ADS `:`, sanitizzazione `safeFileName`, Mark-of-the-Web `Zone.Identifier` su Windows, controllo caratteri e cap 20 MB in `attach` | `antigravity/security-sprint-2` |
| R-012 | 2026-12-20 | alta | `MainWindow.cpp`, `AttachmentsPanel.cpp`, `MapDialog.cpp`, `LinkItem.cpp` | `Qt::PlainText` nei `QMessageBox` e `MapDialog::m_status`, `.toHtmlEscaped()` nei tooltip di `LinkItem` | `antigravity/security-sprint-2` |
| R-013 | 2026-12-20 | alta | `Exchange.cpp`, `MainWindowExchange.cpp`, `McpEngine.cpp` | Fix troncamento `safeFileName` + confinamento `exportNotesFolder`; validazione colori/align/stencil in `exportDrawio` e `McpEngine` | `antigravity/security-sprint-2` |
| R-002 | 2026-12-20 | alta | `McpServer.cpp`, `DiagramScene.cpp`, `McpSupport.cpp` | UAF/rientranza su `m_buffers`/`sel`/`this` con `QEventLoop` annidato (`fetchAndWait`); `renderPage` ora usa `QPointer`/ID e `waitForTiles=false` da MCP | `main` (`799e6a3`) |
| R-003 | 2026-12-20 | alta | `DiagramScene.cpp`, `Commands.cpp`, `MainWindow.cpp` | UAF sui puntatori di drag/connect/handle con `Ctrl+Z`/MCP; aggiunto `cancelInteraction()` | `antigravity/security-sprint-1` |
| R-004 | 2026-12-20 | alta | `McpEngine.*`, `McpSupport.cpp` | `open_file` scartava il disegno caricato e `save_file` sovrascriveva il file su disco; `host.open`/`host.save` ora operano su `Drawing&` di lavoro | `antigravity/security-sprint-1` |
| R-005 | 2026-12-20 | alta | `3rdparty/libvisio`, `VisioBinary.cpp` | Patch CVE-2026-106535 (`normalizedSegments.empty()`) e filtro header binario OLE2/Visio 1–5 per rifiutare ZIP/OPC mascherati da `.vsd`/`.vss` | `antigravity/security-sprint-1` |
| R-006 | 2026-12-20 | alta | `VisioImport.cpp` | OOB write su `res.drawing.pages[index]` quando una pagina con `BackPage` fallisce `parseXml()` | `antigravity/security-sprint-1` |
| R-007 | 2026-12-20 | alta | `Document.cpp`, `DiagramScene.cpp` | Normalizzazione di `Link::route` sconosciuto al caricamento e controllo limiti indice in `updateLinkDrag` | `antigravity/security-sprint-1` |
| R-000 | 2026-12-19 | alta…bassa | vari (MCP, link, allegati, QSS/HTML, CI) | Audit di sicurezza e bug: 25 punti, tutti corretti; le regole che ne derivano sono in `AGENTS.md` | #7 |
| R-001 | 2026-12-19 | media | AppImage 0.1.0 | `--mcp` non partiva: mancava il plugin Qt `libqoffscreen.so` | `3320b57` (0.2.0) |

## Come scrivere una voce

- **ID** progressivo `R-NNN`; **Dove**: file e funzione (`src/canvas/LinkItem.cpp`, `LinkItem::route`).
- Passi per riprodurre, risultato atteso e ottenuto; commit o versione in cui l'hai visto.
- Se è di sicurezza e il repository è pubblico, non scrivere i dettagli qui: avvisa Andrea.
