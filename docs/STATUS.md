# Stato attuale — aggiornato 2026-12-31 (sessione 14)

Sintesi: Fase 1 (M0–M2) completata nella sessione 2. Fase 2 ("sembra un gioco nuovo", docs/VISION.md,
docs/ROADMAP.md): nella sessione 4 sono completate e verificate in gioco la pausa moderna (tutte le
pagine), dialoghi, nomi dei luoghi, game over ed effetti visivi.

## Sessione 14 — personaggi realistici e giro di controllo (2026-12-31)
Richiesta: rifare i personaggi, che sembravano bambole; poi girare, giocare e segnare che cosa migliorare ancora. Prove in
`runtime/_qa/` con copie della configurazione reale; salvataggi veri mai toccati.

| Verifica | Esito |
| --- | --- |
| Ritratti da vicino e a figura intera: Link bambino e adulto, Saria, Ingo, Zelda (di spalle), Sheik, soldato, carpentiere, Gerudo, Zora, Goron, abitanti di Kakariko, negoziante del Bazar | PASS (Sheik, soldato, Goron e negoziante con la penultima versione della luce, uguale per loro) |
| Filmati: risveglio di Link, Frecce di Luce (Sheik da vicino) fino alla dissolvenza | PASS; gli altri NOT RUN |
| Gioco: combattimento con i Wolfos nel Tempio della Foresta, corsa a Hyrule Field, Kakariko, cortile di Zelda | PASS |
| Giro con la versione finale: 24 luoghi, bambino e adulto, templi compresi | PASS, nessun crash |
| Fotogrammi al secondo a 2560x1440, profilo Massimo (sessione 13) | Hyrule Field 113 (113), Mercato 155 (155), Foresta Kokiri 88 (91) |
| Effetti compilati: avvio con `oot-modern-shaders.bin` già pieno, quattro luoghi | 262 pronti, nessuno da compilare |
| Tutto spento (luce, ombre, immagini, arrotondamento, cielo): 6 luoghi come nel gioco originale | PASS |
| `scripts/hd/build_hd.py` rilanciato | 0 immagini da ridisegnare |
| Shader (28) e build Release | PASS |
| Comando di prova `entrance 5f4` dato a metà del filmato delle Frecce di Luce | CRASH in `Scene_CommandAlternateHeaderList`: codice del gioco di base, non corretto; dalla lettura del codice serve interrompere il filmato con la console, giocando non dovrebbe capitare |
| Boss (visto solo Ganon Spettrale), Ganondorf, 4K, controller, build Debug | NOT RUN |

Entrando a Kokiri i primi secondi restano lenti (13-20 fotogrammi), come nelle sessioni precedenti.
Durante la sessione la risoluzione dei nomi di Internet non funzionava: la prima build finale è fallita perché CMake ha
svuotato `stb_image.h`. Ora si scarica una volta sola; la build riuscita usa la copia 2.30 contenuta in
`Shipwright/torch/lib/n64graphics`. Confrontata con quella ufficiale (2.29): cambiano due righe, senza effetti sul gioco.

### Che cosa migliorare ancora (visto giocando)
1. **Mani e teste**: le mani sono muffole di circa 40 triangoli, la testa di Link bambino e il petto degli Zora hanno poche
   facce. La luce non può aggiungere dita: servono modelli nuovi.
2. **Oggetti grandi** (massi, porte, Albero Deku): immagini ancora a 4 volte, le pareti intorno sono a 8 e 16.
3. **Luoghi dipinti** (Mercato, negozi): una sola immagine con la telecamera fissa, con fasce scure ai lati in 16:9; i
   personaggi sembrano appoggiati sopra.
4. **Colline, pareti e orizzonte**: forme piatte e spigolose; la grana aiuta da vicino, non cambia la sagoma.
5. **Piante grandi** (palme, chiome): piani piatti con poche foglie.
6. **Immagini minuscole**: la cotta di maglia dei soldati (8x8 punti) e i bordi tra le parti dei Goron.
7. **Capelli, cappello e vesti fermi**: si muovono solo con lo scheletro del modello.
8. **Primi secondi lenti** entrando nella Foresta Kokiri.

## Sessione 13 — pareti, terreni e rocce (2026-12-30)
Richiesta: ridisegnare a una risoluzione più alta le superfici rimaste sfocate, a partire dalla Foresta Kokiri. Prove in
`runtime/_qa/play-dp*` con copie della configurazione reale; salvataggi veri mai toccati.

| Verifica | Esito |
| --- | --- |
| Misura di tutti i luoghi: 515 immagini diverse coprono grandi superfici con pochi punti; 366 portate a 8x, 149 a 16x (al massimo 2048 di lato) | PASS |
| `scripts/build-hd.ps1`: pacchetto di 6583 immagini, 576 MB (prima 388); rilanciato, non ridisegna nulla | PASS |
| Confronto automatico con gli originali: scarto medio del colore 5,8 su 255 (a 4x era 4,7), luminosità media invariata, nessuna giuntura nuova evidente | PASS |
| Stessa inquadratura prima e dopo: Kokiri (muretti), Kakariko, Valle Gerudo, Monte Morte, deserto, Lago Hylia, cimitero | PASS |
| Giro con la versione finale: 26 luoghi, bambino e adulto, templi compresi | PASS, nessun crash né errore nei log; guardati in fogli ridotti |
| Fotogrammi al secondo a 2560x1440, profilo Massimo, letture alternate con il pacchetto di prima | uguali: 113 e 113 Hyrule Field; 91 e 91 Foresta Kokiri; 158 e 155 Mercato |
| Lettura delle immagini entrando in un luogo | da 25-40 a 80-140 ms, una volta sola |
| Avvio con "HD Pictures" spento: immagini originali | PASS |
| Shader (28) e build Release | PASS |
| Oggetti grandi (massi, porte), boss, 4K, build Debug | NOT RUN |

Entrando a Kokiri la prima lettura dei fotogrammi è a volte bassa (14-50) con entrambi i pacchetti: è l'arrivo nel luogo,
non le immagini nuove. Fotogrammi, confronto prima e dopo e avvio con le immagini spente sono stati provati con le versioni
precedenti del dettaglio fine (stesse dimensioni, grana appena diversa); giro, colori e giunture con quella finale.

## Sessione 12 — il gioco del Nintendo 64, ridisegnato (2026-12-28)
Richiesta: menu e interazione come nel N64; rifare solo la grafica a pixel, nello stile di Zelda 64, compresi personaggi,
locali e filmati. Prove in `runtime/_qa/play-*` con copie della configurazione reale; salvataggi veri mai toccati.

| Verifica | Esito |
| --- | --- |
| Immagini ridisegnate a 4x: 6583, 388 MB in `runtime/oot-modern-hd.bin` (solo su questo computer); `scripts/build-hd.ps1` | PASS |
| Confronto automatico di 6360 immagini con gli originali, solo dove sono visibili: scarto medio del colore 4,2 su 255 (mediana), 19 nell'1% peggiore (disegni minuscoli o a puntini) | PASS |
| Giro di 102 luoghi da bambino e da adulto: 322 immagini mancanti raccolte, quelle utili ridisegnate | PASS, nessun crash; fogli guardati solo in parte |
| Pausa del N64: oggetti, mappa del mondo, mappa del dungeon (Tempio della Foresta), stato, equipaggiamento; anche con il mouse | PASS |
| HUD, titolo, selezione partita, inserimento del nome | PASS |
| Stanze dipinte e panorami (case, negozi, stalla): nitidi e fedeli; giuntura chiara in casa di Saria sparita | PASS |
| Negozio (Bazar): saluto, scelta con la freccia, dialogo | PASS |
| Modelli arrotondati: Link bambino e adulto, Zelda, Impa, Saria, negozianti; cintura, fibbia e volti intatti, nessun buco nel cappello visto da vicino | PASS |
| Modelli arrotondati: porte e forzieri restano dritti | PASS |
| Memoria del gioco con immagini e modelli nuovi (855 MB) e senza (842 MB) | PASS |
| Fotogrammi al secondo a 2560x1440, profilo Massimo, una lettura per luogo | 119 Hyrule Field; 122 Kakariko; 111 Lago Hylia; 96 Foresta Kokiri; 160 Mercato |
| Le stesse letture con i modelli arrotondati spenti | 125; 138; 121; 120; 174: costano da 0,4 a 2 ms per fotogramma |
| Ocarina: Ninna nanna di Zelda suonata e riconosciuta, pentagramma nitido | PASS |
| Fine partita: scritta, cornice, richiesta di salvataggio | PASS |
| Nomi dei luoghi (Lago Hylia, Fiume degli Zora, Hyrule Field), comparsa e scomparsa | PASS |
| Filmati con salvataggi veri: narrazione, sogno, Impa, mulino di Kakariko, Sheik al Tempio del Tempo | PASS |
| Interruttori "HD Pictures" e "Rounded Models" spenti e riaccesi dal menu durante il gioco | PASS |
| Interfaccia Moderna scelta dal menu durante il gioco (HUD e pausa) e ritorno a quella del N64 | PASS |
| Ultimo giro con le versioni finali: 12 luoghi, bambino e adulto | PASS, nessun crash |
| Boss sconfitti, mouse catturato, controller fisico, 4K, build Debug | NOT RUN |

Durante alcune misure il gioco è sceso a 10-25 fotogrammi al secondo mentre il PC era in uso, anche con le novità spente.
Coprirlo con un'altra finestra non basta a riprodurlo (resta a 113). Causa non trovata; il codice della finestra è quello
originale di libultraship.

Un salto con il comando `entrance` durante un filmato della storia fa chiudere il gioco (cerca una scena che non esiste,
codice originale): riguarda solo le prove, non il gioco normale.

## Sessione 11 — prove in gioco, correzioni, schermate mancanti (2026-12-25/26)
Richiesta: provare a fondo tutto il lavoro, giocare e correggere. Prove con copie della configurazione reale di gioco in
`runtime/_qa/play-*`; salvataggi e configurazione veri mai toccati. Difetti trovati: `docs/BUG_HUNT.md`, voci 19-56.

| Verifica | Esito |
| --- | --- |
| Giri automatici: 36 luoghi all'aperto (bambino e adulto), 36 case, negozi e dungeon, stanze dei boss, zone di notte | PASS, nessun crash |
| 16 luoghi all'aperto con vista "foglie": foglie solo sugli alberi, nessun filo d'erba sospeso | PASS |
| Selezione partita in italiano, 16:9 e 4:3: nome scritto con la tastiera (accenti, numeri, Backspace, Invio), clic sulle lettere, clic destro e "Indietro", copia, cancellazione, opzioni, avventura | PASS |
| Lettere nitide in dialoghi, oggetti, negozio, narrazione, canzoni; tasti veri nelle frasi | PASS |
| Pausa: oggetti assegnati con 1/2/3, mappa, stato, equipaggiamento | PASS |
| Ocarina (Ninna nanna di Zelda, Canzone di Epona), nuoto e immersione, cavallo con carote, negozio, combattimento notturno, cuori bassi, fine partita con salvataggio e "Continua" | PASS |
| Partita nuova vera, giocata dall'inizio: narrazione, sogno, casa di Link, Navi, Saria, salvataggio dalla pausa | PASS |
| Scene della storia con un salvataggio vero (`--save`): incontro con Zelda alla finestra, ricordi color seppia, sogno al ponte levatoio con il lampo | PASS |
| 16 luoghi con torce e bracieri, quasi tutti di notte: fiamme con il loro colore, aloni sfumati, nessuna macchia verde | PASS |
| Notte all'aperto (sei luoghi): sagome lontane visibili, nuvole non più marroni | PASS |
| Magie (Fuoco di Din, Amore di Nayru) e freccia di fuoco assegnata, mirata e scoccata | PASS |
| Nuovi pulsanti degli oggetti (adulto e bambino; 16:9, 4:3, 21:9), numeri, tasti veri, "Navi", simboli del controller, disegno originale con le indicazioni N64 | PASS |
| Cronometro (stanza calda e Monte Morte fino a zero), carote, gara di tiro con l'arco a cavallo dall'iscrizione al punteggio finale | PASS |
| Finestre di testo: tasto con triangolo o rombo, freccia di scelta accanto alla risposta (negozio, cartello, Gerudo) | PASS |
| Interfaccia al 150% e al 200%, pannelli trasparenti, movimento ridotto, HUD centrato in 21:9 | PASS |
| Schermo 21:9 a tutta larghezza; finestra ridimensionata durante il gioco (da 640x360 a 2200x930, anche verticale) | PASS |
| Interruttori dal menu durante il gioco: illuminazione, texture, interfaccia Moderna/Classica e ritorno | PASS |
| Modalità Classica: interfaccia originale invariata | PASS |
| Pausa ripresa fotogramma per fotogramma (apertura e chiusura): sempre la pagina giusta, nessun pulsante del N64, tasti fermi | PASS |
| HUD centrato in 21:9 dentro un dungeon: minimappa, frecce e forzieri nell'area centrale | PASS |
| Forzieri: avviso "Apri", apertura corta e lunga con il bagliore, oggetto alzato, testo | PASS |
| Lente della Verità (pozzo, Kakariko), bomba in mano ed esplosione, polvere del galoppo, cespuglio tagliato | PASS |
| Barinade e Bongo Bongo: introduzione, titolo, combattimento, danni | PASS |
| Fantasma Ganon: introduzione, titolo, cavalcata nei quadri, fulmini a terra (non sconfitto) | PASS |
| Icone di pausa, HUD, carote e mappe prima e dopo la correzione del contorno | PASS |
| Laghetto da pesca, bombchu bowling, negozi di maschere e forzieri, laboratorio, galleria di tiro, tomba di Dampé, covo dei ladri | PASS |
| Vento di Farore nel Tempio della Foresta: assegnato, lanciato, luce verde (scelta del ritorno non vista) | PASS |
| Pioggia al cimitero confrontata con la grafica originale: stesse gocce | PASS |
| Interruttori Foglie, Riflessi, Atmosfera e Cielo dal menu durante il gioco | PASS |
| Fotogrammi al secondo a 2560x1440, profilo Massimo | 115,9 Hyrule Field; 126,9 Kakariko; 110,1 Lago Hylia; 107,9 Foresta Kokiri |
| Boss portati fino alla sconfitta, punteggio del tiro con l'arco sopra lo zero | NOT RUN |
| Mouse catturato (telecamera, mira), controller fisico, frecce della tastiera nella selezione partita | NOT RUN: serve una persona |

Le prove sono state fatte sulle build della sessione, via via più recenti. Ripetute alla fine: 16 luoghi all'aperto ed Epona (build s27, uguale
alla finale salvo le icone); pagine della pausa, mappa di un dungeon, carote, Fantasma Ganon e fluidità (build finale s28). Build Debug non rifatta.

Ultima build: `Shipwright/x64/Release/soh.exe` (Release x64, 2026-12-26 17:38, `logs/build-s28-script.log`). Commit su `oot-modern`: libultraship `f93645b`, Shipwright `469b44e8`.
Per giocare: `scripts/run.ps1`. L'interfaccia segue la lingua di Windows (qui inglese): per l'italiano Impostazioni → OOT Modern → Interface Language.

## Sessione 10 — interni e filmati (2026-10-20)
Richiesta: interni (casa di Link, negozi, villaggi) e filmati ancora "vecchi di 20 anni". Prove in
`runtime/_qa/play-g13..g17` (configurazione reale di gioco, Fx Vivid, 2560x1494 con 21:9 forzato). Commit
locali: libultraship `f6de349`, Shipwright `5c010933`.

| Verifica | Esito |
| --- | --- |
| Case con telecamera che ruota (casa di Link, casa di Impa, Fratelli Sapientoni): panorama a 360° ricostruito a 4x invece che ingrandito a blocchi | PASS (`play-g16`: 7 facce ricostruite, ~85-110 ms ciascuna all'ingresso, nessun riquadro escluso) |
| Giuntura scura tra due facce del panorama (casa di Impa) | corretta, PASS (confronto pixel con l'originale) |
| Negozi e stanze-immagine fisse (Kokiri, pozioni, Bazar, maschere) | PASS, invariati (già ricostruiti nella sessione 8) |
| Filmati d'ingresso (Kakariko, Lago Hylia, Valle Gerudo): profondità di campo con messa a fuoco automatica | PASS: panorami nitidi, soggetto al centro a fuoco, sfondo e primo piano più morbidi |
| Primi piani nei dialoghi dei filmati (Zelda, Malon) | NOT RUN: con il salvataggio di debug quei filmati non partono |
| Giro di controllo interni (9 luoghi) e filmati, log | PASS, nessun crash |
| Logo e filmato del titolo dopo le modifiche | PASS (logo nitido; Link ed Epona a fuoco, collina sfumata) |

Modifiche: vedi CHANGELOG "Sessione 10". Stanze 3D vere al posto delle immagini: non possibili, perché le stanze
pre-renderizzate hanno solo volumi di collisione invisibili o forme segnaposto a tinta unita, e servirebbero
nuovi modelli (esclusi: niente pacchetti HD inventati).

## Sessione 9 — partita da giocatore e caccia ai bug (2026-10-19)
Partita giocata passo per passo con la configurazione reale di gioco (`scripts/qa/qa_play.py`), elenco completo in
`docs/BUG_HUNT.md` (14 voci). Prove in `runtime/_qa/play-g1..g7`.

| Verifica | Esito |
| --- | --- |
| Nuova partita completa (titolo, selezione, missione, nome, intro, casa di Link, Foresta Kokiri) | PASS |
| Salvataggio reale dalla pausa moderna ("Game saved.", `file1.sav` riscritto) | PASS (prima NOT RUN) |
| Combattimento, oggetti, ocarina, negozio, dungeon, nuoto, menu Impostazioni | PASS |
| Crash con l'ocarina all'aperto col cielo dinamico (#13) | corretto, PASS dopo la correzione |
| Titolo all'alba scuro (#3), riquadro sull'acqua (#14), mappe della pausa sgranate (#9) | corretti, PASS |
| Interfaccia moderna di default (#2), testi "Premi A" (#6), "Press to start" (#4) | corretti, PASS |
| Regressioni in pieno giorno / stanze (Hyrule Field, Kokiri, Tempio del Tempo, ranch) | nessuna |
| Prestazioni con la configurazione reale (2560x1494, profilo Massimo) | ~140 FPS a Hyrule Field |
| Tasti reali nei dialoghi (#12) e pentagramma moderno dell'ocarina (#11) | PASS (sessione 9b: negozio Kokiri, Saria, Tempesta, pausa) |

## Sessione 8 — stanze interne, logo del titolo (2026-10-17/19)
Prove in `runtime/_qa/` (title-final, tour-t13-* con 22 stanze, tour-t14-*, tour-dbg4/5/6-links-house).

| Verifica | Esito |
| --- | --- |
| Logo del titolo ricostruito a 4x (bordi lisci, corpo opaco, scritte e copyright più nitidi) a 1920x1080 | PASS (`title-final`; ~30 ms una volta) |
| Stanze pre-renderizzate ricostruite a 4x (case Kokiri, casa di Link, negozi, case di Kakariko e del Mercato) | PASS su 22 stanze (`tour-t13-*`), ~90 ms all'ingresso, nessun errore nei log |
| Ombre dei personaggi nelle stanze pre-renderizzate (prima sparivano) | PASS: tornano le ombre originali (casa di Link, pozioneria) |
| Ombre reali nelle stanze 3D (casa del ranch, mulino) | PASS (ombre morbide sotto Link e i cucco) |
| Raggi di luce, pulviscolo, adattamento della vista | pulviscolo e adattamento visibili; raggi dalle finestre deboli nelle stanze-immagine |
| Esterni dopo le modifiche (Hyrule Field, Foresta Kokiri) | PASS, invariati |
| Casella "Atmosfera" nel menu | NOT RUN (solo sorgente e CVar verificati) |
| Caccia ai bug giocando (scenari `play-*` in `qa_tour.py`) | NOT RUN (interrotta: limite d'uso) |
| Salvataggio reale dalla pausa | NOT RUN |

## Sessione 7 — verifiche, mouse e tastiera, controller moderni (2026-10-15/16)
Commit: libultraship `fd77c65`, Shipwright `9e7e55e7`. Prove in `runtime/_qa/` (mk1, mk-files, pad-glyph-2/3,
input-schemes, save-intro, tour-t7-*).

| Verifica | Esito |
| --- | --- |
| Luci puntiformi (torce) | PASS nel Tempio del Fuoco (modalità debug 3: contributo in rosso attorno alle torce) |
| Acqua riconosciuta (water box) | PASS su Zora's River (debug 3 in blu); grana a scacchi sull'acqua lontana corretta |
| Schemi Comandi: Classico → Controller → Mouse e tastiera → Classico | PASS (`scripts/qa/qa_input_schemes.py`: mappature e opzioni identiche, nessun backup residuo) |
| Mouse e tastiera in gioco | PASS: clic sinistro = spada, Tab = pausa, puntatore sposta il cursore della pausa, rotellina cambia pagina, clic destro chiude; titolo, selezione partita (schede, Opzioni) col mouse |
| Telecamera col mouse catturato, mira col mouse | NOT RUN (serve il focus reale della finestra: prova umana) |
| Simboli Xbox / PlayStation nella pausa e nella HUD | PASS (forzati dall'opzione); controller fisico NOT RUN |
| Nuova partita: missione, nome, scheda piena, filmato iniziale con dialoghi moderni | PASS (`save-intro`) |
| Salvataggio reale dalla pausa | NOT RUN (sequenza troppo corta) |
| Giro di 47 luoghi, nessun errore nei log | PASS (`tour-t7-*`) |

## Sessione 6 — giro di controllo e correzioni (2026-10-15)
Giro automatico in 17 luoghi (`scripts/qa/qa_tour.py`, fogli in `logs/qa-2026-10-15/`; commit libultraship `4bdc308`, `fe7c408`, Shipwright `3f951fb0`, `610ded53`): Hyrule Field (giorno,
notte, verso il ranch), Foresta Kokiri, casa di Link, negozio Kokiri, Lost Woods, Mercato, Tempio del Tempo
(dentro e fuori), Kakariko, negozio di pozioni, Dominio Zora, Lake Hylia, Albero Deku, filmato del titolo.
| Problema trovato | Correzione | Stato |
| --- | --- | --- |
| Erba gigante davanti alle camere basse dei filmati (titolo) | fili ridotti vicino alla camera | PASS (titolo) |
| Erba a blocchi con pareti nette, anche sui sentieri | segue il terreno disegnato, bordi sfumati, chiazze | PASS (Hyrule Field in corsa) |
| Volto di Link giallo e lucido | niente rilievo/meno riflessi sui personaggi | PASS (casa di Link) |
| Pareti vicine sfocate (Kakariko) | Catmull-Rom + micro-dettaglio; scoperto che molte stanze usano normali di vertice e venivano trattate come personaggi | PASS |
| Alberi "vecchi" | fogliame: vento, controluce, ombre, foglie 3D | riconoscimento verificato con la tinta QA; effetto su alberi grandi da valutare giocando |
| Interni piatti | luci puntiformi, ombre interne, riflessi | riflessi PASS (Tempio del Tempo); torce non inquadrate |
| Filmati | renderer attivo anche nei filmati (titolo, Mido al ponte) | PASS |

## Sessione 5 — Fase 3: grafica del mondo (renderer moderno)
Obiettivo: il mondo intero deve sembrare un gioco del 2026, con la stessa logica di gioco.
Nuovo renderer in libultraship (Direct3D 11) + contenuti procedurali generati dai dati del gioco stesso
(luci delle scene, collisioni, water box). Nessun asset nuovo, nessuna modifica alla ROM o ai salvataggi.

| Fase 3 | Stato | Evidenza (`logs/qa-2026-10-13/`) |
| --- | --- | --- |
| R1 Luce per pixel, rilievo, ombre del sole (2 cascate), occlusione ambientale, bagliore, nitidezza, grading, mipmap + anisotropico | PASS in gioco (Foresta Kokiri, Hyrule Field, Albero Deku, Lake Hylia, Zora's River) | `00`–`06`, `08` |
| R2 Erba procedurale (colore/altezza dal terreno visibile, vento, si piega attorno a Link) | PASS | `00`, `02`, `04`, `05`, `06` |
| R3 Cielo dinamico (sole, nuvole, tramonti, luna, stelle, meteo) | PASS di giorno e con pioggia; notte/tramonto non visti in gioco; Foresta Kokiri mantiene il suo cielo (è geometria della stanza) | `00`, `06` |
| R4 Acqua (onde, riflesso del cielo, riflessi del sole) | Implementata; superficie d'acqua limpida non ancora inquadrata in un test | — |
| Bug trovato e corretto: cache shader DX11 a 32 bit (varianti "moderne" e originali si scambiavano: triangoli corrotti con la pioggia) | PASS dopo la correzione | `07` (prima), `06` (dopo) |
| GPU dedicata richiesta (NVIDIA Optimus/AMD) | PASS: il gioco passa dalla Intel UHD (94% occupata) alla RTX 4070 (27% con tutto attivo a 1080p, MSAA 4x); CPU invariata | contatori Windows "GPU Engine" |
| Regressione: pausa moderna, interni, Classica | PASS | `08` |

Commit sessione 5: libultraship (branch locale `oot-modern`) `b0a851c`, `89f21d2`; Shipwright `4d1bc834`,
`3de8d3c7` (+ commit documentazione). Opzioni in Settings → OOT Modern → Grafica (il profilo grafico Moderno
o Massimo le attiva tutte).

| Fase 2 | Stato | Evidenza (`logs/qa-2026-10-11/`, `logs/qa-2026-10-12/`) |
| --- | --- | --- |
| N1 Profilo grafico (Originale/Moderno/Massimo, ora include gli effetti) | Implementato; uso della combo in UI NON verificato a mano | `04-settings-graphics-screens.png` (11/10) |
| N2 Avvio moderno (loghi saltati, splash, "Premi A o Start") | PASS in gioco | `01`, `02` (11/10) |
| N3 Selezione partita moderna | PASS con slot vuoti; schede piene e conferma NOT RUN | `03` (11/10) |
| N4 Pausa moderna: Oggetti, Mappa (mondo e dungeon), Missione (demo melodie), Equipaggiamento, transizioni, richiesta di salvataggio, stato cuori/rupie | PASS in gioco con tastiera: cursore, Z/R, assegnazione C, demo melodia, piani dungeon, Sì/No, chiusura; 16:9, 4:3, 21:9 | `01`–`11` (12/10) |
| N5 Dialoghi moderni (testo originale) | PASS (messaggio di Navi con scelte); riquadro ocarina originale | `12`, `13` |
| N5 Nomi dei luoghi | PASS (Hyrule Field, avvio da Debug Warp Screen) | `14` |
| N5 Game over moderno | PASS: titolo, "Salvare?" (No), "Continuare?" (Sì), rinascita con 3 cuori | `15`–`17` |
| N6 Effetti visivi (bagliore, tono caldo, vignettatura; Disattivati/Leggeri/Intensi) | PASS in gioco; HUD e testi non toccati; CPU invariata (0,81 → 0,69–0,70 s/10 s), memoria +20 MB | `18` |
| Regressione Classica (pausa, HUD, nessun effetto) | PASS | `19` |
| Schermate di caricamento, supporto mouse, controller fisico | Non iniziati / NOT RUN | — |

Riferimento `reference/OOT Project final update`: remake Unreal Engine; usato solo come riferimento
di design (struttura delle schermate), nessun asset estratto (motore diverso, licenze Marketplace).
Commit sessione 3: `fad13870`, `6a6e6512`, `17870c2b`, `de2251aa`. Commit sessione 4: `3e96e38e`
(pausa v2, Missione, transizioni, salvataggio), `84878619` (Mappa), `3b3877c4` (dialoghi, nomi dei
luoghi), `def1c8e3` (game over), `eba909fe` (effetti visivi).

Note di build della sessione 4: una sessione interrotta durante la compilazione ha lasciato
`soh.dir\Release\vc143.pdb`, alcuni `.obj` e `soh.ipdb` corrotti (C1033, LNK2001, C1354). Risolto
cancellando quei file intermedi; da allora il link incrementale segnala `soh.ipdb` corrotto dopo ogni
build riuscita, quindi prima di ogni build si cancellano `soh.ipdb`/`soh.iobj` (link completo, circa
2 minuti in più). Va ricontrollato in una build pulita.

Sintesi sessione 2: **M0 completata**, **M1 implementata** (persistenza da configurazione verificata,
uso dei controlli via interfaccia da verificare a mano), **M2 prima versione funzionante verificata in
gioco** con screenshot reali a 16:9, 21:9, 4:3 e 1080p.

## Come avviare
```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run.ps1
```
- Eseguibile: `Shipwright\x64\Release\soh.exe` (CMake lo scrive nel sorgente, non in `build/x64`).
- Dati (config `shipofharkinian.json`, `Save/`, `logs/`): `runtime\` (backup automatico di `Save/` in
  `backups\save-<data>` a ogni avvio). Archivi copiati da `Shipwright\build\x64\soh\`.
- Attivare OOT Modern: Esc → Settings → **OOT Modern** → "Modalità interfaccia" = Moderna.
- Ricompilare: `scripts\build.ps1` (completo) oppure, per iterare (da PowerShell),
  `cmake --build Shipwright\build\x64 --config Release --target soh --parallel 16 -- /p:PostBuildEventUseInBuild=false /nodeReuse:false`
  (salta la ricopiatura dei 20k YAML già presenti in `x64\Release\assets`). Se compare
  `C1354 ... corrupt ipdb`, cancellare `Shipwright\build\x64\soh\soh.dir\Release\soh.ipdb` e `soh.iobj`.
- Effetti visivi: Settings → OOT Modern → Grafica → "Effetti visivi" (o il profilo grafico).
- Renderer moderno: Settings → OOT Modern → Grafica → "Illuminazione moderna", "Ombre del sole",
  "Occlusione ambientale", "Rilievo delle superfici", "Erba", "Cielo dinamico", "Texture nitide"
  (CVar `gSettings.Modern.Render.*`), oppure profilo grafico Moderno/Massimo. Solo con Direct3D 11.
- Modifiche solo agli shader (`libultraship/src/fast/shaders/`): basta
  `cmake --build Shipwright\build\x64 --config Release --target GenerateSohOtr` (rigenera `soh.o2r`).
- Test automatici: `scripts/qa/qa_run.py` (vedi il docstring): `QA_WARP_ENTRANCE/POS/ROT` per partire
  altrove (es. nell'Albero Deku), tasti tenuti premuti con `scan:attesa:ms`, cartelli dei luoghi con
  `gSettings.BootSequence: 3` + A, A.

## Ambiente verificato
- Windows 11 Pro 10.0.26300; VS 2022 Community, MSVC 14.44.35207 (v143), Windows SDK 10.0.26100;
  CMake 4.4.4; Python 3.13.14; Git 2.54.0; 32 thread, 32 GB; RTX 4070 Laptop; display 2560x1600.
- ROM `roms/oot-usa-1.2.z64`: 33554432 byte, SHA1 `41b3bdc48d98c48529219919015a1af22f5057c2`
  (doctor, bootstrap, e riconosciuta da torch come NTSC 1.2). Mai modificata.
- Shipwright 9.3.0 `ecd889c2`, libultraship `62e973a`, torch `2ab12fe`; branch locale `oot-modern`.
- Problemi d'ambiente risolti:
  1. Con la cartella di lavoro della sessione dentro `Shipwright`, l'app desktop avviava decine di
     `git status` (indice non aggiornato) che saturavano il disco: cartella riportata alla radice,
     processi chiusi, `git update-index --refresh` eseguito una volta (ora `git status` è istantaneo).
  2. La prima generazione CMake fallì perché un sorgente era temporaneamente non accessibile
     (disco saturo); la seconda è riuscita.
  3. NordVPN Threat Protection e Defender scansionano ogni file nuovo: la copia post-build dei
     20.353 YAML richiede ~10 minuti. Facoltativo (decisione tua): esclusione della cartella progetto.

## M0 — Baseline
| Verifica | Esito | Evidenza |
| --- | --- | --- |
| doctor.ps1 | PASS | tool e ROM verificati |
| bootstrap.ps1 | PASS | branch `oot-modern`, submodule coerenti |
| Build Release x64 upstream non modificato | PASS | `logs/build-release-run2.console.log`; copia `build/baseline-9.3.0-Release/soh.exe` (SHA256 `604F00E1…`) |
| ExtractAssets | FAIL → CORRETTO | bug upstream 9.3.0 in `soh/assets/tools/torch-cli/main.cpp` (C2664), commit `4a3f38ab`; `oot.o2r` 33.914.022 B in 11 s, `soh.o2r` 4.447.537 B; `logs/extract-assets-release.log` |
| Avvio baseline | PASS | titolo "PRESS START", uscita pulita, log senza errori (`logs/qa-2026-10-10/01-…`) |
| Gameplay automatico | PASS | avvio diretto in Kokiri Forest con Boot Sequence "Warp Point" (contesto di salvataggio debug, nessun file scritto); tasto B → fendente |
| Salvataggio usa-e-getta da menu, riavvio e ricarica | NOT RUN | richiede input umano |

## M1 — Fondamenta UI Modern
Implementato: pagina Settings → OOT Modern; CVar `gSettings.Modern.*` (Mode, UIScale 75–200%,
ReducedMotion, Language Auto/EN/IT, Hud.Hearts/Magic/Counters/ActionPrompts/ShowValues/
PanelOpacity/UltrawideFull); "Ripristina impostazioni OOT Modern" con conferma; tabella stringhe
IT/EN centralizzata con fallback inglese. Classic è il predefinito.
| Verifica | Esito | Evidenza |
| --- | --- | --- |
| Pagina in gioco, etichette IT con accenti | PASS | `06-settings-page-1080p-it.png` |
| Valori letti al riavvio (Mode, Language, UIScale, ShowValues) | PASS | più di 10 avvii con config preimpostata (`scripts/qa`) |
| Classic invariato rispetto alla baseline | PASS | `02-classic-16x9…` |
| Modifica dei controlli con mouse/tastiera/controller e persistenza dopo riavvio | NOT RUN | umano |
| Animazioni ridotte (pulsazione/lampeggio disattivati) | NOT RUN | richiede danno/salute bassa |

## M2 — HUD Modern (prima versione)
| Verifica | Esito | Evidenza |
| --- | --- | --- |
| Cuori (quarti, doppia difesa), magia, rupie, chiavi, indicazione A da stato reale | PASS parziale | 14 cuori, magia 48/48, 150 rupie, A = "Put Away"/"Riponi" (`03`); quarti/chiavi non osservati |
| Nessun duplicato; minimappa e pulsanti classici mantenuti | PASS | `03`–`05` |
| 16:9 1280x720 / 21:9 1680x720 (area 16:9) / 4:3 960x720 / 1080p | PASS | `03`, `04`, `05`, `07` |
| Scala 75% e 200%, limite davanti ai pulsanti classici | PASS | `07`, `08`, `09` |
| HUD sotto il menu del port (difetto trovato e corretto) | PASS | `06` |
| Nessuna cattura input (finestra `NoInputs`) | PASS | il tasto B arriva al gioco con HUD attivo |
| Prestazioni stessa scena | PASS (metodo grossolano) | CPU processo/10 s: baseline 0,36–1,22 s, Modern 0,56–0,67 s; memoria ~270 MB in entrambi |
| Titolo senza partita (Modern attivo): nessun HUD Moderno | PASS | `10-modern-title-no-hud.png` |
| Pausa, cutscene, negozio, ocarina, danno/salute bassa, morte, magia assente, dungeon | NOT RUN | umano (regole ereditate dagli hook in `Interface_Draw`); i test automatici pausa/ocarina/caduta sono stati saltati perché la finestra si è aperta minimizzata e lo script non invia tasti fuori dal gioco |
| 4K, ridimensionamento live, DPI estremi, controller fisico | NOT RUN | display 2560x1600; umano |

Build Debug x64 (`Shipwright\x64\Debug\soh.exe`): PASS al 5° tentativo incrementale; i tentativi 1–4
fallivano solo con `C1083 Cannot open include file` intermittenti su header esistenti (file system
sotto scansione antivirus), zero errori di codice. Log `logs/build-modern-debug-*.log`.
La cartella `runtime\_qa\` (~700 MB, 19 profili di test con copie degli archivi) si può eliminare.

## File modificati (Shipwright, branch `oot-modern`)
- Nuovi: `soh/soh/Enhancements/Modern/` (ModernSettings, ModernStrings, ModernLayout, ModernTheme,
  ModernHud), `soh/soh/SohGui/SohMenuModern.cpp`.
- Modificati: `GIVanillaBehavior.h` (3 hook), `soh/src/code/z_parameter.c` (3 chiamate
  `GameInteractor_Should`), `SohGui.cpp`, `SohMenu.h`, `SohMenuSettings.cpp`,
  `soh/assets/tools/torch-cli/main.cpp` (fix build).
- Commit: `4a3f38ab`, `cb2c93c1`, `bccf7e23`.
- Radice: `scripts/run.ps1` (percorso exe, cartella dati, backup), `scripts/build.ps1`
  (stampa percorso exe), `scripts/qa/` (QA visivo automatico), documenti.

