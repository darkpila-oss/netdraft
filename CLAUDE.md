# CLAUDE.md: istruzioni per Claude Code

Le istruzioni comuni a tutti gli agenti sono in [AGENTS.md](AGENTS.md), importato qui sotto: regole,
convenzioni e protocollo valgono anche per te. Prima di iniziare leggi
[.ai/CURRENT_STATE.md](.ai/CURRENT_STATE.md) e [.ai/TASKS.md](.ai/TASKS.md) su `main`.

@AGENTS.md

## In più per Claude Code

- **Sessioni nei thread di progetto (cloud)**: lavora sul branch che la sessione ti assegna e apri
  la PR con il testo di attribuzione richiesto dalla sessione. All'inizio aggiungi la tua riga in
  `.ai/TASKS.md` con il titolo del thread, così gli altri agenti sanno chi chiedere.
- **Remote Control su ARBORSTONE**: cartella `D:\Claude`. Il clone è `D:\Claude\netdraft`, gli
  strumenti in `D:\Claude\netdraft-tools` (non cancellarli: Andrea vuole tenerli per le build
  future). Linux si compila in WSL (`wsl -d Ubuntu-24.04`). Il PC è sempre acceso e libero di
  notte: preferiscilo al cloud per build e test lunghi.
- **GitHub dal cloud**: si usa `gh api` (REST). Non si possono creare GitHub Release né
  repository dai thread; Andrea li crea lui.
- **Memoria di progetto**: le preferenze personali e le cose del thread vanno nella memoria del
  progetto; qui e in `.ai/` va solo ciò che serve a tutti gli agenti, anche non Claude.
- Non spendere minuti di GitHub Actions per Windows o Linux; per macOS rilancia solo i job falliti.
