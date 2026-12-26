# Attività aperte e assegnazioni

> Chi fa cosa. Prima di prendere un'attività controlla qui (su `main`) e nelle PR aperte; poi
> segnati sul tuo branch e apri una PR in bozza (protocollo in [AGENTS.md](../AGENTS.md)).
> Un'attività presa da un altro agente non si tocca senza accordo. Le priorità vengono da Andrea
> e dalla [roadmap](../docs/ROADMAP.md).

Stati: `libera` (nessuno la sta facendo) · `in corso` · `in revisione` (PR aperta) · `bloccata`
(scrivi perché) · `fatta` (si sposta in "Chiuse di recente").

**Aree** = cartelle o file principali toccati, per vedere a colpo d'occhio le sovrapposizioni.

## In corso

| ID | Attività | Assegnata a | Branch / PR | Aree | Stato | Aggiornata |
|---|---|---|---|---|---|---|
| T-021 | Feedback di un utente: etichette e linee tra icone vicine (`R-030`, `R-031`), risposta di `delete` (`R-032`), `save_file` nell'app; versione 0.5.0 | Claude, thread "Correggere etichette e salvataggio MCP" | `claude/project-thread-tnpwrm` | `core/Routing`, `core/McpEngine`, `canvas/DiagramScene`, `canvas/LinkItem`, `app/MainWindow*`, `netdraft_it.ts`, manuale | in corso | 2026-12-26 |

## Libere (da fare)

In ordine di priorità indicativo. Prima di prenderne una non banale, conferma la priorità con Andrea.

| ID | Attività | Note |
|---|---|---|
| T-004 | Provare la mappa OSM con i server veri (tile, Nominatim, attribuzione, stampa) | Su ARBORSTONE; il cloud non li raggiunge |
| T-005 | Testo dei master negli stencil Visio | Limite noto, vedi docs/ROADMAP.md "Fase 7" |
| T-006 | Immagini solo EMF+ (GDI+) negli stencil | Limite noto di `src/stencils/Metafile.cpp` |
| T-015 | Decisioni di Andrea rimaste dall'audit: programmi locali senza token in sola lettura per default (`ai/localReadOnly`), aggiornamento di `miniz`, opzioni di hardening del compilatore | Nessuna è un bug: sono scelte |
| T-007 | TLS per MCP in rete locale | Oggi HTTP non cifrato con token (PR #4) |
| T-009 | Firma degli installer (SignPath) | Solo dopo che il repository diventa pubblico |

## Chiuse di recente

| ID | Attività | PR | Chiusa |
|---|---|---|---|
| T-020 | Etichette dei dispositivi su più righe, segnalate da R2Cptp nella issue #2 (`R-028`, `R-029`) | #3 | 2026-12-23 |
| T-003 | Installer macOS 0.4.2 (dmg universale, macOS 13+) | #1 | 2026-12-22 |
| T-019 | Pulizia prima della pubblicazione e versione 0.4.2 | 0.4.2 | 2026-12-22 |
| T-018 | Ancoraggio dei collegamenti ai punti in basso, segnalato da un beta tester (`R-027`) | #16 | 2026-12-22 |
| T-008 | Simulazione didattica stile Packet Tracer: **annullata**, fuori da NetDraft (semmai un progetto separato) | #15 | 2026-12-22 |
| T-017 | Testo libero via MCP: `add_text` con dimensioni e riquadro adattato al testo, nuovo strumento `update_text` | #14 | 2026-12-22 |
| T-016 | Disposizione automatica delle etichette dei collegamenti, strumento MCP `arrange_labels` | #13 | 2026-12-21 |
| T-013 | Audit 2026-12-20 Sprint 4: bug funzionali e sicurezza media/bassa (`R-018`) | `claude/fix-audit-r014-r018` | 2026-12-20 |
| T-012 | Audit 2026-12-20 Sprint 3: parser, mappe, coordinate, routing e finestre di dialogo (`R-014`…`R-017`) | `claude/fix-audit-r014-r018` | 2026-12-20 |
| T-014 | Regressioni degli sprint di sicurezza di Antigravity (`R-019`…`R-024`) | `main` (`965f846`) | 2026-12-20 |
| T-011 | Audit 2026-12-20 Sprint 2: hardening sicurezza MCP, allegati, Rich Text ed export (`R-008`…`R-013`) | `antigravity/security-sprint-2` | 2026-12-20 |
| T-010 | Audit 2026-12-20 Sprint 1: memory safety e perdita dati (`R-002`…`R-007`) + report revisione | `main` (`799e6a3`) | 2026-12-20 |
| T-001 | Struttura per più agenti: `AGENTS.md`, `CLAUDE.md`, `.ai/`, architettura e decisioni in `docs/` | #11 | 2026-12-20 |
| T-002 | Forme da disegno (19 forme, linea, spezzata, matita) con riempimento e contorno stile Inkscape, anche per i contenitori | #12 | 2026-12-20 |
