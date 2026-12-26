# NetDraft 0.5.0

Installer non firmati, compilati in locale dal codice della versione 0.5.0 (commit `151caa0`): Windows e
Linux. Il dmg per macOS viene da GitHub Actions e non è in questa cartella.

Novità:

- **Icone vicine**: "Disponi etichette dei collegamenti" tiene leggibili le etichette e i nomi delle
  interfacce anche tra dispositivi molto vicini, spostandoli se serve sopra, sotto o di fianco alle icone.
  Un collegamento tra porte distanti pochi pixel è diritto e non gira più attorno alle icone.
- **`delete` via MCP** dice cosa ha eliminato: tipo, nome e id, anche per linee e forme senza testo.
- **`save_file` nell'app**: un assistente AI può salvare il file aperto, e solo quello, se lo consenti con
  "Consenti agli assistenti di salvare il file aperto" nel menu AI (spento all'inizio). Prima del suo primo
  salvataggio la tua versione viene copiata accanto, con `.bak` aggiunto al nome.

Le versioni precedenti aprono i file della 0.5.0, ma rimettono accanto alla linea i testi spostati più lontano.

| File | Sistema | Note |
|---|---|---|
| `NetDraft-0.5.0-Windows-Setup.exe` | Windows 10/11 x64 | SmartScreen → Ulteriori informazioni → Esegui comunque. Aggiorna una versione già installata. |
| `NetDraft-0.5.0-Windows-portable.zip` | Windows 10/11 x64 | Scompatta e avvia `netdraft.exe`. Licenze in `LICENSE.txt` e `licenses\`. |
| `NetDraft-0.5.0-x86_64.AppImage` | Linux x86_64 | `chmod +x` e avvialo. Richiede glibc 2.38 o più recente (Ubuntu 24.04, Fedora 39 e successive). Con `--mcp` fa da server MCP. |

SHA-256:

```
85233b938cdd1a48236418b50a4484c61576755a1903ce7e3cd2b07895c7acec  NetDraft-0.5.0-x86_64.AppImage
33df7f8d61859b83e086b629141b04a3b9c2e183da301eeceded8964073bcb52  NetDraft-0.5.0-Windows-Setup.exe
aa15dde9108851883084cd3b790006136931f5960e7d2b188aa3c5bcc44da4c8  NetDraft-0.5.0-Windows-portable.zip
```
