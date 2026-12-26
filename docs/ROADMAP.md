# Roadmap di NetDraft

Obiettivo: un editor di diagrammi di rete completo, con le funzioni che ci si aspetta da un
programma professionale di diagrammi (allineamento, gruppi, livelli, connettori, pagine…) più
ciò che serve specificamente alle reti: note con configurazioni, dati per dispositivo e
interfaccia, inventario. Aspetto, icone e formato file sono originali di NetDraft; l'import
di stencil Visio resta un obiettivo (fase 7) ma il programma non ne copia marchi, icone o formato.

Le fasi sono in ordine di valore per chi disegna reti. Ogni fase si chiude con una PR
testata (CI su Windows, macOS e Linux).

## Fase 1: disporre e annotare ✔

- **Allinea** a sinistra, centro, destra, in alto, al centro, in basso (rispetto al riquadro
  della selezione), anche su forme di dimensioni diverse, senza arrotondamenti alla griglia
- **Distribuisci** in orizzontale e in verticale con spazi uguali (estremi fermi)
- **Ordine**: porta in primo piano, avanti di uno, indietro di uno, porta in fondo
  (salvato nel file)
- **Raggruppa / Separa** (`Ctrl+G` / `Ctrl+Shift+G`), con gruppi annidati: un clic su un
  membro seleziona tutto il gruppo, che si allinea e si sposta come un blocco
- **Spostamento con le frecce** (passo griglia; `Shift` = ×5, `Alt` = 1 px)
- **Aggancio alla griglia** attivabile/disattivabile; durante il trascinamento si aggancia la
  forma afferrata e le altre la seguono senza perdere gli allineamenti
- **Note legate agli oggetti**: ogni dispositivo e collegamento può avere più note con titolo
  (es. "running-config", "Inventario"), in un pannello con carattere monospazio; import da
  file di testo, export, annulla/ripeti, segnalino sul foglio e anteprima al passaggio del
  mouse, doppio clic per aprirle
- Formato file v2 (compatibile: i file v1 si aprono e il vecchio campo "Notes" diventa una nota)

## Fase 2: manipolare le forme ✔

- Maniglie per ridimensionare (gli angoli mantengono le proporzioni, `Shift` libero, `Alt`
  senza griglia) e maniglia di rotazione (scatti di 15°, `Alt` libera)
- Ruota di 90° (`Ctrl+R` / `Ctrl+L`), specchia orizzontale/verticale (`Ctrl+H` / `Ctrl+J`);
  i gruppi ruotano attorno al proprio centro; l'etichetta resta sempre dritta
- Taglia, copia, incolla (a cascata), incolla in posizione (`Ctrl+Shift+V`), duplica (`Ctrl+D`):
  note, collegamenti interni e gruppi vengono copiati con nuovi identificativi
- Stessa larghezza / altezza / dimensione (riferimento: l'ultima forma cliccata),
  spaziatura fissa tra forme (Distribute → Spacing…)
- **Guide dinamiche** durante il trascinamento: aggancio a bordi e centri delle altre forme,
  con linee rosa di riferimento
- Righelli (View → Rulers) e guide: trascina dal righello sul foglio per creare una guida,
  trascinala per spostarla, `Canc` per eliminarla; le forme si agganciano alle guide
- Blocco posizione e dimensione (`Ctrl+Shift+K`), con lucchetto sul foglio

## Fase 3: connettori professionali ✔

- Tre tipi di linea: ad angolo retto (predefinita), diritta, curva (pannello **Format**)
- Le linee ad angolo retto **girano attorno alle forme** in automatico, con poche curve
- Punti di piega: sulle linee ad angolo retto trascina un tratto interno per spostarlo;
  sulle diritte/curve trascina il pallino a metà tratto per aggiungere una piega,
  doppio clic su una piega per toglierla; "Reset route" torna all'instradamento automatico
- Trascina un estremo su un'altra forma per **ricollegarlo**: su una porta si aggancia a
  quella porta, altrove sceglie il lato più vicino in automatico
- Stile: colore, spessore, tratteggio, frecce all'inizio/fine (freccia, aperta, punto),
  applicabile a più collegamenti insieme
- **Salti di linea** dove una linea orizzontale incrocia una verticale (View → Line Jumps)
- Nomi delle interfacce (campi "From/To interface") scritti vicino agli estremi
  (View → Interface Names on Links); etichetta trascinabile lungo la linea

## Fase 4: testo, stili e contenitori ✔

- **Testo libero**: strumento Text (`T`, clic sul foglio) o Insert → Text Box; doppio clic per
  modificarlo; si ridimensiona con le maniglie, il testo va a capo da solo
- **Contenitori** (Insert → Container, `Ctrl+Shift+R`): con forme selezionate le racchiude, con
  titolo e colore, per VLAN, subnet, rack, sedi, zone di sicurezza. Restano dietro alle forme e
  quando li sposti (trascinamento, frecce, allinea) portano con sé ciò che contengono
- **Callout** dalle note: nel pannello Note, "Show on Page" mette sul foglio un riquadro che
  mostra la nota (es. la configurazione) collegato all'oggetto con una linea; si aggiorna da
  solo quando cambi la nota e segue l'oggetto. Esistono anche callout con testo libero
- Pannello **Format**: testo (colore, dimensione, grassetto, corsivo, allineamento) per
  etichette dei dispositivi e annotazioni; riempimento e bordo per testi, contenitori e callout
- **Copia formato** (`Ctrl+Shift+C`) e **incolla formato** (`Ctrl+Shift+P`) tra oggetti
- **Temi** (Format → Theme): ricolorano linee, contenitori, callout e testi in un solo passo

## Fase 5: livelli e pagine ✔

- **Pagine**: più pagine nello stesso file, con le schede sotto il foglio (`+` per aggiungerne,
  doppio clic per rinominare, clic destro per il menu). Menu **Page**: nuova, rinomina, elimina,
  sposta a sinistra/destra, `Ctrl+PgSu`/`Ctrl+PgGiù` per scorrerle. Ogni pagina ha il suo
  Annulla/Ripeti
- **Pagine di sfondo**: cornice, cartiglio, logo… disegnati una volta e mostrati dietro le pagine
  che le usano (Page → Background… o Page Setup); a video appaiono sbiaditi, in stampa pieni
- **Riferimenti tra pagine** (Insert → Off-page Reference…): un'etichetta a freccia col nome della
  pagina di destinazione; sull'altra pagina se ne crea una che torna indietro. Doppio clic per
  saltare. Il nome si aggiorna se rinomini la pagina
- **Livelli** per pagina (pannello Layers): aggiungi, rinomina, elimina; mostra/nascondi, blocca
  (non si seleziona né si sposta), stampabile o no; livello attivo per le nuove forme;
  "Move Selection Here" sposta la selezione su un livello. Un collegamento si nasconde se è
  nascosto uno dei suoi dispositivi
- **Page Setup**: foglio A4, A3, Letter, Tabloid o "adatta al disegno", orizzontale o verticale;
  il foglio si vede sul piano di lavoro
- **Stampa** (`Ctrl+P`) ed **export PDF** (`Ctrl+Shift+E`) di tutte le pagine (non quelle di
  sfondo), ognuna col suo formato. Export PNG/SVG della pagina corrente. In stampa ed export non
  compaiono guide, selezioni, icone delle note e lucchetti, né i livelli non stampabili

## Fase 6: dati di rete ✔

- **Tabella interfacce** per ogni dispositivo (nome, IP/maschera, VLAN, descrizione) e **campi
  personalizzati** (seriale, rack, contratto…) per dispositivi e collegamenti, nel pannello Properties
- **Trova** (`Ctrl+F`): cerca in etichette, campi, interfacce, note e testi su tutte le pagine;
  un clic porta all'oggetto
- Menu **Data**:
  - **Export Inventory (CSV)**: tre file, dispositivi (con i campi personalizzati come colonne),
    collegamenti e interfacce. Separatore `;` con le impostazioni italiane, così Excel lo apre bene
  - **Check IP Addresses**: IP duplicati tra dispositivi (anche su pagine diverse) e indirizzi non validi
  - **Import from CSV**: crea una nuova pagina da un elenco di dispositivi (`nome/name, tipo/type,
    hostname, vendor, modello/model, ip`, le altre colonne diventano campi personalizzati) e,
    facoltativo, uno di collegamenti (`from/da, to/a, fromIf, toIf, speed, vlan`); il tipo sceglie
    la forma (router, switch, firewall…)
- **Auto Layout** (`Ctrl+Shift+L`, menu Arrange): dispone la selezione o la pagina a livelli:
  Internet in alto, poi firewall, router, switch, host; riduce gli incroci; annullabile

## Fase 7: librerie e file ✔

- **Le tue forme**: nel pannello Shapes, "Import…" aggiunge immagini **SVG, PNG o JPG** come forme
  nella libreria "My shapes" (senza scrivere stencil); clic destro per rinominarle o toglierle
- **Stencil Visio `.vssx`**: ogni master diventa una forma SVG, in una libreria col nome del file.
  Convertiti: linee, archi, ellissi, Bézier, NURBS, polilinee, gruppi, colori, sfumature lineari,
  punti di connessione, immagini PNG/JPEG/BMP/GIF e (da dicembre 2026) EMF/WMF. Non ancora: testo
  dei master. Dal dicembre 2026 anche i vecchi `.vss` binari (vedi sotto)
- Le librerie utente stanno nella cartella dati dell'utente (`…/NetDraft/libraries`), una cartella
  per libreria con `library.json` e gli SVG: si possono copiare tra computer
- **Forme incorporate nel file**: le forme che non fanno parte di NetDraft vengono salvate dentro il
  `.netd`, così il disegno si apre uguale su un altro computer; lì compaiono come libreria
  "(from drawing)" e si possono aggiungere alle proprie con "Add to My Shapes"
- Il file resta JSON leggibile (le forme incorporate sono SVG in chiaro): niente contenitore zip
- **Gruppi nella libreria**: il pannello Shapes è un albero libreria → gruppo → forma. Trascina le
  forme da un gruppo all'altro (anche più forme insieme) o i gruppi su e giù per riorganizzarli;
  clic destro per nuovo gruppo, rinomina, elimina (le forme tornano in "General")
- **Metadati delle forme**: doppio clic su una forma (o clic destro → Shape Properties) per nome,
  gruppo, parole chiave, descrizione e campi liberi (produttore, modello, codice, altezza in U…).
  Dagli stencil Visio arrivano già compilati: i dati forma con un valore e la descrizione del master.
  Quando trascini la forma sul foglio, i metadati diventano i campi del dispositivo (produttore e
  modello nei loro campi, il resto come campi personalizzati)
- **Ricerca sui metadati**: ogni parola deve comparire in nome, gruppo, parole chiave, descrizione o
  metadati; `campo:valore` cerca solo in quel campo (`manufacturer:allied`, `group:wan`, `lib:aws`)
- Le tue librerie salvano gruppi, ordine e metadati nel loro `library.json`; per quelle incluse o
  arrivate con un disegno le modifiche vanno in `stencil-overrides.json` nella cartella dati

## Dopo l'MVP

- Export verso containerlab/GNS3
- **Punti di connessione a mano**: clic destro su una forma della libreria → Connection Points…
  (o Arrange → Connection Points of Shape… sulla forma selezionata). Clic sulla porta disegnata
  per aggiungere un punto, trascina per spostarlo (Shift lo tiene in linea), frecce per i ritocchi,
  Canc per togliere, doppio clic per il nome. "Row of Ports…" riempie lo spazio fra due punti
  scelti (es. 24 porte Gi1/0/1…24 in quattro clic). Le modifiche valgono per tutte le copie della
  forma, anche già sul foglio; collegando una porta con nome, il nome finisce nell'interfaccia del
  collegamento. "Default" torna ai 4 punti standard

## Informazioni sugli oggetti ed esportazioni (dicembre 2026)

- **Files and Relations** (pannello accanto alle Note): file tenuti dentro il disegno (backup di
  config, datasheet, foto; trascinali sulla lista), link a documentazione (siti, wiki, percorsi),
  relazioni tra dispositivi anche su pagine diverse ("depends on", "protected by", "powered by"…),
  con l'elenco delle relazioni che altri dispositivi hanno verso quello selezionato. Le relazioni
  si vedono sul foglio come frecce tratteggiate viola (View → Relations Between Devices)
- **Note in Markdown**: Preview (`Ctrl+Shift+M`) mostra titoli, elenchi, tabelle, link e codice
- **Trova** cerca anche nomi e testo dei file allegati (config), indirizzi dei link e relazioni
- **File → Export**: pagina corrente o tutte le pagine in PNG/SVG, PDF, tutte le note (un unico
  Markdown oppure un file per nota), draw.io (`.drawio`, con campi e note che tornano indietro
  reimportando), Visio `.vsdx` (immagini, Shape Data, connettori incollati), containerlab
  (`.clab.yml`), progetto GNS3 (`.gns3`), CSV di import per NetBox (siti, produttori, ruoli,
  modelli, dispositivi, interfacce, IP, cavi, nell'ordine di import)
- **File → Import → draw.io** (anche da File → Open): pagine, livelli, dispositivi riconosciuti
  da stile e nome, testi, contenitori, collegamenti con punti di piega ed etichette

## AI via MCP (dicembre 2026)

- Server MCP **dentro l'app** (Streamable HTTP su 127.0.0.1, risposte JSON, controllo Origin):
  ogni chiamata di strumento diventa un passo di Annulla sulla pagina (`DiagramScene::applyDocument`)
- **`netdraft-mcp`**: stesso motore (`core/McpEngine`) su stdio, sui file `.netd`/`.drawio`;
  `--connect` inoltra all'app aperta
- Provato con l'SDK MCP ufficiale (Python) su stdio, HTTP e ponte

## Lingue e manuale (dicembre 2026)

- Interfaccia **multilingue**: testi inglesi nel codice, traduzioni in `translations/*.ts`
  (Qt Linguist), italiano completo; nomi delle forme incluse tradotti (la ricerca trova anche il
  nome inglese); messaggi di errore di core e librerie tradotti. I testi per gli assistenti AI
  (strumenti MCP) restano in inglese
- **View → Language**: lingua del sistema, English, Italiano; riavvio proposto subito, con il
  disegno riaperto. Traduzioni Qt delle finestre standard incluse nell'app
- **Manuale utente** in italiano e inglese (`docs/manual`, con schermate nelle due lingue), anche
  dentro l'app: **Help → User Manual** (`F1`), con indice dei capitoli e scelta della lingua

## Import da Visio (dicembre 2026)

- **File → Import → Visio Drawing** (anche da File → Open): `.vsdx` letti col codice di NetDraft
  (pagine, sfondi, livelli, master con ereditarietà di celle e sezioni, testo, contenitori,
  connettori incollati → collegamenti con porte, Shape Data → campi, interfacce, link, note). Un
  `.vsdx` esportato da NetDraft torna con le forme originali (celle User `netdraftStencil` e
  `netdraftKind`)
- `.vsd` (Visio 2003–2010) e stencil `.vss` tramite **libvisio 0.1.8 + librevenge 0.0.7**
  (MPL-2.0) in `3rdparty/`, compilate su tutti i sistemi (`cmake/LibVisio.cmake`); ICU sostituita
  da `3rdparty/icu-shim` (iconv / code page di Windows). Con libvisio di sistema
  (`NETD_SYSTEM_LIBVISIO`) si usa quella
- Limiti: nei `.vsd` i collegamenti si riconoscono dalle linee che toccano due forme

## Immagini EMF/WMF (dicembre 2026)

- Molti stencil dei produttori (Nortel, Tripp Lite, TP-Link, Panduit, Sun, Cisco…) disegnano le
  forme come immagini EMF o WMF: ora diventano forme vettoriali, in `.vss`, `.vssx`, `.vsd` e `.vsdx`
- Lettore nostro in `src/stencils/Metafile.cpp`: riproduce i comandi GDI (map mode, finestra e
  viewport, world transform, penne, pennelli, font, percorsi, archi, testo, bitmap, maschere
  SRCAND/SRCPAINT, sfumature) su un QPainter; con QSvgGenerator diventa SVG. Nessuna dipendenza
  in più. libemf2svg è stata scartata: è GPL-2.0 soltanto, non compatibile con GPL-3.0-or-later
- Anche le BMP a 32 bit tengono la trasparenza (Qt la perdeva: sfondi blu o neri)
- Limiti: i file solo EMF+ (GDI+) non vengono disegnati (quelli di Visio hanno anche i comandi
  GDI); i tratteggi diventano una tinta; il ritaglio (clip) non sempre arriva nell'SVG; testo con indici di glifo
  saltato
- Prova: 294 immagini EMF di Nortel, Panduit, TP-Link e Tripp Lite e 90 stencil a caso del set
  pubblico github.com/girlpunk/VisioStencils; test automatici in `tests/test_metafile.cpp`

## Forme da disegno (dicembre 2026)

- Forme classiche da programma di disegno vettoriale, accanto ai dispositivi: 19 forme
  (rettangolo, ellisse, poligoni, stella, frecce, cilindro, nuvola…), linea, spezzata/poligono,
  matita a mano libera. Annotazioni di tipo `shape` e `path` nel file (`src/core/DrawShapes.cpp`)
- Riempimento e contorno separati con opacità, spessore, tratteggio, frecce alle estremità;
  la forma successiva prende l'ultimo aspetto usato. Opacità anche per contenitori, testi e fumetti
- Vertici modificabili, rotazione e specchio a 90°, ordine comune con i dispositivi (in fondo =
  sotto anche ai collegamenti); export draw.io e Visio con ritorno esatto; strumenti MCP
  `add_shape` e `add_line`
- Limiti: niente sfumature né rotazione libera delle forme; in Visio le curve sono spezzate

## Testi modificabili dagli assistenti AI (dicembre 2026)

- `add_text` accetta larghezza, altezza e colore; senza dimensioni il riquadro si adatta al testo
  (fino a 1200 px, poi va a capo), così una riga di tabella resta su una riga
- Nuovo strumento MCP `update_text`: testo, posizione, dimensioni e colore di testi, fumetti,
  contenitori, forme e linee. Spostare un contenitore non sposta ciò che contiene

## Etichette dei collegamenti in ordine (dicembre 2026)

- **Disponi → Disponi etichette dei collegamenti** e strumento MCP `arrange_labels`: le etichette
  e i nomi delle interfacce si spostano (lungo la linea, sopra o accanto) per non coprirsi tra
  loro e non coprire dispositivi, loro nomi, testi, titoli dei contenitori o altre linee. Un solo
  passo di Annulla; la **Disposizione automatica** (anche via MCP) lo fa da sola alla fine
- Algoritmo in `src/core/LabelLayout.cpp` (candidati con un costo, scelta golosa e poi
  miglioramenti locali), candidati e misura del testo in `DiagramScene::arrangeLabels`
- Le etichette lunghe non vengono più tagliate (il riquadro si adatta al testo); i nomi delle
  interfacce stanno accanto alla linea invece che a cavallo
- File: campi facoltativi `labelSide`, `fromIfAt`, `toIfAt` dei collegamenti
- Limiti: i nomi dei dispositivi restano sotto l'icona (fanno da ostacolo); se due collegamenti
  corrono sovrapposti, un'etichetta accanto alla linea può sembrare dell'altro; gli export
  draw.io/Visio tengono solo la posizione lungo la linea

## Etichette dei dispositivi su più righe (dicembre 2026)

- L'etichetta di un dispositivo può avere più righe (nome sopra, IP sotto): il riquadro è largo
  quanto la riga più lunga e alto quanto tutte le righe, sulla pagina e negli export. Nel pannello
  Proprietà `Shift+Invio` va a capo; via MCP basta un a capo in `label`
- Dove serve una riga sola (ricerca, titoli, nomi nei file esportati) le righe sono unite da uno
  spazio (`oneLine()` in `src/core/Document`). Via MCP un dispositivo si trova anche con la sola
  prima riga, se è l'unico ad averla
- Segnalazione e prima patch di R2Cptp (issue #2)

## Icone vicine e salvataggio dagli assistenti AI (dicembre 2026)

- **Disponi etichette dei collegamenti** funziona anche tra dispositivi molto vicini: se i testi non
  stanno lungo la linea si spostano sopra, sotto o di fianco alle icone, restando dal lato del loro
  dispositivo. `labelSide`, `fromIfAt` e `toIfAt` possono indicare anche la distanza dalla linea;
  le versioni precedenti alla 0.5.0 aprono il file ma rimettono quei testi accanto alla linea
- Un collegamento tra porte distanti pochi pixel è diritto, non gira più attorno alle icone
- MCP: `delete` risponde con tipo, nome e id di ciò che ha eliminato; `save_file` anche nell'app,
  solo per il file aperto, con un'opzione nel menu AI spenta all'inizio e una copia `.bak`

## Prossimi passi

Le attività aperte, chi le sta facendo e le priorità sono in [.ai/TASKS.md](../.ai/TASKS.md); lo
stato del progetto in [.ai/CURRENT_STATE.md](../.ai/CURRENT_STATE.md). Quando una funzione è fatta,
descrivila qui sopra, nella sezione giusta, con lo stesso stile.
