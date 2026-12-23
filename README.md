<p align="center"><img src="resources/icon/singularity.png" width="120" alt="Icona di Singularity"></p>

# Singularity

Analisi, calcolo e grafici per dati di laboratorio, in fogli a colonne che conoscono le **unità di misura**. Moltiplichi una corrente per un tempo e ottieni Ah; sommi volt e ampere e il programma segnala l'errore.

È pensato soprattutto per l'elettrochimica: impedenza, voltammetria, Tafel, Butler-Volmer, batterie e celle a combustibile. Comprende anche statistica, fit e cromatografia.

**[Scarica l'ultima versione](https://github.com/DarthPlasma/Singularity/releases/latest)** · **[Manuale in PDF](docs/Manuale-Singularity.pdf)** · **[Progetti di esempio](examples/)**

![Curve di polarizzazione e potenza di una cella a combustibile, con i cursori sulla potenza massima](docs/esempi/cella-a-combustibile.png)

## Che cosa fa

- **Fogli con unità:** prefissi, conversioni e unità derivate nei calcoli. Le colonne con una formula si ricalcolano da sole. Filtri, trova e sostituisci, unione di fogli e tabelle pivot.
- **Formule:** oltre 100 funzioni, costanti fondamentali, costanti del progetto, numeri complessi e precisione fino a 128 bit.
- **Grafici per articoli:** singola e doppia colonna, caratteri degli assi, cursori su massimi e minimi, testi e frecce, riquadri ingranditi, assi interrotti, mappe di colore, grafici 3D (superfici, punti, linee, curve affiancate), preset, più grafici in un layout con scala comune. Esporta in PNG, JPEG, SVG e PDF.
- **Elettrochimica:** fit di impedenza con circuiti equivalenti, verifica di Kramers-Kronig, picchi di voltammetria, Tafel e Butler-Volmer anche su più curve insieme, correzione iR, Randles-Ševčík, Koutecký-Levich, Mott-Schottky, area attiva da doppio strato, elettrodi di riferimento con pH e temperatura.
- **Batterie:** capacità, efficienza coulombica, ritenzione ed energia per ciclo, curve di carica e scarica, dQ/dV.
- **Picchi di spettri:** XRD, Raman e UV-Vis, con linea di base, ricerca e fit di picchi sovrapposti; distanza *d* di Bragg e cristalliti di Scherrer.
- **Cromatografia:** GC e LC, picchi sovrapposti, tarature con rette pesate, LOD e LOQ, standard interno; concentrazioni, frazioni molari e volumi.
- **Report in PDF:** grafici, tabelle, risultati e note scelti dal progetto, in pagine con figure e tabelle numerate.
- **Statistica e fit:** test t, ANOVA a una e due vie con confronti a coppie, test non parametrici e di normalità, componenti principali (PCA), correlazione, istogrammi, regressioni e funzioni scritte da te, bande di confidenza, confronto tra modelli, lo stesso fit su più curve e fit globale.
- **Segnali:** spettro di frequenza (FFT), filtri passa-basso, passa-alto e di banda senza ritardo, taglio dei 50 Hz di rete, Savitzky-Golay.
- **Strumenti:** calcolatrice scientifica con unità, tavola periodica e masse molari da formula.
- **Aspetto:** tema chiaro, scuro o come il sistema, con i grafici scuri a scelta.
- **Claude nel progetto (MCP):** Claude può leggere e modificare il progetto aperto, con tre livelli di consenso. È spento finché non lo attivi.
- **Script Python:** una finestra con editor per automatizzare importazioni, calcoli, fit e grafici sul progetto aperto, con il modulo `singularity`. Usa il Python 3.8 o successivo installato sul computer, con o senza numpy.

L'interfaccia è in italiano, inglese, francese, tedesco, spagnolo e polacco.

| | |
|---|---|
| ![Fit di impedenza](docs/esempi/impedenza-due-costanti-di-tempo.png) | ![Gascromatografia](docs/esempi/gascromatografia.png) |
| Impedenza con due costanti di tempo | Gascromatografia di una miscela |
| ![Voltammetria ciclica](docs/esempi/voltammetria-ciclica.png) | ![Butler-Volmer](docs/esempi/butler-volmer.png) |
| Voltammetria ciclica a più velocità | Fit di Butler-Volmer |

## Installazione

| Sistema | File della [release](https://github.com/DarthPlasma/Singularity/releases/latest) | Requisiti |
|---|---|---|
| macOS | `Singularity-…-macos.dmg` | processore Apple, macOS 26 o successivo |
| Windows | `Singularity-…-windows.zip` | 64 bit; si estrae e si avvia `Singularity.exe` |
| Linux | `Singularity-…-linux-x86_64.AppImage` | 64 bit, recente almeno quanto Ubuntu 22.04 |

I programmi non sono firmati, quindi il sistema può avvisare al primo avvio:

- **macOS:** *Impostazioni di Sistema → Privacy e sicurezza → Apri comunque*.
- **Windows:** *Ulteriori informazioni → Esegui comunque*.
- **Linux:** rendi il file eseguibile con `chmod +x`.

## Per cominciare

1. Scarica un progetto dalla cartella [examples](examples/) e aprilo con *File → Apri progetto…*. La nota «Leggimi» spiega i dati e propone qualche prova.
2. Per i tuoi dati usa *File → Importa dati…*, che legge file TXT, CSV, DAT ed Excel (XLSX).
3. Il [manuale](docs/Manuale-Singularity.pdf) descrive tutto il resto.

## Compilare dal codice

Servono CMake 3.21, un compilatore C++20 e Qt 6 (Widgets e Svg).

```bash
cmake -S . -B build-qt -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build-qt -j8
```

```bash
build-qt/sing-tests
```

La struttura del codice è descritta in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) (in inglese).

## In English

Singularity is a column-based program for analysing and plotting lab data, with units of measurement carried through every calculation. It includes impedance fitting, voltammetry, battery cycling, Tafel, Butler-Volmer, Koutecký-Levich and Mott-Schottky analysis, chromatography, statistics, publication-ready graphs and Python scripting. The interface is available in English, French, German, Spanish, Polish and Italian (*Impostazioni → Lingua*); the manual is in Italian for now.
