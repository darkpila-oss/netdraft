# Revisione Indipendente di Sicurezza e Bug — NetDraft (2026-12-20)

> Revisione eseguita integralmente sulla codebase (versione 0.2.0 + PR #12, `darkpila-oss/netdraft`). Tutti i riferimenti, le righe e gli scenari sono stati verificati direttamente sui sorgenti.  
> Per il tracciamento operativo multi-agente, vedere [`.ai/REVIEW_FINDINGS.md`](../.ai/REVIEW_FINDINGS.md) e [`AGENTS.md`](../AGENTS.md).

## Sintesi Esecutiva

Nel complesso **NetDraft** ha una buona architettura di base (separazione pulita `core`/`canvas`/`stencils`/`app`/`mcp`, salvataggi atomici con `QSaveFile`, diversi accorgimenti di sicurezza già pensati come controllo `Origin`/`Host`, token 256-bit via `QRandomGenerator::system()`, limiti per-entry ZIP, escape YAML/CSV, protezione contro cicli in gruppi e background).

La revisione ha tuttavia individuato **problemi critici e ad alta gravità** sia sul fronte **sicurezza** sia sul fronte **stabilità/corruzione memoria e perdita dati**:

| Area | Critici | Alti | Medi | Bassi |
|---|---:|---:|---:|---:|
| **MCP Server, Engine & CLI** | 1 | 6 | 5 | 4 |
| **Parser Binari, Visio, EMF/WMF & Librerie** | — | 5 | 9 | 5 |
| **Allegati, Rete/Mappe, UI & Export** | — | 5 | 8 | 4 |
| **Canvas, Undo/Redo, Algoritmi Core & Build/Packaging** | 1 | 5 | 10 | 8 |

---

## 1. Problemi Critici (Priorità Immediata)

### [CRIT-1] Use-After-Free e rientranza in `McpServer::onReadyRead` tramite `QEventLoop` annidato
- **File:** [`src/app/McpServer.cpp`](../src/app/McpServer.cpp#L240-L391), [`src/canvas/DiagramScene.cpp`](../src/canvas/DiagramScene.cpp#L2578-L2620), [`src/canvas/MapLayer.cpp`](../src/canvas/MapLayer.cpp#L244-L252)
- **Causa:** `McpServer::onReadyRead(QTcpSocket *s)` mantiene il riferimento `QByteArray &buf = m_buffers[s]` e il puntatore grezzo `s` attraverso la chiamata `handleOne(...)`. Quando un tool MCP (anche in **sola lettura**) invoca `render_page` o `export` (`png`/`svg`/`pdf`) su un disegno con mappa online attiva, `MapTiles::fetchAndWait()` avvia un `QEventLoop::exec(QEventLoop::ExcludeUserInputEvents)` fino a 15 secondi.
- **Impatto / Sfruttabilità:** Durante il loop annidato i socket e i timer continuano a eseguire:
  1. Nuove connessioni fanno rehash di `m_buffers`, invalidando `buf` (**heap UAF** al giro successivo del `while (true)`).
  2. La disconnessione (o idle timeout) del client `s` rimuove `s` da `m_buffers` e chiama `s->deleteLater()`, causando **UAF** su `respond(s, ...)` e `buf`.
  3. Nuovi byte sullo stesso socket rientrano ricorsivamente in `onReadyRead(s)` corrompendo il buffer.
  4. Lo stesso loop annidato in `DiagramScene::renderPage()` espone a **UAF** anche i puntatori grezzi `sel` (`QList<QGraphicsItem *>`), `m_bgScene` e `this` se nel frattempo arriva una richiesta MCP di mutazione o `setDrawing()`.
- **Rimedio:** Non tenere mai riferimenti dentro `m_buffers` o raw `QTcpSocket *` attraverso `handleOne()` (usare `QPointer<QTcpSocket>`, flag di rientranza per socket, rilettura da `m_buffers`); in `DiagramScene::renderPage()` salvare gli ID selezionati invece di `QGraphicsItem *`, proteggere `this`/`m_bgScene` con `QPointer` e sospendere le mutazioni MCP durante il rendering (oppure evitare `fetchAndWait` bloccante nelle chiamate MCP).

### [CRIT-2] Use-After-Free deterministico sui puntatori di drag/connect/handle in `DiagramScene`
- **File:** [`src/canvas/DiagramScene.cpp`](../src/canvas/DiagramScene.cpp#L428-L557), [`src/canvas/DiagramScene.cpp`](../src/canvas/DiagramScene.cpp#L1938-L1971), [`src/canvas/Commands.cpp`](../src/canvas/Commands.cpp#L45-L79)
- **Causa:** `DiagramScene` conserva puntatori non-owning (`m_connectFrom`, `m_handleNode`, `m_annDrag`, `m_linkDrag`, `m_dragAnchor`, `m_carrier`, `m_pressPositions`, `m_carried`) fra `mousePressEvent`, `mouseMoveEvent` e `mouseReleaseEvent`, senza azzerarli in `takeItems()`, `undo()`, `applyDocument()` o cambio pagina.
- **Riproduzione deterministica (100%):**
  1. Aggiungere un nodo `A` (`AddItemsCommand(A)` sullo stack undo).
  2. In modalità Connect (`C`), premere il tasto sinistro su `A` (`m_connectFrom = A`).
  3. Tenendo premuto il mouse, premere `Ctrl+Z` (`AddItemsCommand(A)::undo()` toglie `A` dalla scena; `A` resta di proprietà del comando nello stack redo).
  4. Rilasciare su un nodo `B`: `m_undo->push(new AddItemsCommand(...))` **distrugge prima il ramo redo obsoleto** (`delete A`), poi chiama `link->attach()` → `m_from->attachLink(this)` su **memoria già liberata**.
  Lo stesso UAF scatta con `m_linkDrag`, `m_handleNode`, `m_annDrag` e `m_pressPositions` (anche via mutazione MCP concorrente).
- **Rimedio:** Annullare/ripulire tutto lo stato di trascinamento attivo in `takeItems()`, `setMode()`, `applyDocument()` e prima di `switchToPage()`, usando `QPointer` o ID.

---

## 2. Problemi ad Alta Gravità

### A. Sicurezza MCP & Filesystem

#### [HIGH-1] Bypass della validazione `Origin` e `Host` in `McpServer::localHost()`
- **File:** [`src/app/McpServer.cpp`](../src/app/McpServer.cpp#L39-L50), [`src/app/McpServer.cpp`](../src/app/McpServer.cpp#L307-L315)
- **Causa:**
  1. Se `host` inizia con `[`, tutto ciò che segue `]` viene ignorato: `[::1].evil.example` o `[localhost]attacker` vengono accettati.
  2. `Origin` viene controllato con `QUrl(...).authority()`, che include `userinfo@host:port`. Poiché `localHost()` divide su un singolo `:`, `Origin: http://localhost:x@evil.example` o `Origin: http://[::1]@evil.example` superano il controllo.
  3. Non viene verificato lo schema (`http`/`https`) né vengono rifiutati header `Origin`/`Authorization`/`Content-Type` duplicati.
- **Rimedio:** Usare `QUrl` in strict mode per `Origin`, pretendere schema `http`/`https`, `userInfo().isEmpty()`, e validare `url.host()`. Per `Host`, ammettere solo `localhost`, `127.0.0.1` o `[::1]` seguiti opzionalmente da `:<porta numerica>`. Rifiutare header duplicati con `400`.

#### [HIGH-2] Bug in `open_file` (stdio): scarta il disegno aperto e distrugge il file su disco al `save_file`
- **File:** [`src/core/McpEngine.cpp`](../src/core/McpEngine.cpp#L591-L595), [`src/mcp/McpSupport.cpp`](../src/mcp/McpSupport.cpp#L280-L318)
- **Causa:** `McpEngine::handle()` copia `Drawing work = d;`, chiama `callTool("open_file", ..., work, &c)` e, se non c'è errore, esegue `d = std::move(work);`. Ma `host.open` assegna il disegno caricato alla variabile esterna `drawing` (che è `d`), lasciando `work` sul vecchio disegno vuoto, mentre imposta `path` al file appena aperto.
- **Impatto:** Subito dopo `open_file`, `d = std::move(work)` **sovrascrive `drawing` con il vecchio disegno vuoto** lasciando `path` puntato al file reale. Il successivo `save_file` (senza `path`) **sovrascrive e distrugge il file `.netd` su disco**.
- **Rimedio:** Passare `Drawing &` come parametro di output a `host.open(path, work)` in modo che modifichi `work` invece di `drawing`.

#### [HIGH-3] Escape da `fileRoot` tramite symlink pendente (dangling symlink) in `McpEngine::confinePath()`
- **File:** [`src/core/McpEngine.cpp`](../src/core/McpEngine.cpp#L503-L535), [`src/mcp/McpSupport.cpp`](../src/mcp/McpSupport.cpp#L152-L186)
- **Causa:** `QFileInfo::exists(probe)` segue i symlink e restituisce `false` per un symlink pendente. Il ciclo risale alla directory padre (dentro `fileRoot`) e restituisce `base + "/" + symlinkName` come path sicuro. Successivamente `QSvgGenerator` / `QPdfWriter` (che aprono direttamente il file in scrittura, non via `QSaveFile`) seguono il symlink e creano file fuori da `fileRoot`. Inoltre se `root` termina con `/` (`/` o `C:/`), `base + '/'` diventa `"//"`/`"C://"` rompendo il prefisso; e `QDir().mkpath(root)` crea directory anche in operazioni read-only.
- **Rimedio:** Nel ciclo controllare `QFileInfo(probe).isSymLink()` (rifiutando o risolvendo esplicitamente il target con limite di profondità), gestire il trailing `/` in `base` e non chiamare `mkpath` in lettura.

#### [HIGH-4] Accesso filesystem non confinato di default in `netdraft-mcp` e lettura arbitraria in `--read-only`
- **File:** [`src/mcp/McpSupport.cpp`](../src/mcp/McpSupport.cpp#L271-L318), [`src/app/MainWindowAi.cpp`](../src/app/MainWindowAi.cpp#L345-L351), [`src/core/McpEngine.cpp`](../src/core/McpEngine.cpp#L288-L295)
- **Causa:** Lo snippet di configurazione generato dall'app per `"Without NetDraft open"` non imposta `--root`, lasciando `host.fileRoot` vuoto (`open_file`, `save_file`, `export` operano su tutto il filesystem senza vincoli di estensione). Inoltre `open_file` è permesso anche con `--read-only`, consentendo letture arbitrarie e mutazione di stato globale (`registerEmbedded`, `path`).
- **Rimedio:** Includere `--root` negli snippet / impostare un default confinato, validare le estensioni in `export` e disabilitare `open_file` fuori da `--root` in modalità `--read-only`.

#### [HIGH-5] Bypass del limite header HTTP, buffering non limitato, Slowloris e leak di socket `503`
- **File:** [`src/app/McpServer.cpp`](../src/app/McpServer.cpp#L146-L166), [`src/app/McpServer.cpp`](../src/app/McpServer.cpp#L240-L286)
- **Causa:**
  1. Il limite `buf.size() > 64 * 1024` è verificato **solo** quando `headerEnd < 0`; se arrivano >64 KB di header già terminati da `\r\n\r\n`, il controllo viene saltato.
  2. Dopo un `413` con `headerEnd < 0`, `buf` non viene svuotato né `readyRead` disconnesso, quindi i dati in arrivo continuano a crescere in RAM.
  3. `buf += s->readAll()` non ha cap per lettura; con 32 connessioni × 32 MB si raggiunge ~1 GB di RAM.
  4. Ogni byte ricevuto resetta `idle` (2 minuti) senza deadline totale della richiesta (**Slowloris** permanente saturando i 32 slot); i socket rifiutati con `503` (righe 146–151) non hanno alcun timer di `abort()` e restano in memoria se il peer non chiude la connessione.
- **Rimedio:** Controllare `headerEnd > 64 * 1024` sempre; usare `s->read(maxRemaining)`; disconnettere `readyRead` su 400/413; aggiungere deadline totale per richiesta e timer di `abort()` sui socket `503`.

#### [HIGH-6] Trasporto LAN in chiaro e bridge `--connect` senza protezione da redirect/timeout
- **File:** [`src/app/McpServer.cpp`](../src/app/McpServer.cpp#L133), [`src/mcp/McpSupport.cpp`](../src/mcp/McpSupport.cpp#L216-L226)
- **Causa:** In modalità `--connect`, `QNetworkRequest` lascia attiva la redirect policy di default (`NoLessSafeRedirectPolicy`) insieme all'header raw `Authorization: Bearer ...`, non valida lo schema URL e non imposta `setTransferTimeout()` (blocco infinito del `QEventLoop` se il server non risponde). *(Nota: TLS in LAN è già tracciato come `T-007`.)*
- **Rimedio:** Impostare `QNetworkRequest::ManualRedirectPolicy`, validare schema `http`/`https` e impostare un timeout di trasferimento.

---

### B. Allegati, Rich Text, Mappe & Export

#### [HIGH-7] Bypass della denylist allegati (NUL byte, NTFS ADS `::$DATA`, estensioni mancanti) + nessuna Mark-of-the-Web
- **File:** [`src/app/AttachmentsPanel.cpp`](../src/app/AttachmentsPanel.cpp#L543-L554), [`src/app/AttachmentsPanel.cpp`](../src/app/AttachmentsPanel.cpp#L599-L632), [`src/core/McpEngine.cpp`](../src/core/McpEngine.cpp#L923-L936)
- **Causa:**
  1. **Bypass NUL byte & NTFS ADS:** `runsCode()` usa `QFileInfo(name).suffix()` sull'intera `QString`. Un allegato (da `.netd` o tool MCP `attach`) chiamato `payload.bat\u0000.txt` o `payload.exe::$DATA` (su Windows NTFS) produce un suffisso non presente in `kinds`, supera `runsCode()`, ma a livello OS/Win32 viene scritto ed eseguito come `payload.bat` / `payload.exe`.
  2. **Denylist incompleta:** Mancano `.xlsb`, `.doc`/`.xls`/`.ppt`/`.rtf`, `.vsdm`/`.vstm`/`.vssm`, `.chm`, `.diagcab`, `.msix`/`.appinstaller`, `.sct`, `.jnlp`, `.webloc`/`.inetloc`/`.mobileconfig`, `.deb`/`.rpm`, `.html`/`.htm`/`.svg`.
  3. I file estratti in `%TEMP%` vengono aperti con `QDesktopServices::openUrl()` senza conferma né NTFS `Zone.Identifier` (Mark-of-the-Web), aggirando Protected View / SmartScreen su Windows.
- **Rimedio:** Passare a una **allowlist** stretta di formati passivi (es. `.txt`, `.log`, `.cfg`, `.conf`, `.pdf`, `.png`, `.jpg`, `.webp`), sanitizzare il nome con `safeFileName()` (bloccando NUL, `:`, separatori), richiedere conferma / `Save As` per tutto il resto e scrivere `Zone.Identifier` su Windows.

#### [HIGH-8] Rich Text (HTML) Injection in `QMessageBox` e tooltip (rischio leak NTLMv2 via SMB su Windows)
- **File:** [`src/app/MainWindow.cpp`](../src/app/MainWindow.cpp#L881-L884), [`src/app/AttachmentsPanel.cpp`](../src/app/AttachmentsPanel.cpp#L625-L631), [`src/app/MainWindow.cpp`](../src/app/MainWindow.cpp#L1249-L1254), [`src/canvas/LinkItem.cpp`](../src/canvas/LinkItem.cpp#L46)
- **Causa:** Gli helper statici `QMessageBox::question`/`warning`/`information` usano `Qt::AutoText`. Inserendo stringhe provenienti dal file (`info.pageName`, `path` contenente `a.name`, `warnings` CSV) sulla **prima riga**, `Qt::mightBeRichText()` attiva il rendering HTML. Anche `LinkItem::setNotes()` imposta `setToolTip(...)` senza `.toHtmlEscaped()` (a differenza di `NodeItem.cpp:77`).
- **Impatto:** Un nome pagina o nome allegato come `<img src="\\attacker\share\x.png">` (su Windows i caratteri `<`/`>` forzano automaticamente il fallimento di `f.open` in `AttachmentsPanel.cpp:625`) induce Qt a tentare l'accesso al path UNC, esponendo hash NTLMv2 su Windows.
- **Rimedio:** Creare `QMessageBox` espliciti con `setTextFormat(Qt::PlainText)` e usare `.toHtmlEscaped()` in `LinkItem.cpp:46`.

#### [HIGH-9] Path Traversal verso la directory padre su Windows in `safeFileName()` (`exportNotesFolder`)
- **File:** [`src/core/Exchange.cpp`](../src/core/Exchange.cpp#L69-L82), [`src/core/Exchange.cpp`](../src/core/Exchange.cpp#L126-L128), [`src/app/MainWindowExchange.cpp`](../src/app/MainWindowExchange.cpp#L207-L212)
- **Causa:** `s = s.left(100)` viene eseguito **dopo** `s.trimmed()` e `while (s.endsWith('.')) s.chop(1)`. Un `pageName` composto da `".."` + 98 spazi + `"x"` (lunghezza 101) supera il trim, viene troncato a `"..   ..."` (100 char) e passato a `dir + '/' + it.key()`. Su Windows la normalizzazione Win32 rimuove gli spazi finali trasformando il segmento in `..`, scrivendo file **fuori dalla cartella scelta dall'utente**.
- **Rimedio:** Applicare `s = s.left(100)` **prima** di rimuovere spazi/punti finali in ciclo, rifiutare esplicitamente `.` e `..`, e verificare che il path risultante resti sotto `dir`.

#### [HIGH-10] Iniezione di direttive `style` in `exportDrawio()` (override di `html=0` → XSS / URL esterni)
- **File:** [`src/core/Exchange.cpp`](../src/core/Exchange.cpp#L204-L211), [`src/core/Exchange.cpp`](../src/core/Exchange.cpp#L395-L407), [`src/core/Exchange.cpp`](../src/core/Exchange.cpp#L444)
- **Causa:** Valori non validati dal `.netd` (`textColor`, `align`, `fill`, `line`, `l.style.color`, `n.stencilId`) vengono concatenati dopo `html=0;` nell'attributo `style` delimitato da `;`. Un valore come `#000000;html=1;image=https://...` sovrascrive `html=0` quando il `.drawio` esportato viene aperto in diagrams.net/draw.io.
- **Rimedio:** Validare rigidamente i colori (`^#[0-9a-fA-F]{3,8}$`), `align` (`left|center|right`) e rimuovere `;`/`=` da `stencilId`.

#### [HIGH-11] Integer Overflow a 32 bit in `MapTiles::visibleTiles()` → bypass del limite `kMaxTilesPerPaint` (OOM/Freeze)
- **File:** [`src/canvas/MapLayer.cpp`](../src/canvas/MapLayer.cpp#L160-L177), [`src/core/Document.cpp`](../src/core/Document.cpp#L286)
- **Causa:** `qint64(x1 - x0 + 1)` calcola `x1 - x0 + 1` in **`int` a 32 bit** prima del cast a `qint64` (e il cast `int(std::floor(...))` è UB su coordinate estreme caricate non validate da `map.anchor`). Se `x1 - x0 + 1` supera `INT_MAX`, fa overflow a un numero negativo, bypassa il cap di 400 tile ed esegue miliardi di `keys.append(...)` fino a OOM.
- **Rimedio:** Validare `std::isfinite` e limiti su coordinate/anchor, calcolare `x0`/`x1`/`y0`/`y1` in `qint64` e fare la sottrazione in `qint64`.

---

### C. Parser Binari, Visio, EMF/WMF & Dipendenze Native

#### [HIGH-12] `libvisio 0.1.8` inclusa vulnerabile a CVE-2026-106535 (OOB write) e forzata in CI
- **File:** [`3rdparty/libvisio/src/VSDXMLHelper.cpp`](../3rdparty/libvisio/src/VSDXMLHelper.cpp#L66-L72), [`.github/workflows/ci.yml`](../.github/workflows/ci.yml#L80), [`src/stencils/VisioBinary.cpp`](../src/stencils/VisioBinary.cpp#L400-L440)
- **Causa:** `VSDXRelationship::rebaseTarget()` esegue `normalizedSegments.pop_back()` senza verificare `!normalizedSegments.empty()` quando un target contiene `..` iniziali (**CVE-2026-106535**, corretta in libvisio 0.1.11). Un file OPC/ZIP malevolo rinominato `.vsd` o `.vss` entra direttamente in `libvisio::VisioDocument::parse()` → `VSDXParser` causando corruzione di memoria heap. Inoltre la CI forza `-DNETD_SYSTEM_LIBVISIO=OFF`.
- **Rimedio:** Aggiornare `3rdparty/libvisio` a `0.1.11+` (o almeno applicare la patch su `rebaseTarget` e sulla ricorsione in `VSDXParser`) e verificare l'header OLE2 in `VisioBinary.cpp` rifiutando stream ZIP/OPC.

#### [HIGH-13] Scrittura Out-of-Bounds su `QList` in `importVisioDrawing()` quando una pagina fallisce il parsing
- **File:** [`src/stencils/VisioImport.cpp`](../src/stencils/VisioImport.cpp#L1052-L1079), [`src/stencils/VisioImport.cpp`](../src/stencils/VisioImport.cpp#L1317-L1320)
- **Causa:** `backPages` salva `res.drawing.pages.size()` prima di verificare `pageDoc.isNull()`. Se il caricamento di quella pagina fallisce (`continue`), la pagina non viene aggiunta, e a riga 1320 `res.drawing.pages[index].backgroundPage = ...` scrive **fuori dai limiti del vettore** (o corrompe la pagina sbagliata).
- **Rimedio:** Registrare `backPages` solo dopo `res.drawing.pages << doc` (o mappare tramite `doc.pageId`) e verificare `index < res.drawing.pages.size()`.

#### [HIGH-14] DoS O(N²) in WMF `addObject()` e amplificazione SVG/RAM in EMF `GRADIENTFILL` / `EXTTEXTOUTW`
- **File:** [`src/stencils/Metafile.cpp`](../src/stencils/Metafile.cpp#L424-L433), [`src/stencils/Metafile.cpp`](../src/stencils/Metafile.cpp#L1256-L1275), [`src/stencils/Metafile.cpp`](../src/stencils/Metafile.cpp#L1335-L1371)
- **Causa:**
  1. `addObject()` per WMF non ha cap sulla dimensione di `m_objects` (EMF ha `65535`) e fa una scansione lineare dall'indice 0 ad ogni oggetto: ~12 KB compressi in un `.vssx` con 2M di record da 6 byte provocano ~2×10¹² iterazioni (freeze permanente).
  2. In `EMR_GRADIENTFILL` (case 118) ed `EMR_EXTTEXTOUTW` (case 84) manca `r.has(...)` per verificare che i record contengano davvero `nVer`/`nTri`/`n` elementi: record troncati da 36 byte producono 100.000 gradienti/elementi SVG (~3,6 KB di EMF → ~3 GB di SVG → OOM).
- **Rimedio:** Limitare `m_objects` a 65.535 con free-list O(1); aggiungere `r.has(...)` prima dei loop in case 84 e case 118.

#### [HIGH-15] ZIP Bomb multi-riferimento e clonazione DOM in `VisioImport.cpp`
- **File:** [`src/stencils/VisioImport.cpp`](../src/stencils/VisioImport.cpp#L44-L74), [`src/stencils/VisioImport.cpp`](../src/stencils/VisioImport.cpp#L492-L501), [`src/stencils/VisioImport.cpp`](../src/stencils/VisioImport.cpp#L859-L909)
- **Causa:** `kMaxEntrySize` (128 MiB) è applicato per singola chiamata `zip.read()`, senza tetto cumulativo e senza cache/deduplicazione dei media. Una singola entry compressa (128 KB → 128 MiB) referenziata 100 volte da `<ForeignData>` o `<Page>` alloca 12,8 GiB; lo stesso avviene clonando master XML grandi via `importNode(base, true)`.
- **Rimedio:** Tracciare il budget cumulativo di byte decompressi in `ZipReader`, deduplicare i media per path e limitare il numero totale di nodi DOM clonati.

#### [HIGH-16] Dereferenziazione NULL su allocazione `QImage` fallita in `Metafile.cpp`
- **File:** [`src/stencils/Metafile.cpp`](../src/stencils/Metafile.cpp#L137-L140), [`src/stencils/Metafile.cpp`](../src/stencils/Metafile.cpp#L861-L866)
- **Causa:** `dibImage()` non controlla `img.isNull()` prima di `std::memcpy(img.scanLine(...), ...)`, e `Player::bitmap()` non controlla `mask.isNull()` dopo `.scaled(pic.size())` prima di `mask.pixel(x, y)`.
- **Rimedio:** Controllare `isNull()` dopo costruzione/scaling di `QImage`.

---

### D. Canvas, Algoritmi Core & Stabilità UI

#### [HIGH-17] Crash / OOB write in `DiagramScene::updateLinkDrag` su `Link::route` sconosciuto
- **File:** [`src/canvas/DiagramScene.cpp`](../src/canvas/DiagramScene.cpp#L1906-L1916), [`src/core/Document.cpp`](../src/core/Document.cpp#L330)
- **Causa:** `Document::pageFromJson` non valida `l.route`. Un valore sconosciuto usa il ramo ortogonale in `LinkItem::updatePath()` (4–6 segmenti con `waypoints` vuoto), ma il ramo `else` (straight) in `updateLinkDrag()`, chiamando `d.waypoints.insert(m_linkHandleIndex, sp)` con indice > 0 su lista vuota.
- **Rimedio:** Normalizzare `l.route` al caricamento e verificare i limiti dell'indice in `updateLinkDrag`.

#### [HIGH-18] Loop infinito / OOM in `DiagramScene::drawBackground` e `Ruler::paintEvent` su coordinate estreme
- **File:** [`src/canvas/DiagramScene.cpp`](../src/canvas/DiagramScene.cpp#L238-L249), [`src/canvas/Ruler.cpp`](../src/canvas/Ruler.cpp#L58), [`src/core/Document.cpp`](../src/core/Document.cpp#L305-L306)
- **Causa:** Un nodo a `(1e18, 1e18)` da `.netd` ha ULP IEEE-754 = `128.0 > step (20.0)`: `x += step` non avanza mai, causando loop infinito con allocazione in `dots` fino a OOM e freeze permanente in `Ruler::paintEvent`.
- **Rimedio:** Validare `std::isfinite` e intervalli sensati al caricamento JSON e proteggere i loop contro `x + step == x` e conteggio massimo di punti/tacche.

#### [HIGH-19] Complessità O(M × N³) e propagazione `Inf`/`NaN` in `routeOrthogonal()`
- **File:** [`src/core/Routing.cpp`](../src/core/Routing.cpp#L111-L201)
- **Causa:** Ogni passo di Dijkstra scansiona linearmente tutti gli ostacoli `g.blocks` sia in `inside()` sia in `blockedH()`/`blockedV()` (fino a ~96M di controlli per singolo collegamento al cap di 40.000 celle), e `updatePath()` viene invocato più volte per link all'apertura. Inoltre ostacoli con coordinate `1e308` producono `+Inf` / `NaN` in `g.xs`/`g.ys` rompendo `std::unique`/`lower_bound`.
- **Rimedio:** Precalcolare una griglia booleana di occupazione/archi bloccati prima di Dijkstra e validare `std::isfinite` sugli ostacoli.

#### [HIGH-20] Accesso out-of-bounds `m_pages[index]` dopo dialoghi modali se MCP modifica le pagine
- **File:** [`src/app/MainWindow.cpp`](../src/app/MainWindow.cpp#L855-L906), [`src/app/MainWindow.cpp`](../src/app/MainWindow.cpp#L920-L1030), [`src/app/MainWindow.cpp`](../src/app/MainWindow.cpp#L1498-L1523)
- **Causa:** Gli indici numerici di pagina (`index`, `m_current`, `foreground`) catturati prima di `QInputDialog`/`QMessageBox`/`QPrintDialog::exec()` vengono usati senza riverifica dopo la chiusura del dialogo; se durante il loop modale il server MCP modifica/elimina pagine, `m_pages[index]` va out-of-bounds.
- **Rimedio:** Identificare le pagine tramite `pageId` e verificarne l'esistenza dopo ogni `.exec()`, oppure sospendere le mutazioni MCP durante i dialoghi modali.

---

## 3. Problemi di Media Gravità (Sintesi Verificata)

### Sicurezza & Integrità Dati
1. **Leak di token MCP** ([`src/app/MainWindowAi.cpp`](../src/app/MainWindowAi.cpp#L60-L67), [`src/app/MainWindowAi.cpp`](../src/app/MainWindowAi.cpp#L219-L326), [`src/mcp/McpSupport.cpp`](../src/mcp/McpSupport.cpp#L242-L243)): snippet CLI con `--header "Authorization: Bearer <token>"` e suggerimento `--token` (finiscono in shell history e `ps`/`/proc`), race condition TOCTOU in `protectSettings()` (`sync()` prima di `setPermissions(0600)`), token mostrati in chiaro nella UI.
2. **Auth locale permissiva e allowlist di default ampia** ([`src/app/McpServer.cpp`](../src/app/McpServer.cpp#L68-L84), [`src/app/McpServer.cpp`](../src/app/McpServer.cpp#L290-L298)): `ai/localReadOnly` è `false` di default; header `Authorization` malformati da localhost ricadono nell'accesso locale senza `401`; l'allowlist di default include `100.64.0.0/10` (CGNAT condiviso tra clienti ISP).
3. **Violazioni RFC del parser HTTP (request smuggling dietro reverse proxy)** ([`src/app/McpServer.cpp`](../src/app/McpServer.cpp#L253-L276)): split su `\n` invece di `\r\n`, righe senza `:` ignorate, trim sui nomi header, `toLongLong()` accetta `+10`.
4. **DoS sulle sessioni MCP da client read-only** ([`src/app/McpServer.cpp`](../src/app/McpServer.cpp#L172-L182), [`src/app/McpServer.cpp`](../src/app/McpServer.cpp#L370-L385)): un client read-only può inviare 64 `initialize` (anche notifiche senza `id`) per espellere tutte le sessioni full-access; `stop()` non svuota `m_sessions`.
5. **Esaurimento risorse in MCP `export` / `inventory` / batch / stdio** ([`src/mcp/McpSupport.cpp`](../src/mcp/McpSupport.cpp#L152-L186), [`src/core/McpEngine.cpp`](../src/core/McpEngine.cpp#L1083-L1088)): `svg`/`pdf` non hanno cap di dimensioni (a differenza di `renderPagePng`), `inventory` ricrea la lista `shapes()` per ogni nodo (O(N×S)), stdio non limita lunghezza riga né batch.
6. **Schemi URI pericolosi nei link allegati/Markdown** ([`src/app/AttachmentsPanel.cpp`](../src/app/AttachmentsPanel.cpp#L577-L597), [`src/app/NotesPanel.cpp`](../src/app/NotesPanel.cpp#L41-L47)): `file://`, `smb://`, `ms-msdt:`, ecc. possono essere aperti via `QDesktopServices::openUrl`; in `NotePreview`, link Markdown senza schema vengono convertiti da `QUrl::fromUserInput()`.
7. **Rich Text injection in `MapDialog::m_status`**, **buffering HTTP senza cap / decompression bomb PNG** in `MapTiles`/`MapDialog`, **HTTP in chiaro e redirect SSRF**, e **memory leak di `QNetworkReply*`** in `MapDialog::~MapDialog()` ([`src/canvas/MapLayer.cpp`](../src/canvas/MapLayer.cpp#L301-L322), [`src/app/MapDialog.cpp`](../src/app/MapDialog.cpp#L61-L287)).
8. **CSV formula injection via `\n`/spazi iniziali** ([`src/core/Csv.cpp`](../src/core/Csv.cpp#L106-L112)): `\n=...` e ` =...` non vengono prefissati con `'`.
9. **Deflate bomb multi-diagramma in `importDrawio()`** ([`src/core/Exchange.cpp`](../src/core/Exchange.cpp#L548-L569)) e **letture/decodifiche Base64 illimitate e ripetute** ([`src/core/Document.cpp`](../src/core/Document.cpp#L490), [`src/core/NetworkData.cpp`](../src/core/NetworkData.cpp#L95-L97), [`src/app/FindPanel.cpp`](../src/app/FindPanel.cpp#L71-L72)).
10. **Build, CI e Packaging** ([`CMakeLists.txt`](../CMakeLists.txt), [`.github/workflows/ci.yml`](../.github/workflows/ci.yml#L1-L125), [`packaging/netdraft.iss`](../packaging/netdraft.iss#L48-L62), [`3rdparty/miniz/miniz.c`](../3rdparty/miniz/miniz.c#L2707-L2742)):
    - Mancano flag di hardening compilatore/linker (`-fstack-protector-strong`, `_FORTIFY_SOURCE`, PIE, RELRO, `/guard:cf`, `/NXCOMPAT`, `/SDL`) e build di test ASan/UBSan (eseguibile anche localmente in WSL su ARBORSTONE).
    - `.github/workflows/ci.yml` manca di `permissions: contents: read` top-level e (qualora si riabilitasse Windows) installa Inno Setup via `choco` non pinnato. *(La scelta di compilare Windows e Linux localmente su ARBORSTONE anziché su Actions è intenzionale, vedi `AGENTS.md`.)*
    - Su Windows `windeployqt --compiler-runtime` copia `vc_redist.x64.exe` ma `packaging/netdraft.iss` non lo esegue in `[Run]` (l'app può non avviarsi su Windows puliti senza VC++ Redistributable).
    - `miniz 3.0.2` manca dei fix `code_len == 0` in `tinfl_decompress` (3.1.x).

### Bug Funzionali & Corruzione di Stato
11. **Crash in `exportDrawio()` su annotazione `path` con `points` vuoto** ([`src/core/Exchange.cpp`](../src/core/Exchange.cpp#L318-L350)): chiama `pts.first()` senza controllare `pts.size() >= 2`.
12. **Attributi XML duplicati / `xmlns` corrotto in `exportDrawio()` e `exportVsdx()`** ([`src/core/Exchange.cpp`](../src/core/Exchange.cpp#L411-L463), [`src/core/Vsdx.cpp`](../src/core/Vsdx.cpp#L255-L257), [`src/core/Vsdx.cpp`](../src/core/Vsdx.cpp#L626-L632)): due proprietà che sanitizzano allo stesso nome producono XML malformato; manca `break;` sul loop `BackPage`.
13. **`NaN`/`Inf` da XML Visio → UB in `std::stable_sort` (`PortEditor`)** ([`src/stencils/VisioImport.cpp`](../src/stencils/VisioImport.cpp#L123-L124), [`src/stencils/PortEditor.cpp`](../src/stencils/PortEditor.cpp#L356)).
14. **Squatting librerie embedded (`my-shapes`) e perdita silenziosa di stencil personalizzati** ([`src/stencils/StencilLibrary.cpp`](../src/stencils/StencilLibrary.cpp#L271-L274), [`src/stencils/StencilLibrary.cpp`](../src/stencils/StencilLibrary.cpp#L489-L661)): un `.netd` con stencil embedded `"my-shapes/x"` blocca l'import utente per tutta la sessione; `writeLibraryJson()` sovrascrive `"file"` con `id + ".svg"` perdendo eventuali nomi file personalizzati; mancano controlli sui nomi device Windows (`CON`, `NUL`, `AUX`) in `safeIdPart()`/`slug()`.
15. **Stack overflow in `DrawShapes.cpp::rdp()`** ([`src/core/DrawShapes.cpp`](../src/core/DrawShapes.cpp#L254-L276)): ricorsione lineare O(N) su tratti a mano libera lunghi (~10k punti su stack Windows da 1 MB).
16. **Divisione per zero → `NaN` in `updateHandleDrag`** ([`src/canvas/DiagramScene.cpp`](../src/canvas/DiagramScene.cpp#L1515-L1536)) su nodi con `w == 0` o `h == 0`, e bug di `fmod` su rotazioni negative.
17. **`zoomToFit()` include i `GuideItem` (±100.000 px) bloccando Zoom In / Zoom Out** ([`src/canvas/DiagramView.cpp`](../src/canvas/DiagramView.cpp#L100-L125), [`src/canvas/GuideItem.cpp`](../src/canvas/GuideItem.cpp#L18-L22)): con una guida presente, `Ctrl+0` porta lo zoom a ~0,4% e `zoomBy()` blocca ogni successivo zoom.
18. **`FormatPanel::colorButton()` muta `QColorDialog::layout()` senza `DontUseNativeDialog`** ([`src/app/FormatPanel.cpp`](../src/app/FormatPanel.cpp#L276-L284)): potenziale crash NULL o bottone "No colour" invisibile su macOS.
19. **Corruzione undo/redo e divergenze di stato su canvas**:
    - `pasteFragment()` muta `m_groups` fuori dal comando undo e non rimappa callout verso link o layer mancanti ([`src/canvas/DiagramScene.cpp`](../src/canvas/DiagramScene.cpp#L1717-L1763)).
    - `AnnotationItem::setData()` non applica `setZValue(a.z)` e `applyDocument()` ignora diversi campi modificati via MCP ([`src/canvas/AnnotationItem.cpp`](../src/canvas/AnnotationItem.cpp#L166-L174), [`src/canvas/DiagramScene.cpp`](../src/canvas/DiagramScene.cpp#L983-L1046)).
    - Blocco/visibilità layer aggirati da `setMode()`, `setState()`, `setData()`, trascinamento contenitori e creazione nuovi oggetti ([`src/canvas/DiagramScene.cpp`](../src/canvas/DiagramScene.cpp#L200-L203)).
    - Tasto destro durante disegno polilinea/forma è codice morto perché `DiagramView::mousePressEvent` assorbe `Qt::RightButton` ([`src/canvas/DiagramView.cpp`](../src/canvas/DiagramView.cpp#L148-L151)).
    - Cambio pagina durante trascinamento slider mappa (`MainWindowMap.cpp:106-115`) o dialoghi modali (`LayersPanel.cpp`, `FormatPanel.cpp`) corrompe la pagina sbagliata.
20. **Validazione IP in `checkIpAddresses()`** ([`src/core/NetworkData.cpp`](../src/core/NetworkData.cpp#L336-L358)): ignora IP duplicati tra due interfacce dello *stesso* dispositivo e accetta forme non standard (`"192.168.1"`, `"010.0.0.1"`, `"+24"`).
21. **Salvataggi/export con errori silenziosi e `m_path` corrotto** ([`src/app/MainWindow.cpp`](../src/app/MainWindow.cpp#L1397-L1398), [`src/app/MainWindow.cpp`](../src/app/MainWindow.cpp#L1489-L1495), [`src/app/MainWindow.cpp`](../src/app/MainWindow.cpp#L1283-L1290)): `saveAs()` sovrascrive `m_path` prima di verificare il successo; `exportPdf`/`exportImage`/`exportInventory` non controllano tutti gli errori di scrittura.
22. **Filename Unicode su Windows in `main.cpp`** ([`src/app/main.cpp`](../src/app/main.cpp#L47-L48)): `QString::fromLocal8Bit(argv[1])` senza manifest UTF-8 corrompe i percorsi non-ANSI (usare `QCoreApplication::arguments()`).
23. **Deserializzazione JSON `Document`** ([`src/core/Document.cpp`](../src/core/Document.cpp#L260-L443)): controllo versione aggirabile da float/stringhe/overflow `toInt()`, `waypoints` senza limite, `fontSize`/dimensioni non clamped.

---

## 4. Problemi Minori (Bassa Gravità)

- **MCP / Protocollo:** UB su `int(double)` per `rotation` ([`src/core/McpEngine.cpp`](../src/core/McpEngine.cpp#L995)); `baseMcpHost().exportTo` passa sempre `page = 0` ignorando `currentPage()` ([`src/mcp/McpSupport.cpp`](../src/mcp/McpSupport.cpp#L80)); batch vuoto `[]` o oggetti senza `method` non restituiscono `-32600`; `setAiServer(true)` persiste `ai/enabled` anche se il bind fallisce ([`src/app/MainWindowAi.cpp`](../src/app/MainWindowAi.cpp#L154-L172)); `sameSecret()` senza `volatile` ([`src/app/McpServer.cpp`](../src/app/McpServer.cpp#L53-L61)).
- **Parser & Core:** `3rdparty/icu-shim/unicode/ucnv.h` tronca `ptrdiff_t` a `long` 32-bit su Windows x64 e non valida i low surrogate; `VisioBinary.cpp` può mandare `m_skip` a `-1`; `Document.cpp:85` cancella qualsiasi proprietà custom chiamata `"notes"` anche in file v2; `Layout.cpp:70` ha soglia `best = 99`; `Geo.cpp` doppia negazione su `"-45 S"`; `Csv.cpp:45` gestisce male `"` non quotati a metà campo; `Exchange.cpp:953` emette chiavi YAML non quotate (`true`/`null`/`123`); `NetworkData.cpp:81` può spezzare caratteri UTF-8 multi-byte al byte 4090.
- **UI & Packaging:** default path non sanitizzati in `QFileDialog::getSaveFileName` ([`src/app/AttachmentsPanel.cpp`](../src/app/AttachmentsPanel.cpp#L648), [`src/app/NotesPanel.cpp`](../src/app/NotesPanel.cpp#L412)); `NotesPanel::commit()` controlla `item->scene()` su puntatore grezzo; `m_spaceHeld` bloccato su focus-out in `DiagramView`; `Ctrl+A` seleziona i `GuideItem`; `FormatPanel` su multiselezione sovrascrive attributi non toccati; `Document::newId()` a 32 bit (rischio collisione birthday ~65k ID); `packaging/netdraft.iss:56` lascia chiave registry vuota.

---

## 5. Difese Già Presenti e Verificate (Positive)

- **Salvataggi atomici (`QSaveFile`):** usati correttamente in `Document::save`, `Drawing::save` e `StencilLibrary`.
- **Protezione XXE / Billion Laughs:** Qt 6 (`QDomDocument`, `QXmlStreamReader`) disabilita entità esterne e limita l'espansione entità di default.
- **Protezione da cicli:** `m_drawingAsBackground` blocca la ricorsione infinita tra pagine di sfondo; `QSet` previene cicli in `DiagramScene` e `importDrawio()`.
- **Entropia token MCP:** `QRandomGenerator::system()` con 256 bit (Base64URL) è crittograficamente solido.
- **Pinning GitHub Actions:** tutte le `uses:` in `ci.yml` sono pinnate a SHA-40 completi e `linuxdeploy` è verificato con SHA-256.
- **Escape YAML containerlab:** `yamlQuote()` e `yamlComment()` gestiscono correttamente virgolette, caratteri di controllo e newline Unicode.

---

## 6. Piano di Intervento Consigliato (4 Sprint)

1. **Sprint 1 — Memory Safety & Perdita Dati:** `CRIT-1` (`McpServer`/`renderPage` event loop UAF), `CRIT-2` (drag/connect UAF in `DiagramScene`), `HIGH-2` (`open_file` overwrite bug), `HIGH-12` (patch/upgrade `libvisio`), `HIGH-13` (`VisioImport` OOB `backPages`), `HIGH-17` (`updateLinkDrag` OOB).
2. **Sprint 2 — Hardening Sicurezza MCP & Allegati:** `HIGH-1` (`Origin`/`Host` strict parsing), `HIGH-3`/`HIGH-4` (`confinePath` symlink + `--root`), `HIGH-5`/`HIGH-6` (HTTP limits, Slowloris, `--connect`), `HIGH-7` (allowlist allegati + NUL/ADS + MOTW), `HIGH-8` (`Qt::PlainText` nei `QMessageBox` e tooltip), `HIGH-9`/`HIGH-10` (`safeFileName` + `exportDrawio` style).
3. **Sprint 3 — DoS, Parser & Coordinate Validation:** `HIGH-11` (`MapTiles` int overflow), `HIGH-14`/`HIGH-15`/`HIGH-16` (`Metafile` + `VisioImport` caps & `isNull`), `HIGH-18`/`HIGH-19` (validazione coordinate al load JSON, `drawBackground`/`Ruler`, griglia precalcolata in `Routing.cpp`), `HIGH-20` (page ID nei dialoghi modali).
4. **Sprint 4 — Bug Funzionali, Hardening Build & Packaging:** flag hardening CMake + test locali ASan/UBSan, fix `vc_redist` in `netdraft.iss`, aggiornamento `miniz`, bug medi su `StencilLibrary`, `FormatPanel`, `DiagramView::zoomToFit`, `NetworkData::checkIpAddresses` e `main.cpp` Unicode.
