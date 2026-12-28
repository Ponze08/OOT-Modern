# Caccia ai bug — sessione 9 (2026-10-19)

Partita giocata come un giocatore con la configurazione reale di gioco (copia di `runtime/shipofharkinian.json`:
profilo grafico Massimo, schema Mouse e tastiera, risoluzione avanzata 21:9) in una cartella QA separata
(`runtime/_qa/play-*`, salvataggi propri). Strumento: `scripts/qa/qa_play.py` (tasti solo alla finestra del gioco,
cattura dopo ogni comando).

Tipi: **UI** interfaccia, **GIOCO** comportamento, **GRAFICA** aspetto ancora vecchio o difetto visivo,
**CONFIG** impostazioni. Gravità: alta (blocca o rovina), media (si nota), bassa (dettaglio).

| # | Dove | Cosa succede | Tipo | Gravità | Stato |
| --- | --- | --- | --- | --- | --- |
| 1 | Ovunque | Con "Risoluzione avanzata" 21:9 attiva in una finestra ~16:9 l'immagine ha bande nere sopra e sotto; nei filmati (bande cinematografiche) e nelle stanze pre-renderizzate (bande laterali) resta un riquadro piccolo al centro | CONFIG | media | impostazione del giocatore |
| 2 | Titolo, selezione partita, HUD, pausa | Nella configurazione reale l'interfaccia moderna è spenta: `gSettings.Modern.Mode` non è mai stato impostato e vale il default Classico, quindi titolo ("PRESS START"), selezione partita, HUD e menu restano quelli del N64 | CONFIG | alta | corretto e verificato (interfaccia moderna di default, Classica nel menu) |
| 3 | Titolo (alba, Link a cavallo) | Con il renderer moderno il prato dell'alba diventa una massa d'erba procedurale quasi nera (a renderer spento il pendio è verde-bruno e leggibile): la luce della scena del titolo è debole e bluastra (colore 0,24/0,25/0,31) e i fili d'erba la seguono; è la "tinta blu e macchiata" di uno screenshot | GRAFICA | alta | corretto e verificato (luminosità del prato 15,6 → ~27-30 su 44 dell'originale; alba rosa conservata) |
| 4 | Titolo | Il suggerimento "Press to start" è quasi invisibile (testo e pillola molto chiari su sfondo chiaro, appare tardi) | UI | bassa | corretto (pillola più opaca, pulsazione ridotta) |
| 5 | Titolo (alba) | Macchia scura sfocata nel cielo in alto a destra, sopra l'orizzonte | GRAFICA | bassa | non riprodotto |
| 6 | Selezione partita moderna | Il testo dice "Press A to begin a new adventure" mentre i simboli in basso mostrano il mouse (schema Mouse e tastiera): il testo non segue il dispositivo | UI | bassa | corretto e verificato ("Begin a new adventure.") |
| 7 | Scelta della missione, inserimento nome | Schermate ancora originali del N64 ("Please select a quest.", "A-Decide • B-Cancel" con lettere dei tasti N64) dopo la selezione partita moderna | UI | media | corretto e verificato (sessione 11; restano originali solo gli elenchi di opzioni di Randomizer, Boss Rush e Speedrun) |
| 8 | Narrazione dell'intro ("In the vast, deep forest...", "Navi... where art thou?") | Testo dei filmati senza riquadro ancora nel carattere pixel originale, piccolo, mentre i dialoghi usano il riquadro moderno | GRAFICA | bassa | corretto e verificato (sessione 11: lettere nitide in tutti i testi) |
| 9 | Pausa → Mappa | Mappa del mondo e nuvole delle zone non visitate sono le texture originali ingrandite: sfocate e a blocchi accanto all'interfaccia moderna nitida | GRAFICA | media | corretto e verificato (mappe ricostruite a 4x) |
| 10 | Foresta Kokiri (giorno) | Scena cupa e velata: confrontata a renderer spento è scura allo stesso modo (illuminazione originale), non è una regressione | GRAFICA | bassa | originale |
| 11 | Ocarina (suonare una canzone) | Il pentagramma in basso è quello originale del N64 (chiave rossa, note come frecce gialle dei tasti C) anche con l'interfaccia moderna: le note non mostrano i tasti reali (1, 2, 3, Q / frecce) | UI | media | corretto e verificato (sessione 9b: pentagramma moderno, note come tasti reali con alone blu/giallo) |
| 12 | Dialoghi (negozio, cartelli, Navi) | Le icone dei tasti nei testi del gioco restano quelle del N64 ("difendi con R", levetta, A/B/C) anche con lo schema Mouse e tastiera, mentre l'HUD mostra i tasti reali (Maiusc, E, F, 1/2/3) | UI | media | corretto e verificato (sessione 9b: A, B, C, L, R, Z, C su/giù/sinistra/destra e levetta come tasti reali; D-pad e triangolo restano originali) |
| 13 | Zone all'aperto con cielo normale (Hyrule Field, Lake Hylia, Kakariko...) con "Cielo dinamico" attivo | **CRASH** (0xc0000005 in `guMtxF2L` da `Play_Draw`) appena entra in gioco una telecamera che aggiorna la vista (`view.unk_124`): ocarina e oggetti mostrati (`Camera_KeepOn4`), alcune inquadrature di dialogo (`KeepOn3`), cunicoli (`Subj4`); la prima persona con Q non lo provoca: il cielo procedurale salta `SkyboxDraw_Draw`, che è l'unico punto che alloca `sSkyboxDrawMatrix`, e `Play_Draw` ci scrive comunque (`SkyboxDraw_UpdateMatrix`). Riprodotto 2 volte su 2 (adulto, ocarina, Hyrule Field) | GIOCO | **alta** | **corretto e verificato** (ocarina da adulto col cielo dinamico: nessun crash) |
| 14 | Lago Hylia (acqua bassa) | Un riquadro chiaro quadrato segue Link sull'acqua: l'ombra/increspatura originale (quadrato semitrasparente sopra la superficie) viene riconosciuta come acqua dallo shader moderno, che ne alza l'opacità e la riflette | GRAFICA | media | corretto e verificato (Zora's Fountain: solo increspature) |
| 15 | Case con telecamera che ruota (casa di Link, casa di Impa, Fratelli Sapientoni) | Il panorama a 360° dello sfondo è l'immagine originale 256 colori ingrandita: sgranato e a blocchi accanto ai personaggi nitidi | GRAFICA | alta | corretto e verificato (sessione 10: panorami ricostruiti a 4x) |
| 16 | Casa di Impa (panorama ricostruito) | Linea scura sottile e piccolo sfasamento verticale dove due facce del panorama si toccano: le facce sono 253x249 con un bordo bianco fino a 256x256 che finiva nell'ingrandimento | GRAFICA | media | corretto e verificato (sessione 10) |
| 17 | Filmati | Nessun linguaggio cinematografico: i filmati hanno lo stesso aspetto piatto del gioco | GRAFICA | media | corretto (sessione 10: profondità di campo con messa a fuoco automatica); primi piani nei dialoghi visti nella sessione 11 |
| 18 | Ingresso di Kakariko, Valle Gerudo | Pareti di roccia a bassa risoluzione e "a mosaico" quando la camera è vicina (anche durante il gioco) | GRAFICA | bassa | corretto (sessione 11, voce 24: spariti mosaico e trama fitta; le texture restano quelle originali) |

## Verificato funzionante (giocando)
- Nuova partita completa: titolo → selezione moderna → missione → nome "LINK" → intro con dialoghi moderni → casa di Link → Foresta Kokiri.
- Salvataggio reale dalla pausa moderna: "Would you like to save?" → Sì → "Game saved.", `file1.sav` riscritto (19:41:57).
- Pausa moderna in 21:9: quattro pagine, cambio pagina con Maiusc, simboli tasti secondo il layout della tastiera (Y/Maiusc).
- Scala, rotolata, vista in prima persona (Q), Navi.
- Spada, attacco rotante, scudo, bombe (prendi/posa), fionda in prima persona, ocarina e canzone di Saria.
- Negozio Kokiri: parlare, scorrere gli scaffali, scheda dello scudo, "Compra" → "You can't get this now." (lo scudo c'è già: corretto).
- Combattimento notturno a Hyrule Field (Stalchild), dungeon dell'Albero Deku con mappa del dungeon nella pausa, arco in prima persona e ocarina da adulto (senza cielo dinamico), canzone di Epona, Kakariko, Sentiero del Monte Morte (Tektite), Goron City, menu Impostazioni → OOT Modern.
- Prestazioni con la configurazione reale a 2560x1494, profilo Massimo: ~140 FPS a Hyrule Field (7,6 ms per fotogramma).
- "Riponi" sul tasto A senza nulla in mano: comportamento originale (Navi attiva), non è un bug.

## Correzioni (sessione 9)
- #13 crash: `ModernRender.cpp` alloca `sSkyboxDrawMatrix` nel fotogramma quando il cielo procedurale salta quello
  originale.
- #3 titolo scuro: la luce moderna non scurisce più lo scenario pre-illuminato oltre la sua ombreggiatura quando la
  luce chiave è debole (alba, tramonto, luna, stanze; ombre piene invariate); la gradazione non schiaccia più i
  toni scuri; vignettatura più leggera; base dei fili d'erba più chiara; le scene con il cielo normale sono
  "all'aperto" anche nei filmati (prima il titolo riceveva occlusione e pulviscolo da stanza), ma il cielo
  procedurale resta solo dove il cielo segue l'ora del giorno (il titolo tiene l'alba dipinta).
- #14 acqua: niente acqua sulle decalcomanie scure, e le parti trasparenti restano trasparenti.
- #2 interfaccia moderna di default; #4 "Press to start" più leggibile; #6 e testi della pausa senza "Premi A/C";
  #9 mappe della pausa ricostruite (`gfx_modern_upscale_picture`, nuovo `fast/modern_upscale.h`).
- Rimandati (sono nuove schermate o funzioni, non correzioni): #7 scelta missione e nome in stile moderno, #8
  carattere moderno per le narrazioni, #11 pentagramma dell'ocarina moderno con i tasti reali, #12 icone dei tasti
  reali dentro i testi del gioco.

## Sessione 9b — pentagramma e tasti nei dialoghi
- Il codice dei messaggi (`z_message_PAL.c`) chiama `ModernDialogue_ButtonIcon` prima di ogni icona-tasto dei testi
  e `ModernDialogue_OcarinaNote` prima di ogni nota; con l'interfaccia moderna le icone N64 non vengono disegnate e
  l'overlay disegna al loro posto il tasto reale (tastiera, mouse o controller), allargando lo spazio solo quanto
  serve. Il riquadro dell'ocarina è il riquadro moderno con cinque righe sottili, senza chiave di violino.
- Nuovo simbolo "Levetta" (`Glyphs::Button::Stick`): con la tastiera i tasti di movimento reali (WASD), con il
  controller una levetta stilizzata.
- Verificato: negozio Kokiri ("difendi con [Shift]", "muoviti con [WASD]"), canzone di Saria (2 3 1 2 3 1),
  Canzone della Tempesta (E 2 Q), pratica delle canzoni nella pausa (nessuna nota doppia).

## Sessione 11 (2026-12-25/26) — prove in gioco e correzioni
Provato con `qa_remote.py` (giri veloci di decine di luoghi) e `qa_play.py` (partita con tasti e mouse), copie della
configurazione reale di gioco.

| # | Dove | Cosa succede | Tipo | Gravità | Stato |
| --- | --- | --- | --- | --- | --- |
| 19 | Zone in ombra o al buio | Fili d'erba neri | GRAFICA | media | corretto e verificato |
| 20 | Monte Morte, Tomba Reale, ranch, Foresta Kokiri | Foglie sospese nel vuoto o attaccate alla roccia: le pareti disegnate con ritaglio sembravano chiome | GRAFICA | media | corretto e verificato (16 zone, vista "foglie") |
| 21 | Stanze da letto, neve | Erba che cresceva su letti, tappeti e neve | GRAFICA | media | corretto e verificato |
| 22 | Foresta Kokiri | Fili d'erba sospesi davanti ai gradini di roccia | GRAFICA | bassa | corretto e verificato |
| 23 | Alberi, recinzioni, cancelli | Ombre rettangolari o assenti: contava tutto il poligono, non la sagoma | GRAFICA | alta | corretto e verificato (`ModernCutouts`) |
| 24 | Pareti di roccia | Trama fitta di puntini e "mosaico" con la luce radente | GRAFICA | alta | corretto e verificato (chiude anche #18) |
| 25 | Lago Hylia e altre zone in ombra | Muschio che brilla all'ombra | GRAFICA | media | corretto e verificato |
| 26 | Superfici chiare | Bianchi bruciati | GRAFICA | media | corretto e verificato |
| 27 | Valle Gerudo | Taglio d'ombra sulla cascata | GRAFICA | bassa | corretto e verificato |
| 28 | Personaggi | Passaggio tra luce e ombra a triangoli netti su viso e braccia | GRAFICA | media | corretto e verificato (`ModernActorShadow`) |
| 29 | Notte | Stelle allungate e a grappoli | GRAFICA | bassa | corretto e verificato |
| 30 | HUD | Punte sul contorno dei cuori; icona di dungeon fuori posto sulla minimappa | UI | bassa | corretto e verificato |
| 31 | HUD 21:9 | Cuori e rupie verso il centro, lontani dal bordo | UI | media | corretto e verificato (tutta larghezza di default) |
| 32 | Selezione partita | Un mouse fermo su una scheda bloccava i tasti | UI | alta | corretto e verificato |
| 33 | Selezione partita | Start e Indietro affiancati rispondevano solo a su e giù; frecce della tastiera senza effetto | UI | media | corretto; frecce NOT RUN (serve la finestra attiva) |
| 34 | Testi con i tre tasti oggetto | I tasti [1][2][3] coprivano la parola seguente | UI | media | corretto (larghezza vera; le righe troppo lunghe si stringono) |
| 35 | Pausa | Badge degli oggetti con le frecce gialle del N64 anche con tastiera e mouse; pannello vuoto quando il cursore è sulla freccia di pagina | UI | bassa | corretto (tasti veri; nome della pagina) |
| 36 | Dialoghi | Nomi blu quasi illeggibili sul fondo scuro (Navi, Saria) | UI | bassa | corretto e verificato |
| 37 | Oggetti in mano davanti al cielo | Scia scura attraverso il cielo (raggi di luce) | GRAFICA | media | corretto e verificato |
| 38 | Cortile di Zelda | Cielo dipinto della cupola con grana di pietra | GRAFICA | bassa | corretto |
| 39 | Torce, fate, magie, fumo | Aloni come dischi piatti; effetti illuminati e ombreggiati dalla scena | GRAFICA | media | corretto |
| 40 | Sogno di Link, lampi | Sagome grigie sfaccettate nel lampo (effetti disegnati sopra il colore del lampo) | GRAFICA | bassa | corretto e verificato |
| 41 | Compilazione | Crash all'avvio di alcune build: dopo un errore dell'antivirus gli oggetti compilati restavano vecchi | STRUMENTI | alta | corretto (`check-dependencies.py`, automatico in `build.ps1`) |
| 42 | Notte all'aperto | Orizzonte nero: sparivano le sagome lontane (castello, ranch); nuvole marroni sotto la luna | GRAFICA | media | corretto e verificato |
| 43 | Torce | Alone e luce verdognoli sulla pietra | GRAFICA | bassa | corretto e verificato |
| 44 | HUD | Pulsanti oggetto, numeri, "Navi" e "Stop" ancora a pixel del N64; disco A vuoto; chiamata di Navi senza tasto | UI | media | corretto e verificato (nuovi pulsanti moderni) |
| 45 | Finestre di testo | Segnalino blu quadrato e freccia di scelta a pixel, lontana dalla risposta e senza il tasto vero | UI | bassa | corretto e verificato |
| 46 | HUD | Cronometro, punteggio del tiro a cavallo e carote ancora a pixel del N64 | UI | bassa | corretto e verificato |
| 47 | Smeraldo dei Kokiri e altre gemme verdi | La gemma si deformava e si strappava: scambiata per una foglia, il vento la muoveva | GRAFICA | alta | corretto e verificato |
| 48 | Pausa | Per un istante, mentre si apre, si vedeva un'altra pagina (la mappa) | UI | bassa | corretto e verificato |
| 49 | HUD 21:9 centrato (opzione) | La minimappa, e nei dungeon le icone dei forzieri, restavano sul bordo dello schermo invece di seguire il resto | UI | bassa | corretto e verificato |
| 50 | Galoppo, polvere e fumo | Strisce orizzontali scure dentro gli sbuffi di polvere: la loro normale si ribaltava da un pixel all'altro | GRAFICA | media | corretto e verificato |
| 51 | Pausa | Mentre si apre e si chiude cambiavano le icone dei tasti accanto a "Salva" e "Chiudi" | UI | bassa | corretto e verificato |
| 52 | Pausa | All'apertura e alla chiusura ricomparivano per un istante i pulsanti a pixel del N64 | UI | media | corretto e verificato |
| 53 | Cielo e controluce | Grana finissima nei raggi di luce, visibile sul cielo tra gli oggetti scuri | GRAFICA | bassa | corretto e verificato |
| 54 | Epona (coda) e altri modelli con poche facce | Macchia scura a bordo netto: la normale si rovesciava a metà di un triangolo e l'ombra veniva tolta due volte | GRAFICA | media | corretto e verificato |
| 55 | Personaggi vicini in controluce | Velo grigio dei raggi di luce su Link, scudo e cavallo | GRAFICA | media | corretto e verificato |
| 56 | Icone in pausa, HUD, carote, mappe | Contorno nero a scalini: il bordo sfumato delle icone originali diventava opaco (regola pensata per il logo del titolo) | UI | media | corretto e verificato |

Controllati e originali (non sono difetti): "Riponi" senza nulla in mano, viola di Hyrule Field da adulto vicino al
castello, grigio delle dissolvenze, poligono arcobaleno sul fondo delle grotte, uscita chiara nelle tombe, scaffali
vuoti nei negozi, cuori nascosti a cavallo, riflessi verdastri nel pelo bianco di Epona, fiamme delle torce visibili nella scena della sconfitta, gocce di pioggia
rade, lampo giallo di Barinade, poligono nero quando la telecamera entra nella base della casa di Link.
