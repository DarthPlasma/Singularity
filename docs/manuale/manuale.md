# Introduzione

Singularity serve ad analizzare, calcolare e disegnare dati di laboratorio. I dati stanno in fogli a colonne, come in Origin, ma ogni colonna conosce la propria **unità di misura**: se moltiplichi una corrente per un tempo ottieni una carica, e se sommi volt e ampere il programma segnala l'errore.

Accanto ai fogli ci sono i grafici per le pubblicazioni, la statistica, i fit e le analisi elettrochimiche e cromatografiche: impedenza, voltammetria, cicli di batteria, Tafel, Butler-Volmer, picchi e tarature.

Questo manuale descrive la versione **{{version}}** per macOS, Windows e Linux.

> Le scorciatoie sono scritte per Windows e Linux. Sul Mac al posto di Ctrl si usa ⌘ Cmd.

## Un primo giro in cinque minuti

- **Importa i dati:** *File → Importa dati…*, scegli un file di testo, controlla l'anteprima e premi *Importa*.
- **Controlla le unità:** la riga *Unità* in cima al foglio deve dire `V`, `mA`, `h` e così via. Se manca, scrivila.
- **Calcola una colonna:** aggiungi una colonna (*Foglio → Aggiungi colonna*) e nella riga *F(x)=* scrivi per esempio `integ(B, A)`.
- **Disegna:** seleziona le colonne Y e scegli *Grafico → Linea*.
- **Salva:** *File → Salva* mette fogli, grafici e analisi in un solo file `.sgp`.

# Installazione

I file si scaricano dalla pagina delle release su GitHub: `github.com/DarthPlasma/Singularity/releases`.

## macOS

Scarica `Singularity-v{{version}}-macos.dmg`, aprilo e trascina **Singularity** su **Applicazioni**. Servono un Mac con processore Apple e macOS 26 o successivo.

L'app non è firmata da Apple, quindi al primo avvio macOS la blocca. Apri **Impostazioni di Sistema → Privacy e sicurezza** e premi **Apri comunque**.

## Windows

Scarica `Singularity-v{{version}}-windows.zip`, estrailo in una cartella e avvia **Singularity.exe**. Se compare SmartScreen, scegli *Ulteriori informazioni* e poi *Esegui comunque*.

## Linux

Scarica `Singularity-v{{version}}-linux-x86_64.AppImage`, rendilo eseguibile e aprilo:

`chmod +x Singularity-v{{version}}-linux-x86_64.AppImage`

Il pacchetto è costruito su Ubuntu 22.04 a 64 bit: serve un sistema almeno altrettanto recente.

## Lingua, separatore decimale e tema

- **Lingua:** *Impostazioni → Lingua* offre italiano, inglese, francese, tedesco, spagnolo e polacco. Il programma si riavvia. La prima volta usa la lingua del computer, se è tra queste, altrimenti l'inglese.
- **Virgola o punto:** *Impostazioni* ha due scelte separate, una per i fogli e una per i grafici.
- **Tema:** *Impostazioni → Tema* sceglie fra chiaro, scuro e come il sistema. Cambia subito, senza riavviare.
- **Grafici scuri:** con il tema scuro i grafici restano su fondo bianco. *Impostazioni → Tema → Grafici scuri sullo schermo* li mostra su fondo scuro, con i colori troppo scuri resi più chiari. Immagini esportate, layout e report in PDF restano sempre su bianco e con i colori scelti.

> Nelle formule e nei file di testo esportati il separatore decimale è sempre il punto.

# La finestra e il progetto

![La finestra principale: a sinistra il navigatore del progetto, al centro un foglio con colonne calcolate e il suo grafico.](finestra)

- **Navigatore del progetto**, a sinistra: elenca fogli, grafici, analisi, layout, note e preset. Un doppio clic apre l'elemento; il tasto destro lo rinomina o lo elimina.
- **Area centrale:** le finestre aperte. Il menu *Finestra* le affianca, le mette a cascata o a schede. Chiudere una finestra non cancella il suo contenuto.
- **Risultati**, in basso: i numeri di statistiche, fit e analisi, con l'ora.

## File del programma

| Estensione | Contenuto |
|---|---|
| `.sgp` | Il progetto intero: fogli, costanti, grafici, analisi, tarature, layout, note e preset |
| `.gsd` | Un preset di grafico o di layout, da portare in altri progetti |
| `.sgcal` | Una taratura cromatografica |

## Aprire e salvare

- *File → Progetti recenti* riapre gli ultimi dieci progetti aperti o salvati.
- Puoi anche **trascinare i file** sulla finestra: un progetto si apre, i dati si importano, un preset si aggiunge al progetto.
- **Copia automatica:** se ci sono modifiche non salvate, Singularity ne tiene una copia a parte, aggiornata circa ogni minuto (meno spesso con i progetti molto grandi). Il tuo file non viene toccato.

Se il programma si chiude all'improvviso, all'avvio successivo propone di **recuperare** la copia. Dopo il recupero, il progetto va salvato. Salvando, o chiudendo normalmente, la copia si elimina.

## Report in PDF

*File → Report in PDF…* raccoglie parti del progetto in un documento con pagine, figure e tabelle numerate, da stampare o allegare.

![A sinistra il contenuto e il suo ordine, a destra le pagine come verranno.](finestra-report)

1. In **Nel progetto** scegli che cosa mettere e premi *Aggiungi*: grafici, layout, analisi, fogli, note e quanto scritto nel riquadro *Risultati* da quando il progetto è aperto. La prima volta trovi già una proposta.
2. In **Nel report** cambi l'ordine con *Su* e *Giù*, e aggiungi titoli di sezione, testi e pagine nuove.
3. Seleziona una voce per cambiarne didascalia e larghezza. **Due figure a metà pagina**, una dopo l'altra, stanno affiancate.
4. Premi *Esporta PDF…*

- **Fogli:** scegli le colonne, quante righe al massimo (di solito 30) e le cifre. Una tabella larga continua sotto, ripetendo la prima colonna. Le righe filtrate non ci sono; i valori esclusi sono barrati.
- **Analisi:** scegli le figure, per esempio Nyquist e Bode, e se mettere la tabella dei risultati con gli errori.
- **Modalità tabella** della cromatografia: crea prima il foglio con i risultati e aggiungi quello.

![Una pagina del report.](pagina-report)

Le scelte restano nel progetto. Se i dati cambiano, riapri la finestra ed esporta di nuovo: grafici, fogli e analisi sono sempre quelli del momento. Solo i testi presi dal riquadro *Risultati* restano com'erano.

## Note di testo

*Foglio → Nuova nota di testo* crea una pagina per appunti, salvata nel progetto.

## Versioni nuove

All'avvio, al massimo una volta al giorno, Singularity chiede a GitHub qual è l'ultima versione pubblicata. Se è più recente della tua lo dice, con un pulsante che apre la pagina da cui scaricarla. *Salta questa* evita di ripetere l'avviso. L'installazione resta a te: il programma non scarica niente da solo.

![L'avviso di una versione nuova.](versione)

- *Aiuto → Controlla aggiornamenti…* controlla subito.
- *Impostazioni → Avvisa se c'è una versione nuova* lo spegne.

Con la richiesta non parte nessun dato tuo né del progetto. Senza internet il programma funziona come sempre.

## Segnalare un problema

Il pulsante rosso con il punto esclamativo salva nella cartella `debug`, accanto al programma, lo stato (`.dmp`), il progetto (`.sgp`) e un'immagine della finestra. I file restano sul tuo computer e contengono i tuoi dati.

# I fogli

## Importare dati

*File → Importa dati…* legge file di testo (TXT, CSV, DAT) ed Excel (XLSX). Separatore e decimale si riconoscono da soli e si possono correggere.

![L'importazione: si scelgono colonne, ruoli e righe. La colonna non spuntata e le righe fuori dall'intervallo sono in grigio.](importa)

- Con la spunta scegli quali **colonne** importare.
- Il **ruolo** dice se una colonna è X, Y, Z, un errore o un'etichetta.
- **Nomi e unità** vengono letti dalle intestazioni come `E (V)`, `Ewe/V` o `freq_Hz`. Un doppio clic li corregge.
- **Righe di dati da… a** importa solo una parte del file.
- Con **più file** insieme, *Usa queste scelte anche per gli altri file* li importa senza altre domande. Un file fatto in modo diverso viene chiesto a parte.

### File Excel

Per un file `.xlsx` scegli il **foglio del file**; con una spunta importi anche gli altri. La tabella si trova da sola, anche se sopra ci sono titoli e note.

![Un foglio Excel con le unità sotto i nomi, celle vuote e una colonna di parole.](excel)

- Le **unità** si leggono accanto ai nomi, come `E (V)`, oppure nella riga sotto.
- Le **celle vuote** restano al loro posto e le colonne di parole diventano etichette.
- Le **formule** portano il loro valore, non la formula.
- **Date e ore** diventano secondi. Le date si contano dalla prima, che resta scritta nel commento della colonna.

I vecchi `.xls` e i file con password vanno prima salvati in Excel come `.xlsx`.

## Colonne

Ogni colonna ha un nome breve (`A`, `B`…), che si usa nelle formule, e quattro righe di intestazione: *Nome lungo*, *Unità*, *Commento* e *F(x)=*. Le colonne calcolate hanno lo sfondo giallo.

Il tasto destro sull'intestazione di una colonna apre il menu con grafici, ruolo, formula, unità, ordinamento e riempimento. *Proprietà colonna…* riunisce tutto in una finestra.

![Le proprietà di una colonna calcolata: sotto la formula c'è l'anteprima del risultato, con la sua unità.](colonna)

- **Riempi con questo valore**, con il tasto destro su una cella, copia quel valore nelle celle selezionate.
- **Riempi con numeri di riga** scrive 1, 2, 3… La stessa cosa si ottiene con la formula `i`.
- **Annulla e Ripeti** (Ctrl+Z) valgono per ogni foglio separatamente.

## Precisione dei numeri

Ogni colonna può contenere numeri in virgola mobile o interi con segno, da 16 a 128 bit. La scelta normale è *Double (64 bit)*, circa 16 cifre. I 128 bit ne tengono circa 31.

> Se riduci la precisione, le cifre perse nei dati scritti a mano non tornano aumentandola di nuovo: si può solo annullare la modifica.

## Celle che non sono numeri

Un calcolo può dare un numero complesso, una divisione per zero, un infinito o un risultato non definito. Queste celle sono colorate, e i grafici le saltano.

## Filtrare le righe

*Foglio → Filtra…*, anche con il tasto destro sulla colonna, mostra solo le righe che interessano: quelle con un valore maggiore di un numero, compreso tra due, uguale a un testo, vuoto, oppure con i valori spuntati in un elenco. Si possono filtrare più colonne: restano le righe che soddisfano tutte le condizioni.

![Un foglio con due filtri. I numeri di riga restano quelli del foglio, in blu; la barra sotto dice quante righe si vedono.](foglio-filtrato)

- Le righe nascoste restano nel foglio, ma **fuori da grafici, fit, statistiche e analisi**. Tolto il filtro tornano.
- Le **formule** le usano ancora, e quindi anche derivata, integrale, media mobile e normalizzazione. Per calcolare solo sulle righe che si vedono, usa *Copia in un foglio nuovo* nella barra sotto.
- Copiare, svuotare, riempire ed eliminare righe agisce solo su quelle che si vedono. *Ordina* e l'esportazione del foglio riguardano invece tutte le righe.
- Il filtro si aggiorna quando cambiano i dati, si salva con il progetto e si annulla con Ctrl+Z. Se cambi l'unità con una conversione, o l'elettrodo di riferimento, le righe scelte restano le stesse.

Per un'analisi già aperta, ripeti il fit dopo aver cambiato il filtro.

## Trovare e sostituire

*Modifica → Trova e sostituisci…* (Ctrl+F) apre una barra sotto il foglio. Invio passa alla cella successiva, Maiusc+Invio alla precedente, Esc chiude.

- **Cella intera:** la cella deve essere tutta uguale. Per i numeri conta il valore: `0,3` trova anche `0,30`. Con il campo vuoto si trovano le celle vuote, per esempio per riempirle con 0.
- **Solo nelle colonne selezionate:** seleziona le colonne prima di spuntarla.
- *Sostituisci tutto* si annulla con un solo Ctrl+Z.

Le colonne con una formula e le righe nascoste da un filtro non cambiano. Un numero che dopo la sostituzione non sarebbe più un numero resta com'era, e la barra lo dice.

## Unire due fogli

*Foglio → Unisci due fogli…* affianca le righe di due fogli dove una colonna in comune ha lo stesso valore: per esempio i cicli di più celle, e un foglio con la massa di ogni cella.

![I due fogli, la colonna in comune e le colonne da copiare.](unisci-fogli)

- **Righe:** solo quelle presenti in tutti e due, tutte quelle del primo, oppure tutte. Dove manca il valore la cella è vuota.
- **Unità:** se la colonna in comune è in s da una parte e in min dall'altra, i valori si convertono. Unità non compatibili si segnalano.
- **Tolleranza:** serve quando due strumenti non hanno misurato negli stessi istanti. A ogni riga del primo foglio va la riga più vicina del secondo, se è entro la distanza scritta.
- Senza tolleranza, un valore ripetuto in entrambi i fogli dà tutte le coppie.

Nei testi le maiuscole contano: `C1` e `c1` sono diversi.

## Tabelle pivot

*Foglio → Tabella pivot…* raggruppa le righe con lo stesso valore e ne calcola numero, somma, media, deviazione standard, errore standard, minimo, massimo e mediana.

![Una riga per materiale, una colonna per corrente, media e deviazione standard della capacità.](pivot)

- **Una riga per ogni** valore di una colonna, o di ogni combinazione di due.
- **Una colonna per ogni** valore di un'altra: il valore è scritto nel commento, e quindi nella legenda del grafico.
- La deviazione o l'errore standard accanto alla media diventa la sua **barra d'errore** nel grafico.
- Le unità restano. Punti esclusi e righe filtrate non contano; le righe senza un gruppo si segnalano.

![Il risultato.](pivot-foglio)

> Fogli uniti, tabelle pivot e copie filtrate sono **fogli nuovi con i valori**: non seguono le modifiche dei fogli di partenza. Se i dati cambiano, ripeti il comando.

# Unità di misura

## Scrivere un'unità

Si scrive come sulla carta: `mA`, `kΩ`, `mA/cm^2`, `mV/s`, `J/(mol·K)`.

- I **prefissi** vanno da y (10⁻²⁴) a Y (10²⁴). Al posto di µ si può scrivere `u`: `uA` vale µA.
- `Ω` si può scrivere `Ohm` o `ohm`.
- `M` è la molarità (mol/L).
- Le **potenze** si scrivono con `^` (`cm^-2`) o con gli apici (`cm⁻²`). Va bene anche `cm2`.

## Regole nei calcoli

| Formula | Risultato |
|---|---|
| corrente in `mA` × tempo in `h` | `mAh` |
| `mAh` × `V` | `mWh` |
| `C / V` | `F` |
| `mV + V` | in mV: il secondo termine viene convertito |
| `mV + A` | errore: grandezze diverse |
| `mV / V` | numero puro, già moltiplicato per 0,001 |
| `A + 5`, con A in mV | somma 5 mV |

- Se scrivi tu l'unità di una colonna calcolata, il risultato viene **convertito** in quella.
- Se la lasci vuota, l'unità arriva dal calcolo.
- *Converti unità…* cambia l'unità di una colonna di dati ricalcolando i numeri.

> Funzioni come `ln`, `exp` e `sin` vogliono numeri puri. Con una grandezza usano il numero e danno un avviso.

# Formule

Una formula vale per tutta la colonna e si ricalcola da sola quando cambiano i dati. Si scrive nella riga *F(x)=*, oppure con *Imposta valori (formula)…* (Ctrl+Q), che offre l'elenco di funzioni, colonne e costanti.

## Sintassi

| Scrittura | Significato |
|---|---|
| `B*2 + C` | riga per riga, sulle colonne B e C |
| `C(1)` | la sola cella della riga 1 di C |
| `col("Nome lungo")` | una colonna per nome lungo |
| `col(3)` | la terza colonna |
| `i` | il numero di riga |
| `5[mV]` | un numero con la sua unità |
| `$area` | una costante del foglio Costanti |
| `3+4i`, `1i` | numeri complessi (`i` da solo è il numero di riga) |

Gli operatori sono `+ - * / ^`, i confronti `< > <= >= == !=` e i logici `&& || !`.

## Esempi

| Formula | A che cosa serve |
|---|---|
| `B/B(1)` | normalizza al primo valore |
| `integ(B, A)` | carica, se B è una corrente e A un tempo |
| `(B - mean(B))/std(B)` | valori standardizzati |
| `cumsum(B)` | somma progressiva |
| `if(B > 0, B, nan)` | tiene solo i valori positivi |
| `to(C, "mA")` | converte in mA |
| `rnd()` | numeri casuali tra 0 e 1 |

Se rinomini una colonna, le formule del foglio che la usano si aggiornano da sole.

## Il foglio Costanti

È sempre presente nel navigatore e ha tre colonne: nome, valore e unità. Una costante vale in tutti i fogli e si richiama con il `$`.

![Il foglio Costanti. In rosso le righe con un errore: un nome non valido e una somma tra grandezze diverse.](costanti)

- Il valore può essere un calcolo che usa altre costanti, per esempio `c_R*$T0`.
- Il nome può avere solo lettere, cifre e `_`, e non inizia con una cifra.
- Un nome già usato da una colonna o da una costante fondamentale viene rifiutato.
- Rinominando una costante, le formule che la usano la seguono.

# Grafici

Seleziona le colonne Y e scegli un tipo dal menu *Grafico*: linea, dispersione, linea + simboli o colonne. La X è la colonna con quel ruolo; se manca si usa il numero di riga.

## Muoversi nel grafico

| Gesto | Effetto |
|---|---|
| Rotella | zoom; sopra un asse, solo quell'asse |
| Trascinamento | sposta la vista |
| Maiusc + trascinamento | zoom sul rettangolo |
| Doppio clic nel grafico | scala automatica |
| Doppio clic su un asse o sul titolo | caratteri dell'asse |
| Doppio clic sulla legenda | caratteri della legenda |
| Trascinamento di legenda, testi, frecce e riquadri | li sposta |
| Tasto destro | tutte le altre funzioni |

*Modifica → Annulla* (Ctrl+Z) e *Ripeti* valgono per il grafico in primo piano: zoom, spostamenti, cursori, dimensioni, proprietà, caratteri e serie aggiunte. Ogni grafico ricorda gli ultimi 100 passi, finché il progetto è aperto. Il nome del grafico non cambia.

## Proprietà del grafico

![Le proprietà del grafico: assi in alto, serie in basso.](proprieta)

- **Assi:** titolo, intervallo, scala logaritmica o invertita.
- **Un numero ogni:** la distanza tra un numero e il successivo. Vuoto è automatico; su un asse logaritmico sono decadi.
- **Unità negli assi:** *Grandezza [unità]*, *Grandezza (unità)* o *Grandezza / unità*. Vale per i titoli automatici: quelli scritti a mano restano come sono.
- **Serie:** colonne, barre di errore su Y e su X, righe da usare, stile, colore, asse Y destro. *Aggiungi serie* ne mette altre, anche da un altro foglio.
- **Simbolo:** scegliendone uno, i simboli compaiono anche su una linea; cerchio, quadrato, triangolo e rombo ci sono pieni e vuoti; *Nessuno* li toglie.
- **Un simbolo ogni (righe):** 1 lo mette su ogni riga di dati, 10 su una ogni dieci. *Auto* li distanzia da solo secondo lo spazio, e li mostra tutti se sono pochi.

Se accanto alla colonna X o Y c'è una colonna con ruolo *Errore X* o *Errore Y*, le barre di errore compaiono da sole.

## Testi e frecce

Con il tasto destro, *Testi e frecce*, aggiungi un testo, una freccia o un testo da cui parte una freccia. Il testo può avere più righe e gli stessi comandi dei titoli (vedi *Legenda, pedici e apici*).

- **Trascina** il testo o la punta per spostarli; un doppio clic li modifica, **Canc** elimina quello selezionato.
- **Posizione:** *Sui dati* segue zoom e assi; *Fermo nel riquadro* resta dov'è.

## Ingrandire una zona

*Grafico → Riquadro ingrandito*, poi traccia un rettangolo sulla zona. Compare un riquadro con quella parte ingrandita e i suoi assi, dove copre meno dati.

![Un riquadro ingrandito, un testo, una freccia e le barre di errore su X e Y.](riquadro)

Il riquadro si trascina e si allarga dall'angolo in basso a destra. La rotella sopra il riquadro cambia la zona che mostra. Con un doppio clic scrivi l'intervallo esatto e scegli se segnare la zona sul grafico.

## Assi interrotti

Quando due serie sono molto lontane, l'asse può saltare il tratto vuoto. In *Intervallo degli assi…* scrivi *Interruzione da* e *a*; *Prima parte* dice quanto asse occupa il tratto prima dell'interruzione.

![Un asse Y interrotto tra 10 e 880.](interrotto)

> I dati dentro il tratto saltato non si vedono. L'interruzione non si può usare insieme a *Stessa scala su X e Y*.

## Mappe di colore

*Grafico → Mappa di colore…* disegna un numero Z come colore su X e Y. I dati possono essere:

- **Tre colonne X, Y e Z.** I punti possono stare su una griglia o essere sparsi: in questo caso il colore è interpolato tra punti vicini, e fuori dalla zona dei punti non c'è niente.
- **Una tabella**, con una colonna per ogni valore di Y: per esempio spettri a tempi diversi. Se i nomi delle colonne contengono un numero, quello diventa la Y.

![Una mappa da punti sparsi, con le curve di livello.](mappa)

Un doppio clic sulla barra dei colori, o *Scala di colori…* con il tasto destro, cambia colori, intervallo, titolo e curve di livello.

Per colorare i **simboli** di un grafico a dispersione secondo una terza colonna, scegli *Colore da (Z)* nelle proprietà del grafico.

## Grafici 3D

*Grafico → Grafico 3D…* disegna Z come altezza su X e Y. I dati sono quelli delle mappe di colore: tre colonne, oppure una tabella con una colonna per ogni valore di Y. In *Tipo* scegli:

- **Superficie** o **Reticolo**, anche da punti sparsi, con le curve di livello se servono.
- **Punti**, **Linea**, **Linea + simboli** o **Steli**, che scendono fino al piano.
- **Curve affiancate:** una curva per ogni valore di Y, una dietro l'altra. Va bene per spettri a tempi diversi o cicli in serie.

![Una superficie da punti sparsi.](spazio)

![Spettri a tempi diversi, uno dietro l'altro.](affiancate)

Per cambiare la vista:

- **Trascina** per ruotare, con **Maiusc** per spostare.
- **Rotella** per ingrandire. Sopra i numeri di un asse, la rotella cambia l'intervallo di quell'asse.
- **Doppio clic** per tornare alla vista intera. Su un asse apre i suoi caratteri e il titolo.
- **Tasto destro → Vista 3D** per le viste pronte: di tre quarti, dall'alto, di fronte e di lato.

*Tasto destro → Aspetto 3D…* cambia rotazione e proporzioni con i numeri esatti, il colore (secondo Z, secondo Y o quello della serie), il reticolo, la luce e la mappa di colore proiettata sul piano. Passando il mouse su una superficie leggi in basso x, y e z.

> Nei grafici 3D non ci sono cursori, riquadri ingranditi, assi interrotti ed esclusione dei punti con il mouse. I testi e le frecce restano fermi sulla pagina quando giri il grafico.

> In SVG e PDF le superfici sono immagini ad alta risoluzione; assi, testi, linee e simboli restano vettoriali.

## Escludere punti

Un punto sbagliato si può lasciare fuori **senza cancellarlo**:

- **Dal grafico:** *Grafico → Escludi punti con il mouse*. Un clic su un punto lo esclude o lo include di nuovo; trascinando si esclude tutto un rettangolo (con Maiusc si include). **Esc** termina. Il tasto destro su un punto offre gli stessi comandi, e *Includi di nuovo tutti*.
- **Dal foglio:** seleziona le celle, tasto destro, *Escludi da grafici e analisi*.

Nel foglio il numero resta, in grigio e barrato. Nel grafico al suo posto c'è una piccola × grigia, che non compare nelle immagini esportate; una linea prosegue fino al punto dopo. Il punto resta fuori da tutti i grafici che usano quella colonna, dalla scala automatica, dai fit, dalle statistiche e dalle analisi di elettrochimica e cromatografia. Per un'analisi di impedenza già aperta, ripeti il fit.

> Le **formule** usano ancora i numeri esclusi, e quindi anche derivata, integrale, media mobile e normalizzazione. Lo stesso vale per Savitzky-Golay.

## Unità diverse sullo stesso asse

I numeri sono disegnati come sono nel foglio, senza conversioni. Se sullo stesso asse ci sono unità diverse (mA e A) o grandezze diverse (mA e V), sotto il grafico compare un **avviso giallo**. Porta le colonne alla stessa unità, oppure sposta una serie sull'asse Y destro. L'avviso non compare nelle immagini esportate.

## Caratteri degli assi

Un doppio clic su un asse apre la finestra dei caratteri, con numeri e titolo separati. L'elenco propone i caratteri tipici degli articoli scientifici presenti sul computer.

![I caratteri di un asse: numeri e titolo si cambiano separatamente.](caratteri)

Le dimensioni predefinite sono 7 pt per i numeri e 8 pt per i titoli, adatte a una figura in singola colonna. Titolo del grafico ed etichette dei cursori usano il carattere dei numeri dell'asse X; anche la legenda, finché non ne scegli un altro.

## Legenda, pedici e apici

Il nome di una serie nella legenda è il **Commento** della colonna Y. Se il commento manca, è il *Nome lungo*. Un nome scritto in *Proprietà del grafico* vale più di entrambi, solo per quel grafico.

La legenda si **trascina** con il mouse dentro il grafico e mantiene la posizione anche se cambi dimensioni. Un doppio clic ne cambia **carattere e dimensione** (di solito 7 pt, con il carattere dell'asse X). Con il tasto destro torna in alto a destra.

Nella legenda, nei titoli degli assi e nel titolo del grafico si possono usare questi comandi, che si aprono e si chiudono allo stesso modo:

| Scrittura | Effetto |
|---|---|
| `H/d2/dO` | pedice: H₂O |
| `cm/u-2/u` | apice: cm⁻² |
| `/bPt/b` | grassetto |
| `/iE/i` | corsivo |
| `/gm/gA` | lettera greca: μA |

Un comando mai chiuso resta testo normale. Per scrivere proprio `/d` raddoppia la barra: `//d`.

## Dimensioni

| Scelta | Misure |
|---|---|
| Singola colonna | 85 × 65 mm |
| Doppia colonna | 175 × 110 mm |
| Personalizzata | quelle che scrivi, con proporzioni libere o bloccate |

Si scelgono con il tasto destro, *Dimensioni*. Se cambi la grandezza della finestra a mano, si torna a *Personalizzata*.

![Un grafico in singola colonna con i caratteri predefiniti.](singola)

## Cursori

Con il tasto destro, *Cursori*, metti sul grafico un segno con i valori di x e y e le loro unità.

- **Massimo e minimo più vicino:** si agganciano al picco più vicino al clic.
- **Cursore libero:** si mette sulla curva più vicina al clic e scorre lungo di essa. Agli incroci resta sulla sua curva.
- **Δx e Δy:** la differenza tra i cursori liberi.

![Due cursori su un massimo e un minimo e due liberi con le differenze. Quello selezionato ha il bordo tratteggiato.](cursori)

I cursori si trascinano. Un clic ne seleziona uno e **Canc** lo elimina. L'etichetta cerca da sola un posto che non copra curve, legenda e assi.

## Esportare un'immagine

*Esporta immagine…* (Ctrl+E) salva in PNG, JPEG, SVG o PDF. Misure e risoluzione si scelgono nella finestra. SVG e PDF sono vettoriali e non perdono qualità ingrandendo.

![L'esportazione, con le misure in centimetri e la risoluzione.](esporta)

## Preset

*Salva preset di progetto…*, con il tasto destro, conserva dimensioni, caratteri e stile delle serie. Il preset compare nel navigatore e si applica ad altri grafici con *Applica preset*. Dati, titoli e intervalli non ne fanno parte.

Dal navigatore un preset si rinomina, si elimina o si esporta come file `.gsd`. *File → Importa preset (.gsd)…* lo porta in un altro progetto.

> Caratteri, dimensioni, cursori, testi, riquadri ingranditi e preset valgono per i grafici del progetto, non per i disegni dentro le finestre di analisi.

# Layout: più grafici in una pagina

*Grafico → Nuovo layout…* riunisce più grafici in una sola figura.

![Un layout in doppia colonna: il grafico largo occupa entrambe le colonne.](layout)

Le proprietà del layout si riaprono con il tasto destro.

![Le proprietà del layout.](finestra-layout)

- **Aggiungi e togli** i grafici con i menu a tendina; *Su* e *Giù* cambiano l'ordine.
- **Disposizione:** in linea a singola colonna, a quadrato in doppia colonna, oppure libera. Se trascini un grafico, la disposizione diventa libera.
- **Larghezza:** un grafico a doppia colonna occupa due colonne; si può cambiare per ognuno.
- **Spazio tra i grafici:** in millimetri. Nella disposizione libera i grafici affiancati si allontanano o si avvicinano di conseguenza.
- **Sfondo trasparente:** toglie il bianco sotto il grafico scelto. Dove due grafici si sovrappongono si vedono tutti e due.
- **Indici:** lettere maiuscole, minuscole o numeri, con o senza parentesi. Seguono l'ordine dei grafici.

### Cambiare un grafico dal layout

Il tasto destro su un grafico apre, sotto *Proprietà del layout…*, le voci che lo riguardano: caratteri e intervallo degli assi, legenda, proprietà, sfondo trasparente. Se clicchi sui numeri di un asse, la prima voce è quella dei suoi caratteri. Il grafico cambia ovunque, non solo nel layout; *Annulla* torna indietro anche da qui.

### Scala comune

*Scala comune* dà a tutti i grafici gli stessi intervalli, su X, su Y o su entrambi, così le curve si confrontano a occhio. L'intervallo va dal numero più basso al più alto fra quelli mostrati.

- Unità diverse della stessa grandezza vanno bene: mA e A sono convertite.
- Grandezze diverse, come V e A, danno un errore che dice quali grafici non vanno d'accordo, e non cambia niente. Lo stesso vale per elettrodi di riferimento diversi e per una scala logaritmica insieme a una lineare.
- L'asse Y destro resta com'è. *Torna alle scale automatiche* toglie la scala comune.

### Dopo una modifica

Il layout segue i grafici: se ne modifichi uno, cambia anche qui. Un doppio clic lo apre. Si esporta come un grafico normale e anche la sua disposizione si salva come preset.

# Statistica e fit

Seleziona una o più colonne e scegli dal menu *Statistica*.

| Comando | Che cosa serve |
|---|---|
| Statistica descrittiva | una o più colonne |
| Istogramma | una colonna; il numero di classi può essere automatico |
| Correlazione | almeno due colonne; dà Pearson e Spearman |
| Test t | una colonna contro un valore, oppure due colonne (varianze uguali, Welch o appaiato) |
| Confronto tra gruppi (ANOVA) | una colonna per gruppo, oppure una di valori e una che dice il gruppo |
| ANOVA a due vie | una colonna di valori e due di fattori |
| Test non parametrici | due colonne, o tre e più per Friedman |
| Test di normalità | una o più colonne |
| Componenti principali (PCA) | una colonna per variabile, una riga per campione |

Gli ultimi cinque aprono una finestra dove si possono ancora cambiare le colonne. Celle vuote, punti esclusi e righe filtrate restano fuori. Il **livello di significatività** è 0,05 se non lo cambi.

### Confronto tra gruppi

Dice se le medie di due o più gruppi sono diverse, e **quali**.

| Test | Quando | Confronti a coppie |
|---|---|---|
| ANOVA | varianze simili | Tukey, Bonferroni o Holm |
| ANOVA di Welch | varianze diverse | Games-Howell |
| Kruskal-Wallis | dati non normali, o in ordine di merito | Dunn con correzione di Holm |

![Quattro elettroliti: le barre sono le deviazioni standard, le lettere vengono dai confronti a coppie.](gruppi)

- Le **lettere** riassumono i confronti: due gruppi con una lettera in comune non sono diversi in modo significativo. La *a* va al gruppo più alto.
- Nel foglio *Confronti* c'è una riga per coppia: differenza, intervallo di confidenza e *p* già corretto per il numero di confronti. Holm e Dunn non danno l'intervallo.
- Nei *Risultati* c'è anche il test di Levene sulle varianze: se dice che sono diverse, un avviso consiglia Welch.
- Le colonne possono avere unità diverse, come mA e µA: si convertono in quella della prima.

### ANOVA a due vie

Serve quando cambiano due cose insieme, per esempio temperatura e catalizzatore. I dati vanno in tre colonne, con una riga per misura: il valore e i livelli dei due fattori, scritti come parole o come numeri.

![Le medie con i due fattori: le linee non sono parallele, quindi i fattori interagiscono.](duevie)

La tabella dà l'effetto di ciascun fattore e della loro **interazione**: se è significativa, l'effetto di uno dipende dal livello dell'altro. L'η² parziale dice quanto pesa ogni effetto, da 0 a 1.

> Con una sola misura per combinazione l'interazione non si può stimare: togli la spunta. I gruppi possono avere numerosità diverse; si usano le somme dei quadrati di tipo III.

### Test non parametrici

Usano l'ordine dei valori invece dei valori stessi, quindi non chiedono che i dati siano normali.

- **Mann-Whitney:** due gruppi indipendenti.
- **Wilcoxon:** due misure degli stessi campioni, uno per riga.
- **Friedman:** tre o più misure degli stessi campioni.

Con pochi dati e senza valori uguali *p* è esatta. La *differenza tipica* (Hodges-Lehmann) dice di quanto la prima colonna sta sopra la seconda.

### Test di normalità

Shapiro-Wilk e Anderson-Darling, con un grafico **Q-Q** per ogni colonna: se i dati sono normali, i punti seguono la retta. Una *p* sotto il livello scelto indica che non lo sono. Con meno di 8 valori si vedono solo scarti molto grandi, e Anderson-Darling non si calcola.

### Componenti principali (PCA)

Riassume molte colonne in poche componenti. Serve per esempio a vedere se una serie di spettri si divide in famiglie. Ogni riga è un campione e ogni colonna una variabile.

![Punteggi di 24 spettri: i tre lotti si separano.](pca)

- I **punteggi** dicono dove sta ogni campione. Se indichi una colonna con il gruppo, ogni gruppo ha il suo colore; con pochi campioni ne compaiono i nomi.
- I **pesi** dicono quali colonne contano in ogni componente. Se i nomi delle colonne sono numeri, come le lunghezze d'onda, il grafico li usa come asse X.
- La **varianza spiegata** dice quanta parte delle differenze sta in ogni componente. Se non scegli quante tenerne, bastano quelle che arrivano al 95%, e almeno due.

Dividere ogni colonna per la sua deviazione standard serve quando le unità o le ampiezze sono diverse; per gli spettri di solito si toglie la spunta.

## Fit

In *Analisi → Fit* ci sono la regressione lineare, quella polinomiale e il fit non lineare.

I modelli pronti sono: lineare, esponenziale semplice, doppio e crescente, gaussiana, lorentziana, potenza, logaritmica, sigmoide, Hill/Michaelis-Menten, Cottrell e Arrhenius. Per questi i valori iniziali si stimano dai dati.

Puoi scrivere anche una **funzione tua**, per esempio `a*exp(-x/t) + y0`: `x` è la variabile e ogni altro nome è un parametro. In questo caso i valori iniziali li scrivi tu. Un parametro si può tenere fisso.

> Nel modello di Arrhenius la temperatura deve essere in kelvin.

### Bande intorno alla curva

Ogni fit disegna una fascia intorno alla curva e ne scrive i bordi nel foglio dei risultati. In *Analisi → Fit → Bande intorno alla curva* scegli quali e a che livello (90, 95 o 99%). La scelta vale per i fit successivi.

- **Confidenza:** dove può stare la curva. Si stringe se aggiungi punti.
- **Previsione:** dove può cadere un nuovo punto. È più larga, perché conta anche la dispersione dei dati.

![Una retta con la sua banda di confidenza.](banda)

### Confronto tra modelli

Seleziona la colonna Y e scegli *Analisi → Fit → Confronto tra modelli…* Spunta i modelli da provare e, se vuoi, aggiungi le tue formule con i valori iniziali: `a*exp(-x/t); a=1, t=10`.

La tabella li ordina per **AICc**, che premia la vicinanza ai dati e penalizza i parametri in più. Vince il valore più basso.

- **ΔAICc** è la distanza dal migliore: sotto 2 i due modelli sono quasi equivalenti.
- Il **peso di Akaike** è la probabilità che il modello sia il migliore fra quelli provati, non che sia vero.
- **p del test F** compare quando un modello ne contiene uno più semplice. Sotto 0,05 i parametri in più servono.

![I modelli migliori sugli stessi punti.](confronto)

### Fit globale su più curve

*Analisi → Fit → Fit globale su più curve…* adatta una formula a più curve insieme. Un parametro **comune** ha lo stesso valore in tutte; gli altri ne hanno uno per curva. Per esempio, più decadimenti con la stessa costante di tempo e ampiezze diverse.

Nella formula **p** è il numero scritto accanto a ogni curva, come una temperatura o una concentrazione: `k*p*exp(-x/t)`.

![Quattro decadimenti con la stessa costante di tempo.](globale)

### Lo stesso fit su più curve

*Analisi → Fit → Lo stesso fit su più curve…* ripete un modello su molte curve, anche in fogli diversi. Ogni curva ha i **suoi** parametri, e una riga nella tabella dei risultati; un grafico mostra tutti i dati con i loro modelli.

![Le curve da adattare, il modello e i valori iniziali.](finestra-serie)

- Se hai appena fatto un fit su una curva, la finestra propone lo stesso modello, con i valori trovati.
- Il **valore** accanto a ogni curva, letto dai nomi, diventa la X della tabella: per esempio la temperatura. Si può lasciare vuoto.
- **Valori iniziali:** stimati su ogni curva (solo per i modelli pronti), quelli scritti, oppure il risultato della curva precedente, utile quando le curve cambiano poco alla volta.
- Le unità si portano a quelle della prima curva spuntata.
- Una curva che non si riesce ad adattare lascia la riga vuota, e la colonna **Nota** dice perché.

![Quattro decadimenti a temperature diverse, ognuno con la sua costante di tempo.](serie-fit)

## Segnale

*Analisi → Segnale* offre derivata, integrale cumulativo, media mobile, Savitzky-Golay e normalizzazione. Derivata, integrale, media mobile e normalizzazione aggiungono colonne con una formula, che si aggiornano con i dati.

### Spettro di frequenza (FFT)

Mostra quali oscillazioni ci sono in un segnale misurato nel tempo, per esempio il disturbo della rete elettrica a 50 Hz. Scegli la colonna del segnale e quella del tempo; se il tempo non c'è, scrivi ogni quanti secondi è stato preso un punto. L'anteprima si aggiorna mentre cambi le scelte.

- Il foglio dei risultati contiene frequenza, **ampiezza** di ogni oscillazione, **densità spettrale di potenza** e fase. Nei *Risultati* ci sono le cinque frequenze che spiccano di più.
- La **finestra** riduce le sbavature intorno ai picchi. *Hann* va bene quasi sempre; *Flat-top* dà le ampiezze più esatte, con picchi più larghi.
- **Media su tratti** divide il segnale in pezzi e fa la media dei loro spettri: il fondo diventa più liscio, ma le frequenze vicine si distinguono meno.
- Si vedono solo le frequenze fino alla **metà di quella di campionamento**: con un punto ogni 10 ms, fino a 50 Hz. Quelle più alte compaiono in un posto sbagliato.

Se la X non è un tempo, come una lunghezza d'onda, le frequenze sono nell'inverso della sua unità.

### Filtri

![Il disturbo di rete, prima e dopo il filtro, nel tempo e nello spettro.](filtro)

| Filtro | Che cosa toglie |
|---|---|
| passa-basso | il rumore veloce, sopra la frequenza di taglio |
| passa-alto | la deriva lenta, sotto la frequenza di taglio |
| passa-banda | tutto quello che sta fuori da una fascia |
| elimina-banda | tutto quello che sta in una fascia |
| rete elettrica | 50 Hz (o 60) e i suoi multipli, lasciando il resto |

Il segnale filtrato va in una colonna nuova accanto a quella di partenza, che non cambia. Se hai selezionato più colonne si filtrano insieme.

- I filtri passano sul segnale avanti e indietro, quindi **non lo spostano nel tempo**. Per questo alla frequenza di taglio l'ampiezza si dimezza.
- Un **ordine** più alto separa meglio, ma può creare piccole onde vicino ai salti.
- Agli **estremi** del segnale il risultato è meno sicuro. Il tratto è più lungo quanto più bassa è la frequenza di taglio, o più stretto il taglio della rete.
- Celle vuote e punti esclusi restano vuoti. Se il passo non è costante, i punti si interpolano per il calcolo e un avviso lo dice.
- La colonna filtrata contiene numeri, non una formula: se cambi i dati, rifai il filtro.

> In una voltammetria ciclica la X è il potenziale, che va avanti e indietro: scegli la colonna del tempo, oppure «nessuna» e scrivi il passo.

> Se il campionamento è troppo lento per vedere i 50 Hz, il disturbo non si può togliere con il filtro di rete: compare a un'altra frequenza, che il programma ti dice.

## Picchi: XRD, Raman, UV-Vis

*Analisi → Picchi (XRD, Raman, UV-Vis)…* toglie la linea di base, cerca i picchi e li fitta tutti insieme, anche sovrapposti. La tecnica si riconosce dall'unità di X (gradi, cm⁻¹, nm) e si può cambiare.

![Il diffrattogramma di un silicio: posizione, d e dimensione dei cristalliti di ogni riga.](xrd)

1. Scegli la **linea di base**: automatica, una retta calcolata insieme ai picchi, oppure per punti cliccati sul grafico.
2. Premi **Trova i picchi**. *Altezza minima* decide quali contano; il rumore è escluso comunque.
3. Aggiungi con un clic quelli nascosti sotto un altro, e togli dalla tabella quelli di troppo.
4. Scegli la **forma**: gaussiana, lorentziana o pseudo-Voigt, che è una miscela delle due.

Per ogni picco hai posizione, altezza, area e larghezza a metà altezza (FWHM), con gli errori. Selezionando due righe leggi il rapporto tra altezze e aree, per esempio D e G di un carbonio.

![Le bande D e G di un carbonio sopra la fluorescenza.](raman)

- **Rigidità** regola la linea automatica: alzala se sale sotto i picchi, abbassala se non segue il fondo. Con bande larghe quanto lo spettro conviene la retta o i punti.
- Gli errori vengono dal fit. Non comprendono l'incertezza della linea di base automatica o per punti, che per le code larghe può valere qualche per cento dell'altezza.
- **Picchi verso il basso** serve per gli spettri in trasmittanza.
- *Registra nel foglio dei risultati* scrive una riga per picco. *Curve del fit* mette dati, linea di base, picchi e residui in un foglio con il suo grafico.

### Diffrazione di raggi X

- La distanza **d** viene dalla legge di Bragg, la dimensione dei **cristalliti** dalla formula di Scherrer.
- Senza monocromatore ogni riga è doppia, Kα1 e Kα2. Di partenza il fit le separa e dà i valori di Kα1.
- La **larghezza strumentale** è la FWHM di uno standard misurato con lo stesso strumento. Se non la scrivi, la dimensione trovata è un limite inferiore. La deformazione del reticolo non è considerata.

## La stessa analisi su più fogli

Quando hai molte misure uguali, fai l'analisi su una sola: un fit di impedenza, un picco di voltammetria, i picchi di un cromatogramma o di uno spettro. Poi scegli *Analisi → Ripeti un'analisi su più fogli…*

![I fogli con le colonne giuste sono già spuntati.](ripeti)

- Ogni foglio ha la **sua analisi**, con lo stesso circuito, gli stessi punti della linea di base o gli stessi picchi. Si apre dal navigatore e si corregge come le altre.
- Nell'impedenza ogni fit parte dai parametri dell'analisi scelta, oppure da una stima nuova. Nei picchi parte da quelli dell'analisi scelta, oppure li cerca di nuovo.
- Alla fine una **tabella** riporta i risultati, una riga per foglio, pronta per un grafico. La colonna X è il numero che cambia nei nomi dei fogli (`CV 10 mV`, `CV 20 mV`…), oppure 1, 2, 3…
- La colonna **Nota** compare se c'è qualcosa da controllare: una scansione che manca, punti fuori dai dati, un fit che non converge.

Per i fit, Tafel e Butler-Volmer ci sono comandi a parte: *Lo stesso fit su più curve…*, *Tafel su più curve…* e *Butler-Volmer su più curve…*.

La tabella non si aggiorna da sola. Dopo una correzione, *Analisi → Tabella riassuntiva delle analisi…* ne fa una nuova.

# Elettrochimica

## Impedenza

*Analisi → Elettrochimica → Impedenza* chiede tre colonne: frequenza, Z′ e Z″. Il segno di Z″ si riconosce da solo, oppure lo indichi tu.

![Il fit di uno spettro con due archi, nel piano di Nyquist.](nyquist)

Il circuito si sceglie dai modelli pronti, si disegna con i pulsanti *+ Serie* e *+ Parallelo*, oppure si scrive: il trattino mette in serie, `p(…, …)` in parallelo. Per esempio `R0-p(R1,CPE1)` è un circuito di Randles con CPE.

| Elemento | Significato | Parametri |
|---|---|---|
| `R` | resistenza | Ω |
| `C` | condensatore | F |
| `L` | induttanza | H |
| `CPE` | elemento a fase costante | Q, n |
| `W` | Warburg semi-infinito | Ω·s^-1/2 |
| `Wo` | Warburg finito, aperto | R, T |
| `Ws` | Warburg finito, in corto | R, T |
| `G` | Gerischer | R, t |

- **Stima iniziale** propone i valori di partenza.
- **Fit** trova i parametri, con errore standard e χ² ridotto. Ognuno può essere fisso o avere limiti.
- **Avvii** ripete il fit da valori casuali, per non fermarsi in un minimo locale.
- **Simula** disegna il circuito anche senza dati, tra le frequenze che indichi.
- **Kramers-Kronig** controlla se i dati sono coerenti, prima di fidarsi di un fit.
- **Esporta in un foglio** porta dati e curve in un foglio nuovo.

### Più spettri nello stesso grafico

*Grafico → Impedenza…* sovrappone gli spettri del progetto, come **Nyquist**, **Bode** o entrambi.

- L'elenco contiene le analisi di impedenza e i fogli con una colonna in Hz seguita da due in Ω. Spunta quelli da mettere; un doppio clic cambia il nome nella legenda.
- **Curve dei fit** aggiunge la linea del fit, dello stesso colore dei suoi punti.
- **Circuito nel riquadro** disegna nel grafico il circuito equivalente di un'analisi.

![Tre spettri sovrapposti, due con il loro fit, e il circuito nel riquadro.](spettri)

I numeri finiscono nel foglio *Spettri di impedenza*: sono una copia, quindi dopo un nuovo fit il grafico va rifatto.

Il riquadro si **trascina** con il mouse; un doppio clic cambia circuito, larghezza e cornice. Con il tasto destro, *Circuito equivalente…* lo aggiunge a qualsiasi grafico.

![La verifica di Kramers-Kronig: residui piccoli e senza andamento sono compatibili con il solo rumore.](kk)

## Voltammetria

*Integrazione picchi di voltammetria* divide i dati in scansioni e misura un picco.

![Un picco integrato sopra la linea di base, con altezza e larghezza a metà altezza.](voltammetria)

- Scegli le colonne e scrivi la **velocità di scansione**: serve per passare dall'area alla carica.
- Scegli la **scansione di lavoro** e, se vuoi, una scansione di fondo da sottrarre.
- Premi **Clicca i punti sul grafico** e segna la linea di base: 2 punti per una retta, da 3 a 6 per una spline.
- **Calcola area e carica**. *Registra nel foglio dei risultati* aggiunge una riga al foglio dei picchi.

*Dividi in scansioni* mette invece ogni scansione in colonne separate.

## Tafel e Butler-Volmer

Seleziona la colonna della corrente; la X deve essere un potenziale.

**Analisi di Tafel** fa passare una retta per ciascun ramo e dà pendenze, coefficienti α, E_corr, i_corr e il coefficiente di Stern-Geary. Le finestre dei due rami sono sovratensioni rispetto al potenziale di corrente minima.

![L'analisi di Tafel.](tafel)

**Fit di Butler-Volmer** ricava la corrente di scambio, αa e αc e, se vuoi, il potenziale di equilibrio.

![Il fit di Butler-Volmer, in scala lineare e di Tafel.](butler)

### Su più curve

*Tafel su più curve…* e *Butler-Volmer su più curve…*, nello stesso menù, fanno l'analisi su tutte le curve spuntate, anche di fogli diversi, con le stesse scelte. Partono da quelle dell'ultima analisi. Il risultato è una **tabella** con una riga per curva e un grafico con dati e modelli.

![Tre concentrazioni: la tabella dei risultati di Butler-Volmer.](serie-tabella)

![L'analisi di Tafel delle tre curve.](serie-tafel)

Il **valore** accanto a ogni curva, per esempio la concentrazione, diventa la X della tabella. Le finestre di Tafel si contano dal potenziale di corrente minima di ciascuna curva. La colonna **Nota** segnala i rami poco lineari e i fit da controllare.

## Correzione della caduta ohmica (iR)

*Analisi → Elettrochimica → Correzione della caduta ohmica (iR)…* aggiunge accanto alla corrente il potenziale corretto, E − compensazione · R · i, e una copia della corrente. Un grafico delle due colonne è la curva corretta.

La resistenza si scrive, oppure si prende da un fit di impedenza del progetto. Sono formule: se cambi i dati si aggiornano. Con una densità di corrente serve anche l'area.

## Cicli di batteria

*Analisi → Elettrochimica → Cicli di batteria…* parte dalle colonne di tempo e corrente. Con il potenziale calcola anche le energie, le curve e il dQ/dV. Se manca la colonna del ciclo, i cicli si trovano dal verso della corrente.

> Il tempo deve essere quello totale della prova, non quello che riparte da zero a ogni passo.

Con la **massa attiva** le capacità sono in mAh/g. Il foglio *Cicli* contiene, per ogni ciclo:

| Colonna | Significato |
|---|---|
| Capacità in carica e in scarica | integrale della corrente nel tempo |
| Efficienza coulombica | scarica / carica, o il contrario per un anodo contro litio o sodio |
| Ritenzione | capacità rispetto al ciclo di riferimento |
| Energia ed efficienza energetica | integrale della potenza |
| Potenziali medi e isteresi | energia / capacità, e differenza fra carica e scarica |

![Capacità ed efficienza coulombica ciclo per ciclo.](batteria)

In *Curve dei cicli* scrivi quali disegnare: `1, 2, 5-7, ultimo`. Il **dQ/dV** è calcolato a passi uguali di potenziale. Se è rumoroso, aumenta il passo o la lisciatura.

![Il dQ/dV: carica sopra, scarica sotto.](dqdv)

## Analisi su più curve

Randles-Ševčík, doppio strato e Koutecký-Levich usano più curve insieme. La finestra elenca quelle del progetto: spunta quelle giuste e controlla il **numero accanto a ognuna** (velocità di scansione o rotazione), letto dal commento, dal nome della colonna o dal nome del foglio. Un clic lo cambia.

![Le curve con la loro velocità di scansione.](finestra-randles)

### Randles-Ševčík

Trova il picco anodico e il catodico di ogni voltammetria e ne disegna l'altezza contro la radice della velocità. Dà il **coefficiente di diffusione**, ΔEp, E½ e il rapporto fra i picchi. L'altezza si misura da una linea di base fatta passare fra due potenziali.

L'**esponente di v** deve essere vicino a 0,5. Vicino a 1 la specie è sulla superficie e D non ha significato.

### Capacità di doppio strato (ECSA)

Legge la corrente di andata e di ritorno a un potenziale senza reazioni. La pendenza di metà differenza contro la velocità è la capacità; divisa per la **capacità specifica** (di solito 40 µF/cm²) dà l'area attiva. Quel valore cambia da materiale a materiale e l'area ne dipende direttamente.

### Koutecký-Levich

Da curve a più velocità di rotazione ricava, a ogni potenziale scritto, il numero di elettroni **n** e la corrente cinetica **jk**. Per la riduzione dell'ossigeno in KOH e HClO₄ 0,1 M i dati dell'elettrolita sono pronti.

![Le rette di Koutecký-Levich a tre potenziali.](koutecky)

## Mott-Schottky

Disegna 1/C² contro il potenziale e ricava il tipo di semiconduttore, la **densità dei portatori** e il **potenziale di banda piatta**. Parte da una colonna di capacità, oppure da Z'' e dalla frequenza. Limita l'intervallo di potenziale al tratto dritto, e metti la costante dielettrica del tuo materiale.

## Elettrodi di riferimento

Con il tasto destro su una colonna di potenziali:

- **Scegli elettrodo di riferimento…** dice contro quale elettrodo sono stati misurati. I valori non cambiano.
- **Cambia elettrodo di riferimento…** li ricalcola su un altro elettrodo.

![Il passaggio da Hg/HgO a RHE, con pH e temperatura.](elettrodo)

| Elettrodo | V contro SHE a 25 °C |
|---|---|
| SHE | 0 |
| RHE, DHE | dipende da pH e temperatura |
| Ag/AgCl (sat. KCl) | 0,197 |
| Ag/AgCl (3 M KCl) | 0,210 |
| SCE | 0,241 |
| Hg/HgO (1 M NaOH) | 0,140 |
| Hg/Hg₂SO₄ (sat. K₂SO₄) | 0,640 |

Il valore si può correggere e si può aggiungere un elettrodo personalizzato. Ogni conversione riparte dai valori misurati, quindi gli errori di arrotondamento non si accumulano.

# Cromatografia

*Analisi → Cromatografia → Picchi e concentrazioni…* chiede il tipo di misura (GC o LC) e il risultato: concentrazioni, frazioni molari o volumi.

![Un cromatogramma con quattro picchi, i composti riconosciuti e le concentrazioni. In arancione un valore fuori dall'intervallo tarato.](cromatografia)

## Tarature

![La finestra delle tarature.](tarature)

Per ogni composto bastano nome, tempo di ritenzione, pendenza e unità. Intercetta, errori, intervallo tarato e massa molare sono facoltativi. Si possono incollare righe da Excel.

La retta si può anche **calcolare dagli standard**: in ogni riga, accanto al nome, *Inserisci retta di taratura* apre una finestra dove scrivere (o incollare) concentrazione e area di ogni standard.

![La retta calcolata dagli standard, con errori e R².](retta-taratura)

- **Forza il passaggio per lo zero** toglie l'intercetta; in questo caso basta anche un solo standard.
- Con *OK* pendenza, intercetta, errori e intervallo tarato vengono scritti nella riga, al posto di quelli che c'erano.
- **Peso** decide quanto conta ogni standard. Senza peso la retta segue i più concentrati e può sbagliare molto su quelli diluiti; con *1/C* o *1/C²* contano anche loro. Conviene quando l'errore cresce con la concentrazione, come succede di solito su intervalli ampi.
- La colonna **Scarto** dice di quanto la retta sbaglia ogni standard. Con un buon peso gli scarti sono simili dal primo all'ultimo.
- Lo stesso pulsante riapre gli standard per modificarli. Se cambi la forma della retta (*Area = m · C + q* o *C = m · Area + q*) il calcolo si ripete da solo.

### LOD e LOQ

Con la retta il programma calcola il limite di rilevabilità e quello di quantificazione secondo ICH Q2: **LOD = 3,3 s/m** e **LOQ = 10 s/m**, dove m è la pendenza. La deviazione standard s si sceglie:

| Scelta | Quando |
|---|---|
| Residui della retta | retta senza peso, con standard vicini al limite |
| Errore dell'intercetta | anche con una retta pesata, ma non forzata per lo zero |
| Bianco | se hai misurato più bianchi: scrivi la loro deviazione standard |
| Scritti a mano | se li conosci già: vanno nelle colonne LOD e LOQ |

Nei risultati i valori sotto i limiti restano scritti, ma sono in giallo (in grigio sotto il LOD) e hanno una nota, anche nel foglio.

> Sono stime. Un LOD calcolato da standard molto concentrati è troppo alto: usa standard vicini al limite, e verificalo con un campione.

### Standard interno

Lo standard interno (IS) è un composto aggiunto in quantità nota a standard e campioni. Il calcolo usa il rapporto tra i due segnali, così le perdite di preparazione e il volume iniettato non contano.

1. Scrivi lo standard interno come gli altri composti: nome, tempo di ritenzione e unità. La pendenza non serve.
2. Sopra la tabella sceglilo in **Standard interno (IS)** e scrivi la sua concentrazione.
3. In *Inserisci retta di taratura* compare anche il suo segnale, standard per standard. **Conc. IS** si riempie solo dove è diversa dal solito.

![Una retta pesata 1/C² con standard interno: a destra gli scarti di ogni standard.](retta-interno)

La retta diventa *Area/Area IS = m · C/C IS + q*. Se nel campione la concentrazione è un'altra, scrivila in **Conc. IS** nella finestra dell'analisi: vale per tutti i campioni di quella finestra. Lo standard interno resta fuori da frazioni e percentuali; se il suo picco manca, le concentrazioni non si calcolano e il programma lo dice.

Una taratura si salva nel progetto, con i suoi standard. *Su file…* e *Da file…* la portano in un altro (`.sgcal`).

## Delimitare i picchi

- **Clicca i punti della base** e segna l'inizio e la fine di ogni picco, uno dopo l'altro.
- Per picchi sovrapposti usa **Clicca le cime sovrapposte** dentro un picco già delimitato.
- In **Aree** scegli l'integrazione, il fit gaussiano o il fit con coda (EMG). Con l'integrazione i picchi sovrapposti si dividono alla valle; con i fit ognuno ha la sua curva.

La tabella riporta tempo di ritenzione, area, altezza, larghezza, asimmetria, risoluzione e piatti teorici.

## Risultati

- **Concentrazioni:** dalle rette di taratura.
- **Frazioni molari:** sulla somma dei composti. Con concentrazioni in massa serve la massa molare.
- **Volumi:** per iniezioni di gas, con rette in µL contro area. Con il volume iniettato le percentuali sono sul campione intero, altrimenti sulla somma dei composti.

> I picchi senza composto restano fuori dalla somma delle frazioni. Il programma segnala quanti sono.

## Modalità tabella: dalle aree già note

Alcuni strumenti danno solo le aree, non il cromatogramma. *Analisi → Cromatografia → Modalità tabella* parte da quelle.

![Due campioni: in grigio ciò che il programma ricava da solo, in rosso un composto che non è nella taratura.](tabella-aree)

- Scegli la **taratura**, poi scrivi le aree o incollale da Excel: campione, composto, area e tempo di ritenzione.
- Il **composto** si sceglie per nome. Se lo lasci vuoto, viene riconosciuto dal tempo di ritenzione.
- Il **campione** serve solo se ne hai più di uno. Vuoto è quello della riga sopra; le percentuali si calcolano campione per campione.
- Il **risultato** è lo stesso dell'analisi dei picchi: concentrazioni, frazioni molari (%) o volumi (µL e %).
- **Unità delle aree** va scritta solo se è diversa da quella della taratura.

*Crea un foglio con i risultati* ne fa ogni volta uno nuovo. La tabella resta nel progetto, come le altre analisi.

# Strumenti

## Calcolatrice scientifica

*Analisi → Calcolatrice scientifica…* accetta le stesse funzioni, unità e costanti dei fogli, comprese quelle del progetto con il `$`: `5[mV]/2[mA]` dà 2,5 Ω.

![La calcolatrice, con la storia dei calcoli a destra.](calcolatrice)

- `ans` è l'ultimo risultato.
- **RAD/DEG** sceglie l'unità degli angoli.
- Un doppio clic su un calcolo della storia lo riprende.

## Tavola periodica e masse molari

*Analisi → Tavola periodica…* mostra numero atomico, massa, tipo e stato a 25 °C di ogni elemento.

![La tavola periodica con la massa molare di un sale idrato.](tavola)

Nel campo in basso scrivi una formula: `CuSO4.5H2O` diventa CuSO₄·5H₂O, con i pedici messi da soli. Sotto compare il contributo di ogni elemento. Un doppio clic su un elemento lo aggiunge alla formula.

**Aggiungi alle costanti** mette la massa molare nel foglio Costanti, con il nome M seguito dalla formula. Per esempio `98.072[g]/$MH2SO4` dà 1 mol. Parentesi e punti diventano `_`: Ca(OH)₂ è `$MCa_OH_2`.

> Le masse tra parentesi quadre sono di elementi senza massa standard: conta l'isotopo più stabile.

# Claude al lavoro nel progetto (MCP)

Singularity può farsi guidare da **Claude**: gli chiedi a parole di importare dati, creare fogli e grafici, fare un fit o un'analisi, e lui lavora nel progetto aperto nella finestra. Il collegamento usa MCP, il protocollo con cui Claude parla con gli altri programmi.

## Collegare Claude

1. *MCP → Attiva il server MCP*. La prima volta è spento; poi il programma ricorda la scelta.
2. *MCP → Crea il file JSON per Claude…* prepara la configurazione, con il percorso di Singularity già scritto.
3. Scegli per quale programma e premi **Crea il file…**:
   - **Claude Code:** indica la cartella in cui lo apri; lì nasce il file `.mcp.json`.
   - **Claude Desktop:** viene proposta la sua cartella; il file è `claude_desktop_config.json`. Poi chiudi e riapri Claude Desktop.

![La configurazione per Claude, pronta da creare o da copiare.](mcp-json)

Se il file c'è già, gli altri server restano al loro posto e la versione di prima è conservata con estensione `.bak`. **Copia il testo** serve per incollare la configurazione a mano.

> Se sposti Singularity in un'altra cartella, crea di nuovo il file: contiene il percorso del programma.

## Che cosa può fare senza chiedere

Il menù *MCP* ha tre livelli. Leggere il progetto non chiede mai niente.

| Livello | Modifiche al progetto | Salvare ed esportare file |
|---|---|---|
| Approva tutto | passano | passano |
| Chiedi solo per scrivere su disco | passano | si approvano ogni volta |
| Approva un passo per volta | si approvano ogni volta | si approvano ogni volta |

Il livello iniziale è l'ultimo. La richiesta mostra che cosa sta per succedere e avvisa se un file verrà sostituito. Mentre è aperta puoi continuare a usare il programma.

![Una richiesta di Claude, da approvare o rifiutare.](mcp-consenso)

- Ogni operazione che cambia qualcosa è scritta nel riquadro **Risultati**.
- Le modifiche ai fogli e ai grafici si annullano come quelle fatte a mano. Le **eliminazioni** di fogli, grafici, analisi e note no.
- Se in Singularity è aperta una finestra di dialogo, Claude aspetta che tu la chiuda.

> Quello che Claude legge dal progetto viene inviato al servizio di Claude, come il testo che gli scrivi.

# Script Python

Uno **script** fa in un colpo solo un lavoro lungo o ripetitivo: importare venti file, fare lo stesso fit su tutti, preparare i grafici. Si scrive in Python, in una finestra di Singularity, e lavora sul progetto aperto.

![Uno script che crea un foglio, fa un fit e disegna il grafico.](script)

## Prima di cominciare

Serve **Python 3.8 o successivo**, installato sul computer: Singularity non lo contiene. Si scarica da `python.org`. Il programma lo trova da solo e, se ce n'è più di uno, preferisce quello con numpy. *Script → Python da usare…* mostra la scelta e permette di cambiarla, anche con quello di un ambiente virtuale.

Numpy, scipy, pandas e matplotlib non sono obbligatori, ma se ci sono puoi usarli negli script.

## Scrivere ed eseguire

- *Script → Nuovo script* apre una finestra: sopra il codice, sotto ciò che lo script stampa con `print`.
- **Esegui** lo avvia (anche con Ctrl+R; su Mac Cmd+R). **Interrompi** lo ferma: ciò che ha già fatto resta nel progetto.
- Se c'è un errore, la riga sbagliata si colora di rosso.
- *Script → Esempi* ha tre script pronti da modificare: dati, fit e grafico; riassunto di tutti i fogli; tutti i file di una cartella.
- Gli script si salvano nel progetto. *Apri un file .py…* e *Salva come file .py…* li scambiano con gli altri programmi.

## Il modulo singularity

```
import singularity as sg

s = sg.sheet("Scarica")
s["Potenza [mW]"] = [i * v for i, v in zip(s["Corrente"], s["Tensione"])]
g = sg.plot(s, "Potenza", style="line")
g.save("potenza.pdf")
```

| Comando | Che cosa fa |
|---|---|
| `sg.sheet("nome")`, `sg.sheets()` | un foglio, tutti i fogli |
| `s["A"]` | legge una colonna, con il nome breve o lungo |
| `s["Potenza [mW]"] = valori` | scrive una colonna, con la sua unità |
| `s.formula("Q [mAh]", "A*B")` | mette una formula, che si ricalcola da sola |
| `sg.new_sheet("nome", {"t [s]": t})` | crea un foglio |
| `sg.import_file("dati.csv")` | importa un file di testo o Excel |
| `sg.plot(s, "B")`, `g.add`, `g.set`, `g.save` | crea, completa ed esporta un grafico |
| `sg.fit(s, "B", "a*exp(-x/t)", a=1, t=10)` | fa un fit: `f["a"]`, `f.errors["a"]`, `f.r2` |
| `sg.constants()`, `sg.note()`, `sg.log()` | costanti, note, riquadro Risultati |
| `sg.call("strumento", …)` | tutte le altre analisi |

L'elenco completo è in *Script → Il modulo singularity*. I file senza cartella si cercano in quella del progetto.

> Leggendo una colonna arrivano solo i numeri, nell'unità della colonna: `mA × V` calcolato in Python non diventa `mW` da solo. Le unità le segue Singularity, con `s.formula`.

## Script ricevuti da altri

Uno script può leggere, cambiare e cancellare i file del computer. Per questo non parte mai da solo quando apri un progetto e, se non l'hai scritto tu, la prima volta Singularity chiede conferma. Eseguilo solo se sai che cosa fa.

# Progetti di esempio

Nella cartella `examples` della pagina GitHub ci sono otto progetti pronti. I dati sono **simulati**: la nota «Leggimi» di ognuno riporta i valori veri, così puoi controllare che cosa trovano le analisi.

| Progetto | Che cosa mostra |
|---|---|
| `batteria-scarica` | scarica a tre correnti; carica, capacità specifica ed energia |
| `cella-a-combustibile` | polarizzazione e potenza a due temperature, con cursori |
| `impedenza-due-costanti-di-tempo` | fit con circuito equivalente e Kramers-Kronig |
| `tafel-corrosione` | potenziale e corrente di corrosione |
| `butler-volmer` | corrente di scambio e coefficienti di trasferimento |
| `voltammetria-ciclica` | coppia reversibile a cinque velocità e Randles-Sevcik |
| `co-stripping` | carica del picco e area attiva del platino |
| `gascromatografia` | quattro gas, picchi sovrapposti, taratura |

![L'esempio della cella a combustibile: la potenza è calcolata dal foglio e sta sull'asse destro.](esempio)

# Funzioni delle formule

L'elenco si trova anche nel programma, in *Aiuto → Funzioni, costanti e unità…*

{{functions}}

# Costanti fondamentali

Si scrivono senza `$`, in ogni formula e nella calcolatrice.

{{constants}}

# Scorciatoie

| Tasti | Comando |
|---|---|
| Ctrl+N, Ctrl+O, Ctrl+S | nuovo progetto, apri, salva |
| Ctrl+I | importa dati |
| Ctrl+E | esporta il grafico o il layout |
| Ctrl+Z | annulla, nel foglio, nel grafico o nella nota in primo piano |
| Ctrl+F | trova e sostituisci nel foglio |
| Ctrl+T | nuovo foglio |
| Ctrl+D | aggiungi colonna |
| Ctrl+Q | formula della colonna |
| Canc | elimina il cursore selezionato, o svuota le celle |
| F1 (⌘? sul Mac) | funzioni, costanti e unità |
