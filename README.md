<p align="center"><img src="resources/icons/netdraft-128.png" width="128" alt="NetDraft"></p>

<h1 align="center">NetDraft</h1>

<p align="center"><b>Disegna la rete. Tieni accanto a ogni oggetto quello che serve per gestirla.</b><br>
Editor di diagrammi di rete libero, compilato e multipiattaforma (Windows, macOS, Linux).</p>

<p align="center"><a href="README.en.md">English</a> · <a href="docs/manual/manual_it.md">Manuale</a> · <a href="docs/ROADMAP.md">Roadmap</a></p>

![NetDraft](docs/manual/images/main_it.png)

## Cos'è

NetDraft nasce da un problema semplice: per fare network design o si paga caro (Visio, SmartDraw)
o si usano strumenti generici che non sanno niente di reti. NetDraft è un editor di diagrammi con
la facilità di Dia e la ricchezza di Visio, pensato per chi progetta e documenta reti: studenti,
sistemisti, consulenti, MSP.

Il disegno non è solo un'immagine. Ogni dispositivo e collegamento porta con sé i suoi dati:
hostname, modello, IP di gestione, interfacce, VLAN, campi personalizzati, note (anche in
Markdown), configurazioni, file allegati, link alla documentazione e relazioni con gli altri
dispositivi. Da lì NetDraft ricava inventari, controlli sugli indirizzi IP e file per gli
strumenti che usi già: Visio, draw.io, containerlab, GNS3, NetBox.

E si può pilotare da un assistente AI: con MCP (Model Context Protocol) Claude o un altro
assistente disegna, documenta e riordina la rete mentre guardi, e ogni modifica si annulla.

- **Libero**: GPL-3.0-or-later, nessun abbonamento.
- **Nativo**: C++20 e Qt 6, niente browser né runtime da installare; installer per Windows, macOS
  (Intel e Apple Silicon) e Linux (AppImage).
- **Aperto**: il file `.netd` è JSON leggibile, adatto a Git; le librerie di forme sono SVG.
- **In italiano e in inglese**, con il manuale nelle due lingue.

## Funzioni

### Disegno, stile Visio

- Librerie di forme ad albero (libreria → gruppo → forma), ricerca per nome e metadati; gruppi personali ("I miei gruppi") riempiti trascinando forme da qualsiasi libreria
  (`vendor:aruba`, `group:wan`), trascinamento sul foglio.
- Selezione, spostamento con aggancio alla griglia, guide dinamiche, righelli e guide.
- Ridimensiona, ruota, capovolgi; taglia, copia, incolla, incolla nella stessa posizione, duplica.
- Disponi: allinea, distribuisci, ordine, gruppi annidati, stessa dimensione, spaziatura, blocco.
- Collegamenti ad angolo retto che girano intorno alle forme, diritti o curvi; pieghe, ricollegamento
  degli estremi, colori, spessori, tratteggi, frecce, salti di linea, nomi delle interfacce agli estremi.
- Testo libero, contenitori per VLAN/rack/sedi che portano con sé il contenuto, fumetti, formato
  del testo e dei riquadri, copia/incolla formato, temi.
- Più pagine per file, pagine di sfondo (cornice, cartiglio), rimandi tra pagine, livelli con
  mostra/blocca/stampa, formato del foglio, stampa e PDF.
- Mappa OpenStreetMap facoltativa sotto la pagina (per le WAN), con ricerca per luogo o
  coordinate; spenta di default, nel file solo le coordinate, in stampa e PDF l'immagine.
- Disposizione automatica a livelli: Internet, firewall, router, switch, host.
- Annulla e ripeti per ogni modifica.

### Informazioni sugli oggetti

- Proprietà di rete: hostname, produttore, modello, IP di gestione; tabella delle interfacce
  (nome, IP/maschera, VLAN, descrizione); velocità, VLAN e interfacce dei collegamenti.
- Campi personalizzati (numero di serie, rack, contratto…), inclusi in ricerca ed esportazioni.
- Più note con titolo per oggetto, con anteprima Markdown e fumetti sul foglio.
- File allegati dentro il disegno (backup di configurazione, schede tecniche, foto) e link alla
  documentazione esterna.
- Relazioni tra dispositivi ("dipende da", "protetto da", "alimentato da"…), visibili sul foglio.
- Ricerca in tutto il disegno: etichette, campi, interfacce, IP, note, file, link, relazioni.
- Inventario CSV, controllo degli IP duplicati o non validi, creazione di una pagina da CSV.

### Forme

- 129 forme di rete incluse (CC0), in 10 gruppi: rete, sicurezza, wireless, server, storage e
  data center, dispositivi utente, voce e video, cloud e servizi, IoT e industria, luoghi.
- Importa immagini SVG, PNG, JPG, EMF e WMF come forme, senza scrivere stencil.
- Importa gli stencil Visio `.vssx` e `.vss` (ogni master diventa una forma), compresi quelli dei
  produttori disegnati come immagini EMF/WMF, che diventano forme vettoriali.
- Punti di connessione disegnati a mano sulle porte di switch e patch panel, con il nome della
  porta che diventa l'interfaccia del collegamento.
- Le forme usate viaggiano dentro il file `.netd`: il disegno si apre uguale su un altro computer.

### Importare ed esportare

| Formato | Esporta | Importa |
|---|---|---|
| NetDraft `.netd` (JSON) | ✔ | ✔ |
| PNG, SVG (pagina corrente o tutte) | ✔ | |
| PDF multipagina, stampa | ✔ | |
| draw.io / diagrams.net `.drawio` | ✔ | ✔ |
| Visio `.vsdx` (disegno) | ✔ | ✔ |
| Visio `.vsd` (disegno, Visio 2003–2010) | | ✔ |
| Visio `.vssx`, `.vss` (stencil) | | ✔ |
| containerlab `.clab.yml` | ✔ | |
| GNS3 `.gns3` | ✔ | |
| NetBox (CSV per l'importazione massiva) | ✔ | |
| Note (un Markdown unico o un file per nota) | ✔ | |
| Inventario CSV / dispositivi e collegamenti da CSV | ✔ | ✔ |

### Assistenti AI (MCP)

- **Dentro l'app aperta**: menu **AI → Consenti agli assistenti AI di usare NetDraft**. Le
  modifiche compaiono dal vivo e ognuna si annulla con `Ctrl+Z`. **AI → Collega un assistente AI…**
  mostra la configurazione da copiare per Claude Code, Claude Desktop, VS Code, Cursor, LM Studio.
  Server HTTP su `127.0.0.1` (porta 47800, modificabile).
- **Da un altro computer della rete** (per esempio un LLM locale su un server): nella stessa
  finestra attiva **Rete locale**. Serve un token (`Authorization: Bearer …`), sono ammessi solo
  gli indirizzi privati o quelli scelti, ed è disattivato di default. La connessione non è cifrata:
  su reti non fidate passa da una VPN.
- **Due livelli di accesso**: token di sola lettura (guardare, cercare, controllare) e token
  completo (anche modificare). Anche i programmi locali possono essere messi in sola lettura;
  `netdraft-mcp --read-only` per i file.
- **Senza aprire l'app**: `netdraft-mcp [disegno.netd]` lavora sui file (stdio), con gli stessi
  strumenti più `open_file`, `save_file`, `new_drawing`. `netdraft-mcp --connect` fa da ponte
  verso l'app aperta. Nell'AppImage e su macOS si usa `netdraft --mcp`.

Strumenti: `get_overview`, `list_shapes`, `list_items`, `get_item`, `add_device`, `update_device`,
`connect`, `update_link`, `delete`, `set_note`, `delete_note`, `add_relation`, `remove_relation`,
`attach`, `add_text`, `update_text`, `add_container`, `add_page`, `auto_layout`, `arrange_labels`, `search`, `inventory`,
`check_ips`, `render_page`, `export`, e nell'app `get_selection`, `select` e `save_file` (solo il file aperto, se lo consenti).

## Installare

Gli installer sono nella cartella [`releases`](releases), una sottocartella per versione:

- **Windows**: `NetDraft-<versione>-Windows-Setup.exe` oppure `NetDraft-<versione>-Windows-portable.zip`.
- **macOS** 13 o successivo: `NetDraft-<versione>-macOS.dmg` (universale, Intel e Apple Silicon).
- **Linux**: `NetDraft-<versione>-x86_64.AppImage` (`chmod +x`, poi avvialo).

Gli installer non sono ancora firmati: su Windows scegli **Ulteriori informazioni → Esegui
comunque**, su macOS **Impostazioni → Privacy e sicurezza → Apri comunque**. I dettagli sono nel [manuale](docs/manual/manual_it.md).

## Lingue e manuale

- Interfaccia in **italiano** e **inglese**: parte nella lingua del sistema, oppure si sceglie da
  **Visualizza → Lingua**.
- Il **manuale utente**, in [italiano](docs/manual/manual_it.md) e [inglese](docs/manual/manual_en.md),
  si apre anche dentro l'app con **Aiuto → Manuale utente** (`F1`).
- I testi dell'interfaccia sono in inglese nel codice (`tr("…")`); le traduzioni stanno in
  `translations/netdraft_<lingua>.ts` (XML di Qt Linguist) e vengono compilate nell'app.
  `scripts/update-translations.sh` raccoglie i testi nuovi dopo una modifica al codice.
  Per aggiungere una lingua: copia `netdraft_it.ts` in `netdraft_<codice>.ts`, cambia
  `language="…"`, traduci con Qt Linguist e, se vuoi, aggiungi `docs/manual/manual_<codice>.md`.

## Compilare

Servono CMake ≥ 3.21, un compilatore C++20 e Qt ≥ 6.4 (Widgets, Svg, Xml, Network, PrintSupport,
Linguist Tools).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
scripts/fetch-test-files.sh   # facoltativo: un disegno .vsd di prova che non possiamo ridistribuire
ctest --test-dir build --output-on-failure
./build/netdraft examples/small-office.netd
```

Su Debian/Ubuntu:

```sh
sudo apt install cmake g++ qt6-base-dev qt6-svg-dev qt6-tools-dev qt6-l10n-tools \
                 qt6-translations-l10n libgl1-mesa-dev \
                 libvisio-dev librevenge-dev   # oppure: libboost-dev libxml2-dev zlib1g-dev
```

I disegni `.vsd` e gli stencil `.vss` passano per libvisio: CMake usa quella di sistema se c'è,
altrimenti compila la copia in `3rdparty/` (servono gli header di Boost, libxml2 e zlib). Su Windows
la CI prende Boost, libxml2 e zlib da vcpkg, su macOS Boost da Homebrew. Senza libvisio NetDraft si
compila lo stesso e apre solo i `.vsdx`.

La CI (GitHub Actions) compila e prova su Ubuntu, Windows e macOS con Qt 6.10 e produce gli
installer. Un tag `v*` pubblica una Release con gli installer allegati.

## Struttura

| Cartella | Contenuto |
|---|---|
| `src/core` | Modello del documento, file `.netd`, geometria (allinea, distribuisci, percorsi), dati di rete, CSV, layout automatico, import/export (draw.io, Visio, containerlab, GNS3, NetBox), motore MCP. Solo Qt Core, testato |
| `src/canvas` | Scena, vista, dispositivi, collegamenti, testi, contenitori, comandi di annulla |
| `src/stencils` | Librerie di forme, pannello forme, import di immagini e stencil Visio, editor dei punti di connessione |
| `src/app` | Finestra principale, menu, pannelli (proprietà, formato, livelli, note, file e relazioni, trova), server MCP nell'app, lingua e manuale |
| `src/mcp` | `netdraft-mcp`, il server MCP da riga di comando |
| `resources` | Icona e libreria di forme inclusa (CC0) |
| `translations` | Traduzioni dell'interfaccia (Qt `.ts`) |
| `docs/manual` | Manuale utente in italiano e inglese (Markdown, mostrato anche nell'app) |
| `examples` | Disegni e CSV di esempio |
| `tests` | Test unitari (Qt Test) |
| `licenses` | Licenze dei programmi di terzi contenuti nei pacchetti |
| `packaging` | Script dell'installer Windows (Inno Setup) |
| `AGENTS.md`, `CLAUDE.md`, `.ai/` | Regole per gli agenti di sviluppo (AI), stato del progetto, attività aperte, bug di revisione |
| `docs/ARCHITECTURE.md`, `docs/DESIGN_DECISIONS.md` | Architettura del codice e decisioni di progetto |

## Formato delle librerie di forme

Una libreria è una cartella con un file SVG per forma e un `library.json`:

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

Le porte sono punti di connessione in coordinate relative (0..1), con nomi facoltativi
(`portNames`). Le immagini e gli stencil Visio importati dal pannello Forme vengono convertiti in
questo formato, nella cartella dati dell'utente.

## Stato e roadmap

Versione 0.5.0. Le sette fasi del piano (disporre e annotare, forme, connettori, testo e
contenitori, pagine e livelli, dati di rete, librerie e stencil Visio) sono complete, insieme a
informazioni sugli oggetti, esportazioni, MCP, lingue e manuale. Il dettaglio delle funzioni e
i limiti noti sono nella [roadmap](docs/ROADMAP.md).

Gli stencil dei produttori (Cisco, Juniper, Fortinet…) di norma non sono ridistribuibili:
NetDraft li importa da `.vssx`, ma non li include.

## Licenza

Codice: GPL-3.0-or-later (vedi `LICENSE`). Forme incluse in `resources/stencils/generic`: CC0-1.0.
Terze parti: [miniz](https://github.com/richgel999/miniz) 3.0.2 (MIT, `3rdparty/miniz`) per i
pacchetti ZIP di Visio (`.vssx`, `.vsdx`) e i file draw.io compressi;
[libvisio](https://gitlab.freedesktop.org/libreoffice/libvisio) 0.1.8 e
[librevenge](https://sourceforge.net/projects/libwpd/) 0.0.7 (MPL-2.0, `3rdparty/libvisio`,
`3rdparty/librevenge`) per i disegni `.vsd` e gli stencil `.vss`.
Elenco completo e testi delle licenze: [`licenses/THIRD-PARTY-NOTICES.md`](licenses/THIRD-PARTY-NOTICES.md)
(sono anche dentro gli installer).
