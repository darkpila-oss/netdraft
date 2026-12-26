# AGENTS.md: istruzioni comuni per tutti gli agenti

Questo file vale per **ogni agente** che lavora su NetDraft: sessioni Claude in cloud, Claude Code
sul PC ARBORSTONE (Remote Control), altri assistenti in locale. Le istruzioni in più per Claude
Code stanno in [CLAUDE.md](CLAUDE.md).

## Dove sta cosa

| File | Contenuto | Chi lo aggiorna |
|---|---|---|
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | Moduli, dipendenze, modello dati, annulla/ripeti, MCP, librerie, i18n | Chi cambia la struttura |
| [docs/DESIGN_DECISIONS.md](docs/DESIGN_DECISIONS.md) | Decisioni prese (da Andrea o tecniche) e perché | Chi prende o riceve una decisione |
| [docs/ROADMAP.md](docs/ROADMAP.md) | Funzioni fatte (per fasi) e prossimi passi; è linkata dal README | Chi finisce o pianifica una funzione |
| [.ai/CURRENT_STATE.md](.ai/CURRENT_STATE.md) | Stato effettivo: versione, build, cose bloccate, fatto di recente | **Ogni agente, a ogni lavoro** |
| [.ai/TASKS.md](.ai/TASKS.md) | Attività aperte e chi le ha prese | Chi prende, aggiorna o chiude un'attività |
| [.ai/REVIEW_FINDINGS.md](.ai/REVIEW_FINDINGS.md) | Bug trovati nelle revisioni, aperti e chiusi | Chi revisiona e chi corregge |

## Protocollo di lavoro tra agenti

1. **Prima di iniziare**: `git fetch origin main`, leggi `.ai/CURRENT_STATE.md` e `.ai/TASKS.md`
   *di main* e le PR aperte (`gh api 'repos/darkpila-oss/netdraft/pulls?state=open'`). Se
   un'attività è già assegnata o tocca gli stessi file, non partire in parallelo: scegline
   un'altra o chiedi ad Andrea.
2. **Prendi l'attività**: sul tuo branch metti in `.ai/TASKS.md` il tuo nome/thread, il branch e
   lo stato `in corso` (aggiungi la riga se l'attività non c'era) e apri subito una **PR in bozza**
   con quel commit: finché il branch non è in main, la PR aperta è ciò che gli altri vedono.
3. **Durante il lavoro**: aggiorna la tua riga quando cambia qualcosa che serve agli altri (aree
   toccate, blocchi). Una decisione di Andrea che vale per tutti va in `docs/DESIGN_DECISIONS.md`
   e in una riga di "Decisioni recenti" di `.ai/CURRENT_STATE.md`.
4. **Bug trovati** mentre fai altro o durante una revisione: una voce in `.ai/REVIEW_FINDINGS.md`
   (anche se non li correggi tu). Chi li corregge li segna chiusi con la PR.
5. **Alla fine** (nella stessa PR del codice): attività chiusa in `.ai/TASKS.md`, una riga in
   "Fatto di recente" di `.ai/CURRENT_STATE.md`, `docs/ROADMAP.md` aggiornata, e
   `docs/ARCHITECTURE.md` se cambia la struttura. Lo stato entra in main insieme al codice.
6. **Conflitti**: modifica solo le tue righe e le sezioni del tuo lavoro. Un conflitto nei file di
   `.ai/` si risolve tenendo le righe di entrambi. File che tutti toccano spesso: `MainWindow.cpp`,
   `CMakeLists.txt`, `translations/netdraft_it.ts`; scrivili nella colonna "Aree" e fai merge di
   main spesso. Per `netdraft_it.ts` in conflitto: prendi la versione di main, rilancia
   `scripts/update-translations.sh` e reinserisci le tue traduzioni.
7. **Niente segreti** nel repository (token, password, indirizzi interni): diventerà pubblico.

## Convenzioni

- **Lingue**: Andrea scrive in italiano, rispondigli in italiano. Codice, commenti, messaggi di
  commit possono essere in italiano (come la storia) o inglese; i testi dell'interfaccia sono in
  inglese nel codice e tradotti in `translations/netdraft_it.ts`. I testi degli strumenti MCP
  restano in inglese. I documenti in `docs/` e `.ai/` sono in italiano.
- **C++20 + Qt 6** (minimo Qt 6.4, quella di Ubuntu 24.04; le build ufficiali usano Qt 6.10).
  Namespace `netd`. Ogni file sorgente inizia con `// SPDX-License-Identifier: GPL-3.0-or-later`.
- **Stratificazione**: `src/core` usa solo Qt Core/Network (niente GUI) e va coperto da test;
  `src/canvas` e `src/stencils` non dipendono da `src/app`. Vedi [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
- **Ogni modifica del disegno è annullabile** (comando su `QUndoStack`), anche quelle fatte da MCP.
- **Formato `.netd`**: JSON leggibile; nuovi campi facoltativi e retrocompatibili. Se serve un
  cambio incompatibile, alza `Document::kFormatVersion` e continua a leggere i file vecchi.
- **Scorciatoie** pensate per la tastiera italiana (niente `Ctrl+[` / `Ctrl+]`).
- **Testi dell'interfaccia cambiati** → `scripts/update-translations.sh` e traduzione delle voci
  nuove in `netdraft_it.ts`. **Funzione visibile all'utente** → manuale IT e EN in `docs/manual`
  (con schermate se cambia l'aspetto) e, se è una funzione importante, i due README.
- **Dipendenze nuove**: solo con licenza compatibile con GPL-3.0-or-later (niente GPL-2.0-only),
  da scrivere in `docs/DESIGN_DECISIONS.md`.

## Regole di sviluppo

- Un branch per attività: `claude/<argomento>` o quello assegnato dalla sessione. **Mai push su
  `main`** senza il permesso esplicito di Andrea; si entra in main con una PR che Andrea approva.
- **Windows e Linux si compilano e si provano in locale**, sul PC ARBORSTONE di Andrea; GitHub
  Actions serve solo per la build macOS (vedi sotto).
- Prima di aprire la PR (non in bozza): build pulita e `ctest` verde almeno su una piattaforma,
  meglio Windows e Linux. Le correzioni di bug arrivano con un test, quando si può.
- Regole di sicurezza da non rompere (dall'audit di PR #7):
  - MCP nell'app senza token: solo Host localhost e `Content-Type: application/json`, niente
    `Origin: null`; in LAN solo con token (sola lettura o completo) e allowlist.
  - Export via MCP solo dentro `Documenti/NetDraft AI` (`McpHost::fileRoot`); `netdraft-mcp --root`.
  - `save_file` nell'app: solo il file già aperto, senza percorso, con l'opzione del menu AI (spenta
    all'inizio) e la copia `.bak`; mai in sola lettura.
  - Strumenti MCP tutto-o-niente: un errore non lascia il disegno a metà.
  - Link non web con conferma; eseguibili e macro allegati non si aprono direttamente.
  - Mai interpolare testo letto da file in QSS o HTML (usare `QLabel` in `Qt::PlainText`).
  - Azioni della CI fissate allo SHA; download di strumenti con sha256 verificato.

## Compilare e provare

Requisiti: CMake ≥ 3.21, compilatore C++20, Qt ≥ 6.4 (Widgets, Svg, Xml, Network, PrintSupport,
LinguistTools). libvisio è facoltativa (si compila da `3rdparty/` se manca quella di sistema).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

| Piattaforma | Dove | Come |
|---|---|---|
| Windows | PC ARBORSTONE, clone `D:\Claude\netdraft`, strumenti in `D:\Claude\netdraft-tools` (Qt 6.10 via aqtinstall, vcpkg, Inno Setup 6, VS 2026 Build Tools) | `powershell -ExecutionPolicy Bypass -File D:\Claude\netdraft-tools\build-netdraft.ps1` → `D:\Claude\netdraft-dist` |
| Linux | PC ARBORSTONE in WSL Ubuntu-24.04 (preparazione: `D:\Claude\netdraft-tools\prepare-linux.sh`); in alternativa il container cloud Ubuntu 24.04 | Comandi sopra; AppImage con i passi "Package (Linux)" di `.github/workflows/ci.yml` (linuxdeploy, `APPIMAGE_EXTRACT_AND_RUN=1`, plugin `libqoffscreen.so` obbligatorio per `--mcp`). Con Qt 6.4 di Ubuntu 24.04 l'AppImage richiede glibc ≥ 2.38 |
| macOS | Solo GitHub Actions (`.github/workflows/ci.yml`, matrice `[macos-26-intel]`) | Push su una PR o su main; repository pubblico, minuti gratuiti. Il dmg si scarica dagli Artifacts della run (serve l'accesso a GitHub; il container cloud non ci arriva) e deve partire da macOS 13 |

- **Build notturna**: ARBORSTONE compila `main` (Windows + Linux + test) verso le 03:10 con
  `D:\Claude\netdraft-tools\nightly.ps1`, risultato in `D:\Claude\netdraft-nightly\dist`. Avvisa
  solo se fallisce e non pubblica nulla.
- **Rilasci**: versione in `CMakeLists.txt` (`project(NetDraft VERSION …)`); installer non firmati
  messi nel repo in `releases/<versione>/` con un `README.md`, non come GitHub Release. Un tag
  `v*` farebbe partire il job di release della CI: serve l'OK di Andrea.
- Il container cloud non raggiunge i server OSM (tile, Nominatim): le prove con i server veri si
  fanno su ARBORSTONE.
