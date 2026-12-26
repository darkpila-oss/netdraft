# Decisioni di progetto

Registro delle decisioni prese, con data, chi ha deciso e perché. Prima di cambiare una di queste
cose chiedi ad Andrea. Aggiungi in fondo alla sezione giusta; non cancellare le decisioni superate:
segnale come *superata* e scrivi quale le sostituisce.

## Prodotto

| Data | Decisione | Chi | Perché / note |
|---|---|---|---|
| 2026-12-10 | Editor di diagrammi di rete libero, compilato (niente Python/Electron), multipiattaforma, per studenti e professionisti | Andrea | Alternative care (Visio, SmartDraw) o generiche; facilità di Dia, ricchezza di Visio |
| 2026-12-10 | Nome NetDraft (dal nome del repository) | Andrea | |
| 2026-12-10 | Simulazione di rete solo dopo l'MVP; prima export verso containerlab/GNS3 | Andrea | Ispirazione Packet Tracer. *Superata* il 2026-12-22 per la simulazione; gli export restano |
| 2026-12-17 | Editor completo stile Visio, ma con aspetto, icone e formato originali (nessun marchio o formato copiato) | Andrea | Roadmap a 7 fasi in `docs/ROADMAP.md` |
| 2026-12-17 | Note multiple legate a dispositivi e collegamenti (config, inventario) | Andrea | Il disegno porta i dati per gestire la rete |
| 2026-12-18 | Logo: mano con matita che disegna una rete | Andrea | Master `resources/icons/netdraft.svg` |
| 2026-12-18 | Interfaccia multilingue (testi in file separati), italiano e inglese, manuale IT/EN | Andrea | Qt Linguist `.ts` |
| 2026-12-18 | Server MCP sia dentro l'app aperta (priorità) sia separato sui file (`netdraft-mcp`) | Andrea | "Averli entrambi" |
| 2026-12-18 | Import di `.vsdx` e dei vecchi `.vsd`/`.vss` binari, inclusi negli installer di tutti i sistemi | Andrea | |
| 2026-12-19 | MCP in rete locale facoltativo (spento di default), con token sola lettura e token completo, allowlist di indirizzi privati | Andrea | Un LLM su un altro PC della rete deve poter pilotare l'app; TLS eventualmente dopo |
| 2026-12-19 | Mappa OpenStreetMap facoltativa sotto la pagina; nel file solo le coordinate; in PDF/stampa l'immagine | Andrea | Per le WAN |
| 2026-12-19 | "I miei gruppi" nel pannello Forme, riempiti trascinando forme da qualsiasi libreria | Andrea | |
| 2026-12-22 | Niente simulazione di rete in NetDraft; semmai sarà un progetto separato | Andrea | *Supera* la decisione del 2026-12-10 |
| 2026-12-26 | `save_file` anche nel server MCP dell'app: solo il file già aperto, opzione nel menu AI spenta all'inizio, copia `.bak` prima del primo salvataggio dell'assistente, mai in sola lettura | Andrea | Comodo in uso dal vivo; il rischio è sovrascrivere il file con modifiche non ancora controllate |

## Tecnica

| Data | Decisione | Chi | Perché / note |
|---|---|---|---|
| 2026-12-10 | C++20 + Qt 6 + CMake | Andrea | Nativo, multipiattaforma, Graphics View adatto ai diagrammi |
| 2026-12-10 | Licenza GPL-3.0-or-later | Andrea | Dipendenze solo con licenze compatibili |
| 2026-12-17 | `.netd` resta JSON leggibile, senza contenitore zip; forme usate incorporate come SVG | Claude, accettata | Diverso dal piano iniziale (zip+JSON): più semplice e adatto a Git |
| 2026-12-17 | Scorciatoie pensate per la tastiera italiana (niente `Ctrl+[` / `Ctrl+]`) | Claude, accettata | |
| 2026-12-17 | Import `.vssx`/`.vsdx` con codice nostro + miniz | Claude | Nessuna dipendenza pesante per il formato moderno |
| 2026-12-18 | libvisio 0.1.8 + librevenge 0.0.7 (MPL-2.0) in `3rdparty/`, ICU sostituita da `icu-shim` | Claude | Unica via per `.vsd`/`.vss`; ICU troppo grande |
| 2026-12-18 | Lettore EMF/WMF nostro (`Metafile.cpp`), **non** libemf2svg né libUEMF | Claude | Sono GPL-2.0-only, incompatibili con GPL-3.0-or-later |
| 2026-12-21 | Etichette dei collegamenti disposte su comando (menu, MCP, dopo la disposizione automatica), non a ogni modifica | Claude, richiesta di Andrea | Prevedibile e annullabile; le posizioni scelte dall'utente non cambiano da sole. Algoritmo puro in `core/LabelLayout`, posizioni salvate come campi facoltativi (`labelSide`, `fromIfAt`, `toIfAt`) |
| 2026-12-19 | Regole di sicurezza dall'audit (MCP solo localhost senza token, `fileRoot`, tutto-o-niente, link con conferma, niente testo dei file in QSS/HTML, CI pinnata a SHA) | Andrea | PR #7; elenco in `AGENTS.md` |

## Build, rilasci, repository

| Data | Decisione | Chi | Perché / note |
|---|---|---|---|
| 2026-12-11 | Repository privato finché il programma non è "a un livello decente", poi pubblico | Andrea | |
| 2026-12-18 | Installer non firmati; firma (SignPath) solo dopo che il repository è pubblico | Andrea | |
| 2026-12-19 | Windows e Linux si compilano e si provano sempre in locale; GitHub Actions solo per macOS | Andrea | Minuti gratuiti di Actions esauriti (repo privato, piano gratuito) |
| 2026-12-19 | Toolchain Windows tenuta su ARBORSTONE in `D:\Claude\netdraft-tools` | Andrea | "Tieni tutto", per le build future |
| 2026-12-19 | Installer nel repository in `releases/<versione>/`, non come GitHub Release | Andrea | Le sessioni cloud non possono creare Release |
| 2026-12-19 | Lavorare il più possibile su ARBORSTONE (sempre acceso, libero di notte); Linux in WSL; build notturna di `main` | Andrea | *Supera* "Linux nell'ambiente cloud" delle istruzioni di progetto, ora che l'ambiente è pronto |
| 2026-12-22 | Pubblicazione con cronologia nuova da 0.4.2; il repository vecchio resta archivio privato | Andrea | L'indirizzo email dei vecchi commit non deve diventare pubblico |
| 2026-12-22 | Licenze e note di terzi in `licenses/`, copiate in ogni pacchetto; niente file di terzi con diritti incerti nel repository | Claude, richiesta di Andrea | Obbligo della GPL; il `.vsd` di prova si scarica con `scripts/fetch-test-files.sh` |
| 2026-12-20 | Coordinamento tra agenti con `AGENTS.md`, `CLAUDE.md` e `.ai/` (stato, attività, bug di revisione) | Andrea | Distribuire lo sviluppo tra più agenti locali e cloud |
