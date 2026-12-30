# Changelog

## Sessione 14 — 2026-12-31 (personaggi realistici, giro di controllo)
Richiesta: rifare i personaggi, che sembravano bambole, poi giocare un po' e segnare che cosa migliorare ancora.

- **Ogni parte di un personaggio è fatta di qualcosa**: pelle, capelli, stoffa, cuoio, metallo, pelliccia, gemme. Le parti
  sono riconosciute dalle immagini del gioco (`scripts/hd/hd_materials.py`, eccezioni in `scripts/hd/materials.txt`) e ognuna
  prende la luce a modo suo, punto per punto: ombra morbida e calda sulla pelle, occhi umidi, pieghe e trama sulla
  stoffa, riflessi lungo le ciocche, riflessi sul metallo.
- **Colori più naturali**: il giallo limone di visi, mani e capelli biondi torna pelle e biondo; le stoffe non sono più a
  saturazione piena, così si vedono le pieghe.
- **Forme più morbide**: i modelli sono gli originali, ma la luce non disegna più i triangoli su braccia, visi e corpi.
- **Pareti e terreni vicini alla telecamera**: dove l'immagine è stirata troppo, una grana di roccia e terra nelle misure
  del mondo, che non si allunga con l'immagine.
- **Meno scatti**: gli effetti compilati si conservano in `oot-modern-shaders.bin` e dalla volta dopo sono già pronti.
- **Corretto un blocco del gioco**: le tavolozze di pochi colori erano lette oltre la loro fine (visto una volta al Lon Lon
  Ranch; difetto già presente in Ship of Harkinian).
- La compilazione funziona anche senza rete: `stb_image.h` si scarica una volta sola e non viene più svuotato.
- Strumenti: `scripts/qa/qa_portraits.py` (ritratti di qualsiasi personaggio), `Render.Debug` 8 (di che cosa è fatto).

## Sessione 13 — 2026-12-30 (pareti, terreni e rocce)
Richiesta: ridisegnare a una risoluzione più alta le superfici rimaste sfocate, a partire dalla Foresta Kokiri.

- **Le superfici più stirate di tutti i luoghi sono ridisegnate a 8 e 16 volte** (515 immagini): muretti, pareti di roccia,
  sentieri, sabbia, cortecce, assi. Prima un punto del disegno originale poteva coprire mezzo Link. Colori e disegno
  restano quelli originali; il dettaglio fine (terra, pietra, venature) è nuovo.
- Quali immagini e quanto ingrandirle lo decide una misura fatta sui luoghi del gioco. Acqua, ghiaccio, cieli, vetrate e
  simboli restano puliti (`scripts/hd/surfaces.txt`).
- La grana artificiale che copriva le superfici sgranate è quasi tolta dove ora c'è dettaglio vero; il rilievo segue i
  punti nuovi, più fini.
- `scripts/build-hd.ps1` ridisegna solo queste immagini se le altre ci sono già.
- Strumenti di prova: variabile `QA_HD` per confrontare due pacchetti di immagini nella stessa inquadratura.

## Sessione 12 — 2026-12-28 (il gioco del Nintendo 64, ridisegnato)
Richiesta: menu e interazione com'erano nel N64; rifare tutta la grafica a pixel nello stile di Zelda 64.

- **L'interfaccia originale è quella predefinita**, con mouse e tastiera utilizzabili anche nella sua pausa. L'interfaccia
  Moderna resta una scelta in Impostazioni → OOT Modern.
- **Immagini ridisegnate**: lettere, icone, menu, personaggi, luoghi, cieli e stanze dipinte a una risoluzione quattro
  volte più alta, stessi colori e stesso disegno. Le crea `scripts/build-hd.ps1` sul computer di chi gioca, dalla sua copia
  del gioco; senza quel file restano le immagini originali. Si spengono con "HD Pictures".
- **Modelli arrotondati**: i contorni di personaggi e oggetti sono curve invece di spigoli; porte, casse e forzieri restano
  dritti. I modelli sono gli originali. Si spengono con "Rounded Models". La regola è una per tutto il personaggio o
  l'oggetto: triangoli vicini si curvano allo stesso modo e tra loro non si aprono buchi.
- I disegni di pochi punti (sfumature, teschio del boss sulla mappa) sono solo ingranditi: ridisegnarli li deformava.
- Mappe dei dungeon ricostruite mentre cambiano colore.
- Barra della magia: letta con le righe che l'immagine ha davvero (prima il doppio).
- Strumenti: `qa_remote.py` e `qa_play.py` con nuove opzioni; raccolta delle immagini mancanti durante il gioco.

## Sessione 11 — 2026-12-25/26 (prove in gioco, correzioni, schermate mancanti)
Richiesta: provare a fondo il lavoro fatto finora, girare per il gioco, giocare e correggere tutto ciò che non va.

### Interfaccia
- **Tutta la selezione partita è moderna**: copia, cancellazione, scelta dell'avventura, inserimento del nome e opzioni
  erano ancora le schermate del N64. Il gioco originale continua a decidere tutto (salvataggi, regole, suoni).
  Il nome si scrive direttamente con la tastiera (Invio conferma, Backspace cancella) o cliccando le lettere.
  Restano originali solo gli elenchi di opzioni di Randomizer, Boss Rush e Speedrun e la tastiera giapponese.
- **Lettere nitide nei dialoghi, nei cartelli e nelle narrazioni** al posto del carattere a pixel. Parole, tempi, a capo
  e scelte non cambiano; i testi giapponesi restano con le lettere originali.
- Selezione partita con mouse e tastiera: un mouse fermo su una scheda non blocca più i tasti; le frecce muovono il
  cursore anche qui e nelle scelte dei dialoghi; Start e Indietro affiancati rispondono a destra e sinistra.
- HUD a tutta larghezza sugli schermi 21:9 (prima i cuori restavano verso il centro); si cambia nelle impostazioni.
- Cuori senza punte sul contorno; niente più icona di dungeon fuori posto sulla minimappa.
- I tasti disegnati dentro le frasi ([1] [2] [3], [WASD]) hanno il loro spazio e non coprono più la parola seguente.
- Pausa: sugli oggetti assegnati compaiono i tasti veri al posto delle frecce gialle; con il cursore sul cambio di pagina
  il pannello dice quale pagina viene dopo invece di restare vuoto.
- Nomi blu nei dialoghi leggibili sul fondo scuro.
- **Pulsanti degli oggetti rifatti**: dischi scuri con bordo colorato, icone originali ricostruite a 4x, numeri leggibili
  e il tasto vero accanto a ognuno. La spada sta vicino agli oggetti; il vecchio disco A vuoto non c'è più (l'azione è
  scritta sotto). "Navi" e "Stop" sono indicazioni con il loro tasto. Con le indicazioni N64, con gli oggetti sulla croce
  direzionale o con i pulsanti spostati dall'editor cosmetico resta il disegno originale.
- **Cronometro, punteggio del tiro con l'arco a cavallo e carote** ridisegnati con lo stile del nuovo HUD: il cronometro
  parte dal centro come nell'originale e si ferma sotto cuori e magia; ultimi dieci secondi in rosso. Tutte le
  icone ricostruite (oggetti, carote, mappe) conservano il bordo sfumato originale: niente più contorno nero a scalini.
- Finestre di testo: al posto del segnalino blu a pixel c'è il tasto da premere con un triangolo (il testo continua) o un
  rombo (ultima finestra); la risposta scelta è indicata da una freccia dorata proprio accanto al testo.
- Icone della pausa ricostruite a 4x; aprendola non lampeggiano più per un istante la pagina sbagliata e i pulsanti del
  N64, e le icone dei tasti in basso non cambiano mentre si apre.
- Con l'HUD centrato in 16:9 su schermi 21:9 anche la minimappa, con le icone dei forzieri, resta dentro l'area centrale.

### Grafica
- Ombre con la vera sagoma per chiome, recinzioni e cancelli, anche quando sono fuori dall'inquadratura.
- Pareti di roccia: spariti il mosaico e la trama fitta (la luce radente ombreggiava le facce da sola); il muschio non
  brilla più all'ombra e le superfici chiare non diventano bianche.
- Personaggi: il passaggio tra luce e ombra segue le curve invece dei triangoli del modello.
- Erba: niente più fili neri, erba su letti e neve o fili sospesi davanti ai gradini di roccia.
- Foglie: solo sulle chiome (prima ne nascevano sulle pareti di roccia) e con il colore della loro pianta.
- Cascate senza tagli d'ombra; ondeggiano solo le foglie vere; stelle rotonde e ben distribuite.
- Fiamme, fate, scintille, magie e fumo tengono il loro colore: prima ricevevano sole, ombra e perfino la luce della
  propria torcia. L'alone di torce e fate sfuma dal centro, non è più un disco piatto.
- Raggi di luce: un oggetto tenuto in mano davanti alla camera non lascia più una scia scura nel cielo; niente grana
  fine sul cielo; ciò che è vicino alla telecamera (Link, Epona) non prende più un velo grigio.
- Epona e altri modelli con poche facce: niente più macchie scure a bordo netto (la coda), le ombre seguono la stessa
  luce che il gioco ha già dato al personaggio.
- Smeraldo dei Kokiri, bottiglie e altre gemme verdi non vengono più mosse dal vento delle foglie (si deformavano).
- Polvere e fumo del galoppo, degli urti e delle esplosioni: colore originale e nessuna striscia scura.
- Cortile di Zelda: il cielo dipinto sulla cupola non ha più grana di pietra. Nei lampi delle scene (il sogno) non restano
  più sagome grigie.
- Notte: un chiarore blu all'orizzonte lascia vedere le sagome lontane (castello, ranch, colosso) e le nuvole non sono più
  marroni. Torce e bracieri fanno una luce arancione, non più verdognola.

### Strumenti e compilazione
- `scripts/build.ps1`: riprova da solo gli errori casuali dell'antivirus, ricompila gli oggetti rimasti vecchi
  (`check-dependencies.py`: erano la causa di un crash all'avvio), salta la copia di circa 20.000 file già copiati e non
  parte se il gioco da sostituire è aperto. `relocate-build.py` ripara la cartella di build dopo uno spostamento.
- `scripts/qa/qa_remote.py`: giri veloci di molti luoghi nella stessa partita, confronti fra opzioni, comandi dalla
  console, ora del giorno fissa (`--time`), partenza da un salvataggio copiato (`--save`: così girano le vere scene della
  storia). `check_shaders.py` e `try_shaders.py` provano gli shader in pochi secondi.
- `scripts/qa/qa_play.py`: nuovi passi `t:TESTO` (scrive) e `size:LxA` (ridimensiona la finestra).

## Sessione 10 — 2026-10-20 (interni e filmati)
- Case dove la telecamera ruota (casa di Link, casa di Impa, Fratelli Sapientoni...): il panorama a 360° originale
  (facce 256x256 a 256 colori disegnate a riquadri) è ricostruito a 4x per intero e i riquadri sono ritagliati
  dall'immagine ricostruita, quindi senza giunture; il bordo bianco di riempimento delle facce (253x249 in
  256x256) è escluso, così non resta più una linea scura dove due facce si toccano. Con la qualità delle texture
  attiva i riquadri usano CLAMP invece di WRAP (`z_vr_box.c`).
- Filmati: profondità di campo cinematografica con messa a fuoco automatica sul centro dell'inquadratura. Nei
  primi piani lo sfondo si sfoca, nelle panoramiche il paesaggio resta nitido e si ammorbidisce solo in
  lontananza. Vignettatura un po' più profonda solo durante i filmati. È attiva con gli effetti moderni accesi
  (più forte con Vivid) e mai sopra le stanze-immagine.
- Registro QA: per ogni stanza sono annotati anche l'impostazione della telecamera e il tipo di stanza.
- Verificato: casa di Link, negozio Kokiri, Fratelli Sapientoni, casa di Impa, pozioni, Bazar, negozio di
  maschere, casa del ranch, Tempio del Tempo; filmati d'ingresso di Kakariko, Lago Hylia e Valle Gerudo.

## Sessione 9b — 2026-10-19 (pentagramma dell'ocarina e tasti reali nei dialoghi)
- Nei testi del gioco le icone dei tasti N64 diventano i tasti che usi davvero: "difendi con [Shift]",
  "muoviti con [WASD]", e così via con mouse e controller (A, B, C, L, R, Z, C su/giù/sinistra/destra, levetta).
- Ocarina: riquadro moderno con pentagramma sottile; le note sono i tuoi tasti (1, 2, 3, Q, E...) all'altezza
  della nota, con un alone blu per A e giallo per i tasti C come sul N64; note dimostrative più tenui.
- Verificato nel negozio Kokiri, con la canzone di Saria, la Canzone della Tempesta e la pratica nella pausa.

## Sessione 9 — 2026-10-19 (giocare come un giocatore, trovare e correggere i bug)
Obiettivo: giocare come un giocatore e osservare come uno sviluppatore, annotare ogni bug e ciò che non ha ancora la
grafica nuova, poi correggere. Il gioco è pilotato nella sua finestra con il nuovo `scripts/qa/qa_play.py` (sessione che
resta aperta tra i comandi, tasti e cattura dopo ogni comando, warp, fogli riassuntivi). Registro: `docs/BUG_HUNT.md`.
- **Crash corretto**: suonare l'ocarina (e altre inquadrature) all'aperto con il cielo dinamico mandava in crash il
  gioco (matrice del cielo mai allocata quando il cielo originale è sostituito).
- Titolo all'alba non più "nero e macchiato": luce moderna più rispettosa delle scene con luce debole, toni scuri
  non schiacciati, vignettatura più leggera, erba più chiara alla base; il titolo resta con il suo cielo dipinto.
- Niente più riquadro chiaro che segue Link sull'acqua.
- Interfaccia moderna attiva di default (nella configurazione di gioco era spenta perché mai impostata); si torna
  alla Classica in Impostazioni → OOT Modern → Modalità interfaccia.
- "Press to start" più leggibile; testi della selezione e della pausa senza "Premi A/C" (il tasto reale è già
  mostrato come simbolo); mappe della pausa ricostruite in alta qualità invece che ingrandite a blocchi.
- Verificato per la prima volta il salvataggio reale dalla pausa moderna.
- Annotati e rimandati (nuove schermate/funzioni): scelta missione e nome in stile moderno, carattere delle
  narrazioni, pentagramma dell'ocarina con i tasti reali, icone dei tasti dentro i testi del gioco. Nota:
  l'impostazione "Risoluzione avanzata" 21:9 forza 21:9 in una finestra quasi 16:9 (bande nere).

## Sessione 8 — 2026-10-17/19 (stanze interne, logo del titolo)
Richiesta: stanze interne (casa di Link, "bar", ogni stanza del villaggio) come un gioco nuovo; logo Zelda
della schermata iniziale nuovo e non pixelato; poi giocare e correggere ogni bug.
- Logo del titolo ricostruito a 4x al caricamento (interpolazione direzionale DCCI + bordi accentuati) dalla
  texture originale estratta localmente: niente scalini, e il corpo del logo è opaco (sul N64 era in parte
  trasparente sopra uno schermo scuro; ora il campo non traspare più tra le lettere). Anche "THE LEGEND OF",
  "OCARINA OF TIME" e il copyright vengono ricostruiti. Nessun asset nuovo o scaricato.
- Scoperto che quasi tutte le stanze del villaggio (casa di Link compresa, case Kokiri, negozi, case di
  Kakariko e del Mercato) sono immagini 320x240 con telecamera fissa: ora vengono ricostruite a 4x con pulizia
  degli artefatti JPEG (bordi netti, grana naturale), ~90 ms all'ingresso, su più thread.
- Corretto: nelle stanze pre-renderizzate Link e i personaggi non avevano ombra (il renderer nascondeva quelle
  originali e il pavimento-immagine non può ricevere quelle reali). Nelle stanze 3D al chiuso l'ombra reale era
  annullata da soffitto e pareti: ora proiettano ombra solo personaggi e oggetti, con luce più alta.
- Atmosfera (opzione "Atmosfera", attiva di default): raggi di luce dal cielo e dalle aperture luminose,
  pulviscolo che fluttua nelle stanze, adattamento della vista (stanze buie e notti un po' più leggibili);
  occlusione ambientale un po' più forte al chiuso.
- QA: nuove tappe del giro per 18 stanze interne in `qa_tour.py`; modalità debug 4/5/6 del renderer (ombra,
  log dei triangoli esclusi dal percorso moderno, tinta del percorso moderno); log della luce di ogni stanza e
  dei tempi di ricostruzione delle immagini.
- Non fatto: caccia ai bug giocando, salvataggio reale dalla pausa, raggi più forti dalle
  finestre nelle stanze-immagine.

## Sessione 7 — 2026-10-15/16 (verifiche, mouse e tastiera, controller moderni, giro completo)
Richiesta: verificare ciò che mancava; vero supporto mouse e tastiera "come un gioco nuovo" con scelta tra i
comandi vecchi e nuovi; lo stesso per i controller moderni (PS5, Xbox...); giro completo del gioco con filmati,
correggendo ciò che sembra vecchio e ogni bug.
- Nuova sezione "Comandi" nella pagina OOT Modern: schema Classico (i tuoi comandi), Mouse e tastiera,
  Controller (Xbox, PlayStation, Switch). Applicare uno schema salva le tue mappature e le opzioni che cambia;
  Classico le rimette identiche (test automatico `scripts/qa/qa_input_schemes.py`: tutto PASS).
- Mouse e tastiera: WASD (Ctrl per camminare), telecamera col mouse (free look di SoH), spada clic sinistro,
  aggancio clic destro, E/Spazio azione, Maiusc scudo, 1 2 3 oggetti, Q o clic centrale prima persona, M mappa,
  Tab/Invio pausa; con arco/fionda/rampino il clic sinistro tira e il destro ripone; ocarina con Spazio, 1 2 3, Q
  o le frecce. Nei menu il mouse è un puntatore: pausa (oggetti, equipaggiamento, missione, schede, Sì/No),
  selezione partita, titolo, scelte dei dialoghi; rotellina = pagina, clic destro = indietro/chiudi. Mouse
  catturato in gioco e libero nei menu, rilasciato quando la finestra perde il focus.
- Controller: A azione, B/X spada, Y/LB/RB oggetti, LT aggancio, RT scudo, levetta destra telecamera (premuta =
  prima persona), mira con levetta destra e giroscopio (PlayStation/Switch), ocarina con levetta destra/croce,
  vibrazione e barra luminosa (colore della tunica).
- Simboli dei pulsanti reali ovunque nell'interfaccia Moderna (HUD, pausa, selezione partita, titolo, note delle
  melodie): tasti con i nomi della tua tastiera, mouse, Xbox, PlayStation, Switch o N64, letti dalle mappature;
  "Automatici" segue l'ultimo dispositivo usato. Accanto ai pulsanti B/C della HUD compaiono i tasti.
- Grafica: eliminata la "grana" scintillante su sentieri, pareti e acqua lontana (micro-dettaglio limitato in
  banda, rilievo che sfuma quando la texture è rimpicciolita); superfici chiare (sabbia, marmo) non più bruciate.
- Script QA: tasti e mouse inviati solo alla finestra del gioco anche senza focus (`press-key.ps1`,
  `post-mouse.ps1`, passi mouse in `qa_run.py`), nuove tappe del giro (`qa_tour.py`).

## Sessione 6 — 2026-10-15 (giro di controllo: filmati, erba, alberi, interni)
Richiesta: qualità anche nei filmati, erba "un po' buggata", alberi e interni dall'aspetto vecchio; fare un
giro e correggere. Nuovo script `scripts/qa/qa_tour.py` (entra in qualsiasi luogo dalla lista della schermata
di warp di debug e fa camminare Link) e `scripts/qa/qa_sheet.py` (fogli riassuntivi).
- Filmati: il renderer moderno è attivo anche nei filmati (verificato: titolo, Mido al ponte); corretto
  l'erba enorme davanti alle camere basse dei filmati.
- Erba: segue il terreno disegnato (niente erba sui sentieri anche se la collisione dice "erba"), bordi
  sfumati invece di pareti nette, chiazze più alte e più basse, fili più sottili e variati, punte più chiare,
  controluce; colore corretto quando la radice è nascosta.
- Alberi e cespugli: riconoscimento automatico del fogliame (texture con trasparenze verdi, grigie o
  verde-oliva, confermato dal colore disegnato), ondeggiamento al vento, luce attraverso le foglie, ombre delle
  chiome, foglie 3D sulle chiome verdi. Nuova opzione "Fogliame".
- Interni: luci puntiformi (torce, fuochi), ombre morbide dalla luce principale della stanza, riflessi in
  tempo reale sui pavimenti lucidi (Tempio del Tempo, Caverna di ghiaccio, castello, fontane...) e sul terreno
  bagnato quando piove. Nuova opzione "Riflessi".
- Texture: ricostruzione Catmull-Rom quando sono ingrandite e micro-dettaglio procedurale (rilievo e
  sfumature) sulle superfici ruvide: le pareti rocciose vicine non sono più una macchia sfocata.
- Personaggi: niente rilievo e meno riflessi sul volto (Link non è più giallo e lucido); i personaggi sono
  distinti dalla scenografia dalla scala del modello (molte stanze usano normali di vertice).
- Grading più morbido (meno saturazione e calore).
- Commit: libultraship `4bdc308`, `fe7c408`; Shipwright `3f951fb0`, `610ded53`. Prove in `logs/qa-2026-10-15/`.

## Sessione 5 — 2026-10-13 (Fase 3: grafica del mondo come un gioco del 2026)
Nuova richiesta: non solo interfaccia, tutto il mondo (alberi, erba, ecc.) deve sembrare nuovo, con lo stesso
gioco. Lavoro nel renderer di libultraship (sottomodulo, branch locale `oot-modern`) e nel gioco.
- libultraship `b0a851c` Renderer moderno Direct3D 11: "world pass" aperto/chiuso dal gioco (opcode
  `G_MODERN`), posizione e normale nel mondo per vertice, luce per pixel (sole, cielo, rilievo dalle texture,
  speculare, rim), ombre del sole a 2 cascate dai triangoli opachi, occlusione ambientale, bagliore,
  nitidezza, color grading, vignettatura; mipmap e filtro anisotropico 16x opzionali.
- Shipwright `4d1bc834` Integrazione nel gioco (luci, nebbia e camera dell'ambiente originale), opzioni
  nella pagina OOT Modern, profili grafici, hook `VB_DRAW_ACTOR_SHADOW` (ombre rotonde nascoste quando ci
  sono ombre reali).
- libultraship `89f21d2` Erba procedurale (mappa dall'alto del terreno, fili istanziati con colore e
  altezza del terreno visibile, vento, si piega attorno a Link), cielo procedurale (sole, nuvole, tramonti,
  luna, stelle, meteo), acqua sui water box (onde, Fresnel, riflessi del sole), orologio di animazione
  fluido. Correzione: chiave a 32 bit della cache shader DX11 (varianti che si scambiavano).
- Shipwright `3de8d3c7` Terreno ed erba dalla collisione della scena (suono del pavimento 6/8), water box
  più vicini, vento, hook `VB_DRAW_SKYBOX`/`VB_DRAW_SUN_AND_MOON`, opzioni Erba e Cielo dinamico, sole mai
  oltre ~55° per ombre leggibili, richiesta della GPU dedicata sui portatili (Optimus/AMD).
- Verifiche reali in gioco: screenshot in `logs/qa-2026-10-13/` (prima/dopo Hyrule Field e Foresta Kokiri,
  Zora's River, Lake Hylia con pioggia, pausa/Albero Deku/Classica). GPU: dalla Intel UHD al 94% alla
  RTX 4070 al 27% con tutto attivo a 1080p.

## Sessione 4 — 2026-10-12 (Fase 2: pausa completa, dialoghi, game over, effetti)
- `3e96e38e` Pausa v2: corretto il ritaglio delle pagine originali (`KaleidoScope_SetView` azzerava lo
  scissor, ora viene impostato dopo; il pannello informazioni si salta); nuovo hook
  `VB_RENDER_ITEM_BUTTONS` per nascondere i pulsanti B/A/C sotto la pausa moderna; pagina Missione
  (stessa geometria del cursore originale, colori delle melodie, note e stati della demo), apertura e
  chiusura in dissolvenza, scorrimento al cambio pagina, richiesta di salvataggio moderna, stato
  cuori/rupie.
- `84878619` Pagina Mappa moderna: mappa del mondo (immagine originale convertita, nuvole sulle aree
  inesplorate, area attuale, punti, indicatore dello scambio) e mappa del dungeon (piani, testa di Link,
  piano del boss, mappa del piano con la palette delle stanze visitate, forzieri e boss con la bussola,
  chiave del boss/bussola/mappa, chiavi). Ora tutte e quattro le pagine sono moderne.
- `3b3877c4` Riquadri dei dialoghi moderni (hook `VB_RENDER_MESSAGE_BOX`, texture generata disegnata a
  9 fette nella display list del gioco, testo originale sopra; ocarina originale) e cornice moderna
  dei nomi dei luoghi.
- `def1c8e3` Game over moderno: titolo, scena scurita con tinta rossa, "Vuoi salvare la partita?",
  "Partita salvata.", "Vuoi continuare a giocare?" (scelte e rinascita originali).
- `eba909fe` Effetti visivi del mondo 3D (bagliore morbido, tono più caldo, vignettatura) con livelli
  Disattivati/Leggeri/Intensi, collegati al profilo grafico; solo comandi framebuffer già presenti in
  libultraship, HUD e testi esclusi.
- Script QA: punto di partenza configurabile (`QA_WARP_ENTRANCE/POS/ROT/ROOM`), tasti tenuti premuti
  (`scan:attesa:ms`).
- Verifiche reali in gioco (screenshot in `logs/qa-2026-10-12/`): tutte le pagine della pausa a 16:9,
  4:3 e 21:9, demo delle melodie, mappa del dungeon nell'Albero Deku, richiesta di salvataggio,
  dialogo di Navi con scelte, nome del luogo (Hyrule Field), game over completo fino alla rinascita,
  effetti ai tre livelli con misura CPU/memoria, regressione Classica.

## Sessione 3 — 2026-10-11 (Fase 2: esperienza da "gioco nuovo")
Nuova direzione concordata: ogni schermata dall'avvio al gameplay nuova, rendering moderno, gameplay
originale (docs/VISION.md, Fase 2 in docs/ROADMAP.md). Il remake Unreal in `reference/` è usato
solo come riferimento di design: nessun asset estratto o riusato.
- `fad13870` Hook `VB_RENDER_TITLE_PRESS_START` (titolo) e `VB_DRAW_FILE_SELECT_MENU` (selezione
  partita); default invariato.
- `6a6e6512` Profilo grafico Originale/Moderno/Massimo (solo opzioni visive esistenti, backup e
  ripristino dei tuoi valori); avvio moderno (loghi saltati con sequenza Default/Authentic, splash
  OOT Modern, invito "Premi A o Start"); selezione partita moderna (schede con nome, cuori,
  pietre/medaglioni con icone originali, rupie, Skulltula, sconfitte, tipo di missione; dettaglio,
  conferma, suggerimenti A/B); font Montserrat 64 px per testi grandi nitidi; helper overlay comuni.
- `17870c2b` Hook `VB_DRAW_KALEIDO_PAGES`: le pagine della pausa continuano a eseguire la loro logica
  ma il loro disegno viene ritagliato (scissor a dimensione zero, poi ripristinato).
- `de2251aa` Pausa moderna, pagine Oggetti ed Equipaggiamento (schede, Z/R, griglia con icone
  originali, munizioni, badge C, età, potenziamenti, equipaggiato, dettaglio con nome originale).
- Script: `scripts/qa/qa_run.py` accetta sequenze di tasti; sicurezza invariata (tasti solo con il
  gioco in primo piano).
- Verifiche reali: splash, titolo, selezione partita (slot vuoti), pagina impostazioni, regressione
  HUD. Non eseguite: pausa moderna e schede piene (il gioco non era in primo piano), profilo grafico
  applicato dalla UI.

## Sessione 2 — 2026-10-10 (M0, M1, M2 prima versione)
Branch locale `oot-modern` in `Shipwright/` (commit non pubblicati).

### Build e ambiente (M0)
- Build Release x64 di Shipwright 9.3.0 non modificato riuscita (VS 2022 v143, CMake 4.4.4, vcpkg).
- `4a3f38ab` Fix del tool `soh-torch` (target ExtractAssets non compilava in 9.3.0: passava il
  percorso della ROM a `SohTorch::Extract`, che ora vuole i byte big-endian). Estrazione dalla ROM
  locale riuscita: `oot.o2r` e `soh.o2r` in `Shipwright/build/x64/soh/`.
- `scripts/run.ps1`: trova l'eseguibile reale (`Shipwright/x64/<Config>/soh.exe`), usa `runtime/`
  come cartella dati (config, Save, logs), copia gli archivi e fa il backup di `Save/` in
  `backups/` prima di ogni avvio. `scripts/build.ps1`: stampa il percorso dell'eseguibile.
- `scripts/qa/`: avvio automatico in gameplay tramite Boot Sequence "Warp Point" con dati isolati,
  cattura della sola finestra di gioco, un tasto opzionale inviato solo se il gioco è in primo piano.

### OOT Modern (M1/M2)
- `cb2c93c1` Nuovi hook vanilla-behavior in `Interface_Draw`: `VB_RENDER_LIFE_METER`,
  `VB_RENDER_MAGIC_METER`, `VB_RENDER_DO_ACTION_LABEL` (default invariato).
- `bccf7e23` Pagina Settings → OOT Modern: modalità Classica/Moderna (Classica predefinita),
  scala interfaccia 75–200%, animazioni ridotte, lingua dell'interfaccia (Automatica/English/
  Italiano), opzioni per elemento HUD, valori numerici, opacità pannelli, larghezza piena
  ultrawide, ripristino con conferma. CVar `gSettings.Modern.*`, persistenti.
- HUD Moderno (overlay ImGui senza input sopra l'immagine di gioco): cuori vettoriali con quarti a
  area corretta, doppia difesa, lampo danno e salute critica (anche senza colore), barra magia
  (anteprima consumo, magia infinita), rupie (colore portafoglio, MAX) e chiavi dei dungeon,
  indicazione leggibile dell'azione del pulsante A sotto i pulsanti C. Visibilità e trasparenza
  ereditate dall'HUD originale; minimappa, pulsanti oggetto e pausa restano Classici.
- Layout: rettangolo dell'immagine calcolato come `Fast3dGui::DrawGame`, area 16:9 su ultrawide,
  margini di sicurezza, riduzione automatica davanti ai pulsanti classici; HUD sempre sotto le
  finestre del port.

### Verifiche
- Reali in gioco (screenshot in `logs/qa-2026-10-10/`): 16:9, 21:9, 4:3, 1080p, scala 75/200%,
  Classic invariato, pagina impostazioni in italiano, prestazioni comparabili alla baseline.
- Titolo con Modern attivo senza HUD; build Debug riuscita (dopo errori I/O transitori).
- Non eseguite: interazione manuale con i controlli, pausa/cutscene/negozio/ocarina/danno/morte,
  magia assente, 4K, controller fisico.

## Starter — 2026-10-10
Pinned upstream source and dependencies, local verified ROM, project specification and Windows helper scripts. No game code changes yet.
