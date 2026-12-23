// The tools an assistant has: what they are and what they do.
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "app/AnalysisView.h"
#include "app/Batch.h"
#include "app/Dialogs.h"
#include "app/EisWindow.h"
#include "app/Electro.h"
#include "app/Fits.h"
#include "app/Signals.h"
#include "app/Statistics.h"
#include "app/GraphWindow.h"
#include "app/ImpedanceGraph.h"
#include "app/CircuitEditor.h"
#include "app/Lang.h"
#include "app/LayoutWindow.h"
#include "app/MainWindow.h"
#include "app/Mcp.h"
#include "app/PdfReport.h"
#include "app/TableDialogs.h"
#include "app/WorksheetWindow.h"
#include "core/expr.h"
#include "core/textio.h"
#include "eis/circuit.h"
#include "stats/stats.h"

using sing::Column;
using sing::ColumnKind;
using sing::ColumnRole;
using sing::Worksheet;

namespace mcp {

const QList<Tool>& tools() {
    static const QList<Tool> all = {
        {"progetto", Effect::Read,
         "Elenca tutto ciò che c'è nel progetto aperto: fogli con le loro colonne (nome, unità, formula, righe), grafici con le serie, analisi con i risultati, costanti, note. Da chiamare per primo.",
         R"J({"properties":{}})J"},
        {"leggi_foglio", Effect::Read, "I valori di un foglio, al massimo 2000 righe per volta. Le celle vuote sono null.",
         R"J({"properties":{"foglio":{"type":"string"},"colonne":{"type":"array","items":{"type":"string"},"description":"nomi brevi o lunghi; senza: tutte"},"da_riga":{"type":"integer","description":"da 1"},"a_riga":{"type":"integer"}},"required":["foglio"]})J"},
        {"statistica", Effect::Read, "Statistica descrittiva di una colonna: n, media, deviazione standard, minimo, mediana, massimo…",
         R"J({"properties":{"foglio":{"type":"string"},"colonna":{"type":"string"}},"required":["foglio","colonna"]})J"},
        {"immagine", Effect::Read, "L'immagine di un grafico, di un'analisi o di un layout, per vedere com'è venuto.",
         R"J({"properties":{"nome":{"type":"string"}},"required":["nome"]})J"},
        {"leggi_nota", Effect::Read, "Il testo di una nota del progetto.", R"J({"properties":{"nota":{"type":"string"}},"required":["nota"]})J"},
        {"riferimento", Effect::Read, "Gli elenchi utili per scrivere formule: funzioni, costanti fondamentali, modelli pronti per i fit, circuiti per l'impedenza.",
         R"J({"properties":{"argomento":{"type":"string","enum":["funzioni","costanti","fit","circuiti"]}},"required":["argomento"]})J"},
        {"fit", Effect::Read,
         "Fit di una colonna Y contro X, senza cambiare il progetto. modello: 'lineare', 'polinomio' (con grado), il nome di un modello pronto (vedi riferimento fit) o una formula in x, per esempio 'a*exp(-x/t)+y0'. Per una formula libera servono i valori iniziali.",
         R"J({"properties":{"foglio":{"type":"string"},"y":{"type":"string"},"x":{"type":"string","description":"senza: la colonna X di y"},"modello":{"type":"string"},"grado":{"type":"integer"},"iniziali":{"type":"object","additionalProperties":{"type":"number"}},"per_origine":{"type":"boolean"}},"required":["foglio","y","modello"]})J"},
        {"crea_foglio", Effect::Change,
         "Crea un foglio con le colonne date. Una colonna ha valori (numeri, testi o null) oppure una formula che usa i nomi brevi delle altre (A, B, C… nell'ordine), per esempio 'A*2' o 'ln(B)'. Le unità si combinano da sole nelle formule.",
         R"J({"properties":{"nome":{"type":"string"},"colonne":{"type":"array","items":{"type":"object","properties":{"nome":{"type":"string"},"unita":{"type":"string"},"commento":{"type":"string","description":"va nella legenda dei grafici"},"ruolo":{"type":"string","enum":["X","Y","Z","errore_x","errore_y","etichetta"]},"valori":{"type":"array","items":{"type":["number","string","null"]}},"formula":{"type":"string"}}}}},"required":["nome","colonne"]})J"},
        {"aggiungi_colonne", Effect::Change, "Aggiunge colonne in fondo a un foglio; le colonne si scrivono come in crea_foglio.",
         R"J({"properties":{"foglio":{"type":"string"},"colonne":{"type":"array","items":{"type":"object"}}},"required":["foglio","colonne"]})J"},
        {"modifica_colonna", Effect::Change, "Cambia una colonna: solo i campi dati. Con da_riga i valori sostituiscono da quella riga in poi; senza, sostituiscono tutta la colonna.",
         R"J({"properties":{"foglio":{"type":"string"},"colonna":{"type":"string"},"nome":{"type":"string"},"unita":{"type":"string"},"commento":{"type":"string"},"ruolo":{"type":"string","enum":["X","Y","Z","errore_x","errore_y","etichetta"]},"formula":{"type":"string","description":"vuota: toglie la formula"},"valori":{"type":"array","items":{"type":["number","string","null"]}},"da_riga":{"type":"integer"}},"required":["foglio","colonna"]})J"},
        {"elimina_colonne", Effect::Change, "Elimina colonne di un foglio.",
         R"J({"properties":{"foglio":{"type":"string"},"colonne":{"type":"array","items":{"type":"string"}}},"required":["foglio","colonne"]})J"},
        {"crea_grafico", Effect::Change,
         "Crea un grafico con le serie date (colonne dei fogli). I titoli degli assi vuoti vengono da nomi e unità delle colonne. Nei testi: /d pedice /d, /u apice /u.",
         R"J({"properties":{"nome":{"type":"string"},"serie":{"type":"array","items":{"type":"object","properties":{"foglio":{"type":"string"},"x":{"type":"string"},"y":{"type":"string"},"errore":{"type":"string"},"errore_x":{"type":"string"},"z":{"type":"string","description":"colonna che dà il colore: dei simboli, o di una mappa; in un grafico 3D l'altezza"},"colonne_z":{"type":"array","items":{"type":"string"},"description":"mappa da una tabella: una colonna per ogni valore di Y, al posto di y e z"},"valori_y":{"type":"array","items":{"type":"number"},"description":"la Y di ognuna delle colonne_z"},"nome":{"type":"string"},"stile":{"type":"string","enum":["linea","simboli","linea_simboli","colonne","mappa"]},"colore":{"type":"string","description":"#rrggbb"},"spessore":{"type":"number"},"simbolo":{"type":"string","enum":["cerchio","quadrato","triangolo","rombo","croce","piu","cerchio_vuoto","quadrato_vuoto","triangolo_vuoto","rombo_vuoto"]},"grandezza_simbolo":{"type":"number"},"asse_destro":{"type":"boolean"},"in_legenda":{"type":"boolean"}},"required":["foglio"]}},"titolo":{"type":"string"},"x":{"type":"object","description":"titolo, min, max, automatico, passo, log, invertito, interruzione: [da, a] è il tratto da saltare ([] la toglie)"},"y":{"type":"object"},"y_destro":{"type":"object"},"legenda":{"type":"boolean"},"griglia":{"type":"boolean"},"stessa_scala":{"type":"boolean","description":"per i Nyquist"},"dimensione":{"type":"string","enum":["singola","doppia"],"description":"colonna di un articolo"},"circuito":{"type":"string","description":"circuito equivalente in un riquadro, R0-p(R1,CPE1)"},)J"
         R"J("testi":{"type":"array","items":{"type":"object","properties":{"testo":{"type":"string"},"x":{"type":"number"},"y":{"type":"number"},"freccia":{"type":"string","enum":["nessuna","punta","doppia","linea"]},"x_punta":{"type":"number"},"y_punta":{"type":"number"},"fisso":{"type":"boolean","description":"coordinate da 0 a 1 del riquadro, dall'alto a sinistra, invece dei dati"},"colore":{"type":"string"},"spessore":{"type":"number"},"dimensione":{"type":"number","description":"pt"},"bordo":{"type":"boolean"}},"required":["x","y"]},"description":"testi e frecce sul grafico; x e y sono il centro del testo o l'inizio della freccia"},"ingrandimenti":{"type":"array","items":{"type":"object","properties":{"x":{"type":"array","items":{"type":"number"}},"y":{"type":"array","items":{"type":"number"}},"posizione":{"type":"array","items":{"type":"number"},"description":"[0..1, 0..1] dello spazio libero, dall'alto a sinistra"},"larghezza":{"type":"number","description":"0.1..1 del grafico"},"altezza":{"type":"number"},"segna_zona":{"type":"boolean"},"linee":{"type":"boolean"},"numeri":{"type":"boolean"}},"required":["x","y"]},"description":"riquadri che mostrano ingrandita la zona x: [da, a], y: [da, a]"},"scala_colori":{"type":"object","properties":{"colori":{"type":"string","enum":["viridis","inferno","blu_rosso","arcobaleno","grigi"]},"invertita":{"type":"boolean"},"log":{"type":"boolean"},"min":{"type":"number"},"max":{"type":"number"},"automatico":{"type":"boolean"},"titolo":{"type":"string"},"barra":{"type":"boolean"},"sfumata":{"type":"boolean"},"curve_di_livello":{"type":"integer"}},"description":"per le serie con z"},)J"
         R"J("grafico_3d":{"type":"object","properties":{"attivo":{"type":"boolean"},"rotazione":{"type":"number","description":"gradi, attorno all'asse Z"},"altezza_sguardo":{"type":"number","description":"gradi: 0 di fronte, 90 dall'alto"},"ingrandimento":{"type":"number"},"lunghezza_y":{"type":"number","description":"del lato Y rispetto a X"},"lunghezza_z":{"type":"number"},"colore":{"type":"string","enum":["z","y","serie"]},"superficie":{"type":"string","enum":["piena","piena_reticolo","reticolo"]},"linee_reticolo":{"type":"integer"},"luce":{"type":"boolean"},"mappa_sul_piano":{"type":"boolean"},"curve_separate":{"type":"boolean","description":"una curva per ogni valore di Y"},"chiuse_al_piano":{"type":"boolean","description":"le curve nascondono quelle dietro"},"griglia":{"type":"boolean"}},"description":"disegna il grafico nello spazio: la z di ogni serie è l'altezza, mappa è una superficie, colonne sono steli. {} basta"},"z":{"type":"object","description":"asse Z di un grafico 3D, come x"}},"required":["serie"]})J"},
        {"modifica_grafico", Effect::Change,
         "Cambia un grafico: solo i campi dati, scritti come in crea_grafico. serie: con 'indice' (da 1) cambia quella serie, senza ne aggiunge una. togli_serie: indici da togliere. testi e ingrandimenti sostituiscono tutti quelli che ci sono. riquadro: quale, se il grafico ne ha più d'uno (da 1).",
         R"J({"properties":{"grafico":{"type":"string"},"riquadro":{"type":"integer"},"serie":{"type":"array","items":{"type":"object"}},"togli_serie":{"type":"array","items":{"type":"integer"}},"titolo":{"type":"string"},"x":{"type":"object"},"y":{"type":"object"},"y_destro":{"type":"object"},"legenda":{"type":"boolean"},"griglia":{"type":"boolean"},"stessa_scala":{"type":"boolean"},"dimensione":{"type":"string","enum":["singola","doppia"]},"circuito":{"type":"string"},"testi":{"type":"array","items":{"type":"object"}},"ingrandimenti":{"type":"array","items":{"type":"object"}},"scala_colori":{"type":"object"},"grafico_3d":{"type":"object"},"z":{"type":"object"}},"required":["grafico"]})J"},
        {"analisi_impedenza", Effect::Change,
         "Fit di uno spettro con un circuito equivalente. Circuito: '-' in serie, p(…,…) in parallelo; elementi R, C, L, CPE, W, Wo, Ws, G, per esempio 'R0-p(R1,CPE1)'. Resta nel progetto come analisi.",
         R"J({"properties":{"foglio":{"type":"string"},"frequenza":{"type":"string"},"z_reale":{"type":"string"},"z_immaginaria":{"type":"string"},"circuito":{"type":"string"},"iniziali":{"type":"object","additionalProperties":{"type":"number"},"description":"senza: stimati dai dati"},"fissi":{"type":"array","items":{"type":"string"}},"avvii":{"type":"integer","description":"fit ripetuti da valori casuali"}},"required":["foglio","frequenza","z_reale","z_immaginaria","circuito"]})J"},
        {"analisi_voltammetria", Effect::Change,
         "Integra un picco voltammetrico sopra una linea di base: carica, area, altezza, FWHM. punti_base sono potenziali, nell'unità della colonna: 2 per una retta, 3-6 per una spline.",
         R"J({"properties":{"foglio":{"type":"string"},"potenziale":{"type":"string"},"corrente":{"type":"string"},"velocita":{"type":"number"},"unita_velocita":{"type":"string","description":"mV/s se manca"},"scansione":{"type":"integer","description":"da 1"},"scansione_di_fondo":{"type":"integer"},"punti_base":{"type":"array","items":{"type":"number"}}},"required":["foglio","potenziale","corrente","velocita","punti_base"]})J"},
        {"analisi_cromatografia", Effect::Change, "Picchi di un cromatogramma: per ognuno inizio e fine della base ed eventuali cime sovrapposte, nell'unità della colonna del tempo.",
         R"J({"properties":{"foglio":{"type":"string"},"tempo":{"type":"string"},"segnale":{"type":"string"},"picchi":{"type":"array","items":{"type":"object","properties":{"base":{"type":"array","items":{"type":"number"}},"cime":{"type":"array","items":{"type":"number"}}},"required":["base"]}},"metodo":{"type":"string","enum":["integrazione","gaussiane","emg"]},"taratura":{"type":"string","description":"nome di una taratura del progetto"},"conc_standard_interno":{"type":"number","description":"nel campione, nell'unità della taratura; senza, quella della taratura"}},"required":["foglio","tempo","segnale","picchi"]})J"},
        {"analisi_picchi", Effect::Change,
         "Picchi di uno spettro o di un diffrattogramma: linea di base e fit di tutti i picchi insieme; dà posizione, altezza, area, FWHM con gli errori, in XRD anche d (Bragg) e cristalliti (Scherrer), in UV-Vis l'energia. Senza posizioni i picchi si cercano da soli.",
         R"J({"properties":{"foglio":{"type":"string"},"x":{"type":"string"},"y":{"type":"string"},"tecnica":{"type":"string","enum":["generica","xrd","raman","uv-vis"]},"posizioni":{"type":"array","items":{"type":"number"},"description":"cime di partenza, nell'unità della colonna x"},"altezza_minima":{"type":"number","description":"per la ricerca, % del picco più alto; 3 se manca"},"da":{"type":"number"},"a":{"type":"number"},"verso_il_basso":{"type":"boolean"},"linea_di_base":{"type":"string","enum":["nessuna","retta","punti","automatica"]},"punti_base":{"type":"array","items":{"type":"number"}},"rigidita":{"type":"number","description":"% dell'intervallo, per la linea automatica"},"forma":{"type":"string","enum":["gaussiana","lorentziana","pseudo-voigt"]},"stessa_larghezza":{"type":"boolean"},"radiazione":{"type":"string","enum":["Cu","Co","Mo","Cr","Fe","Ag"]},"righe":{"type":"string","enum":["doppietto","media","ka1"],"description":"xrd: Ka1 e Ka2 separate, come una riga sola, o solo Ka1"},"lunghezza_d_onda_A":{"type":"number","description":"al posto della radiazione"},"k_scherrer":{"type":"number"},"larghezza_strumentale":{"type":"number","description":"gradi 2theta"}},"required":["foglio","x","y","tecnica"]})J"},
        {"batteria", Effect::Change, "Cicli di carica e scarica: capacità, efficienza coulombica, ritenzione, energie per ciclo, curve potenziale-capacità e dQ/dV. Il tempo deve essere quello totale della prova.",
         R"J({"properties":{"foglio":{"type":"string"},"tempo":{"type":"string"},"corrente":{"type":"string"},"potenziale":{"type":"string"},"ciclo":{"type":"string","description":"colonna con il numero del ciclo; senza: si trova dalla corrente"},"massa_mg":{"type":"number","description":"massa attiva, se la corrente non è già divisa"},"carica_negativa":{"type":"boolean","description":"la corrente di carica è negativa"},"anodo":{"type":"boolean","description":"semicella anodica: efficienza carica/scarica"},"ciclo_riferimento":{"type":"integer"},"cicli":{"type":"string","description":"da disegnare: 1, 2, 5-7, ultimo"},"passo_mV":{"type":"number","description":"per dQ/dV, 5 se manca; 0: non calcolare"},"lisciatura":{"type":"integer"}},"required":["foglio","tempo","corrente"]})J"},
        {"correggi_ir", Effect::Change, "Aggiunge accanto alla corrente il potenziale corretto per la caduta ohmica, come formula.",
         R"J({"properties":{"foglio":{"type":"string"},"corrente":{"type":"string","description":"la sua X è il potenziale"},"resistenza":{"type":"number","description":"Ω"},"percentuale":{"type":"number","description":"85 se manca"},"area_cm2":{"type":"number","description":"serve con una densità di corrente"}},"required":["foglio","corrente","resistenza"]})J"},
        {"koutecky_levich", Effect::Change, "Analisi di Koutecký-Levich su curve a più velocità di rotazione: n e jk a ogni potenziale. Senza i dati dell'elettrolita vale O2 in KOH 0,1 M.",
         R"J({"properties":{"curve":{"type":"array","items":{"type":"object","properties":{"foglio":{"type":"string"},"y":{"type":"string"},"valore":{"type":"number","description":"giri al minuto"}},"required":["foglio","y"]}},"potenziali":{"type":"array","items":{"type":"number"},"description":"V"},"area_cm2":{"type":"number","description":"se è una corrente"},"D_cm2_s":{"type":"number"},"viscosita_cm2_s":{"type":"number"},"concentrazione_mM":{"type":"number"}},"required":["curve","potenziali"]})J"},
        {"mott_schottky", Effect::Change, "1/C² contro il potenziale: densità dei portatori, tipo n o p, potenziale di banda piatta. La colonna è una capacità o, con la frequenza, Z''.",
         R"J({"properties":{"foglio":{"type":"string"},"potenziale":{"type":"string"},"colonna":{"type":"string"},"frequenza_Hz":{"type":"number","description":"solo per Z''"},"area_cm2":{"type":"number","description":"se la colonna non è già per area"},"epsilon":{"type":"number","description":"costante dielettrica relativa"},"temperatura_C":{"type":"number"},"da_V":{"type":"number","description":"inizio del tratto dritto"},"a_V":{"type":"number"}},"required":["foglio","potenziale","colonna","epsilon"]})J"},
        {"doppio_strato", Effect::Change, "Capacità di doppio strato e area attiva (ECSA) da voltammetrie a più velocità di scansione.",
         R"J({"properties":{"curve":{"type":"array","items":{"type":"object","properties":{"foglio":{"type":"string"},"y":{"type":"string"},"valore":{"type":"number","description":"velocità di scansione, mV/s"}},"required":["foglio","y"]}},"potenziale_V":{"type":"number"},"capacita_specifica":{"type":"number","description":"µF/cm², 40 se manca"},"area_cm2":{"type":"number","description":"geometrica"}},"required":["curve","potenziale_V"]})J"},
        {"randles_sevcik", Effect::Change, "Trova i picchi di voltammetrie a più velocità di scansione e ricava il coefficiente di diffusione, ΔEp ed E½.",
         R"J({"properties":{"curve":{"type":"array","items":{"type":"object","properties":{"foglio":{"type":"string"},"y":{"type":"string"},"valore":{"type":"number","description":"velocità di scansione, mV/s"}},"required":["foglio","y"]}},"n":{"type":"number"},"area_cm2":{"type":"number","description":"se è una corrente"},"concentrazione_mM":{"type":"number"},"temperatura_C":{"type":"number"},"irreversibile":{"type":"boolean"},"alfa":{"type":"number"},"base_anodica":{"type":"array","items":{"type":"number"},"description":"due potenziali in V fra cui passa la linea di base; senza: zero"},"base_catodica":{"type":"array","items":{"type":"number"}},"cerca_fra":{"type":"array","items":{"type":"number"}}},"required":["curve","concentrazione_mM"]})J"},
        {"confronta_modelli", Effect::Change, "Prova più modelli sugli stessi punti e li ordina per AICc. Modelli: 'lineare', 'polinomio 3', un modello pronto (riferimento fit) o una formula con i valori iniziali: 'a*exp(-x/t); a=1, t=10'.",
         R"J({"properties":{"foglio":{"type":"string"},"y":{"type":"string"},"modelli":{"type":"array","items":{"type":"string"}}},"required":["foglio","y","modelli"]})J"},
        {"fit_globale", Effect::Change, "Una formula su più curve, con alcuni parametri comuni a tutte. Nella formula p è il valore della curva.",
         R"J({"properties":{"curve":{"type":"array","items":{"type":"object","properties":{"foglio":{"type":"string"},"y":{"type":"string"},"valore":{"type":"number","description":"il numero p della curva"}},"required":["foglio","y"]}},"formula":{"type":"string","description":"in x, o il nome di un modello pronto"},"iniziali":{"type":"object","additionalProperties":{"type":"number"}},"comuni":{"type":"array","items":{"type":"string"}},"fissi":{"type":"array","items":{"type":"string"}},"peso_uguale":{"type":"boolean"}},"required":["curve","formula"]})J"},
        {"fit_su_curve", Effect::Change, "Lo stesso modello su più curve, ognuna con i suoi parametri: una tabella con una riga per curva e un grafico con i dati e i modelli. Modello: 'lineare', 'polinomio 3', un modello pronto (riferimento fit) o una formula in x.",
         R"J({"properties":{"curve":{"type":"array","items":{"type":"object","properties":{"foglio":{"type":"string"},"y":{"type":"string"},"valore":{"type":"number","description":"diventa la X della tabella: temperatura, concentrazione…"}},"required":["foglio","y"]}},"modello":{"type":"string"},"iniziali":{"type":"object","additionalProperties":{"type":"number"},"description":"senza, con un modello pronto: stimati su ogni curva"},"fissi":{"type":"array","items":{"type":"string"}},"dalla_precedente":{"type":"boolean","description":"ogni fit parte dal risultato del precedente"}},"required":["curve","modello"]})J"},
        {"spettro_fft", Effect::Change, "Spettro di frequenza di un segnale (FFT): foglio con ampiezza, densità di potenza e fase, grafico, e le frequenze che spiccano.",
         R"J({"properties":{"foglio":{"type":"string"},"y":{"type":"string"},"tempo":{"type":"string","description":"colonna del tempo, o altra X crescente; senza: passo_s"},"passo_s":{"type":"number","description":"secondi tra un punto e l'altro, se non c'è la colonna"},"finestra":{"type":"string","enum":["nessuna","hann","hamming","blackman","flattop"]},"togli":{"type":"string","enum":["niente","media","retta"]},"tratti":{"type":"integer","description":"media su più tratti (Welch), 1 se manca"},"densita":{"type":"boolean","description":"nel grafico la densità di potenza su assi logaritmici"}},"required":["foglio","y"]})J"},
        {"filtra_segnale", Effect::Change, "Filtro di frequenza senza ritardo (Butterworth avanti e indietro, o taglio della rete elettrica e dei suoi multipli): aggiunge accanto a ogni segnale la colonna filtrata.",
         R"J({"properties":{"foglio":{"type":"string"},"colonne":{"type":"array","items":{"type":"string"}},"tempo":{"type":"string"},"passo_s":{"type":"number"},"filtro":{"type":"string","enum":["passa_basso","passa_alto","passa_banda","elimina_banda","rete"]},"frequenza":{"type":"number","description":"Hz; di taglio, inizio della banda, o della rete (50 se manca)"},"frequenza_fine":{"type":"number","description":"fine della banda"},"ordine":{"type":"integer","description":"4 se manca"},"larghezza":{"type":"number","description":"del taglio di rete, Hz, 5 se manca"},"multipli":{"type":"integer","description":"di rete, 5 se manca"},"grafico":{"type":"boolean"}},"required":["foglio","colonne","filtro"]})J"},
        {"confronta_gruppi", Effect::Change, "Confronta due o più gruppi: ANOVA a una via, ANOVA di Welch o Kruskal-Wallis, con i confronti a coppie (Tukey, Bonferroni, Holm; Games-Howell per Welch, Dunn per Kruskal-Wallis). Crea un foglio con i gruppi, uno con le coppie e un grafico.",
         R"J({"properties":{"foglio":{"type":"string"},"colonne":{"type":"array","items":{"type":"string"},"description":"una per gruppo"},"valori":{"type":"string","description":"in alternativa a colonne, con gruppo"},"gruppo":{"type":"string","description":"la colonna che dice il gruppo di ogni riga"},"test":{"type":"string","enum":["anova","welch","kruskal"]},"coppie":{"type":"string","enum":["tukey","bonferroni","holm","nessuna"],"description":"per welch e kruskal conta solo nessuna"},"alfa":{"type":"number","description":"0.05 se manca"}},"required":["foglio"]})J"},
        {"anova_due_vie", Effect::Change, "ANOVA a due vie, una riga per misura: effetto di due fattori e della loro interazione (somme dei quadrati di tipo III), con il grafico delle medie.",
         R"J({"properties":{"foglio":{"type":"string"},"valori":{"type":"string"},"fattore_1":{"type":"string"},"fattore_2":{"type":"string"},"senza_interazione":{"type":"boolean"},"alfa":{"type":"number"}},"required":["foglio","valori","fattore_1","fattore_2"]})J"},
        {"test_non_parametrico", Effect::Change, "Test sui ranghi: mann_whitney (due colonne indipendenti), wilcoxon (due colonne appaiate per riga), friedman (tre o più colonne degli stessi campioni). Per gruppi indipendenti: confronta_gruppi con kruskal.",
         R"J({"properties":{"foglio":{"type":"string"},"colonne":{"type":"array","items":{"type":"string"}},"test":{"type":"string","enum":["mann_whitney","wilcoxon","friedman"]},"alfa":{"type":"number"}},"required":["foglio","colonne","test"]})J"},
        {"test_normalita", Effect::Change, "Shapiro-Wilk e Anderson-Darling su una o più colonne, con un grafico Q-Q per ognuna. I risultati danno la p di Shapiro-Wilk (oltre 5000 valori, di Anderson-Darling).",
         R"J({"properties":{"foglio":{"type":"string"},"colonne":{"type":"array","items":{"type":"string"}},"alfa":{"type":"number"}},"required":["foglio","colonne"]})J"},
        {"componenti_principali", Effect::Change, "Analisi delle componenti principali (PCA): righe = campioni, colonne = variabili. Crea fogli e grafici di punteggi, pesi e varianza spiegata.",
         R"J({"properties":{"foglio":{"type":"string"},"colonne":{"type":"array","items":{"type":"string"}},"nomi":{"type":"string","description":"colonna con il nome o il gruppo delle righe"},"non_standardizzare":{"type":"boolean","description":"solo centrate sulla media, come per gli spettri"},"componenti":{"type":"integer","description":"senza: quelle che spiegano il 95%"}},"required":["foglio","colonne"]})J"},
        {"tafel", Effect::Change, "Analisi di Tafel di una o più curve di polarizzazione (corrente con X potenziale): pendenze, α, E_corr, i_corr, una riga per curva, e il grafico.",
         R"J({"properties":{"curve":{"type":"array","items":{"type":"object","properties":{"foglio":{"type":"string"},"y":{"type":"string"},"valore":{"type":"number","description":"diventa la X della tabella: temperatura, concentrazione…"}},"required":["foglio","y"]}},"finestra_anodica_mV":{"type":"array","items":{"type":"number"},"description":"due sovratensioni positive dal potenziale di corrente minima; senza: 50 e 150"},"finestra_catodica_mV":{"type":"array","items":{"type":"number"}},"n":{"type":"integer"},"temperatura_C":{"type":"number"}},"required":["curve"]})J"},
        {"butler_volmer", Effect::Change, "Fit di Butler-Volmer di una o più curve di polarizzazione: corrente di scambio, αa, αc ed E_eq, una riga per curva, e il grafico.",
         R"J({"properties":{"curve":{"type":"array","items":{"type":"object","properties":{"foglio":{"type":"string"},"y":{"type":"string"},"valore":{"type":"number","description":"diventa la X della tabella: temperatura, concentrazione…"}},"required":["foglio","y"]}},"n":{"type":"integer"},"temperatura_C":{"type":"number"},"E_eq":{"type":"number","description":"V, fisso; senza: dal fit"},"finestra_mV":{"type":"number","description":"usa solo |η| fino a questo valore"}},"required":["curve"]})J"},
        {"ripeti_analisi", Effect::Change, "Ripete un'analisi già fatta su altri fogli con le stesse scelte e crea una tabella riassuntiva.",
         R"J({"properties":{"analisi":{"type":"string"},"fogli":{"type":"array","items":{"type":"string"}},"stima_da_capo":{"type":"boolean"}},"required":["analisi","fogli"]})J"},
        {"tabella_riassuntiva", Effect::Change, "Un foglio con una riga per ogni analisi, tutte dello stesso tipo.",
         R"J({"properties":{"analisi":{"type":"array","items":{"type":"string"}}},"required":["analisi"]})J"},
        {"grafico_impedenza", Effect::Change, "Sovrappone gli spettri delle analisi di impedenza (e dei fogli con Hz e Ω) in un Nyquist, un Bode o entrambi.",
         R"J({"properties":{"spettri":{"type":"array","items":{"type":"string"},"description":"nomi di analisi o fogli; senza: tutte le analisi"},"tipo":{"type":"string","enum":["nyquist","bode","entrambi"]},"curve_dei_fit":{"type":"boolean"},"circuito":{"type":"string"}}})J"},
        {"filtra_foglio", Effect::Change,
         "Mostra solo le righe di un foglio con un certo valore in una colonna; le altre restano nel foglio ma fuori da grafici, fit e statistiche (le formule le usano ancora). Più colonne filtrate si sommano. Senza condizione toglie il filtro della colonna, senza colonna tutti.",
         R"J({"properties":{"foglio":{"type":"string"},"colonna":{"type":"string"},"condizione":{"type":"string","enum":["=","≠",">","≥","<","≤","tra","fuori","vuota","non vuota","uno di","contiene","non contiene","inizia con"]},"valori":{"type":"array","items":{},"description":"uno; due per tra e fuori; quanti si vuole per uno di. I numeri nell'unità della colonna"}},"required":["foglio"]})J"},
        {"trova_sostituisci", Effect::Change, "Sostituisce un testo o un numero nelle celle di un foglio. Le colonne con una formula e le righe filtrate non si toccano.",
         R"J({"properties":{"foglio":{"type":"string"},"colonne":{"type":"array","items":{"type":"string"},"description":"senza: tutte"},"cerca":{"type":"string","description":"vuoto con cella_intera: le celle vuote"},"sostituisci":{"type":"string"},"cella_intera":{"type":"boolean","description":"per i numeri confronta il valore"},"maiuscole":{"type":"boolean","description":"distingue maiuscole e minuscole"}},"required":["foglio","cerca","sostituisci"]})J"},
        {"unisci_fogli", Effect::Change, "Affianca due fogli in uno nuovo, dove le colonne in comune hanno lo stesso valore. Le unità compatibili si convertono.",
         R"J({"properties":{"primo":{"type":"string"},"colonna_primo":{"type":"string"},"secondo":{"type":"string"},"colonna_secondo":{"type":"string"},"righe":{"type":"string","enum":["comuni","tutte_del_primo","tutte"]},"tolleranza":{"type":"number","description":"per i numeri, nell'unità del primo: prende la riga più vicina del secondo"}},"required":["primo","colonna_primo","secondo","colonna_secondo"]})J"},
        {"tabella_pivot", Effect::Change, "Raggruppa le righe di un foglio con lo stesso valore e ne calcola medie, somme e altro, in un foglio nuovo.",
         R"J({"properties":{"foglio":{"type":"string"},"righe":{"type":"array","items":{"type":"string"},"description":"una o due colonne: una riga per ogni loro valore"},"colonne":{"type":"string","description":"una colonna del risultato per ogni valore di questa"},"valori":{"type":"array","items":{"type":"string"}},"calcoli":{"type":"array","items":{"type":"string","enum":["n","somma","media","dev_standard","errore_standard","minimo","massimo","mediana"]}}},"required":["foglio","righe","calcoli"]})J"},
        {"costante", Effect::Change, "Aggiunge una costante al foglio Costanti; nelle formule si usa come $nome.",
         R"J({"properties":{"nome":{"type":"string"},"valore":{"type":"number"},"unita":{"type":"string"}},"required":["nome","valore"]})J"},
        {"scrivi_nota", Effect::Change, "Crea una nota di testo o sostituisce il testo di una che c'è già.",
         R"J({"properties":{"nota":{"type":"string"},"testo":{"type":"string"}},"required":["nota","testo"]})J"},
        {"rinomina", Effect::Change, "Cambia il nome di un foglio, un grafico, un'analisi, un layout o una nota.",
         R"J({"properties":{"nome":{"type":"string"},"nuovo_nome":{"type":"string"}},"required":["nome","nuovo_nome"]})J"},
        {"elimina", Effect::Change, "Elimina un foglio, un grafico, un'analisi, un layout o una nota. Non si può annullare: fallo solo se l'utente lo ha chiesto.",
         R"J({"properties":{"nome":{"type":"string"}},"required":["nome"]})J"},
        {"annulla", Effect::Change, "Annulla l'ultima modifica di un foglio o di un grafico.", R"J({"properties":{"nome":{"type":"string"}},"required":["nome"]})J"},
        {"importa_dati", Effect::Change, "Importa un file di testo, CSV o Excel (.xlsx) in un foglio nuovo.",
         R"J({"properties":{"percorso":{"type":"string","description":"assoluto"},"foglio_del_file":{"type":"string","description":"per Excel; senza: il primo con numeri"},"decimale":{"type":"string","enum":[".",","]},"salta_righe":{"type":"integer"}},"required":["percorso"]})J"},
        {"salva_progetto", Effect::Disk, "Salva il progetto (.sgp). Senza percorso: nel suo file.", R"J({"properties":{"percorso":{"type":"string","description":"assoluto, .sgp"}}})J"},
        {"esporta_grafico", Effect::Disk, "Esporta un grafico o un layout in un'immagine: .png, .jpg, .svg o .pdf.",
         R"J({"properties":{"nome":{"type":"string"},"percorso":{"type":"string","description":"assoluto"},"dpi":{"type":"number","description":"per png e jpg, 300 se manca"}},"required":["nome","percorso"]})J"},
        {"report_pdf", Effect::Disk, "Scrive un report in PDF con parti del progetto, nell'ordine dato: grafici, layout, analisi, fogli e note per nome, titoli di sezione, testi e salti di pagina. Senza contenuto: quello scelto l'ultima volta, o uno proposto. Le scelte restano nel progetto.",
         R"J({"properties":{"percorso":{"type":"string","description":"assoluto, .pdf"},"titolo":{"type":"string"},"autore":{"type":"string"},"orizzontale":{"type":"boolean"},"contenuto":{"type":"array","items":{"type":"object","description":"uno tra nome, titolo, testo e pagina_nuova","properties":{"nome":{"type":"string"},"titolo":{"type":"string"},"testo":{"type":"string"},"pagina_nuova":{"type":"boolean"},"didascalia":{"type":"string"},"larghezza":{"type":"string","enum":["propria","meta","tutta"],"description":"di grafici, layout e analisi; due a metà stanno affiancati"},"righe":{"type":"integer","description":"di un foglio al massimo, 30 se manca, 0 = tutte"},"cifre":{"type":"integer"},"tabella":{"type":"boolean","description":"dei risultati di un'analisi"}}}}},"required":["percorso"]})J"},
        {"esporta_foglio", Effect::Disk, "Esporta un foglio in un file di testo: .txt con tabulazioni o .csv con punto e virgola.",
         R"J({"properties":{"foglio":{"type":"string"},"percorso":{"type":"string","description":"assoluto"}},"required":["foglio","percorso"]})J"},
    };
    return all;
}

const Tool* tool(const QString& name) {
    for (const Tool& t : tools())
        if (name == QLatin1String(t.name)) return &t;
    return nullptr;
}

QString title(const QString& name) {
    static const QHash<QString, QString> all = {
        {"progetto", tx("Leggere il progetto")},
        {"leggi_foglio", tx("Leggere un foglio")},
        {"statistica", tx("Statistica di una colonna")},
        {"immagine", tx("Guardare un grafico")},
        {"leggi_nota", tx("Leggere una nota")},
        {"riferimento", tx("Consultare gli elenchi")},
        {"fit", tx("Calcolare un fit")},
        {"crea_foglio", tx("Creare un foglio")},
        {"aggiungi_colonne", tx("Aggiungere colonne")},
        {"modifica_colonna", tx("Modificare una colonna")},
        {"elimina_colonne", tx("Eliminare colonne")},
        {"filtra_foglio", tx("Filtrare un foglio")},
        {"trova_sostituisci", tx("Trovare e sostituire")},
        {"unisci_fogli", tx("Unire due fogli")},
        {"tabella_pivot", tx("Creare una tabella pivot")},
        {"crea_grafico", tx("Creare un grafico")},
        {"modifica_grafico", tx("Modificare un grafico")},
        {"analisi_impedenza", tx("Analisi di impedenza")},
        {"analisi_voltammetria", tx("Analisi di voltammetria")},
        {"analisi_cromatografia", tx("Analisi di cromatografia")},
        {"analisi_picchi", tx("Analisi dei picchi")},
        {"batteria", tx("Analizzare i cicli di una batteria")},
        {"correggi_ir", tx("Correggere la caduta ohmica")},
        {"koutecky_levich", tx("Analisi di Koutecký-Levich")},
        {"mott_schottky", tx("Analisi di Mott-Schottky")},
        {"doppio_strato", tx("Calcolare la capacità di doppio strato")},
        {"randles_sevcik", tx("Analisi di Randles-Ševčík")},
        {"confronta_modelli", tx("Confrontare modelli")},
        {"fit_globale", tx("Fare un fit globale")},
        {"spettro_fft", tx("Calcolare uno spettro (FFT)")},
        {"filtra_segnale", tx("Filtrare un segnale")},
        {"confronta_gruppi", tx("Confrontare dei gruppi")},
        {"anova_due_vie", tx("Fare un'ANOVA a due vie")},
        {"test_non_parametrico", tx("Fare un test non parametrico")},
        {"test_normalita", tx("Fare un test di normalità")},
        {"componenti_principali", tx("Fare un'analisi PCA")},
        {"fit_su_curve", tx("Fare un fit su più curve")},
        {"tafel", tx("Analisi di Tafel")},
        {"butler_volmer", tx("Fit di Butler-Volmer")},
        {"ripeti_analisi", tx("Ripetere un'analisi su più fogli")},
        {"tabella_riassuntiva", tx("Creare una tabella riassuntiva")},
        {"grafico_impedenza", tx("Creare un grafico di impedenza")},
        {"costante", tx("Aggiungere una costante")},
        {"scrivi_nota", tx("Scrivere una nota")},
        {"rinomina", tx("Rinominare")},
        {"elimina", tx("Eliminare")},
        {"annulla", tx("Annullare l'ultima modifica")},
        {"importa_dati", tx("Importare un file")},
        {"salva_progetto", tx("Salvare il progetto")},
        {"esporta_grafico", tx("Esportare un'immagine")},
        {"report_pdf", tx("Scrivere un report in PDF")},
        {"esporta_foglio", tx("Esportare un foglio")},
    };
    const auto it = all.find(name);
    return it == all.end() ? name : *it;
}

namespace {

struct Refused {
    QString why;
};
[[noreturn]] void refuse(const QString& why) { throw Refused{why}; }

QJsonValue numberJson(double v) { return std::isfinite(v) ? QJsonValue(v) : QJsonValue(); }

class Runner {
public:
    Runner(MainWindow& mw, const QJsonObject& args) : mw_(mw), p_(mw.project()), a_(args) {}
    Reply run(const QString& name);

private:
    MainWindow& mw_;
    Project* p_;
    const QJsonObject& a_;

    // ---- finding things by name
    QString text(const char* key) const { return a_[key].toString(); }
    Worksheet* sheet(const QString& name, bool toWrite = false) const {
        for (const auto& s : p_->sheets)
            if (qs(s->name) == name) return s.get();
        for (const auto& s : p_->sheets)
            if (qs(s->name).compare(name, Qt::CaseInsensitive) == 0) return s.get();
        if (qs(p_->constantsSheet()->name).compare(name, Qt::CaseInsensitive) == 0) {
            if (toWrite) refuse("Il foglio delle costanti si cambia con lo strumento `costante`.");
            return p_->constantsSheet();
        }
        refuse("Non c'è un foglio «" + name + "».");
    }
    static int column(const Worksheet& w, const QString& name) {
        for (size_t k = 0; k < w.columns.size(); ++k)
            if (qs(w.columns[k].name) == name) return static_cast<int>(k);
        for (size_t k = 0; k < w.columns.size(); ++k)
            if (qs(w.columns[k].longName).compare(name, Qt::CaseInsensitive) == 0 || qs(w.columns[k].name).compare(name, Qt::CaseInsensitive) == 0) return static_cast<int>(k);
        QStringList all;
        for (const Column& c : w.columns) all << qs(c.name) + (c.longName.empty() ? QString() : " (" + qs(c.longName) + ")");
        refuse("Nel foglio «" + qs(w.name) + "» non c'è la colonna «" + name + "». Ci sono: " + all.join(", ") + ".");
    }
    GraphSpec* graph(const QString& name) const {
        for (const auto& g : p_->graphs)
            if (g->name == name) return g.get();
        refuse("Non c'è un grafico «" + name + "».");
    }
    AnalysisSpec* analysis(const QString& name) const {
        for (const auto& x : p_->analyses)
            if (x->name == name) return x.get();
        refuse("Non c'è un'analisi «" + name + "».");
    }
    // Any item of the navigator: 1 sheet, 2 graph, 3 analysis, 4 layout, 5 note.
    std::pair<int, quint64> item(const QString& name) const {
        for (const auto& x : p_->sheets)
            if (qs(x->name) == name) return {1, x->id};
        for (const auto& x : p_->graphs)
            if (x->name == name) return {2, x->id};
        for (const auto& x : p_->analyses)
            if (x->name == name) return {3, x->id};
        for (const auto& x : p_->layouts)
            if (x->name == name) return {4, x->id};
        for (const auto& x : p_->notes)
            if (x->name == name) return {5, x->id};
        refuse("Nel progetto non c'è «" + name + "».");
    }
    // Where a file may be written: a full path, in a folder that exists, of a kind this program writes.
    QString outPath(const QStringList& kinds) const {
        const QString path = text("percorso");
        const QFileInfo f(path);
        if (path.isEmpty() || !f.isAbsolute()) refuse("Serve un percorso assoluto.");
        if (!kinds.contains(f.suffix().toLower())) refuse("L'estensione deve essere: " + kinds.join(", ") + ".");
        if (!f.absoluteDir().exists()) refuse("La cartella non c'è: " + f.absolutePath());
        if (f.isDir()) refuse("È una cartella: " + path);
        return f.absoluteFilePath();
    }

    // ---- columns
    static ColumnRole role(const QString& r) {
        static const QHash<QString, ColumnRole> all = {{"X", ColumnRole::X}, {"Y", ColumnRole::Y}, {"Z", ColumnRole::Z}, {"errore_x", ColumnRole::XErr},
                                                       {"errore_y", ColumnRole::YErr}, {"etichetta", ColumnRole::Label}};
        if (!all.contains(r)) refuse("Ruolo sconosciuto: " + r);
        return all[r];
    }
    // whole: the column is these values; else they go over those from that row on
    static void values(Column& c, const QJsonArray& v, size_t from, bool whole) {
        bool words = false;
        for (const auto& x : v) {
            double d;
            words = words || (x.isString() && !x.toString().isEmpty() && !sing::parseNumber(ss(x.toString()), '.', d));
        }
        if (whole) {
            c.data.clear();
            c.text.clear();
            c.lo.clear();
            c.cx.clear();
            c.masked.clear();
            c.kind = words ? ColumnKind::Text : ColumnKind::Number;
        } else if (words && c.kind == ColumnKind::Number) {
            refuse("Testi in una colonna di numeri.");
        }
        for (qsizetype i = 0; i < v.size(); ++i) {
            const size_t r = from + static_cast<size_t>(i);
            if (c.kind == ColumnKind::Text) c.setText(r, ss(v[i].isDouble() ? QString::number(v[i].toDouble(), 'g', 12) : v[i].toString()));
            else if (v[i].isDouble()) c.setValue(r, v[i].toDouble());
            else if (v[i].isString()) {
                double d = NAN;
                if (!sing::parseNumber(ss(v[i].toString()), '.', d)) d = NAN;
                c.setValue(r, d);
            } else c.setValue(r, NAN);
        }
    }
    static void apply(Column& c, const QJsonObject& o, size_t from = 0, bool whole = true) {
        if (o.contains("nome")) c.longName = ss(o["nome"].toString());
        if (o.contains("unita")) {
            c.unit = ss(o["unita"].toString());
            c.unitAuto = false;
        }
        if (o.contains("commento")) c.comment = ss(o["commento"].toString());
        if (o.contains("ruolo")) c.role = role(o["ruolo"].toString());
        if (o.contains("formula")) {
            c.formula = ss(o["formula"].toString());
            if (!c.formula.empty() && !o.contains("unita")) c.unitAuto = true;
        }
        if (o.contains("valori")) {
            if (!c.formula.empty()) refuse("Una colonna ha una formula o dei valori, non entrambi.");
            values(c, o["valori"].toArray(), from, whole);
        }
    }
    static void append(Worksheet& w, const QJsonArray& columns) {
        for (const auto& v : columns) {
            const QJsonObject o = v.toObject();
            Column& c = w.addColumn(w.columns.empty() ? ColumnRole::X : ColumnRole::Y);
            c.unitAuto = o.contains("formula") && !o.contains("unita");
            apply(c, o);
            if (c.kind == ColumnKind::Text && !o.contains("ruolo")) c.role = ColumnRole::Label;
        }
    }
    static QJsonObject described(const Column& c) {
        QJsonObject o{{"colonna", qs(c.name)}, {"ruolo", sing::roleTag(c.role)}, {"righe", static_cast<int>(c.size())}};
        if (!c.longName.empty()) o["nome"] = qs(c.longName);
        if (!c.unit.empty()) o["unita"] = qs(c.unit);
        if (!c.unit.empty() && !sing::parseUnit(c.unit).ok) o["attenzione"] = "unità non riconosciuta: resta come etichetta e non entra nei calcoli";
        if (!c.comment.empty()) o["commento"] = qs(c.comment);
        if (!c.formula.empty()) o["formula"] = qs(c.formula);
        if (!c.formulaError.empty()) o["errore_formula"] = qs(c.formulaError);
        if (!c.masked.empty()) o["punti_esclusi"] = static_cast<int>(c.masked.size());
        if (c.filter) o["filtro"] = qs(sing::filterText(c));
        if (c.kind == ColumnKind::Text) o["testo"] = true;
        return o;
    }
    static QJsonObject described(const Worksheet& w) {
        QJsonArray cols;
        for (const Column& c : w.columns) cols.append(described(c));
        QJsonObject o{{"foglio", qs(w.name)}, {"righe", static_cast<int>(w.rowCount())}, {"colonne", cols}};
        if (w.hasFilter()) o["righe_filtrate"] = static_cast<int>(w.filteredRows());
        return o;
    }

    // ---- graphs
    static void axis(AxisSpec& x, const QJsonObject& o) {
        if (o.contains("titolo")) x.title = o["titolo"].toString();
        if (o.contains("log")) x.log = o["log"].toBool();
        if (o.contains("invertito")) x.reversed = o["invertito"].toBool();
        if (o.contains("passo")) x.step = std::max(0.0, o["passo"].toDouble());
        if (o.contains("min") != o.contains("max")) refuse("Per un asse servono min e max insieme.");
        if (o.contains("min")) {
            const double lo = o["min"].toDouble(NAN), hi = o["max"].toDouble(NAN);
            if (!(hi > lo) || (x.log && lo <= 0)) refuse("Intervallo dell'asse non valido.");
            x.min = lo;
            x.max = hi;
            x.autoRange = false;
        }
        if (o["automatico"].toBool()) x.autoRange = true;
        if (o.contains("interruzione")) {
            const QJsonArray b = o["interruzione"].toArray();
            x.breakFrom = x.breakTo = x.breakShare = 0;
            if (!b.isEmpty()) {
                const double u = b[0].toDouble(NAN), v = b.size() == 2 ? b[1].toDouble(NAN) : NAN;
                if (!(v > u) || (x.log && u <= 0)) refuse("L'interruzione è [da, a], con da minore di a.");
                x.breakFrom = u;
                x.breakTo = v;
            }
        }
    }
    void series(LayerSpec& L, const QJsonObject& o) const {
        const bool isNew = !o.contains("indice");
        SeriesSpec made;
        if (!isNew && (o["indice"].toInt() < 1 || o["indice"].toInt() > L.series.size())) refuse("Non c'è la serie " + QString::number(o["indice"].toInt()) + ".");
        SeriesSpec& s = isNew ? made : L.series[o["indice"].toInt() - 1];
        if (isNew) {
            if (!o.contains("foglio") || (!o.contains("y") && !o.contains("colonne_z"))) refuse("Una serie nuova ha bisogno di foglio e y (o colonne_z).");
            // the first colour that no other series has
            for (int k = 0; k < 10; ++k) {
                s.color = seriesColor(k);
                if (std::none_of(L.series.begin(), L.series.end(), [&](const SeriesSpec& x) { return x.color == s.color; })) break;
            }
        }
        if (o.contains("foglio") || o.contains("x") || o.contains("y") || o.contains("errore") || o.contains("errore_x") || o.contains("z") || o.contains("colonne_z")) {
            const Worksheet* w = o.contains("foglio") ? sheet(o["foglio"].toString()) : p_->sheet(s.sheet);
            if (!w) refuse("Il foglio della serie non c'è più: indicane uno.");
            auto id = [&](const QString& n) { return w->columns[static_cast<size_t>(column(*w, n))].id; };
            if (o.contains("foglio") && w->id != s.sheet && !o.contains("y") && !o.contains("colonne_z")) refuse("Con un altro foglio serve anche y.");
            if (w->id != s.sheet) s.errCol = s.errXCol = s.zCol = 0;
            s.sheet = w->id;
            if (o.contains("colonne_z")) {
                const QJsonArray cols = o["colonne_z"].toArray(), at = o["valori_y"].toArray();
                if (cols.size() < 2 || at.size() != cols.size()) refuse("Per una tabella servono almeno due colonne_z e un valori_y per ognuna.");
                s.zCols.clear();
                s.zAt.clear();
                for (int k = 0; k < cols.size(); ++k) {
                    if (!at[k].isDouble()) refuse("valori_y deve contenere numeri.");
                    s.zCols << id(cols[k].toString());
                    s.zAt << at[k].toDouble();
                }
                const int x = w->xFor(w->indexOf(s.zCols.first()));
                if (!o.contains("x")) s.xCol = x >= 0 ? w->columns[static_cast<size_t>(x)].id : 0;
                s.style = SeriesStyle::Map;
            }
            if (o.contains("y")) {
                s.zCols.clear();
                s.zAt.clear();
                s.yCol = id(o["y"].toString());
                const int x = w->xFor(w->indexOf(s.yCol));
                if (!o.contains("x")) s.xCol = x >= 0 ? w->columns[static_cast<size_t>(x)].id : 0;
            }
            if (o.contains("x")) s.xCol = o["x"].toString().isEmpty() ? 0 : id(o["x"].toString());
            if (o.contains("errore")) s.errCol = o["errore"].toString().isEmpty() ? 0 : id(o["errore"].toString());
            if (o.contains("errore_x")) s.errXCol = o["errore_x"].toString().isEmpty() ? 0 : id(o["errore_x"].toString());
            if (o.contains("z")) s.zCol = o["z"].toString().isEmpty() ? 0 : id(o["z"].toString());
        }
        auto pick = [](const QJsonValue& v, const QStringList& all, const char* what) {
            const auto k = all.indexOf(v.toString());
            if (k < 0) refuse(QString::fromUtf8(what) + " sconosciuto: " + v.toString());
            return static_cast<int>(k);
        };
        if (o.contains("nome")) s.name = o["nome"].toString();
        if (o.contains("stile")) s.style = static_cast<SeriesStyle>(pick(o["stile"], {"linea", "simboli", "linea_simboli", "colonne", "mappa"}, "Stile"));
        if (s.style == SeriesStyle::Map && !s.zCol && s.zCols.isEmpty()) refuse("Una mappa ha bisogno di z (una colonna) o di colonne_z e valori_y.");
        if (!L.space.on && !s.zCols.isEmpty() && s.style != SeriesStyle::Map) refuse("Una serie con colonne_z è una mappa.");
        if (L.space.on && !s.zCol && s.zCols.isEmpty()) refuse("In un grafico 3D ogni serie ha bisogno di z (una colonna) o di colonne_z e valori_y.");
        if (o.contains("simbolo"))
            s.symbol = static_cast<SymbolShape>(pick(o["simbolo"], {"cerchio", "quadrato", "triangolo", "rombo", "croce", "piu", "cerchio_vuoto", "quadrato_vuoto", "triangolo_vuoto", "rombo_vuoto"}, "Simbolo"));
        if (o.contains("colore")) {
            const QColor c = QColor::fromString(o["colore"].toString());
            if (!c.isValid()) refuse("Colore non valido: " + o["colore"].toString());
            s.color = c;
        }
        if (o.contains("spessore")) s.width = std::clamp(o["spessore"].toDouble(), 0.1, 20.0);
        if (o.contains("grandezza_simbolo")) s.symbolSize = std::clamp(o["grandezza_simbolo"].toDouble(), 1.0, 40.0);
        if (o.contains("asse_destro")) s.y2 = o["asse_destro"].toBool();
        if (o.contains("in_legenda")) s.inLegend = o["in_legenda"].toBool();
        if (isNew) L.series.append(made);
    }
    static constexpr const char* kArrows[] = {"nessuna", "punta", "doppia", "linea"};
    static constexpr const char* kMaps[] = {"viridis", "inferno", "blu_rosso", "arcobaleno", "grigi"};
    template <size_t N>
    static int oneOf(const char* const (&all)[N], const QString& v, const char* what) {
        QStringList names;
        for (const char* n : all) names << n;
        const auto k = names.indexOf(v);
        if (k < 0) refuse(QString::fromUtf8(what) + " deve essere uno fra: " + names.join(", ") + ".");
        return static_cast<int>(k);
    }
    static QColor colour(const QJsonValue& v) {
        const QColor c = QColor::fromString(v.toString());
        if (!c.isValid()) refuse("Colore non valido: " + v.toString());
        return c;
    }
    static AnnotationSpec annotation(const QJsonObject& o) {
        AnnotationSpec a;
        a.text = o["testo"].toString();
        if (o.contains("freccia")) a.arrow = static_cast<AnnotationSpec::Arrow>(oneOf(kArrows, o["freccia"].toString(), "freccia"));
        if (a.text.isEmpty() && a.arrow == AnnotationSpec::NoArrow) refuse("Serve un testo o una freccia.");
        if (!o["x"].isDouble() || !o["y"].isDouble()) refuse("Un testo ha bisogno di x e y.");
        a.at = {o["x"].toDouble(), o["y"].toDouble()};
        if (a.arrow != AnnotationSpec::NoArrow) {
            if (!o["x_punta"].isDouble() || !o["y_punta"].isDouble()) refuse("Una freccia ha bisogno di x_punta e y_punta.");
            a.tip = {o["x_punta"].toDouble(), o["y_punta"].toDouble()};
        }
        a.fixed = o["fisso"].toBool();
        a.frame = o["bordo"].toBool();
        if (o.contains("colore")) a.color = colour(o["colore"]);
        if (o.contains("spessore")) a.width = std::clamp(o["spessore"].toDouble(), 0.1, 20.0);
        if (o.contains("dimensione")) a.style.size = std::clamp(o["dimensione"].toDouble(), 4.0, 72.0);
        return a;
    }
    static InsetSpec inset(const QJsonObject& o) {
        InsetSpec i;
        const QJsonArray x = o["x"].toArray(), y = o["y"].toArray(), at = o["posizione"].toArray();
        if (x.size() != 2 || y.size() != 2) refuse("Un riquadro ingrandito ha bisogno di x: [da, a] e y: [da, a].");
        i.x0 = x[0].toDouble(NAN), i.x1 = x[1].toDouble(NAN), i.y0 = y[0].toDouble(NAN), i.y1 = y[1].toDouble(NAN);
        if (!(i.x1 > i.x0) || !(i.y1 > i.y0)) refuse("Zona da ingrandire non valida.");
        if (at.size() == 2) i.place.moveTo(std::clamp(at[0].toDouble(), 0.0, 1.0), std::clamp(at[1].toDouble(), 0.0, 1.0));
        if (o.contains("larghezza")) i.place.setWidth(std::clamp(o["larghezza"].toDouble(), 0.1, 1.0));
        if (o.contains("altezza")) i.place.setHeight(std::clamp(o["altezza"].toDouble(), 0.1, 1.0));
        i.region = o["segna_zona"].toBool(true);
        i.links = o["linee"].toBool(true);
        i.numbers = o["numeri"].toBool(true);
        return i;
    }
    static void scale(ColorScaleSpec& c, const QJsonObject& o) {
        if (o.contains("colori")) c.map = oneOf(kMaps, o["colori"].toString(), "colori");
        if (o.contains("invertita")) c.reversed = o["invertita"].toBool();
        if (o.contains("log")) c.log = o["log"].toBool();
        if (o.contains("min") != o.contains("max")) refuse("Per la scala di colori servono min e max insieme.");
        if (o.contains("min")) {
            const double lo = o["min"].toDouble(NAN), hi = o["max"].toDouble(NAN);
            if (!(hi > lo) || (c.log && lo <= 0)) refuse("Intervallo dei colori non valido.");
            c.min = lo;
            c.max = hi;
            c.autoRange = false;
        }
        if (o["automatico"].toBool()) c.autoRange = true;
        if (o.contains("titolo")) c.title = o["titolo"].toString();
        if (o.contains("barra")) c.bar = o["barra"].toBool();
        if (o.contains("sfumata")) c.smooth = o["sfumata"].toBool();
        if (o.contains("curve_di_livello")) c.contours = std::clamp(o["curve_di_livello"].toInt(), 0, 100);
    }
    static constexpr const char* kSpaceColours[] = {"z", "y", "serie"};
    static constexpr const char* kSurfaces[] = {"piena", "piena_reticolo", "reticolo"};
    static void space(SpaceSpec& s, const QJsonObject& o) {
        s.on = o["attivo"].toBool(true);
        auto number = [&o](const char* k, double& v, double lo, double hi) {
            if (!o.contains(k)) return;
            const double q = o[k].toDouble(NAN);
            if (!(q >= lo && q <= hi)) refuse(QString("%1 deve essere fra %2 e %3.").arg(k).arg(lo).arg(hi));
            v = q;
        };
        number("rotazione", s.azimuth, -360, 360);
        s.azimuth = std::remainder(s.azimuth, 360);
        number("altezza_sguardo", s.elevation, -90, 90);
        number("ingrandimento", s.zoom, 0.2, 20);
        number("lunghezza_y", s.depth, 0.1, 10);
        number("lunghezza_z", s.height, 0.1, 10);
        double lines = s.meshLines;
        number("linee_reticolo", lines, 2, 200);
        s.meshLines = static_cast<int>(lines);
        if (o.contains("colore")) s.colour = static_cast<SpaceSpec::Colour>(oneOf(kSpaceColours, o["colore"].toString(), "colore"));
        if (o.contains("superficie")) s.surface = static_cast<SpaceSpec::Surface>(oneOf(kSurfaces, o["superficie"].toString(), "superficie"));
        s.light = o["luce"].toBool(s.light);
        s.floorMap = o["mappa_sul_piano"].toBool(s.floorMap);
        s.perY = o["curve_separate"].toBool(s.perY);
        s.curtain = o["chiuse_al_piano"].toBool(s.curtain);
        s.walls = o["griglia"].toBool(s.walls);
    }
    void look(GraphSpec& g, LayerSpec& L) const {
        if (a_.contains("grafico_3d")) space(L.space, a_["grafico_3d"].toObject());
        // the last first: the numbers of the others do not change
        QList<int> gone;
        for (const auto& v : a_["togli_serie"].toArray()) gone << v.toInt();
        for (const auto& v : a_["serie"].toArray())
            if (v.toObject().contains("indice")) series(L, v.toObject());
        std::sort(gone.begin(), gone.end(), std::greater<int>());
        gone.erase(std::unique(gone.begin(), gone.end()), gone.end());
        for (int k : gone) {
            if (k < 1 || k > L.series.size()) refuse("Non c'è la serie " + QString::number(k) + ".");
            L.removeSeries(k - 1);
        }
        for (const auto& v : a_["serie"].toArray())
            if (!v.toObject().contains("indice")) series(L, v.toObject());
        if (a_.contains("titolo")) L.title = text("titolo");
        axis(L.x, a_["x"].toObject());
        axis(L.y, a_["y"].toObject());
        axis(L.y2, a_["y_destro"].toObject());
        if (a_.contains("z") && !L.space.on) refuse("L'asse z c'è solo nei grafici 3D: serve grafico_3d.");
        axis(L.y2, a_["z"].toObject());
        for (const SeriesSpec& s : L.series) {
            if (L.space.on && !s.zCol && s.zCols.isEmpty()) refuse("In un grafico 3D ogni serie ha bisogno di z.");
            if (!L.space.on && !s.zCols.isEmpty() && s.style != SeriesStyle::Map) refuse("Una serie con colonne_z è una mappa.");
        }
        if (L.space.on && (!a_["ingrandimenti"].toArray().isEmpty() || !text("circuito").isEmpty())) refuse("In un grafico 3D non ci sono riquadri ingranditi né circuiti.");
        if (a_.contains("legenda")) L.legend = a_["legenda"].toBool();
        if (a_.contains("griglia")) L.grid = a_["griglia"].toBool();
        if (a_.contains("stessa_scala")) L.equalAspect = a_["stessa_scala"].toBool();
        if (a_.contains("testi")) {
            L.annotations.clear();
            for (const auto& v : a_["testi"].toArray()) L.annotations.append(annotation(v.toObject()));
            if (L.space.on)
                for (AnnotationSpec& n : L.annotations) n.fixed = true;
        }
        if (a_.contains("ingrandimenti")) {
            L.insets.clear();
            for (const auto& v : a_["ingrandimenti"].toArray()) L.insets.append(inset(v.toObject()));
        }
        if (a_.contains("scala_colori")) scale(L.scale, a_["scala_colori"].toObject());
        if (a_.contains("circuito")) {
            if (!text("circuito").isEmpty() && !circuitSize(text("circuito")).isValid()) refuse("Il circuito non è scritto bene: " + text("circuito"));
            L.circuit = text("circuito");
        }
        if (a_.contains("dimensione")) {
            g.sizeMode = text("dimensione") == "doppia" ? GraphSize::DoubleColumn : GraphSize::SingleColumn;
            g.size = presetSize(g.sizeMode);
        }
    }
    static QJsonObject described(const Project& p, const GraphSpec& g) {
        QJsonArray layers;
        static const char* styles[] = {"linea", "simboli", "linea_simboli", "colonne", "mappa"};
        for (const LayerSpec& L : g.layers) {
            QJsonArray all;
            for (int k = 0; k < L.series.size(); ++k) {
                const SeriesSpec& s = L.series[k];
                QJsonObject o{{"indice", k + 1}, {"stile", styles[static_cast<int>(s.style)]}, {"colore", s.color.name()}};
                if (!s.name.isEmpty()) o["nome"] = s.name;
                if (const Worksheet* w = p.sheet(s.sheet)) {
                    o["foglio"] = qs(w->name);
                    if (const Column* c = w->byId(s.xCol)) o["x"] = qs(c->name);
                    if (const Column* c = w->byId(s.yCol)) o["y"] = qs(c->name);
                    if (const Column* c = w->byId(s.errCol)) o["errore"] = qs(c->name);
                    if (const Column* c = w->byId(s.errXCol)) o["errore_x"] = qs(c->name);
                    if (const Column* c = w->byId(s.zCol)) o["z"] = qs(c->name);
                    if (!s.zCols.isEmpty()) {
                        QJsonArray cols, at;
                        for (int j = 0; j < s.zCols.size() && j < s.zAt.size(); ++j)
                            if (const Column* c = w->byId(s.zCols[j])) cols.append(qs(c->name)), at.append(s.zAt[j]);
                        o["colonne_z"] = cols;
                        o["valori_y"] = at;
                    }
                }
                if (s.y2) o["asse_destro"] = true;
                all.append(o);
            }
            QJsonObject l{{"serie", all}};
            if (!L.title.isEmpty()) l["titolo"] = L.title;
            for (int k = 0; k < 3; ++k) {
                if (k == 2 && !L.hasY2()) break;
                const AxisSpec* x = k == 0 ? &L.x : k == 1 ? &L.y : &L.y2;
                QJsonObject o;
                if (!x->title.isEmpty()) o["titolo"] = x->title;
                if (x->log) o["log"] = true;
                if (!x->autoRange) o["min"] = x->min, o["max"] = x->max;
                if (x->hasBreak()) o["interruzione"] = QJsonArray{x->breakFrom, x->breakTo};
                if (!o.isEmpty()) l[k == 0 ? "x" : k == 1 ? "y" : L.space.on ? "z" : "y_destro"] = o;
            }
            if (const SpaceSpec& q = L.space; q.on)
                l["grafico_3d"] = QJsonObject{{"rotazione", q.azimuth}, {"altezza_sguardo", q.elevation}, {"ingrandimento", q.zoom}, {"lunghezza_y", q.depth}, {"lunghezza_z", q.height},
                                              {"colore", kSpaceColours[q.colour]}, {"superficie", kSurfaces[q.surface]}, {"linee_reticolo", q.meshLines}, {"luce", q.light},
                                              {"mappa_sul_piano", q.floorMap}, {"curve_separate", q.perY}, {"chiuse_al_piano", q.curtain}, {"griglia", q.walls}};
            if (!L.circuit.isEmpty()) l["circuito"] = L.circuit;
            QJsonArray notes, larger;
            for (const AnnotationSpec& a : L.annotations) {
                QJsonObject o{{"testo", a.text}, {"x", a.at.x()}, {"y", a.at.y()}, {"freccia", kArrows[a.arrow]}, {"colore", a.color.name()}, {"spessore", a.width}, {"fisso", a.fixed}, {"bordo", a.frame}};
                if (a.arrow != AnnotationSpec::NoArrow) o["x_punta"] = a.tip.x(), o["y_punta"] = a.tip.y();
                if (a.style.size > 0) o["dimensione"] = a.style.size;
                notes.append(o);
            }
            for (const InsetSpec& i : L.insets)
                larger.append(QJsonObject{{"x", QJsonArray{i.x0, i.x1}}, {"y", QJsonArray{i.y0, i.y1}}, {"posizione", QJsonArray{i.place.x(), i.place.y()}},
                                          {"larghezza", i.place.width()}, {"altezza", i.place.height()}, {"segna_zona", i.region}, {"linee", i.links}, {"numeri", i.numbers}});
            if (!notes.isEmpty()) l["testi"] = notes;
            if (!larger.isEmpty()) l["ingrandimenti"] = larger;
            if (L.hasColors()) {
                const ColorScaleSpec& c = L.scale;
                QJsonObject o{{"colori", kMaps[std::clamp(c.map, 0, 4)]}, {"invertita", c.reversed}, {"log", c.log}, {"barra", c.bar}, {"sfumata", c.smooth}, {"curve_di_livello", c.contours}};
                if (!c.title.isEmpty()) o["titolo"] = c.title;
                if (!c.autoRange) o["min"] = c.min, o["max"] = c.max;
                l["scala_colori"] = o;
            }
            layers.append(l);
        }
        QJsonObject o{{"grafico", g.name}, {"riquadri", layers}};
        if (const QStringList mixed = p.mixedUnits(g); !mixed.isEmpty()) o["attenzione"] = mixed.join("; ");
        return o;
    }

    // ---- analyses
    QJsonObject described(const AnalysisSpec& s) const {
        QJsonObject o{{"analisi", s.name}, {"tipo", s.kind == "eis" ? "impedenza" : s.kind == "volt" ? "voltammetria" : s.kind == "chrom" ? "cromatografia" : s.kind == "peaks" ? "picchi" : "tabella cromatografia"}};
        if (const Worksheet* w = p_->sheet(s.state["sheet"].toString().toULongLong())) o["foglio"] = qs(w->name);
        if (s.kind == "eis" && !s.state["circuit"].toString().isEmpty()) o["circuito"] = s.state["circuit"].toString();
        if (!batch::hasResult(*p_, s)) return o;
        std::unique_ptr<QWidget> widget(mw_.makeView(s.kind, s.state["sheet"].toString().toULongLong()));
        if (auto* view = dynamic_cast<AnalysisView*>(widget.get())) {
            view->restore(s.state);
            QJsonArray all;
            for (const AnalysisResult& r : view->results()) {
                QJsonObject x{{"nome", r.name}, {"valore", numberJson(r.value)}};
                if (!r.unit.isEmpty()) x["unita"] = r.unit;
                if (std::isfinite(r.error)) x["errore"] = r.error;
                all.append(x);
            }
            o["risultati"] = all;
        }
        return o;
    }
    // A new analysis, calculated; if it cannot be, nothing is left in the project.
    Reply analyse(const QString& kind, const QString& base, const Worksheet& w, const std::function<void(QJsonObject&)>& choose, bool guess = false) {
        std::unique_ptr<QWidget> widget(mw_.makeView(kind, w.id));
        auto* view = dynamic_cast<AnalysisView*>(widget.get());
        QJsonObject o = view->state();
        choose(o);
        if (guess) {
            // the circuit first: its parameters are guessed on the data, then come those given
            if (auto* e = qobject_cast<EisWindow*>(widget.get())) {
                view->restore(o);
                e->guess();
                QJsonObject g = view->state();
                QJsonArray ps;
                for (const auto& v : g["parameters"].toArray()) {
                    QJsonObject q = v.toObject();
                    const QString n = q["name"].toString();
                    if (const QJsonObject given = a_["iniziali"].toObject(); given.contains(n)) q["value"] = given[n];
                    q["fixed"] = a_["fissi"].toArray().contains(n);
                    ps.append(q);
                }
                g["parameters"] = ps;
                o = g;
            }
        }
        view->restore(o);
        QString err;
        if (!view->run([](int, int) {
                QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);  // the window stays alive
                return true;
            }, &err)) refuse(err.isEmpty() ? QString("Analisi non riuscita.") : err);
        AnalysisSpec* made = p_->addAnalysis(kind, base + " " + qs(w.name));
        made->state = view->state();
        const quint64 id = made->id;
        widget.reset();
        mw_.openAnalysis(id);
        QJsonObject out = described(*p_->analysis(id));
        if (!err.isEmpty()) out["attenzione"] = err;
        return json(out);
    }

    static Reply json(const QJsonObject& o) { return {QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)), {}, false}; }
    QStringList list(const char* key) const {
        QStringList out;
        for (const auto& v : a_[key].toArray()) out << v.toString();
        return out;
    }
    static QString idOf(const Worksheet& w, const QString& name) { return QString::number(w.columns[static_cast<size_t>(column(w, name))].id); }

    double real(const char* key, double otherwise) const { return a_[key].toDouble(otherwise); }
    // column by name, -1 if the argument is missing
    int optional(const Worksheet& w, const char* key) const { return text(key).isEmpty() ? -1 : column(w, text(key)); }
    QVector<analysis::CurveRef> curves(bool needValue) const {
        QVector<analysis::CurveRef> out;
        for (const auto& v : a_["curve"].toArray()) {
            const QJsonObject o = v.toObject();
            const Worksheet* w = sheet(o["foglio"].toString());
            const int y = column(*w, o["y"].toString()), x = w->xFor(y);
            const Column& c = w->columns[static_cast<size_t>(y)];
            if (x < 0 || x == y) refuse("«" + qs(c.displayName()) + "» non ha una colonna X.");
            if (needValue && o["valore"].toDouble() <= 0) refuse("Manca il valore di «" + qs(c.displayName()) + "».");
            out.append({w->id, x, y, o["valore"].toDouble(), qs(c.comment.empty() ? c.displayName() : c.comment)});
        }
        return out;
    }
    void range(const char* key, double& lo, double& hi) const {
        if (!a_.contains(key)) return;
        const QJsonArray v = a_[key].toArray();
        if (v.size() != 2) refuse(QString(key) + ": servono due potenziali.");
        lo = std::min(v[0].toDouble(), v[1].toDouble());
        hi = std::max(v[0].toDouble(), v[1].toDouble());
    }
    Reply done(const analysis::Done& d) const {
        QJsonArray values, sheets, graphs;
        for (const AnalysisResult& r : d.values) {
            QJsonObject x{{"nome", r.name}, {"valore", numberJson(r.value)}};
            if (!r.unit.isEmpty()) x["unita"] = r.unit;
            if (std::isfinite(r.error)) x["errore"] = r.error;
            values.append(x);
        }
        for (quint64 id : d.sheets) sheets.append(described(*p_->sheet(id)));
        for (quint64 id : d.graphs) graphs.append(p_->graph(id)->name);
        QJsonObject o{{"risultati", values}, {"fogli", sheets}, {"grafici", graphs}};
        if (!d.notes.isEmpty()) o["note"] = d.notes.join("\n");
        return json(o);
    }

    Reply project() const;
    Reply readSheet() const;
    Reply picture() const;
    Reply reference() const;
    Reply fit() const;
    Reply import();
};

Reply Runner::project() const {
    QJsonArray sheets, graphs, analyses, constants, notes, layouts;
    for (const auto& s : p_->sheets) sheets.append(described(*s));
    for (const auto& g : p_->graphs) graphs.append(described(*p_, *g));
    for (const auto& x : p_->analyses) analyses.append(described(*x));
    for (const auto& c : p_->constants())
        if (!c.name.empty()) constants.append(QJsonObject{{"nome", "$" + qs(c.name)}, {"valore", qs(c.text)}, {"unita", qs(c.unit)}});
    for (const auto& n : p_->notes) notes.append(n->name);
    for (const auto& l : p_->layouts) layouts.append(l->name);
    return json({{"file", p_->filePath.isEmpty() ? QJsonValue() : QJsonValue(p_->filePath)},
                 {"da_salvare", p_->isModified()},
                 {"fogli", sheets},
                 {"grafici", graphs},
                 {"analisi", analyses},
                 {"costanti", constants},
                 {"note", notes},
                 {"layout", layouts}});
}

Reply Runner::readSheet() const {
    const Worksheet& w = *sheet(text("foglio"));
    QList<int> cols;
    for (const QString& n : list("colonne")) cols << column(w, n);
    if (cols.isEmpty())
        for (int k = 0; k < static_cast<int>(w.columns.size()); ++k) cols << k;
    const int rows = static_cast<int>(w.rowCount()), from = std::max(1, a_["da_riga"].toInt(1));
    // tutte: of the scripts, which have no use for a limit
    const int to = std::min({rows, a_["a_riga"].toInt(rows), a_["tutte"].toBool() ? rows : from + 1999});
    QJsonArray out;
    for (int k : cols) {
        const Column& c = w.columns[static_cast<size_t>(k)];
        QJsonObject o = described(c);
        QJsonArray v;
        for (int r = from - 1; r < to; ++r) {
            const size_t i = static_cast<size_t>(r);
            if (c.kind == ColumnKind::Text) v.append(qs(c.textAt(i)));
            else if (const double d = c.value(i); std::isfinite(d)) v.append(d);
            else if (const QString t = qs(c.numberText(i, false)); !t.isEmpty()) v.append(t);  // complex, DIV/0
            else v.append(QJsonValue());
        }
        o["valori"] = v;
        if (!c.masked.empty()) {
            QJsonArray m;
            for (size_t r : c.masked) m.append(static_cast<int>(r) + 1);
            o["righe_escluse"] = m;
        }
        out.append(o);
    }
    QJsonObject all{{"foglio", qs(w.name)}, {"righe_totali", rows}, {"da_riga", from}, {"a_riga", to}, {"colonne", out}};
    if (w.hasFilter()) {
        QJsonArray hidden;
        for (int r = from - 1; r < to; ++r)
            if (w.columns[0].isFiltered(static_cast<size_t>(r))) hidden.append(r + 1);
        all["righe_filtrate"] = hidden;
    }
    return json(all);
}

Reply Runner::picture() const {
    const auto [kind, id] = item(text("nome"));
    if (kind == 2) {
        const GraphWindow* g = mw_.openGraph(id);
        return {"", g->plot()->toImage(g->graph()->pageSize(), 1.5), false};
    }
    if (kind == 3) {
        QWidget* w = mw_.openAnalysis(id);
        if (!w) refuse("L'analisi non si apre.");
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        QImage img = w->grab().toImage();
        if (img.width() > 1400) img = img.scaledToWidth(1400, Qt::SmoothTransformation);
        return {"", img, false};
    }
    if (kind == 4) {
        LayoutView* v = mw_.openLayout(id)->view();
        return {"", v->toImage(v->pictureSize(), 1.5), false};
    }
    refuse("Un'immagine si può avere di un grafico, di un'analisi o di un layout.");
}

Reply Runner::reference() const {
    const QString what = text("argomento");
    QStringList out;
    if (what == "funzioni")
        for (const auto& f : sing::functionList()) out << QString("%1: %2").arg(f.signature, f.description);
    else if (what == "costanti")
        for (const auto& c : sing::constantList()) out << QString("%1 = %2 %3: %4").arg(c.name, QString::number(c.value, 'g', 12), c.unit, c.description);
    else if (what == "fit")
        for (const auto& f : sing::stats::fitPresets()) out << QString("%1: %2").arg(f.name, f.formula);
    else if (what == "circuiti")
        for (const auto& c : sing::eis::presets()) out << QString("%1: %2").arg(c.name, c.circuit);
    else refuse("Argomento sconosciuto: " + what);
    return {out.join("\n"), {}, false};
}

Reply Runner::fit() const {
    namespace st = sing::stats;
    const Worksheet& w = *sheet(text("foglio"));
    const int yc = column(w, text("y")), xc = a_.contains("x") ? column(w, text("x")) : w.xFor(yc);
    const std::vector<double> ys = w.columns[static_cast<size_t>(yc)].kept(), xs = xc >= 0 ? w.columns[static_cast<size_t>(xc)].kept() : std::vector<double>();
    std::vector<double> x, y;
    for (size_t i = 0; i < ys.size(); ++i) {
        const double v = xc < 0 ? static_cast<double>(i + 1) : i < xs.size() ? xs[i] : NAN;
        if (std::isfinite(v) && std::isfinite(ys[i])) x.push_back(v), y.push_back(ys[i]);
    }
    const QString model = text("modello");
    QJsonArray ps;
    auto add = [&ps](const QString& n, double v, double e) { ps.append(QJsonObject{{"nome", n}, {"valore", numberJson(v)}, {"errore", numberJson(e)}}); };
    QJsonObject out{{"x", xc >= 0 ? qs(w.columns[static_cast<size_t>(xc)].axisLabel()) : QString("riga")}, {"y", qs(w.columns[static_cast<size_t>(yc)].axisLabel())}, {"punti", static_cast<int>(x.size())}};
    if (model == "lineare") {
        const auto r = st::linearRegression(x, y, nullptr, a_["per_origine"].toBool());
        out["formula"] = "y = pendenza*x + intercetta";
        add("pendenza", r.slope, r.seSlope);
        add("intercetta", r.intercept, r.seIntercept);
        out["r2"] = numberJson(r.r2);
    } else if (model == "polinomio") {
        const auto r = st::polynomialRegression(x, y, std::clamp(a_["grado"].toInt(2), 1, 12));
        for (size_t k = 0; k < r.coeffs.size(); ++k) add("c" + QString::number(k), r.coeffs[k], r.se[k]);
        out["formula"] = "y = c0 + c1*x + c2*x^2 …";
        out["r2"] = numberJson(r.r2);
    } else {
        std::string formula = ss(model);
        std::vector<double> init;
        for (const auto& f : st::fitPresets())
            if (model.compare(QString::fromUtf8(f.name), Qt::CaseInsensitive) == 0) {
                formula = f.formula;
                init = f.guess(x, y);
            }
        std::string err;
        const auto names = st::formulaParameters(formula, &err);
        if (!err.empty()) refuse(qs(err));
        const QJsonObject given = a_["iniziali"].toObject();
        const bool guessed = init.size() == names.size();
        init.resize(names.size(), 1);
        for (size_t k = 0; k < names.size(); ++k) {
            if (given.contains(qs(names[k]))) init[k] = given[qs(names[k])].toDouble();
            else if (!guessed) refuse("Manca il valore iniziale di " + qs(names[k]) + ".");
        }
        const auto r = st::fitUserFunction(formula, names, init, x, y);
        out["formula"] = "y = " + qs(formula);
        for (size_t k = 0; k < r.names.size(); ++k) add(qs(r.names[k]), r.values[k], r.stderr_[k]);
        out["r2"] = numberJson(r.r2);
        out["chi2_ridotto"] = numberJson(r.chi2Reduced);
        if (!r.success) out["attenzione"] = qs(r.message);
    }
    out["parametri"] = ps;
    return json(out);
}

Reply Runner::import() {
    const QFileInfo f(text("percorso"));
    if (!f.isAbsolute() || !f.isFile()) refuse("Il file non c'è, o il percorso non è assoluto: " + text("percorso"));
    ImportDialog dlg(f.absoluteFilePath());  // never shown: its automatic choices
    QString err;
    if (!dlg.choose(text("foglio_del_file"), text("decimale"), a_["salta_righe"].toInt(), &err)) refuse(err);
    Worksheet* w = mw_.addImported(f.absoluteFilePath(), dlg.imported());
    mw_.openSheet(w->id);
    return json(described(*w));
}

Reply Runner::run(const QString& name) {
    emit p_->aboutToWrite();  // the open analyses put their state in the project
    if (name == "progetto") return project();
    if (name == "leggi_foglio") return readSheet();
    if (name == "immagine") return picture();
    if (name == "riferimento") return reference();
    if (name == "fit") return fit();
    if (name == "importa_dati") return import();
    if (name == "leggi_nota") {
        const auto [kind, id] = item(text("nota"));
        if (kind != 5) refuse("Non è una nota.");
        return {p_->note(id)->text, {}, false};
    }
    if (name == "statistica") {
        const Worksheet& w = *sheet(text("foglio"));
        const Column& c = w.columns[static_cast<size_t>(column(w, text("colonna")))];
        const auto d = sing::stats::describe(c.kept());
        return json({{"colonna", qs(c.axisLabel())}, {"n", d.n}, {"mancanti", d.missing}, {"media", numberJson(d.mean)}, {"deviazione_standard", numberJson(d.sd)},
                     {"errore_standard", numberJson(d.sem)}, {"minimo", numberJson(d.min)}, {"q1", numberJson(d.q1)}, {"mediana", numberJson(d.median)},
                     {"q3", numberJson(d.q3)}, {"massimo", numberJson(d.max)}, {"somma", numberJson(d.sum)}});
    }

    // ---------------------------------------------------------------- sheets
    if (name == "crea_foglio") {
        Worksheet made;
        append(made, a_["colonne"].toArray());  // an error leaves nothing behind
        Worksheet* w = p_->addSheet(text("nome"));
        p_->beginEdit(w->id);
        w->columns = made.columns;
        p_->endEdit(w->id);
        mw_.openSheet(w->id);
        return json(described(*w));
    }
    if (name == "aggiungi_colonne" || name == "modifica_colonna" || name == "elimina_colonne") {
        Worksheet* w = sheet(text("foglio"), true);
        Worksheet copy = *w;
        if (name == "aggiungi_colonne") append(copy, a_["colonne"].toArray());
        else if (name == "modifica_colonna") {
            const int from = a_["da_riga"].toInt(1);
            if (from < 1 || from > static_cast<int>(copy.rowCount()) + 1) refuse("da_riga è fuori dal foglio.");
            apply(copy.columns[static_cast<size_t>(column(copy, text("colonna")))], a_, static_cast<size_t>(from - 1), !a_.contains("da_riga"));
        } else {
            std::set<int, std::greater<int>> gone;
            for (const QString& n : list("colonne")) gone.insert(column(copy, n));
            for (int k : gone) copy.columns.erase(copy.columns.begin() + k);
        }
        p_->beginEdit(w->id);
        w->columns = copy.columns;
        p_->endEdit(w->id);
        return json(described(*w));
    }
    if (name == "filtra_foglio") {
        Worksheet* w = sheet(text("foglio"), true);
        if (p_->isConstants(w->id)) refuse("Il foglio delle costanti non si filtra.");
        const int c = optional(*w, "colonna");
        std::optional<sing::Filter> f;
        if (const QString how = text("condizione"); !how.isEmpty()) {
            if (c < 0) refuse("Serve la colonna da filtrare.");
            using F = sing::Filter;
            static const std::map<QString, F::Op> ops{{"=", F::Equal}, {"≠", F::NotEqual}, {">", F::Greater}, {"≥", F::GreaterEqual}, {"<", F::Less},
                                                      {"≤", F::LessEqual}, {"tra", F::Between}, {"fuori", F::Outside}, {"vuota", F::Empty}, {"non vuota", F::NotEmpty},
                                                      {"uno di", F::OneOf}, {"contiene", F::Contains}, {"non contiene", F::NotContains}, {"inizia con", F::StartsWith}};
            const auto op = ops.find(how);
            if (op == ops.end()) refuse("Condizione sconosciuta: " + how + ".");
            const Column& k = w->columns[static_cast<size_t>(c)];
            const bool words = k.kind == ColumnKind::Text;
            if (words ? F::forNumbers(op->second) : F::forText(op->second)) refuse(words ? "Questa condizione è per i numeri, e la colonna ha testi." : "Questa condizione è per i testi, e la colonna ha numeri.");
            f = F{op->second, 0, 0, {}, {}};
            const QJsonArray v = a_["valori"].toArray();
            const bool two = op->second == F::Between || op->second == F::Outside, none = op->second == F::Empty || op->second == F::NotEmpty;
            if (!none && (two ? v.size() != 2 : op->second == F::OneOf ? v.isEmpty() : v.size() != 1)) refuse(two ? "Servono due valori." : "Serve un valore.");
            for (const auto& x : v) {
                if (words) {
                    f->texts.push_back(ss(x.isDouble() ? QString::number(x.toDouble(), 'g', 12) : x.toString()));
                    continue;
                }
                double d = x.toDouble(NAN);
                if (x.isString() && !sing::parseNumber(ss(x.toString()), '.', d)) d = NAN;
                if (!std::isfinite(d)) refuse("La colonna ha numeri: i valori devono essere numeri.");
                f->numbers.push_back(d);
            }
            if (!words && !none) {
                f->a = f->numbers.front();
                f->b = f->numbers.back();
            }
            if (op->second != F::OneOf) f->numbers.clear();
        }
        p_->beginEdit(w->id);
        if (c >= 0) w->columns[static_cast<size_t>(c)].filter = f;
        else
            for (Column& k : w->columns) k.filter.reset();
        p_->endEdit(w->id);
        return json(described(*w));
    }
    if (name == "trova_sostituisci") {
        Worksheet* w = sheet(text("foglio"), true);
        if (p_->isConstants(w->id)) refuse("Il foglio delle costanti si cambia con lo strumento costante.");
        const sing::Search s{ss(a_["cerca"].toString()), a_["maiuscole"].toBool(), a_["cella_intera"].toBool(), '.'};
        if (s.what.empty() && !s.whole) refuse("Serve il testo da cercare.");
        std::set<int> cols;
        for (const QString& n : list("colonne")) cols.insert(column(*w, n));
        if (cols.empty())
            for (size_t k = 0; k < w->columns.size(); ++k) cols.insert(static_cast<int>(k));
        const std::string with = ss(a_["sostituisci"].toString());
        const size_t rows = w->rowCount();
        int done = 0, left = 0;
        p_->beginEdit(w->id);
        for (int k : cols) {
            Column& c = w->columns[static_cast<size_t>(k)];
            for (size_t r = 0; r < rows; ++r)
                if (!c.isFiltered(r) && sing::matches(c, r, s)) (sing::replaceIn(c, r, s, with) ? done : left)++;
        }
        p_->endEdit(w->id);
        return json({{"celle_sostituite", done}, {"celle_lasciate", left}});
    }
    if (name == "unisci_fogli" || name == "tabella_pivot") {
        quint64 made = 0;
        size_t skipped = 0;
        try {
            if (name == "unisci_fogli") {
                const Worksheet *a = sheet(text("primo")), *b = sheet(text("secondo"));
                sing::Join how;
                const QString keep = text("righe");
                how.keep = keep == "tutte" ? sing::Join::All : keep == "tutte_del_primo" ? sing::Join::Left : sing::Join::Common;
                how.tolerance = std::max(0.0, real("tolleranza", 0));
                for (size_t k = 0; k < a->columns.size(); ++k) how.left.push_back(static_cast<int>(k));
                for (size_t k = 0; k < b->columns.size(); ++k) how.right.push_back(static_cast<int>(k));
                made = tables::join(p_, a->id, column(*a, text("colonna_primo")), b->id, column(*b, text("colonna_secondo")), how);
            } else {
                const Worksheet* w = sheet(text("foglio"));
                static const QStringList names{"n", "somma", "media", "dev_standard", "errore_standard", "minimo", "massimo", "mediana"};  // as sing::Stat
                sing::Pivot how;
                for (const QString& n : list("righe")) how.rows.push_back(column(*w, n));
                how.column = optional(*w, "colonne");
                for (const QString& n : list("valori")) how.values.push_back(column(*w, n));
                for (const QString& n : list("calcoli")) {
                    if (!names.contains(n)) refuse("Calcolo sconosciuto: " + n + ".");
                    how.stats.push_back(static_cast<sing::Stat>(names.indexOf(n)));
                }
                made = tables::pivot(p_, w->id, how, &skipped);
            }
        } catch (const std::invalid_argument& e) {
            refuse(qs(e.what()));
        }
        mw_.openSheet(made);
        QJsonObject o = described(*p_->sheet(made));
        if (skipped) o["righe_senza_gruppo"] = static_cast<int>(skipped);
        return json(o);
    }
    if (name == "costante") {
        switch (p_->addConstant(text("nome"), a_["valore"].toDouble(), text("unita"))) {
            case Project::Added::Yes: return {"Aggiunta: $" + text("nome"), {}, false};
            case Project::Added::Same: return {"C'era già, con lo stesso valore.", {}, false};
            case Project::Added::Other: refuse("C'è già una costante con questo nome e un altro valore: non l'ho cambiata.");
            case Project::Added::Refused: refuse("Nome non accettato: è già usato da una colonna, una funzione o una costante fondamentale.");
        }
    }

    // ---------------------------------------------------------------- graphs
    if (name == "crea_grafico") {
        GraphSpec made;
        look(made, made.layers[0]);
        if (made.layers[0].series.isEmpty()) refuse("Serve almeno una serie.");
        GraphSpec* g = p_->addGraph(text("nome").isEmpty() ? tx("Grafico") : text("nome"));
        made.id = g->id;
        made.name = g->name;
        *g = made;
        p_->notifyGraph(g->id);
        mw_.openGraph(g->id);
        return json(described(*p_, *g));
    }
    if (name == "modifica_grafico") {
        GraphSpec* g = graph(text("grafico"));
        GraphSpec copy = *g;
        const int k = a_["riquadro"].toInt(1);
        if (k < 1 || k > copy.layers.size()) refuse("Il grafico non ha il riquadro " + QString::number(k) + ".");
        look(copy, copy.layers[k - 1]);
        p_->trackGraph(g->id);
        *g = copy;
        p_->notifyGraph(g->id);
        return json(described(*p_, *g));
    }
    if (name == "grafico_impedenza") {
        const auto all = impedance::spectra(*p_);
        const QStringList names = list("spettri");
        QVector<impedance::Spectrum> chosen;
        for (const auto& s : all)
            if (names.isEmpty() ? s.analysis : names.contains(s.name) || names.contains(s.from.section(':', 0, 0))) chosen << s;
        if (chosen.isEmpty()) {
            QStringList there;
            for (const auto& s : all) there << s.name;
            refuse("Nessuno spettro trovato. Ci sono: " + (there.isEmpty() ? QString("nessuno") : there.join(", ")) + ".");
        }
        if (!text("circuito").isEmpty() && !circuitSize(text("circuito")).isValid()) refuse("Il circuito non è scritto bene: " + text("circuito"));
        const QString kind = text("tipo");
        const GraphWindow* w = impedance::draw(mw_, chosen, kind == "bode" ? impedance::Kind::Bode : kind == "entrambi" ? impedance::Kind::Both : impedance::Kind::Nyquist,
                                               a_["curve_dei_fit"].toBool(true), text("circuito"));
        return json(described(*p_, *w->graph()));
    }

    // -------------------------------------------------------------- analyses
    if (name == "analisi_impedenza") {
        const Worksheet& w = *sheet(text("foglio"));
        const int f = column(w, text("frequenza")), re = column(w, text("z_reale")), im = column(w, text("z_immaginaria"));
        if (const auto d = impedance::read(w, f, re, im, 0); !d.error.isEmpty()) refuse(d.error);
        if (!circuitSize(text("circuito")).isValid()) refuse("Il circuito non è scritto bene: " + text("circuito"));
        return analyse("eis", tx("Impedenza"), w, [&](QJsonObject& o) {
            o["f"] = QString::number(w.columns[static_cast<size_t>(f)].id);
            o["re"] = QString::number(w.columns[static_cast<size_t>(re)].id);
            o["im"] = QString::number(w.columns[static_cast<size_t>(im)].id);
            o["circuit"] = text("circuito");
            o["starts"] = std::clamp(a_["avvii"].toInt(1), 1, 200);
            for (const char* k : {"stderr", "chi2r", "kk", "result", "data", "parameters"}) o.remove(k);
        }, true);
    }
    if (name == "analisi_voltammetria") {
        const Worksheet& w = *sheet(text("foglio"));
        const QString x = idOf(w, text("potenziale")), y = idOf(w, text("corrente"));
        const QJsonArray points = a_["punti_base"].toArray();
        if (points.size() < 2 || points.size() > 6) refuse("I punti della linea di base devono essere da 2 a 6.");
        return analyse("volt", tx("Voltammetria"), w, [&](QJsonObject& o) {
            o["x"] = x;
            o["y"] = y;
            const Column &cx = w.columns[static_cast<size_t>(column(w, text("potenziale")))], &cy = w.columns[static_cast<size_t>(column(w, text("corrente")))];
            o["xUnit"] = qs(cx.unit);
            o["yUnit"] = qs(cy.unit);
            o["rate"] = a_["velocita"];
            o["rateUnit"] = text("unita_velocita").isEmpty() ? QString("mV/s") : text("unita_velocita");
            o["work"] = std::max(1, a_["scansione"].toInt(1)) - 1;
            o["background"] = std::max(0, a_["scansione_di_fondo"].toInt());
            o["spline"] = points.size() > 2;
            o["anchors"] = points;
            o["computed"] = false;
        });
    }
    if (name == "analisi_cromatografia") {
        const Worksheet& w = *sheet(text("foglio"));
        const QString x = idOf(w, text("tempo")), y = idOf(w, text("segnale"));
        QJsonArray zones;
        for (const auto& v : a_["picchi"].toArray()) {
            const QJsonArray base = v.toObject()["base"].toArray();
            if (base.size() < 2 || base.size() > 6) refuse("La base di un picco ha da 2 a 6 punti.");
            zones.append(QJsonObject{{"base", base}, {"tops", v.toObject()["cime"].toArray()}});
        }
        if (zones.isEmpty()) refuse("Serve almeno un picco.");
        quint64 calibration = 0;
        for (const auto& c : p_->calibrations)
            if (c.name == text("taratura")) calibration = c.id;
        if (!text("taratura").isEmpty() && !calibration) refuse("Non c'è la taratura «" + text("taratura") + "».");
        return analyse("chrom", tx("Cromatografia"), w, [&](QJsonObject& o) {
            o["x"] = x;
            o["y"] = y;
            o["xUnit"] = qs(w.columns[static_cast<size_t>(column(w, text("tempo")))].unit);
            o["yUnit"] = qs(w.columns[static_cast<size_t>(column(w, text("segnale")))].unit);
            o["zones"] = zones;
            o["method"] = std::max(0, static_cast<int>(QStringList{"integrazione", "gaussiane", "emg"}.indexOf(text("metodo"))));
            o["calibration"] = QString::number(calibration);
            if (a_["conc_standard_interno"].isDouble()) o["internalConc"] = QString::number(a_["conc_standard_interno"].toDouble(), 'g', 12);
        });
    }
    if (name == "analisi_picchi") {
        const Worksheet& w = *sheet(text("foglio"));
        const QString x = idOf(w, text("x")), y = idOf(w, text("y"));
        auto one = [&](const char* key, const QStringList& of, int none) {
            if (text(key).isEmpty()) return none;
            const int k = static_cast<int>(of.indexOf(text(key)));
            if (k < 0) refuse(QString("%1: valori possibili %2.").arg(QString(key), of.join(", ")));
            return k;
        };
        const int technique = one("tecnica", {"generica", "xrd", "raman", "uv-vis"}, 0);
        const QJsonArray points = a_["punti_base"].toArray();
        const int base = one("linea_di_base", {"nessuna", "retta", "punti", "automatica"}, !points.isEmpty() ? 2 : technique == 3 ? 1 : 3);
        if (base == 2 && points.size() < 2) refuse("Per la linea di base per punti servono almeno 2 punti.");
        const int shape = one("forma", {"gaussiana", "lorentziana", "pseudo-voigt"}, technique == 3 ? 0 : technique == 2 ? 1 : 2);
        const int lines = one("righe", {"doppietto", "media", "ka1"}, 0);
        const int radiation = one("radiazione", {"Cu", "Co", "Mo", "Cr", "Fe", "Ag"}, 0);
        return analyse("peaks", tx("Picchi"), w, [&](QJsonObject& o) {
            o["x"] = x;
            o["y"] = y;
            o["technique"] = technique;
            o["baseline"] = base;
            o["points"] = points;
            o["shape"] = shape;
            o["lines"] = lines;
            o["radiation"] = QStringList{"Cu", "Co", "Mo", "Cr", "Fe", "Ag"}[radiation];
            if (const double l = real("lunghezza_d_onda_A", 0); l > 0) {
                o["radiation"] = "";
                o["wavelength"] = l;
            }
            o["scherrer"] = real("k_scherrer", 0.9);
            o["instrument"] = real("larghezza_strumentale", 0);
            o["stiffness"] = real("rigidita", technique == 2 ? 50 : 25);
            o["share"] = real("altezza_minima", 3);
            o["shared"] = a_["stessa_larghezza"].toBool();
            o["down"] = a_["verso_il_basso"].toBool();
            auto end = [&](const char* key) { return a_.contains(key) ? QString::number(a_[key].toDouble(), 'g', 12) : QString(); };
            o["lo"] = end("da");
            o["hi"] = end("a");
            o["peaks"] = a_["posizioni"].toArray();
        });
    }
    if (name == "batteria") {
        const Worksheet& w = *sheet(text("foglio"));
        analysis::BatteryChoices c;
        c.sheet = w.id;
        c.t = column(w, text("tempo"));
        c.i = column(w, text("corrente"));
        c.v = optional(w, "potenziale");
        c.cycle = optional(w, "ciclo");
        c.mass = real("massa_mg", 0) * 1e-3;
        c.options.chargePositive = !a_["carica_negativa"].toBool();
        c.options.halfCell = a_["anodo"].toBool();
        c.options.reference = a_["ciclo_riferimento"].toInt(1);
        c.curves = a_.contains("cicli") ? text("cicli") : QString("1, 2, ultimo");
        c.step = real("passo_mV", 5);
        c.smooth = std::clamp(a_["lisciatura"].toInt(1), 1, 101);
        return done(analysis::battery(mw_, c));
    }
    if (name == "correggi_ir") {
        const Worksheet& w = *sheet(text("foglio"), true);
        return done(analysis::ohmicDrop(mw_, {w.id, column(w, text("corrente")), real("resistenza", 0), std::clamp(real("percentuale", 85), 0.0, 100.0), real("area_cm2", 0)}));
    }
    if (name == "koutecky_levich") {
        std::vector<double> at;
        for (const auto& v : a_["potenziali"].toArray()) at.push_back(v.toDouble());
        return done(analysis::koutecky(mw_, {curves(true), at, real("area_cm2", 0), {real("D_cm2_s", 1.9e-5) * 1e-4, real("viscosita_cm2_s", 0.01) * 1e-4, real("concentrazione_mM", 1.2)}}));
    }
    if (name == "mott_schottky") {
        const Worksheet& w = *sheet(text("foglio"));
        const int y = column(w, text("colonna"));
        const bool z = a_.contains("frequenza_Hz");
        return done(analysis::mottSchottky(mw_, {w.id, column(w, text("potenziale")), y, z, real("frequenza_Hz", 0), real("area_cm2", 0), real("epsilon", 0), real("temperatura_C", 25), real("da_V", 0), real("a_V", 0)}));
    }
    if (name == "doppio_strato") return done(analysis::doubleLayer(mw_, {curves(true), real("potenziale_V", 0), real("capacita_specifica", 40), real("area_cm2", 0)}));
    if (name == "randles_sevcik") {
        analysis::RandlesChoices c;
        c.curves = curves(true);
        c.n = real("n", 1);
        c.area = real("area_cm2", 0);
        c.conc = real("concentrazione_mM", 0);
        c.celsius = real("temperatura_C", 25);
        c.reversible = !a_["irreversibile"].toBool();
        c.alpha = real("alfa", 0.5);
        range("base_anodica", c.anodic.baseLo, c.anodic.baseHi);
        range("base_catodica", c.cathodic.baseLo, c.cathodic.baseHi);
        range("cerca_fra", c.anodic.lo, c.anodic.hi);
        range("cerca_fra", c.cathodic.lo, c.cathodic.hi);
        return done(analysis::randles(mw_, c));
    }
    if (name == "confronta_modelli") {
        const Worksheet& w = *sheet(text("foglio"));
        return done(analysis::compare(mw_, {w.id, column(w, text("y")), list("modelli")}));
    }
    if (name == "fit_globale") {
        analysis::GlobalChoices c;
        c.curves = curves(false);
        c.formula = text("formula");
        const QJsonObject init = a_["iniziali"].toObject();
        for (auto it = init.begin(); it != init.end(); ++it) c.init[it.key()] = it->toDouble();
        c.shared = list("comuni");
        c.fixed = list("fissi");
        c.guess = init.isEmpty();
        c.evenly = a_["peso_uguale"].toBool();
        return done(analysis::globalFit(mw_, c));
    }
    if (name == "fit_su_curve") {
        analysis::SeriesChoices c;
        c.curves = curves(false);
        c.model = text("modello");
        const QJsonObject init = a_["iniziali"].toObject();
        for (auto it = init.begin(); it != init.end(); ++it) c.init[it.key()] = it->toDouble();
        c.fixed = list("fissi");
        for (const QString& k : c.fixed)
            if (!c.init.contains(k)) refuse("Manca il valore del parametro fisso " + k + ".");
        c.chain = a_["dalla_precedente"].toBool();
        c.guess = !c.chain && c.init.size() == c.fixed.size();
        return done(analysis::seriesFit(mw_, c));
    }
    auto columnsOf = [&](const Worksheet& w) {
        QList<int> o;
        for (const QString& n : list("colonne")) o << column(w, n);
        return o;
    };
    if (name == "spettro_fft" || name == "filtra_segnale") {
        const Worksheet& w = *sheet(text("foglio"), name == "filtra_segnale");
        analysis::SignalOf s;
        s.sheet = w.id;
        s.x = optional(w, "tempo");
        if (s.x < 0 && !a_.contains("passo_s")) refuse("Indica la colonna del tempo o passo_s.");
        s.step = real("passo_s", 1);
        if (name == "spettro_fft") {
            s.y = {column(w, text("y"))};
            analysis::SpectrumChoices c;
            if (a_.contains("finestra")) c.options.window = static_cast<sing::dsp::Window>(std::max<qsizetype>(0, QStringList{"nessuna", "hann", "hamming", "blackman", "flattop"}.indexOf(text("finestra"))));
            if (a_.contains("togli")) c.options.detrend = static_cast<sing::dsp::Detrend>(std::max<qsizetype>(0, QStringList{"niente", "media", "retta"}.indexOf(text("togli"))));
            c.options.segments = std::clamp(a_["tratti"].toInt(1), 1, 200);
            c.density = a_["densita"].toBool();
            return done(analysis::spectrumOf(mw_, s, c));
        }
        s.y = columnsOf(w);
        const auto kind = QStringList{"passa_basso", "passa_alto", "passa_banda", "elimina_banda", "rete"}.indexOf(text("filtro"));
        if (kind < 0) refuse("Filtro sconosciuto.");
        analysis::FilterChoices c;
        c.kind = static_cast<analysis::FilterChoices::Kind>(kind);
        c.f1 = real("frequenza", c.kind == analysis::FilterChoices::Mains ? 50 : 0);
        c.f2 = real("frequenza_fine", 0);
        c.order = a_["ordine"].toInt(4);
        c.width = real("larghezza", 5);
        c.harmonics = std::clamp(a_["multipli"].toInt(5), 1, 50);
        c.graph = a_["grafico"].toBool(true);
        return done(analysis::filterSignal(mw_, s, c));
    }
    const double alpha = std::clamp(real("alfa", 0.05), 1e-6, 0.5);
    if (name == "confronta_gruppi") {
        const Worksheet& w = *sheet(text("foglio"));
        analysis::GroupsOf g;
        g.sheet = w.id;
        if (a_.contains("valori")) g.value = column(w, text("valori")), g.factor = column(w, text("gruppo"));
        else g.columns = columnsOf(w);
        analysis::CompareGroups c;
        c.alpha = alpha;
        if (const QString t = text("test"); t == "welch") c.test = analysis::CompareGroups::Welch;
        else if (t == "kruskal") c.test = analysis::CompareGroups::Kruskal;
        if (const QString t = text("coppie"); t == "nessuna") c.pairs = analysis::CompareGroups::None;
        else if (t == "bonferroni") c.pairs = analysis::CompareGroups::Bonferroni;
        else if (t == "holm") c.pairs = analysis::CompareGroups::Holm;
        return done(analysis::compareGroups(mw_, g, c));
    }
    if (name == "anova_due_vie") {
        const Worksheet& w = *sheet(text("foglio"));
        return done(analysis::twoFactors(mw_, {w.id, column(w, text("valori")), column(w, text("fattore_1")), column(w, text("fattore_2")), !a_["senza_interazione"].toBool(), alpha}));
    }
    if (name == "test_non_parametrico") {
        const Worksheet& w = *sheet(text("foglio"));
        const QString t = text("test");
        return done(analysis::rankTest(mw_, w.id, columnsOf(w), t == "friedman" ? analysis::RankKind::Friedman : t == "wilcoxon" ? analysis::RankKind::Wilcoxon : analysis::RankKind::MannWhitney, alpha));
    }
    if (name == "test_normalita") {
        const Worksheet& w = *sheet(text("foglio"));
        return done(analysis::normality(mw_, w.id, columnsOf(w), alpha));
    }
    if (name == "componenti_principali") {
        const Worksheet& w = *sheet(text("foglio"));
        return done(analysis::components(mw_, {w.id, columnsOf(w), optional(w, "nomi"), !a_["non_standardizzare"].toBool(), a_["componenti"].toInt(0)}));
    }
    if (name == "tafel") {
        analysis::TafelChoices c;
        range("finestra_anodica_mV", c.a0, c.a1);
        range("finestra_catodica_mV", c.c0, c.c1);
        c.n = std::clamp(a_["n"].toInt(1), 1, 10);
        c.celsius = real("temperatura_C", 25);
        return done(analysis::seriesTafel(mw_, curves(false), c));
    }
    if (name == "butler_volmer") {
        analysis::ButlerChoices c;
        c.n = std::clamp(a_["n"].toInt(1), 1, 10);
        c.celsius = real("temperatura_C", 25);
        c.fitEeq = !a_.contains("E_eq");
        c.eEq = real("E_eq", 0);
        c.window = std::max(0.0, real("finestra_mV", 0));
        return done(analysis::seriesButler(mw_, curves(false), c));
    }
    if (name == "ripeti_analisi") {
        const AnalysisSpec* s = analysis(text("analisi"));
        if (!batch::hasResult(*p_, *s)) refuse("L'analisi non ha ancora un risultato.");
        QVector<quint64> sheets;
        for (const QString& n : list("fogli")) {
            const Worksheet* w = sheet(n);
            const auto m = batch::match(*p_, *s, *w);
            if (!m.ok) refuse("«" + n + "»: " + m.why);
            sheets << w->id;
        }
        const quint64 id = s->id;
        const auto o = batch::repeat(mw_, id, sheets, a_["stima_da_capo"].toBool());
        if (o.analyses.isEmpty()) refuse("Analisi interrotte dall'utente.");
        const Worksheet* t = batch::summary(mw_, QVector<quint64>{id} + o.analyses, o.notes);
        QJsonObject notes;
        for (auto it = o.notes.begin(); it != o.notes.end(); ++it) notes[p_->analysis(it.key())->name] = it.value();
        return json({{"analisi", static_cast<int>(o.analyses.size())}, {"da_controllare", notes}, {"tabella", t ? described(*t) : QJsonObject()}});
    }
    if (name == "tabella_riassuntiva") {
        QVector<quint64> ids;
        QString kind;
        for (const QString& n : list("analisi")) {
            const AnalysisSpec* s = analysis(n);
            if (!kind.isEmpty() && s->kind != kind) refuse("Le analisi devono essere dello stesso tipo.");
            kind = s->kind;
            ids << s->id;
        }
        const Worksheet* t = batch::summary(mw_, ids);
        if (!t) refuse("Nessuna di queste analisi ha un risultato.");
        return json(described(*t));
    }

    // ----------------------------------------------------------- the project
    if (name == "scrivi_nota") {
        for (const auto& n : p_->notes)
            if (n->name == text("nota")) {
                mw_.setNote(n->id, text("testo"));
                return {"Nota cambiata.", {}, false};
            }
        const quint64 id = p_->addNote()->id;
        p_->rename(id, text("nota"));
        mw_.setNote(id, text("testo"));
        mw_.openNote(id);
        return {"Nota creata: " + p_->note(id)->name, {}, false};
    }
    if (name == "rinomina") {
        if (!p_->rename(item(text("nome")).second, text("nuovo_nome"))) refuse("Nome vuoto o già usato.");
        return {"Fatto.", {}, false};
    }
    if (name == "elimina") {
        const auto [kind, id] = item(text("nome"));
        mw_.remove(kind, id);
        return {"Eliminato.", {}, false};
    }
    if (name == "annulla") {
        const auto [kind, id] = item(text("nome"));
        if (kind > 2) refuse("Si annullano solo le modifiche di fogli e grafici.");
        if (!(kind == 1 ? p_->undo(id) : p_->undoGraph(id))) refuse("Niente da annullare.");
        return {"Annullato.", {}, false};
    }

    // ------------------------------------------------------------------ disk
    if (name == "salva_progetto") {
        const QString path = a_.contains("percorso") ? outPath({"sgp"}) : p_->filePath;
        if (path.isEmpty()) refuse("Il progetto non ha ancora un file: indica un percorso.");
        QString err;
        if (!mw_.saveTo(path, &err)) refuse(err);
        return {"Salvato in " + path, {}, false};
    }
    if (name == "esporta_grafico") {
        const auto [kind, id] = item(text("nome"));
        const QString path = outPath({"png", "jpg", "jpeg", "svg", "pdf"});
        const double dpi = std::clamp(a_["dpi"].toDouble(300), 50.0, 1200.0);
        Picture* pic = kind == 2 ? static_cast<Picture*>(mw_.openGraph(id)->plot()) : kind == 4 ? static_cast<Picture*>(mw_.openLayout(id)->view()) : nullptr;
        if (!pic) refuse("Si esporta l'immagine di un grafico o di un layout.");
        QString err;
        if (!pic->exportTo(path, pic->pictureSize(), dpi, &err)) refuse(err.isEmpty() ? "Impossibile scrivere " + path : err);
        return {"Esportato in " + path, {}, false};
    }
    if (name == "report_pdf") {
        const QString path = outPath({"pdf"});
        pdf::Spec s = p_->reportChoices.isEmpty() ? pdf::suggested(*p_) : pdf::saved(*p_);
        if (a_.contains("titolo")) s.title = text("titolo");
        if (a_.contains("autore")) s.author = text("autore");
        if (a_.contains("orizzontale")) s.landscape = a_["orizzontale"].toBool();
        if (a_.contains("contenuto")) {
            s.items.clear();
            static const char* const kinds[] = {"", "sheet", "graph", "analysis", "layout", "note"};
            for (const auto& v : a_["contenuto"].toArray()) {
                const QJsonObject o = v.toObject();
                pdf::Item i;
                if (o.contains("nome")) {
                    const auto [kind, id] = item(o["nome"].toString());
                    i.kind = kinds[kind];
                    i.id = id;
                } else if (o["pagina_nuova"].toBool()) {
                    i.kind = "break";
                } else {
                    i.kind = o.contains("titolo") ? "heading" : "text";
                    i.text = o[i.kind == "heading" ? "titolo" : "testo"].toString();
                    if (i.text.trimmed().isEmpty()) refuse("Ogni parte ha un nome, un titolo, un testo o pagina_nuova.");
                }
                i.caption = o["didascalia"].toString();
                const QString width = o["larghezza"].toString();
                i.width = width == "meta" ? pdf::Item::Half : width == "tutta" ? pdf::Item::Full : pdf::Item::AsIs;
                i.rows = std::max(0, o["righe"].toInt(i.rows));
                i.digits = std::clamp(o["cifre"].toInt(i.digits), 2, 15);
                i.table = o["tabella"].toBool(true);
                s.items.append(i);
            }
        }
        if (s.items.isEmpty()) refuse("Il report è vuoto: indica il contenuto.");
        pdf::Sources sources(mw_);
        const pdf::Document doc(sources, s);
        QString err;
        if (!doc.write(path, &err)) refuse(err);
        pdf::keep(*p_, s);
        return {QString("Report di %1 pagine in %2").arg(doc.pages()).arg(path), {}, false};
    }
    if (name == "esporta_foglio") {
        const Worksheet* w = sheet(text("foglio"));
        const QString path = outPath({"txt", "csv"});
        QString err;
        if (!WorksheetWindow::writeText(*w, path, &err)) refuse(err);
        return {"Esportato in " + path, {}, false};
    }
    refuse("Strumento sconosciuto: " + name);
}

}  // namespace

namespace {
int running = 0;
struct Running {
    Running() { ++running; }
    ~Running() { --running; }
};
}  // namespace
bool busy() { return running > 0; }

Reply run(MainWindow& mw, const QString& name, const QJsonObject& args) {
    const Running now;
    // the arguments that a tool cannot do without
    const Tool* t = tool(name);
    if (!t) return {"Strumento sconosciuto: " + name, {}, true};
    for (const auto& k : QJsonDocument::fromJson(t->schema).object()["required"].toArray())
        if (!args.contains(k.toString())) return {"Manca l'argomento «" + k.toString() + "».", {}, true};
    try {
        // refused names of constants are told here, not in a box that waits for the user
        const auto quiet = mw.quietly();
        Reply r = Runner(mw, args).run(name);
        if (!quiet->isEmpty()) r.text += "\n" + quiet->join("\n");
        return r;
    } catch (const Refused& r) {
        return {r.why, {}, true};
    } catch (const std::exception& e) {
        return {QString::fromUtf8(e.what()), {}, true};
    }
}

}  // namespace mcp
