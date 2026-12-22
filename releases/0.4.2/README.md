# NetDraft 0.4.2

Installer non firmati, compilati dal codice della versione 0.4.2: Windows e Linux in locale, macOS con
GitHub Actions.

Novità: ogni pacchetto contiene il testo della licenza di NetDraft e quelli delle librerie usate;
le schermate del manuale sono state rifatte.

| File | Sistema | Note |
|---|---|---|
| `NetDraft-0.4.2-Windows-Setup.exe` | Windows 10/11 x64 | SmartScreen → Ulteriori informazioni → Esegui comunque. Aggiorna una versione già installata. |
| `NetDraft-0.4.2-Windows-portable.zip` | Windows 10/11 x64 | Scompatta e avvia `netdraft.exe`. Licenze in `LICENSE.txt` e `licenses\`. |
| `NetDraft-0.4.2-x86_64.AppImage` | Linux x86_64 | `chmod +x` e avvialo. Richiede glibc 2.38 o più recente (Ubuntu 24.04, Fedora 39 e successive). Con `--mcp` fa da server MCP. |
| `NetDraft-0.4.2-macOS.dmg` | macOS 13 o successivo, Intel e Apple Silicon | Trascina NetDraft in Applicazioni e aprilo una volta; poi Impostazioni di Sistema → Privacy e sicurezza → Apri comunque. Licenze nella cartella `Licenses` del dmg. |

SHA-256:

```
8099e7f91883c07f99ae8b04a71522d57a42ce369f2b26b3ac7e05803f92f3fd  NetDraft-0.4.2-macOS.dmg
05808e17e1f154304d9b729cdc4b45034e1b7e5d1d7d319b9266fb872399baae  NetDraft-0.4.2-x86_64.AppImage
9627a1f013bf8dbfcf869b28d014a4982b8f23ced94bc9db886dd6426720ffc9  NetDraft-0.4.2-Windows-Setup.exe
54704b25994a5f86711165f571a85bdc377fe9670aa840be7ddd7027fd6dfd46  NetDraft-0.4.2-Windows-portable.zip
```
