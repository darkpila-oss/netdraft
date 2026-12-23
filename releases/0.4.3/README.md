# NetDraft 0.4.3

Installer non firmati, compilati in locale dal codice della versione 0.4.3 (commit `9e34e5f`): Windows e
Linux. Il dmg per macOS viene da GitHub Actions e non è in questa cartella.

Novità: le etichette dei dispositivi possono stare su più righe, per esempio il nome sopra e l'indirizzo IP
sotto. Si va a capo con `Shift+Invio` nel campo Etichetta del pannello Proprietà, oppure con un a capo nel
testo via MCP. Segnalazione e prima versione della correzione di R2Cptp (issue #2).

| File | Sistema | Note |
|---|---|---|
| `NetDraft-0.4.3-Windows-Setup.exe` | Windows 10/11 x64 | SmartScreen → Ulteriori informazioni → Esegui comunque. Aggiorna una versione già installata. |
| `NetDraft-0.4.3-Windows-portable.zip` | Windows 10/11 x64 | Scompatta e avvia `netdraft.exe`. Licenze in `LICENSE.txt` e `licenses\`. |
| `NetDraft-0.4.3-x86_64.AppImage` | Linux x86_64 | `chmod +x` e avvialo. Richiede glibc 2.38 o più recente (Ubuntu 24.04, Fedora 39 e successive). Con `--mcp` fa da server MCP. |

SHA-256:

```
d8ec6195af04afbf08904bdf6f80d21300d6733f016a53e0afa0dd7f76a46999  NetDraft-0.4.3-x86_64.AppImage
af1071f8902c2c24eab10d283268dd060405173bddff3d7f49a64d77cc48879e  NetDraft-0.4.3-Windows-Setup.exe
890ed21974f172fdc071e1152a1a29d882fe97a68c00fc8c732119257f9ff4c8  NetDraft-0.4.3-Windows-portable.zip
```
