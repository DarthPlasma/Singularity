# Progetti di esempio

Si aprono con *File → Apri progetto…*. Ognuno ha una nota «Leggimi» con l'origine dei dati, i valori veri usati per generarli e qualche prova da fare.

**Tutti i dati sono simulati**, con un po' di rumore: servono a imparare il programma e a controllare che le analisi ritrovino i valori di partenza.

| Progetto | Che cosa mostra |
|---|---|
| [batteria-scarica.sgp](batteria-scarica.sgp) | Scarica a C/5, 1C e 2C: carica, capacità specifica ed energia calcolate con le unità |
| [cella-a-combustibile.sgp](cella-a-combustibile.sgp) | Polarizzazione e potenza a 60 e 80 °C, con i cursori sulla potenza massima |
| [impedenza-due-costanti-di-tempo.sgp](impedenza-due-costanti-di-tempo.sgp) | Fit con circuito equivalente e verifica di Kramers-Kronig |
| [tafel-corrosione.sgp](tafel-corrosione.sgp) | Potenziale e corrente di corrosione dalle rette di Tafel |
| [butler-volmer.sgp](butler-volmer.sgp) | Corrente di scambio e coefficienti di trasferimento |
| [voltammetria-ciclica.sgp](voltammetria-ciclica.sgp) | Coppia reversibile a cinque velocità, confrontata con Randles-Sevcik |
| [co-stripping.sgp](co-stripping.sgp) | Carica del picco con sottrazione del fondo e area attiva del platino |
| [gascromatografia.sgp](gascromatografia.sgp) | Quattro gas, due picchi sovrapposti, taratura e concentrazioni |

I progetti si rigenerano con `Singularity --make-examples examples`.
