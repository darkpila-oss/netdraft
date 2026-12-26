# Manuale di NetDraft

NetDraft è un editor di diagrammi di rete libero e multipiattaforma (Windows, macOS, Linux). Serve a disegnare la rete e a tenere accanto a ogni oggetto le informazioni che contano: configurazioni, interfacce, indirizzi IP, file, link e relazioni. Dal disegno si ricavano inventari, controlli sugli IP e file per altri strumenti (Visio, draw.io, containerlab, GNS3, NetBox).

Questo manuale si apre anche dall'app con **Aiuto → Manuale utente** (`F1`).

## Installazione

### Windows

Scarica l'installer `NetDraft-…-Setup.exe` ed eseguilo. Gli installer per ora non sono firmati digitalmente: Windows SmartScreen può mostrare l'avviso "PC protetto". Scegli **Ulteriori informazioni → Esegui comunque**. In alternativa c'è la versione portatile in `.zip`: estrai la cartella e avvia `netdraft.exe`.

### macOS

Apri il file `.dmg` e trascina NetDraft in Applicazioni. L'app non è firmata da Apple, quindi macOS la blocca: apri l'app una prima volta, poi vai in **Impostazioni di Sistema → Privacy e sicurezza** e premi **Apri comunque**. Le volte successive si apre normalmente. Serve macOS 13 o successivo. Il pacchetto funziona sia sui Mac Intel sia su Apple Silicon.

### Linux

Scarica il file `.AppImage`, rendilo eseguibile e avvialo:

```
chmod +x NetDraft-*.AppImage
./NetDraft-*.AppImage
```

### Lingua dell'interfaccia

NetDraft parte nella lingua del sistema se è disponibile (italiano o inglese), altrimenti in inglese. Per sceglierla a mano usa **Visualizza → Lingua**. La nuova lingua vale dal riavvio successivo: NetDraft propone di riavviarsi subito e riapre il disegno corrente.

## L'interfaccia

![La finestra principale](images/main_it.png)

- **Barra dei menu**: File, Modifica, Disponi, Visualizza, Inserisci, Pagina, Formato, Dati, AI, Aiuto.
- **Barra degli strumenti**: annulla/ripeti, gli strumenti **Seleziona** (`V`), **Collega** (`C`) e **Testo** (`T`), lo zoom e i comandi più usati per disporre le forme.
- **Forme** (a sinistra): le librerie di forme, con ricerca. Trascina una forma sul foglio per aggiungerla.
- **Foglio** (al centro): la pagina corrente, con righelli e griglia. Le schede delle pagine sono sotto il foglio.
- **Proprietà / Formato / Livelli** (a destra): i dati dell'oggetto selezionato, il suo aspetto e i livelli della pagina.
- **Note / File e relazioni** (in basso a destra): le note dell'oggetto selezionato, i suoi file, i link e le relazioni con altri dispositivi.
- **Trova**: si apre con `Ctrl+F`.

Tutti i pannelli si possono spostare, affiancare, raggruppare a schede o staccare dalla finestra. Per riaprire un pannello chiuso usa il menu **Visualizza**.

### Muoversi nel foglio

- `Ctrl` + rotella del mouse: zoom avanti e indietro.
- **Visualizza → Adatta alla finestra** (`Ctrl+0`): mostra tutta la pagina. **Dimensioni reali** (`Ctrl+1`) torna al 100%.
- Tasto centrale del mouse, oppure `Spazio` + trascinamento: sposta la vista.

## Il primo disegno

1. Trascina un **Router** e uno **Switch** dal pannello Forme sul foglio.
2. Premi `C` (strumento **Collega**) e trascina dal router allo switch: il collegamento si aggancia ai punti di connessione delle due forme. Premi `V` per tornare a **Seleziona**.
3. Seleziona il router: nel pannello **Proprietà** scrivi etichetta, hostname, produttore, modello e IP di gestione.
4. Seleziona il collegamento: scrivi le interfacce alle due estremità (es. `Gi0/1`), la velocità e la VLAN. I nomi delle interfacce compaiono sul foglio vicino agli estremi.
5. Fai doppio clic sul router per aprire le **Note** e incolla la sua configurazione.
6. Salva con `Ctrl+S`. Il file ha estensione `.netd`.

Ogni modifica si annulla con `Ctrl+Z` e si ripete con `Ctrl+Y` (su Linux `Ctrl+Shift+Z`, su macOS `Cmd+Shift+Z`).

## Lavorare con le forme

### Selezionare e spostare

- Clic su una forma per selezionarla. `Ctrl`+clic aggiunge o toglie dalla selezione. Trascina sul foglio vuoto per selezionare con un rettangolo.
- Trascina per spostare. Con **Formato → Aggancia alla griglia** (`Ctrl+Shift+;`) le forme si allineano alla griglia.
- Le frecce spostano la selezione di un passo di griglia, `Shift`+freccia di cinque passi, `Alt`+freccia di un pixel.
- Le **guide dinamiche** (Visualizza → Guide dinamiche) mostrano linee di aggancio ai bordi e ai centri delle forme vicine mentre trascini.
- I **righelli** e le **guide** (Visualizza → Righelli, Guide): trascina da un righello verso il foglio per creare una guida. Le forme si agganciano alle guide.

### Ridimensionare, ruotare, copiare

- Trascina le maniglie per ridimensionare. Gli angoli mantengono le proporzioni; con `Shift` il ridimensionamento è libero. Sopra una maniglia il puntatore del mouse diventa una freccia di ridimensionamento (o una freccia circolare sulla maniglia di rotazione sopra la forma).
- **Disponi → Ruota o capovolgi**: ruota di 90° a destra (`Ctrl+R`) o a sinistra (`Ctrl+L`), capovolgi in orizzontale (`Ctrl+H`) o in verticale (`Ctrl+J`).
- Taglia `Ctrl+X`, copia `Ctrl+C`, incolla `Ctrl+V`, **incolla nella stessa posizione** `Ctrl+Shift+V`, **duplica** `Ctrl+D`. Le copie portano con sé note e campi.
- **Disponi → Blocca posizione e dimensione** (`Ctrl+Shift+K`): la forma non si sposta più per errore. Sul foglio compare un lucchetto.

### Menu del tasto destro

Clic destro su una forma, un collegamento o una casella di testo apre un menu con i comandi principali: **Modifica note…** (o **Modifica testo…** su una casella di testo), taglia, copia, incolla, duplica ed elimina, **Ordine**, **Allinea** (con due o più forme selezionate), **Ruota o capovolgi**, **Raggruppa** e **Separa**, **Blocca posizione e dimensione**, copia e incolla formato, **Punti di connessione della forma…**, **File e relazioni** e **Proprietà**. Il clic destro su un oggetto non selezionato lo seleziona; su uno già selezionato mantiene tutta la selezione, così i comandi agiscono su tutti gli oggetti selezionati.

Clic destro su un punto vuoto della pagina per incollare, selezionare tutto, aggiungere lì una casella di testo o un fumetto, oppure per lo zoom.

### Disporre

Nel menu **Disponi** e nella barra degli strumenti:

- **Allinea** a sinistra, al centro, a destra, in alto, al centro verticale, in basso (`Ctrl+Alt`+frecce per i lati).
- **Distribuisci** in orizzontale o in verticale con spazi uguali.
- **Ordine**: porta in primo piano (`Ctrl+Shift+F`), avanti, indietro, in secondo piano (`Ctrl+Shift+B`).
- **Raggruppa** (`Ctrl+G`) e **Separa** (`Ctrl+Shift+G`). I gruppi si possono annidare: il primo clic seleziona il gruppo, il secondo la forma al suo interno.
- **Stessa dimensione**: stessa larghezza, altezza o dimensione dell'ultima forma cliccata.
- **Spaziatura…**: mette le forme selezionate a una distanza precisa tra loro.
- **Disposizione automatica** (`Ctrl+Shift+L`): dispone la selezione, o tutta la pagina, a livelli: Internet, firewall, router, switch, host. Poi sistema anche le etichette dei collegamenti.
- **Disponi etichette dei collegamenti**: sposta le etichette e i nomi delle interfacce dei collegamenti selezionati (o dei collegamenti dei dispositivi selezionati, o di tutta la pagina) in modo che non si coprano tra loro e non coprano dispositivi, testi o altre linee. Un'etichetta può finire sulla linea o accanto; se i dispositivi sono così vicini che i testi non stanno lungo la linea, anche sopra, sotto o di fianco alle icone. Si annulla con `Ctrl+Z`.

## Collegamenti

- Con lo strumento **Collega** (`C`) trascina da un dispositivo a un altro. Se rilasci su un punto di connessione, il collegamento si aggancia lì; altrimenti si aggancia al lato più comodo.
- Per ricollegare un estremo, seleziona il collegamento e trascina l'estremo su un'altra forma o su un'altra porta.
- Nel pannello **Formato** scegli il tipo di linea: **ad angolo retto** (predefinita, gira intorno alle forme), **diritta** o **curva**. Puoi cambiare colore, spessore, motivo (continua, tratteggiata, punteggiata, tratto-punto) e le frecce di inizio e fine.
- **Pieghe**: sulle linee ad angolo retto trascina un tratto per spostarlo; sulle altre trascina il punto a metà di un tratto per creare una piega. Doppio clic su una piega per toglierla. **Ripristina percorso** nel pannello Formato torna al percorso automatico.
- L'etichetta del collegamento si può trascinare dove serve. Il riquadro bianco si adatta al testo, quindi anche le etichette lunghe si leggono per intero.
- I nomi delle interfacce stanno accanto alla linea, vicino agli estremi. **Disponi → Disponi etichette dei collegamenti** li allontana se si sovrappongono; **Ripristina percorso** li riporta al posto predefinito.
- **Visualizza → Salti di linea** disegna un piccolo arco dove due linee si incrociano.
- **Visualizza → Nomi delle interfacce sui collegamenti** mostra o nasconde i nomi delle interfacce vicino agli estremi.

## Testo, contenitori e fumetti

- **Casella di testo**: strumento **Testo** (`T`) e clic sul foglio, oppure **Inserisci → Casella di testo**. Doppio clic per modificarla.
- **Contenitore** (**Inserisci → Contenitore**, `Ctrl+Shift+R`): una cornice con titolo per una VLAN, un rack, una sede o una zona. Se hai delle forme selezionate, le racchiude. Spostando il contenitore si sposta anche il suo contenuto.
- **Fumetto con testo** (Inserisci): un riquadro di testo in evidenza, da mettere dove serve.
- Dal pannello Note, **Mostra nella pagina** mette sul foglio un fumetto con il testo di una nota, che segue l'oggetto quando lo sposti.
- Nel pannello **Formato** imposti carattere, dimensione, grassetto, corsivo, allineamento, riempimento e contorno.
- **Formato → Copia formato** (`Ctrl+Shift+C`) e **Incolla formato** (`Ctrl+Shift+P`) copiano l'aspetto da un oggetto all'altro.
- **Formato → Tema** ricolora tutta la pagina in un passo (Ardesia, Oceano, Foresta, Grafite, Contrasto elevato).

## Forme da disegno e linee

Oltre ai dispositivi puoi disegnare forme classiche, come in un programma di disegno vettoriale: per evidenziare una zona, fare uno schema o aggiungere una freccia.

- **Forma** (`S`, il pulsante con la freccina nella barra): scegli la forma dal menu (rettangolo, rettangolo arrotondato, ellisse, triangolo, triangolo rettangolo, rombo, parallelogramma, trapezio, pentagono, esagono, ottagono, stella, freccia, freccia doppia, gallone, croce, cilindro, documento, nuvola) e trascina sul foglio. `Ctrl` fa un quadrato o un cerchio, `Maiusc` disegna dal centro, `Alt` ignora la griglia. Un semplice clic mette la forma con la misura predefinita. Scorciatoie rapide: `R` rettangolo, `E` ellisse.
- **Linea** (`L`): trascina da un punto all'altro; con `Ctrl` va a scatti di 15°.
- **Spezzata** (`B`): un clic per ogni vertice; doppio clic, `Invio` o clic destro per finire. Un clic sul primo vertice chiude un **poligono**. `Backspace` toglie l'ultimo vertice, `Esc` finisce.
- **Matita** (`P`): disegna a mano libera; la linea viene ammorbidita. Se finisci dove hai iniziato la forma si chiude.
- Le stesse forme sono in **Inserisci → Forma** e **Inserisci → Linea**.
- Doppio clic su una forma per scriverci un testo dentro (centrato). Le linee non hanno testo.
- Su linee e poligoni trascina un vertice per spostarlo (`Ctrl`: scatti di 15°); doppio clic su un lato aggiunge un vertice, doppio clic su un vertice lo toglie.
- **Disponi → Ruota o capovolgi** (`Ctrl+R`, `Ctrl+L`, `Ctrl+H`, `Ctrl+J`) vale anche per le forme, a passi di 90°; le maniglie le ridimensionano.
- **Ordine**: forme e dispositivi stanno nello stesso ordine. **Porta in fondo** mette una forma dietro dispositivi e collegamenti: comodo per colorare una zona sotto la rete.

### Riempimento e contorno

Nel pannello **Formato**, sezione **Riempimento e contorno**, come in Inkscape:

- **Riempimento** e **Contorno** hanno ognuno il suo colore; **Nessun colore** li toglie (forma vuota, o forma senza bordo).
- **Opacità riempimento** e **Opacità contorno** (0–100%) li rendono trasparenti, per lasciar vedere cosa c'è sotto.
- **Spessore** e **Motivo** del contorno (continuo, tratteggiato, punteggiato, tratto-punto).
- Per le forme, **Forma** cambia il tipo (per esempio da rettangolo a esagono) mantenendo colori e testo.
- Per le linee, **Inizio** e **Fine** mettono una freccia, una freccia aperta o un punto; **Chiusa** unisce l'ultimo punto al primo; **Curva** disegna una curva morbida tra i punti.
- La forma o la linea successiva prende l'aspetto dell'ultima che hai formattato.

Riempimento, contorno e opacità valgono anche per **contenitori**, caselle di testo e fumetti: seleziona il contenitore (clic sulla cornice o sul titolo) e cambia i colori nel pannello Formato.

Le forme si esportano in draw.io (con le forme equivalenti) e in Visio (come geometria); riaprendo il file in NetDraft tornano uguali. Gli assistenti AI le disegnano con gli strumenti `add_shape` e `add_line`. Con `add_text` scrivono testi liberi, in un riquadro largo quanto serve o della larghezza richiesta, e con `update_text` cambiano testo, posizione, dimensioni e colore di testi, contenitori e forme.

## Pagine, livelli e stampa

![Pagine e livelli](images/pages_it.png)

### Pagine

- Un file può contenere più pagine, con le schede sotto il foglio. Il pulsante `+` aggiunge una pagina; doppio clic sulla scheda per rinominarla; clic destro per le altre opzioni.
- Menu **Pagina**: nuova pagina (`Ctrl+Shift+Ins`), rinomina, elimina, sposta a sinistra o a destra, pagina precedente (`Ctrl+PgUp`) e successiva (`Ctrl+PgDown`).
- **Pagine di sfondo**: una cornice, un cartiglio o un logo disegnati una volta e mostrati dietro le pagine che li usano. Creane una con **Pagina → Nuova pagina di sfondo**, poi assegnala con **Pagina → Sfondo…**.
- **Rimando a un'altra pagina** (Inserisci): un'etichetta a freccia che porta a un'altra pagina con un doppio clic. Sull'altra pagina compare l'etichetta corrispondente per tornare.
- **Pagina → Imposta pagina…**: formato del foglio (A4, A3, Letter, Tabloid o adatta al disegno) e orientamento.
- **Pagina → Mappa di sfondo…**: una mappa OpenStreetMap sotto la pagina, vedi sotto.

### Mappa di sfondo (OpenStreetMap)

Per una rete geografica (WAN, sedi, collegamenti tra città) puoi mettere una mappa OpenStreetMap sotto il disegno. È un'opzione: è spenta finché non la attivi, e senza mappa NetDraft non si collega a internet.

1. **Pagina → Mappa di sfondo…** e spunta **Mostra una mappa OpenStreetMap sotto questa pagina**.
2. Nel campo di ricerca scrivi un luogo (città, indirizzo, "Milano", "Via Roma 1, Torino") e premi **Cerca**: scegli il risultato giusto dall'elenco. Puoi anche scrivere direttamente le **coordinate**, per esempio `45.4642, 9.1900`, `45,4642; 9,19`, `45.46N 9.19E` o `45°27'51"N 9°11'24"E`.
3. **Livello di zoom della mappa**: la scala con la vista al 100% (3 mostra un continente, 12 una città, 17 una via). La ricerca lo propone da sola in base alla grandezza del luogo.
4. **Intensità della mappa**: abbassala per sbiadire la mappa e far risaltare la rete.

Il luogo scelto va al centro della vista attuale. Quando una pagina ha la mappa, in basso a sinistra sul foglio compare la **barra della mappa**: con **−**, **+** o il cursore regoli lo zoom della mappa guardando il risultato (la mappa si ingrandisce o si riduce attorno al centro della vista, la rete resta dov'è), con **Intensità** la sbiadisci, e **…** riapre la finestra della mappa.

La mappa segue lo zoom della vista e ogni pagina ha la sua (anche una pagina di sfondo può averne una, condivisa dalle pagine che la usano). Le modifiche si annullano con `Ctrl+Z`.

**Visualizza → Mappe online** è l'interruttore generale: spento, nessuna tessera viene scaricata e le pagine con mappa mostrano solo l'avviso in basso a destra. Si accende da solo quando attivi una mappa dalla finestra.

Nel file `.netd` vengono salvate solo coordinate, zoom, posizione e intensità della mappa, non le immagini. Stampa, PDF, PNG e SVG contengono invece l'immagine della mappa, con la scritta "© OpenStreetMap contributors" come chiede la licenza dei dati. Prima di stampare o esportare NetDraft aspetta qualche secondo che arrivino le tessere mancanti.

Le tessere vengono scaricate solo per la zona che stai guardando, al massimo due alla volta, e restano in una cache sul computer. I server di OpenStreetMap sono gestiti da volontari, che non permettono scaricamenti in massa né l'uso offline. Per un uso intenso, in **Server della mappa (avanzate)** puoi indicare un altro server di tessere (indirizzo con `{z}`, `{x}` e `{y}`), la sua attribuzione e un altro servizio di ricerca compatibile con Nominatim.

### Livelli

Nel pannello **Livelli** ogni pagina ha i suoi livelli. Per ciascuno puoi decidere se è visibile (**Mostra**), bloccato (**Blocca**: le forme non si possono selezionare né spostare), stampato (**Stampa**) e se è quello **attivo**, dove vanno le nuove forme. **Sposta qui la selezione** mette gli oggetti selezionati nel livello evidenziato.

### Stampa ed esportazione PDF

**File → Stampa** (`Ctrl+P`) stampa tutte le pagine. **File → Esporta → PDF (tutte le pagine)** (`Ctrl+Shift+E`) crea un PDF con una pagina per ogni pagina del disegno. I livelli con **Stampa** disattivato non compaiono.

## Dati di rete

![Proprietà, interfacce e ricerca](images/data_it.png)

### Proprietà del dispositivo

Nel pannello **Proprietà** di un dispositivo trovi etichetta, hostname, produttore, modello e IP di gestione, poi:

- **Interfacce**: una tabella con nome, indirizzo IP con maschera (es. `192.168.10.1/24`), VLAN e descrizione.
- **Campi personalizzati**: i tuoi campi, come numero di serie, rack o contratto. Sono inclusi nella ricerca e nelle esportazioni.

L'etichetta può stare **su più righe**, per esempio il nome sopra e l'indirizzo IP sotto: nel campo **Etichetta** premi `Shift+Invio` per andare a capo e `Invio` per confermare. Così i nomi lunghi occupano meno spazio e i dispositivi possono stare più vicini. Gli assistenti AI ottengono lo stesso risultato mettendo un a capo nell'etichetta.

Per un collegamento trovi etichetta, interfaccia di origine e di destinazione, velocità e VLAN.

### Trova

`Ctrl+F` apre il pannello **Trova**: cerca in etichette, campi, interfacce, IP, note, file, link e relazioni di tutte le pagine. Doppio clic su un risultato per andare all'oggetto.

### Menu Dati

- **Importa da CSV…**: crea una nuova pagina da un elenco di dispositivi esportato da Excel o da un inventario. Il file dei dispositivi ha una riga per dispositivo, con colonne come `name, type, hostname, vendor, model, ip`; le altre colonne diventano campi personalizzati. Il file dei collegamenti (facoltativo) ha le colonne `from, to, fromIf, toIf, speed, vlan`, con i nomi dei dispositivi. La pagina viene disposta in automatico.
- **Esporta inventario (CSV)…**: dispositivi (con i campi personalizzati come colonne), collegamenti e indirizzi IP.
- **Controlla indirizzi IP…**: trova gli IP duplicati, anche tra pagine diverse, e quelli non validi.

## Note, file e relazioni

### Note

![Note in Markdown](images/notes_it.png)

Ogni dispositivo e collegamento può avere più note con titolo, ciascuna in una scheda: configurazione, runbook, contatti, numeri di serie. Fai doppio clic su un oggetto, o usa **Disponi → Modifica note…** (`Ctrl+Shift+N`).

- **Aggiungi**, **Rinomina**, **Elimina** gestiscono le schede.
- **Importa…** crea una nota da un file di testo, per esempio una running-config salvata. **Esporta…** salva la nota come file.
- **Anteprima** (`Ctrl+Shift+M`) mostra la nota formattata in Markdown: titoli (`# Titolo`), grassetto (`**testo**`), elenchi (`- voce`), tabelle, link e blocchi di codice. Le configurazioni incollate senza Markdown restano leggibili. L'anteprima non carica immagini da file o dalla rete, e i link seguono le stesse regole dei link allegati.
- **Mostra nella pagina** mette la nota sul foglio in un fumetto.
- Sul foglio un'icona a forma di foglio indica gli oggetti che hanno note.

### File e link

![File e relazioni](images/files_it.png)

Nel pannello **File e relazioni**, scheda **File e link**:

- **Aggiungi file…** conserva un file dentro il disegno: un backup di configurazione, una scheda tecnica, una foto. Puoi anche trascinare i file dal desktop nel pannello. Per i file sopra i 20 MB NetDraft chiede conferma, perché appesantiscono il disegno.
- **Aggiungi link…** collega una pagina web o un file su una condivisione.
- Doppio clic per aprire un file o un link con il programma predefinito. **Salva con nome…** estrae un file.
- Per sicurezza (un disegno può arrivare da altri): i link web (`https://`, `http://`, `mailto:`) si aprono subito, gli altri (file locali, condivisioni di rete, altri programmi) solo dopo aver confermato l'indirizzo completo. Programmi, script, pagine web e documenti che possono contenere macro (`.exe`, `.bat`, `.ps1`, `.sh`, `.html`, `.docm`, `.doc`, `.xls`…) non si aprono con il doppio clic, e nemmeno i file binari di tipo sconosciuto: usa **Salva con nome…** e controllali prima. Un file di testo senza estensione o con un'estensione non riconosciuta (per esempio `running-config`) si apre come copia `.txt`. Le copie temporanee dei file aperti vengono cancellate alla chiusura di NetDraft.

### Relazioni

Nella scheda **Relazioni** colleghi logicamente due dispositivi senza un cavo: "dipende da", "protetto da", "alimentato da", "gestito da", "con backup su", "ridondante con", "ospitato su", "parte di", oppure un tipo scritto da te. Sotto la tabella compaiono le relazioni che altri dispositivi hanno verso quello selezionato. Sul foglio le relazioni sono frecce tratteggiate viola; **Visualizza → Relazioni tra dispositivi** le mostra o le nasconde.

## Le librerie di forme

NetDraft include la libreria **Rete generica**, con 129 forme pronte divise in gruppi: rete (router, switch, modem, ONT, bilanciatori, patch panel…), sicurezza, wireless, server (web, database, DNS, DHCP, posta, directory, backup, virtualizzazione, container…), storage e data center (NAS, SAN, rack, UPS, PDU…), dispositivi utente (PC, portatili, smartphone, stampanti, telecamere…), voce e video, cloud e servizi, IoT e industria, luoghi (edifici, sedi, data center). Il disegno di esempio `examples/company-network.netd` le usa in una piccola rete aziendale.

### Cercare e organizzare

- La casella di ricerca del pannello Forme cerca in nome, gruppo, parole chiave, descrizione e metadati. Ogni parola deve corrispondere. Usa `campo:valore` per i metadati, per esempio `vendor:aruba`, `group:wan` o `lib:aws`.
- Il menu a tendina sceglie una libreria o **Tutte le librerie**.
- Le forme sono organizzate in librerie e gruppi. Trascina le forme tra i gruppi per riorganizzarle; clic destro per creare, rinominare o eliminare un gruppo.
- Doppio clic su una forma, o clic destro → **Proprietà della forma…**: nome, gruppo, parole chiave, descrizione e metadati. I metadati vengono copiati nei campi del dispositivo quando trascini la forma sul foglio.

### I miei gruppi

![I miei gruppi nel pannello Forme](images/groups_it.png)

In cima al pannello Forme c'è **I miei gruppi**: gruppi creati da te, con le forme che usi di più, prese da qualsiasi libreria.

- Crea un gruppo con il pulsante **+** accanto a **Importa…**, oppure trascina una forma su **I miei gruppi**: NetDraft chiede il nome del nuovo gruppo.
- Trascina una forma da una libreria su uno dei tuoi gruppi per aggiungerla. La forma resta anche nella sua libreria. Puoi trascinare anche un gruppo intero di una libreria: diventa un tuo gruppo con lo stesso nome.
- Trascina le forme da un tuo gruppo all'altro per spostarle, e i gruppi in su o in giù per cambiarne l'ordine.
- Clic destro su una forma → **Aggiungi a un mio gruppo** fa lo stesso senza trascinare, anche con più forme selezionate. Su un tuo gruppo, clic destro per rinominarlo o eliminarlo; **Togli da…** toglie una forma dal gruppo. Le forme restano sempre nelle loro librerie.
- I tuoi gruppi sono salvati sul tuo computer (`personal-groups.json` nella cartella dati di NetDraft) e valgono per tutti i disegni. Nel menu a tendina, **I miei gruppi** mostra solo quelli.

### Aggiungere le tue forme

Con **Importa…** nel pannello Forme aggiungi:

- immagini **SVG, PNG, JPG, EMF o WMF**: ognuna diventa una forma nella libreria **Le mie forme**;
- **stencil Visio** `.vssx` (Visio 2013 e successivi) e `.vss` (versioni precedenti): ogni master diventa una forma, in una libreria con il nome del file. Anche le forme disegnate come immagini EMF/WMF, comuni negli stencil dei produttori, diventano forme vettoriali.

Le forme usate in un disegno vengono salvate dentro il file `.netd`, così il disegno si apre uguale anche su un altro computer. Le librerie utente stanno nella cartella dati di NetDraft, nella sottocartella `libraries`.

### Punti di connessione

![Editor dei punti di connessione](images/ports_it.png)

Per uno switch o un patch panel puoi mettere un punto di connessione su ogni porta disegnata. Seleziona il dispositivo e scegli **Disponi → Punti di connessione della forma…**, oppure clic destro sulla forma nella libreria → **Punti di connessione…**.

- Clic su una porta dell'immagine per aggiungere un punto. Trascina per spostarlo (`Shift`: in linea retta), frecce per spostarlo di poco, `Canc` per rimuoverlo, doppio clic per dargli un nome (es. `Gi1/0/1`).
- **Fila di porte…**: posiziona la prima e l'ultima porta di una fila, selezionale entrambe (`Ctrl`+clic) e NetDraft riempie le porte intermedie con nomi numerati (prefisso, primo numero, passo; passo 2 per porte pari o dispari).
- **Ordina** numera i punti dall'alto in basso e da sinistra a destra; **Predefiniti** torna a un punto al centro di ogni lato.

Tutti i dispositivi con quella forma si adeguano. Quando colleghi un cavo a una porta con nome, il nome diventa l'interfaccia del collegamento.

## Importare ed esportare

Dal menu **File → Esporta**:

| Formato | Cosa contiene |
|---|---|
| Pagina corrente come PNG / SVG (`Ctrl+E`) | Un'immagine della pagina |
| Tutte le pagine come PNG / SVG | Un'immagine per pagina, in una cartella |
| PDF (tutte le pagine) (`Ctrl+Shift+E`) | Un PDF multipagina |
| Tutte le note in Markdown | Tutte le note di dispositivi e collegamenti in un unico documento |
| Tutte le note come file | Un file di testo per nota, per esempio una configurazione per dispositivo |
| draw.io / diagrams.net | Si apre in draw.io; campi e note tornano se reimporti il file in NetDraft |
| Visio (.vsdx) | Dispositivi come immagini con dati forma, collegamenti come connettori incollati |
| Topologia containerlab | Un laboratorio `.clab.yml` con un nodo per dispositivo e un link per cavo |
| Progetto GNS3 | Un progetto `.gns3` con la stessa topologia |
| Importazione NetBox (CSV) | File CSV per l'importazione in NetBox: sedi, produttori, ruoli, tipi, dispositivi, interfacce, IP, cavi |

Dal menu **File → Importa**:

- **draw.io / diagrams.net**: apre un file `.drawio` come nuovo disegno (anche compresso). Si apre anche direttamente con **File → Apri**.
- **Disegno Visio…**: apre un disegno Visio come nuovo disegno NetDraft, sia `.vsdx` (Visio 2013 e successivi) sia `.vsd` (Visio 2003–2010). Si apre anche direttamente con **File → Apri**. Arrivano pagine, pagine di sfondo, livelli, forme, testi e contenitori; i connettori incollati a due forme diventano collegamenti, e i dati forma (Shape Data) diventano campi, interfacce, link e note del dispositivo. Un disegno esportato da NetDraft in `.vsdx` torna con le forme originali. Le forme di Visio diventano forme salvate nel disegno; le immagini EMF/WMF non sono ancora supportate e vengono segnalate alla fine dell'importazione.
- **Dispositivi e collegamenti da CSV…**: come **Dati → Importa da CSV…**.

Note sulle esportazioni:

- **containerlab**: controlla `kind` e immagini prima del deploy.
- **GNS3**: switch, NAT e VPCS sono nodi nativi; gli altri dispositivi diventano nodi QEMU a cui assegnare un'immagine in GNS3.
- **NetBox**: importa i file nell'ordine numerato (da 1 a 8) con **Import** in ciascun elenco di NetBox; il file `README.txt` nella cartella spiega i dettagli.
- **Visio**: il file è stato verificato con LibreOffice; segnala eventuali differenze in Visio.

## Assistenti AI (MCP)

![Collegare un assistente AI](images/ai_it.png)

NetDraft parla MCP (Model Context Protocol): Claude e altri assistenti AI possono disegnare e modificare la rete, scrivere note e configurazioni, creare relazioni, riordinare il layout, leggere l'inventario, controllare gli IP e guardare la pagina.

### Dentro l'app aperta

1. Attiva **AI → Consenti agli assistenti AI di usare NetDraft**. Nella barra di stato compare "AI: pronto sulla porta 47800".
2. Apri **AI → Collega un assistente AI…** e copia la configurazione per il tuo assistente: Claude Code, Claude Desktop, VS Code, Cursor o altri.
3. Chiedi all'assistente, per esempio: "aggiungi due switch di accesso collegati al core e documenta le VLAN nelle note".

Le modifiche compaiono dal vivo e ognuna si annulla con `Ctrl+Z`. Di norma il server ascolta solo su `127.0.0.1`: possono collegarsi solo i programmi di questo computer. La porta si cambia nella stessa finestra.

### Sola lettura o anche modifica

Nella sezione **Accesso** ci sono due token:

- **Token sola lettura**: l'assistente può guardare il disegno, cercare, leggere l'inventario, controllare gli IP, vedere la pagina e selezionare oggetti, ma non può modificare nulla né scrivere file. Utile per un'analisi senza rischi.
- **Token completo**: l'assistente può anche aggiungere, modificare ed eliminare.

**Le configurazioni qui sotto danno** sceglie quale token mettere nelle configurazioni da copiare. Con **I programmi di questo computer senza token possono solo leggere** anche gli assistenti sullo stesso PC sono in sola lettura, a meno che non mandino il token completo. Senza l'app aperta, `netdraft-mcp --read-only` lavora sui file in sola lettura.

Gli assistenti non possono scrivere file dove vogliono: lo strumento `export` scrive solo nella cartella **Documenti/NetDraft AI** (indicata nella finestra), e il file aperto lo salvi tu. Se vuoi che possa salvarlo anche l'assistente, attiva **AI → Consenti agli assistenti di salvare il file aperto** (spento all'inizio): lo strumento `save_file` salva solo quel file, solo con accesso completo e solo se lo hai già salvato una volta. Prima del primo salvataggio dell'assistente la tua versione viene copiata accanto, con `.bak` aggiunto al nome (sostituisce un eventuale `.bak` precedente); un tuo `Ctrl+S` fa ripartire da lì.

Un programma che non manda il token è accettato solo se si presenta come `localhost`/`127.0.0.1` e non arriva da una pagina web: un sito aperto nel browser non può pilotare NetDraft.

### Da un altro computer della rete

Un assistente o un LLM locale che gira su un altro PC o su un server della tua rete può pilotare NetDraft:

1. In **AI → Collega un assistente AI…** spunta **Consenti il collegamento agli assistenti su altri computer della rete** e chiudi la finestra.
2. Le configurazioni nelle schede usano ora l'indirizzo di questo computer (per esempio `http://192.168.1.20:47800/mcp`) e il token del livello scelto: copiale sul computer dell'assistente. Chi non manda il token (`Authorization: Bearer …`) viene rifiutato.
3. Per Claude Desktop sull'altro computer serve NetDraft installato anche lì: il ponte si usa con `netdraft-mcp --connect http://192.168.1.20:47800/mcp` e il token nella variabile d'ambiente `NETDRAFT_TOKEN` (la configurazione copiata la mette già in `"env"`; `--token <token>` funziona ancora, ma resta visibile nell'elenco dei processi).

**Consentito da** limita gli indirizzi ammessi: vuoto vale per gli indirizzi privati (10.x, 172.16–31.x, 192.168.x, 100.64.x di Tailscale) e link-local; puoi scrivere sottoreti o indirizzi separati da virgole (`192.168.1.0/24, 10.0.0.5`) oppure `*` per qualsiasi indirizzo. **Nuovo token** invalida quello vecchio. La connessione non è cifrata: usala su reti di cui ti fidi, oppure attraverso una VPN come WireGuard o Tailscale. La prima volta il firewall del sistema può chiedere di consentire NetDraft.

### Senza aprire l'app

Il programma `netdraft-mcp` (incluso negli installer) lavora direttamente sui file `.netd`, con gli stessi strumenti più `open_file`, `save_file` e `new_drawing`. Con `netdraft-mcp --connect` fa invece da ponte verso l'app aperta, per gli assistenti che sanno solo lanciare un comando (come Claude Desktop). Nell'AppImage e su macOS si usa `netdraft --mcp` al posto di `netdraft-mcp`. Con `--root <cartella>` apre, salva ed esporta solo dentro quella cartella: la configurazione proposta da **AI → Collega un assistente AI…** usa **Documenti/NetDraft AI**; per lavorare su disegni altrove cambia la cartella. Con `--read-only` lo strumento `open_file` è disponibile solo insieme a `--root`.

## Scorciatoie da tastiera

| Tasti | Azione |
|---|---|
| `Ctrl+N` / `Ctrl+O` / `Ctrl+S` | Nuovo, apri, salva |
| `Ctrl+Z` / `Ctrl+Y` (`Ctrl+Shift+Z`) | Annulla, ripeti |
| `V` / `C` / `T` | Strumenti Seleziona, Collega, Testo |
| `S` / `R` / `E` | Forma (quella scelta), rettangolo, ellisse |
| `L` / `B` / `P` | Linea, spezzata, matita |
| `Ctrl+X` / `Ctrl+C` / `Ctrl+V` | Taglia, copia, incolla |
| `Ctrl+Shift+V` / `Ctrl+D` | Incolla nella stessa posizione, duplica |
| `Canc` | Elimina |
| `Ctrl+A` | Seleziona tutto |
| Frecce (`Shift`, `Alt`) | Sposta di un passo (×5, 1 pixel) |
| `Ctrl+G` / `Ctrl+Shift+G` | Raggruppa, separa |
| `Ctrl+Shift+F` / `Ctrl+Shift+B` | Porta in primo piano, in secondo piano |
| `Ctrl+Alt`+frecce | Allinea a sinistra, destra, in alto, in basso |
| `Ctrl+R` / `Ctrl+L` | Ruota a destra, a sinistra |
| `Ctrl+H` / `Ctrl+J` | Capovolgi in orizzontale, in verticale |
| `Ctrl+Shift+K` | Blocca posizione e dimensione |
| `Ctrl+Shift+L` | Disposizione automatica |
| `Ctrl+Shift+R` | Contenitore |
| `Ctrl+Shift+C` / `Ctrl+Shift+P` | Copia formato, incolla formato |
| `Ctrl+Shift+;` | Aggancia alla griglia |
| `Ctrl+Shift+N` | Modifica note |
| `Ctrl+Shift+M` | Anteprima Markdown delle note |
| `Ctrl+F` | Trova |
| `Ctrl+0` / `Ctrl+1` | Adatta alla finestra, dimensioni reali |
| `Ctrl` + rotella | Zoom |
| `Spazio` + trascinamento | Sposta la vista |
| `Ctrl+Shift+Ins` | Nuova pagina |
| `Ctrl+PgUp` / `Ctrl+PgDown` | Pagina precedente, successiva |
| `Ctrl+E` / `Ctrl+Shift+E` | Esporta immagine, esporta PDF |
| `Ctrl+P` | Stampa |
| `F1` | Questo manuale |

Su macOS usa `Cmd` al posto di `Ctrl`.

## Il file .netd

Un disegno NetDraft è un file `.netd` in formato JSON leggibile, che contiene pagine, livelli, dispositivi, collegamenti, note, file allegati (codificati nel file) e le forme non incluse in NetDraft. Si può mettere sotto controllo di versione (per esempio Git) e confrontare tra versioni. I file creati con versioni precedenti di NetDraft si aprono senza problemi; un file salvato da una versione più recente può non aprirsi in una più vecchia.

## Problemi comuni

- **Windows mostra "PC protetto"**: l'installer non è firmato. Scegli **Ulteriori informazioni → Esegui comunque**.
- **macOS dice che l'app non può essere aperta**: apri l'app una prima volta, poi vai in **Impostazioni di Sistema → Privacy e sicurezza** e premi **Apri comunque**.
- **L'assistente AI non si collega**: controlla che **AI → Consenti agli assistenti AI di usare NetDraft** sia attivo e che la porta nella configurazione dell'assistente sia la stessa della finestra **Collega un assistente AI**. Se la porta è occupata, scegline un'altra. Da un altro computer: controlla che **Rete locale** sia attiva, che il token sia quello attuale, che il suo indirizzo sia tra quelli consentiti e che il firewall lasci passare la porta.
- **Uno stencil Visio importa poche forme**: l'elenco delle forme saltate, con il motivo, compare alla fine dell'importazione. Di solito sono master con solo testo, o immagini nel formato EMF+ puro, che NetDraft non disegna.
- **La mappa di sfondo non compare**: controlla che **Visualizza → Mappe online** sia attivo e che il computer sia collegato a internet. Se un proxy o un firewall aziendale blocca `tile.openstreetmap.org`, chiedi di sbloccarlo o indica un altro server in **Pagina → Mappa di sfondo… → Server della mappa (avanzate)**.
- **Il disegno è diventato pesante**: controlla i file allegati nel pannello **File e relazioni** e sostituisci quelli grandi con un link.
