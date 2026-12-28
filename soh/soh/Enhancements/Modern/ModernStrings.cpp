#include "ModernStrings.h"

#include <array>
#include <cstdlib>
#include <cstring>

#include "ModernSettings.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

// UTF-8 sequences spelled out: this target is not compiled with /utf-8 on MSVC.
#define A_GRAVE "\xC3\xA0"
#define E_GRAVE "\xC3\xA8"
#define E_ACUTE "\xC3\xA9"
#define I_GRAVE "\xC3\xAC"
#define O_GRAVE "\xC3\xB2"
#define U_GRAVE "\xC3\xB9"

namespace Modern {

namespace {

struct Entry {
    const char* en;
    const char* it; // nullptr falls back to English
};

constexpr size_t kStrCount = static_cast<size_t>(Str::COUNT);

// Order must match the Str enum.
constexpr std::array<Entry, kStrCount> kStrings = { {
    // Settings page
    { "OOT Modern", "OOT Modern" },
    { "Interface", "Interfaccia" },
    { "Interface Mode", "Modalit" A_GRAVE " interfaccia" },
    { "Nintendo 64 is the interface of the original game, drawn sharp when the HD pictures are available.\n"
      "Modern replaces HUD, menus and dialogue boxes with a new design.\n"
      "You can switch at any time.",
      "Nintendo 64 " E_GRAVE " l'interfaccia del gioco originale, disegnata nitida quando ci sono le immagini HD.\n"
      "Moderna sostituisce HUD, menu e riquadri dei dialoghi con un nuovo disegno.\n"
      "Puoi cambiare in qualsiasi momento." },
    { "Nintendo 64", "Nintendo 64" },
    { "Modern", "Moderna" },
    { "Interface Scale", "Scala interfaccia" },
    { "Size of the Modern HUD, relative to the game view (75% - 200%).",
      "Dimensione dell'HUD Moderno rispetto alla vista di gioco (75% - 200%)." },
    { "Reduced Motion", "Animazioni ridotte" },
    { "Disables pulsing, flashing and animated transitions of the Modern interface.\n"
      "Low health stays visible through a static outline.",
      "Disattiva pulsazioni, lampeggi e transizioni animate dell'interfaccia Moderna.\n"
      "La salute bassa resta visibile tramite un contorno statico." },
    { "Interface Language", "Lingua interfaccia" },
    { "Language of the new OOT Modern texts. Original game text is not changed.",
      "Lingua dei nuovi testi OOT Modern. I testi originali del gioco non cambiano." },
    { "Automatic (system)", "Automatica (sistema)" },
    { "English", "English" },
    { "Italiano", "Italiano" },
    { "Modern HUD", "HUD Moderno" },
    { "Hearts", "Cuori" },
    { "Modern life meter. When off, the original hearts are drawn.",
      "Indicatore di salute moderno. Se disattivato, vengono disegnati i cuori originali." },
    { "Magic Meter", "Barra della magia" },
    { "Modern magic meter, shown only once magic has been obtained. When off, the original meter is drawn.",
      "Barra della magia moderna, visibile solo dopo aver ottenuto la magia. Se disattivata, viene disegnata "
      "quella originale." },
    { "Rupees and Keys", "Rupie e chiavi" },
    { "Modern rupee and small key counters. When off, the original counters are drawn.",
      "Contatori moderni di rupie e chiavi piccole. Se disattivati, vengono disegnati quelli originali." },
    { "Item Buttons and Prompts", "Pulsanti oggetto e indicazioni" },
    { "Modern sword and item buttons with the key to press, and the current action as readable text\n"
      "below them. When off, the original buttons are drawn. They are also kept with N64 prompts, with\n"
      "items on the D-pad and when the cosmetics editor moves them.",
      "Pulsanti moderni per spada e oggetti con il tasto da premere, e l'azione attuale come testo\n"
      "leggibile sotto di essi. Se disattivati, vengono disegnati quelli originali. Restano originali anche\n"
      "con le indicazioni N64, con gli oggetti sulla croce e se spostati dall'editor cosmetico." },
    { "Show Numeric Values", "Mostra valori numerici" },
    { "Adds numbers next to hearts and the magic meter.",
      "Aggiunge i numeri accanto a cuori e barra della magia." },
    { "Panel Opacity", "Opacit" A_GRAVE " pannelli" },
    { "Opacity of the dark panels behind Modern HUD elements.",
      "Opacit" A_GRAVE " dei pannelli scuri dietro gli elementi dell'HUD Moderno." },
    { "Full Width on Ultrawide", "Larghezza piena su ultrawide" },
    { "When off, the Modern HUD stays inside a centered 16:9 area on ultrawide screens.",
      "Se disattivato, su schermi ultrawide l'HUD Moderno resta in un'area 16:9 centrata." },
    { "Status", "Stato" },
    { "Nintendo 64 interface active.", "Interfaccia Nintendo 64 attiva." },
    { "Modern HUD active.", "HUD Moderno attivo." },
    { "No game loaded: the HUD appears once a save file is in play.",
      "Nessuna partita caricata: l'HUD compare quando un salvataggio " E_GRAVE " in gioco." },
    { "Still original in this version: item buttons, minimap and the option lists of the Randomizer, Boss Rush "
      "and Speedrun quests.",
      "Ancora originali in questa versione: pulsanti oggetto, minimappa ed elenchi di opzioni delle avventure "
      "Randomizer, Boss Rush e Speedrun." },
    { "Restore OOT Modern Defaults", "Ripristina impostazioni OOT Modern" },
    { "Resets every OOT Modern option and brings back your own controls and graphics options.",
      "Reimposta tutte le opzioni OOT Modern e ripristina i tuoi comandi e le tue opzioni grafiche." },
    { "Restore OOT Modern Defaults", "Ripristino OOT Modern" },
    { "All OOT Modern options will return to their defaults; the controls and graphics options you had before\n"
      "choosing a scheme or a profile come back. Save files are not affected. Continue?",
      "Tutte le opzioni OOT Modern torneranno ai valori predefiniti; tornano anche i comandi e le opzioni\n"
      "grafiche che avevi prima di scegliere uno schema o un profilo. I salvataggi non vengono toccati. "
      "Continuare?" },
    { "Restore", "Ripristina" },
    { "Cancel", "Annulla" },
    { "Available with the Modern interface mode.", "Disponibile con la modalit" A_GRAVE " interfaccia Moderna." },
    { "Graphics", "Grafica" },
    { "Graphics Profile", "Profilo grafico" },
    { "Applies a set of visual options: frame interpolation, anti-aliasing, level of detail, culling, 3D drops,\n"
      "animated pause Link and the modern renderer (lighting, sun shadows, ambient occlusion, surface relief,\n"
      "grass, dynamic sky, sharp textures, visual effects). Gameplay is not affected.\n"
      "Original restores the values you had before the first profile. Single options stay editable here and in\n"
      "Settings > Graphics and Enhancements > Graphics.",
      "Applica un gruppo di opzioni visive: interpolazione dei fotogrammi, antialiasing, livello di dettaglio,\n"
      "culling, oggetti 3D, Link animato nella pausa e il renderer moderno (illuminazione, ombre del sole,\n"
      "occlusione ambientale, rilievo, erba, cielo dinamico, texture nitide, effetti visivi). Il gameplay non\n"
      "cambia.\n"
      "Originale ripristina i valori che avevi prima del primo profilo. Le singole opzioni restano modificabili\n"
      "qui e in Settings > Graphics ed Enhancements > Graphics." },
    { "Original", "Originale" },
    { "Modern (60 FPS, 4x MSAA)", "Moderno (60 FPS, MSAA 4x)" },
    { "Maximum (refresh rate, 1.5x resolution)", "Massimo (frequenza schermo, risoluzione 1.5x)" },
    { "Visual Effects", "Effetti visivi" },
    { "Glow on bright areas, colour grading, sharpening and a light vignette on the 3D world (HUD and text\n"
      "stay sharp). Set by the graphics profile; Off draws the world exactly as the original.",
      "Bagliore sulle zone luminose, color grading, nitidezza e una leggera vignettatura sul mondo 3D (HUD e\n"
      "testi restano nitidi). Impostati dal profilo grafico; Disattivati disegna il mondo come l'originale." },
    { "Off", "Disattivati" },
    { "Subtle", "Leggeri" },
    { "Vivid", "Intensi" },
    { "Modern Lighting", "Illuminazione moderna" },
    { "Per-pixel sunlight and sky light on the whole 3D world, using the scene's own light colours and the\n"
      "time of day. Visual effects add ambient occlusion, bloom, sharpening and colour grading.\n"
      "Menus, HUD and text are not affected. Requires the Direct3D 11 renderer.",
      "Luce del sole e del cielo calcolata per pixel su tutto il mondo 3D, con i colori di luce della scena e\n"
      "l'ora del giorno. Gli effetti visivi aggiungono occlusione ambientale, bagliore, nitidezza e color\n"
      "grading. Menu, HUD e testi non cambiano. Richiede il renderer Direct3D 11." },
    { "Sun Shadows", "Ombre del sole" },
    { "Real shadows cast by the sun or the moon outdoors, from characters, trees and buildings. They replace\n"
      "the round shadows under characters while the sun is up.",
      "Ombre reali proiettate dal sole o dalla luna all'aperto da personaggi, alberi ed edifici. Sostituiscono\n"
      "le ombre rotonde sotto i personaggi quando il sole " E_GRAVE " alto." },
    { "Medium", "Medie" },
    { "High", "Alte" },
    { "Ambient Occlusion", "Occlusione ambientale" },
    { "Soft contact shadows in corners, under objects and between surfaces.",
      "Ombre morbide di contatto negli angoli, sotto gli oggetti e tra le superfici." },
    { "Surface Relief", "Rilievo delle superfici" },
    { "Lights the original textures as if they had depth (stone, bark, grass), without new assets.",
      "Illumina le texture originali come se avessero profondit" A_GRAVE " (pietra, corteccia, erba), senza nuovi\n"
      "asset." },
    { "Sharp Textures", "Texture nitide" },
    { "Mipmaps and 16x anisotropic filtering: distant and slanted surfaces stay clean instead of shimmering.",
      "Mipmap e filtro anisotropico 16x: le superfici lontane e inclinate restano pulite invece di sfarfallare." },
    { "HD Pictures", "Immagini HD" },
    { "The game's own pictures (characters, places, menus, letters) redrawn in high resolution.\n"
      "They are made on your computer from your copy of the game with scripts/build-hd.ps1.",
      "Le immagini del gioco (personaggi, luoghi, menu, lettere) ridisegnate in alta risoluzione.\n"
      "Si creano sul tuo computer dalla tua copia del gioco con scripts/build-hd.ps1." },
    { "Needs Sharp Textures and the file made by scripts/build-hd.ps1.",
      "Richiede Texture nitide e il file creato da scripts/build-hd.ps1." },
    { "Rounded Models", "Modelli arrotondati" },
    { "Characters and objects follow the curves of their shapes instead of showing straight edges.\n"
      "The original models and animations are kept.",
      "Personaggi e oggetti seguono le curve delle loro forme invece di mostrare bordi spigolosi.\n"
      "Modelli e animazioni restano quelli originali." },
    { "Not available with the current renderer (use Direct3D 11 in Settings > Graphics).",
      "Non disponibile con il renderer attuale (usa Direct3D 11 in Settings > Graphics)." },
    { "Available with Modern Lighting.", "Disponibile con l'illuminazione moderna." },
    { "Grass", "Erba" },
    { "Blades of grass that sway in the wind and bend around Link, on every grass surface of the original\n"
      "scenes. They take the colour, light and shadows of the ground under them. Purely visual.",
      "Fili d'erba che ondeggiano al vento e si piegano al passaggio di Link, su tutte le superfici erbose delle\n"
      "scene originali. Prendono colore, luce e ombre del terreno sottostante. Solo grafica." },
    { "Normal", "Normale" },
    { "Dense", "Fitta" },
    { "Dynamic Sky", "Cielo dinamico" },
    { "A new sky outdoors with drifting clouds, sun glow, sunsets, moon and stars, following the game's time\n"
      "of day and weather. The horizon uses the scene's fog colour.",
      "Un nuovo cielo all'aperto con nuvole in movimento, bagliore del sole, tramonti, luna e stelle, che segue\n"
      "l'ora del giorno e il meteo del gioco. L'orizzonte usa il colore della nebbia della scena." },
    { "Foliage", "Fogliame" },
    { "Tree crowns and bushes get 3D leaves, sway in the wind, let the sun shine through and cast shadows.",
      "Chiome e cespugli ricevono foglie 3D, ondeggiano al vento, lasciano passare il sole e fanno ombra." },
    { "Reflections", "Riflessi" },
    { "Real-time reflections on polished floors (marble, ice, crystal) and on wet ground when it rains.",
      "Riflessi in tempo reale sui pavimenti lucidi (marmo, ghiaccio, cristallo) e sul terreno bagnato quando piove." },
    { "Screens", "Schermate" },
    { "Modern Start and Title Screen", "Avvio e titolo moderni" },
    { "Skips the boot logos, shows the OOT Modern splash and a new start prompt on the title screen.\n"
      "The title scene, logo and copyright stay original.",
      "Salta i loghi iniziali, mostra la schermata OOT Modern e un nuovo invito sulla schermata del titolo.\n"
      "Scena, logo e copyright del titolo restano originali." },
    { "Modern File Select", "Selezione partita moderna" },
    { "New screens for the whole file select: save cards with name, hearts, medallions and stats, copy and\n"
      "erase, quest choice, name entry (you can type it on the keyboard) and options.\n"
      "Saves and rules stay original.",
      "Nuove schermate per tutta la selezione partita: schede con nome, cuori, medaglioni e statistiche, copia e\n"
      "cancellazione, scelta dell'avventura, nome (si scrive anche con la tastiera) e opzioni.\n"
      "Salvataggi e regole restano originali." },
    { "Modern Pause Menu", "Menu di pausa moderno" },
    { "New Items, Map, Quest Status and Equipment pages, transitions and save prompt, with the original\n"
      "icons and maps. Cursor, equipping, C-button assignment and saving use the original logic and controls.",
      "Nuove pagine Oggetti, Mappa, Missione ed Equipaggiamento, transizioni e richiesta di salvataggio, con\n"
      "icone e mappe originali. Cursore, equipaggiamento, pulsanti C e salvataggio usano logica e comandi\n"
      "originali." },
    { "Modern Dialogue Boxes", "Riquadri dei dialoghi moderni" },
    { "Rounded, more readable boxes and sharp letters for dialogue, signs and messages, and a new ocarina staff.\n"
      "They show the keys or buttons you really press. The words, their timing and the choices stay original.",
      "Riquadri arrotondati e lettere nitide per dialoghi, cartelli e messaggi, e un nuovo pentagramma per\n"
      "l'ocarina. Mostrano i tasti che premi davvero. Parole, tempi e scelte restano originali." },
    { "Modern Place Names", "Nomi dei luoghi moderni" },
    { "Adds a modern frame to the original place name shown when entering an area.",
      "Aggiunge una cornice moderna al nome originale del luogo mostrato quando entri in un'area." },
    // HUD
    { "MAX", "MAX" },
    // Title screen
    { "Press A or Start", "Premi A o Start" },
    { "The Legend of Zelda: Ocarina of Time", "The Legend of Zelda: Ocarina of Time" },
    { "OOT Modern - based on Ship of Harkinian", "OOT Modern - basato su Ship of Harkinian" },
    // File select
    { "Select a File", "Seleziona una partita" },
    { "Open this file?", "Aprire questa partita?" },
    { "File %d", "Slot %d" },
    { "Empty", "Vuoto" },
    { "Begin a new adventure.", "Inizia una nuova avventura." },
    { "New Game", "Nuova partita" },
    { "Copy", "Copia" },
    { "Erase", "Cancella" },
    { "Options", "Opzioni" },
    { "Start", "Inizia" },
    { "Back", "Indietro" },
    { "Confirm", "Conferma" },
    { "Deaths", "Sconfitte" },
    { "Rupees", "Rupie" },
    { "Skulltulas", "Skulltula" },
    { "Magic", "Magia" },
    { "Master Quest", "Master Quest" },
    { "Randomizer", "Randomizer" },
    { "Boss Rush", "Boss Rush" },
    { "No file to copy.", "Nessuna partita da copiare." },
    { "No file to erase.", "Nessuna partita da cancellare." },
    { "There is no empty file.", "Non ci sono slot vuoti." },
    { "This is an empty file.", "Questo slot " E_GRAVE " vuoto." },
    { "This file is in use.", "Questa partita " E_GRAVE " in uso." },
    { "Choose", "Scegli" },
    { "Copy which file?", "Quale partita vuoi copiare?" },
    { "Copy it to which slot?", "In quale slot vuoi copiarla?" },
    { "Make this copy?", "Fare questa copia?" },
    { "File copied", "Partita copiata" },
    { "From File %d to File %d", "Dallo slot %d allo slot %d" },
    { "Erase which file?", "Quale partita vuoi cancellare?" },
    { "Erase this file?", "Cancellare questa partita?" },
    { "File erased", "Partita cancellata" },
    { "An erased file cannot be brought back.", "Una partita cancellata non si pu" O_GRAVE " recuperare." },
    // New file: quest and name
    { "Choose your quest", "Scegli l'avventura" },
    { "Original Quest", "Avventura originale" },
    { "Ocarina of Time as it has always been.", "Ocarina of Time com'" E_GRAVE " sempre stato." },
    { "The same story with different, harder dungeons.",
      "La stessa storia, con dungeon diversi e pi" U_GRAVE " difficili." },
    { "Items change place in every new world.", "Gli oggetti cambiano posto a ogni nuovo mondo." },
    { "The bosses, one after another.", "I boss, uno dopo l'altro." },
    { "Speedrun", "Speedrun" },
    { "The settings chosen now stay locked, with the timer on screen.",
      "Le impostazioni scelte ora restano bloccate, con il cronometro sullo schermo." },
    { "Speedrun Master Quest", "Speedrun Master Quest" },
    { "A timed run through the Master Quest dungeons.", "Una corsa a tempo nei dungeon di Master Quest." },
    { "What is your name?", "Come ti chiami?" },
    { "Delete", "Elimina" },
    { "Done", "Fine" },
    { "You can type the name on the keyboard.", "Puoi scrivere il nome con la tastiera." },
    // Options of the file select
    { "Sound", "Audio" },
    { "Stereo", "Stereo" },
    { "For two speakers.", "Per due casse." },
    { "Mono", "Mono" },
    { "The same sound from every speaker.", "Lo stesso suono da ogni cassa." },
    { "Headset", "Cuffie" },
    { "For headphones.", "Per chi ascolta in cuffia." },
    { "Surround", "Surround" },
    { "For surround sound systems.", "Per impianti surround." },
    { "Targeting", "Mira" },
    { "Switch", "Alterna" },
    { "Press once to lock onto a target, again to let it go.",
      "Premi una volta per agganciare un bersaglio, di nuovo per lasciarlo." },
    { "Hold", "Mantieni" },
    { "The target stays locked while you hold the button.",
      "Il bersaglio resta agganciato finch" E_ACUTE " tieni premuto il tasto." },
    { "Language", "Lingua" },
    { "Language of the original texts.", "Lingua dei testi originali." },
    { "Choices are saved when you go back.", "Le scelte vengono salvate quando torni indietro." },
    // Pause menu
    { "Items", "Oggetti" },
    { "Map", "Mappa" },
    { "Quest Status", "Missione" },
    { "Equipment", "Equipaggiamento" },
    { "Assign", "Assegna" },
    { "Equip", "Equipaggia" },
    { "Save", "Salva" },
    { "Close", "Chiudi" },
    { "Can be assigned to an item button", "Si assegna a un pulsante oggetto" },
    { "Not equipped", "Non equipaggiato" },
    { "Equipped", "Equipaggiato" },
    { "Not usable at this age", "Non utilizzabile a questa et" A_GRAVE },
    { "Swords", "Spade" },
    { "Shields", "Scudi" },
    { "Tunics", "Tuniche" },
    { "Boots", "Stivali" },
    { "Listen", "Ascolta" },
    { "Select it to hear it", "Selezionala per ascoltarla" },
    { "Listen...", "Ascolta..." },
    { "Now play it", "Ora suonala tu" },
    { "Well played!", "Melodia corretta!" },
    { "Wrong note, try again", "Nota sbagliata, riprova" },
    { "Pieces of Heart", "Frammenti di cuore" },
    { "Collected", "Raccolti" },
    { "Would you like to save?", "Vuoi salvare la partita?" },
    { "Yes", "S" I_GRAVE },
    { "No", "No" },
    { "Game saved.", "Partita salvata." },
    { "Confirm", "Conferma" },
    { "CURRENT POSITION", "POSIZIONE ATTUALE" },
    { "All Gold Skulltulas found", "Tutte le Skulltula d'oro trovate" },
    { "Small Keys", "Chiavi" },
    { "GAME OVER", "GAME OVER" },
    { "Continue playing?", "Vuoi continuare a giocare?" },
    // Controls
    { "Controls", "Comandi" },
    { "Control Scheme", "Schema di controllo" },
    { "Classic uses your own mappings and options, unchanged.\nMouse & keyboard and Controller replace the keyboard/mouse or the controller mappings of the first port\nand set the camera options they need. Your mappings and options are saved first and come back exactly\nwhen you choose Classic again. The game itself does not change.", "Classico usa i tuoi comandi e le tue opzioni, senza modifiche.\nMouse e tastiera e Controller sostituiscono i comandi di tastiera/mouse o del controller della prima porta\ne impostano le opzioni della telecamera necessarie. I tuoi comandi e le tue opzioni vengono salvati prima e\ntornano identici quando scegli di nuovo Classico. Il gioco non cambia." },
    { "Classic (your mappings)", "Classico (i tuoi comandi)" },
    { "Mouse & keyboard", "Mouse e tastiera" },
    { "Controller (Xbox, PlayStation, Switch)", "Controller (Xbox, PlayStation, Switch)" },
    { "Your own mappings (Settings > Controls) and options are used, unchanged.", "Vengono usati i tuoi comandi (Impostazioni > Controlli) e le tue opzioni, senza modifiche." },
    { "Move: W A S D (hold Ctrl to walk)\nCamera: mouse   Sword: left click   Target: right click\nAction / talk: E or Space   Shield: Shift   Items: 1 2 3\nFirst-person view: Q or middle click   Map: M   Pause: Tab or Enter\nBow, slingshot, hookshot: aim with the mouse, left click shoots, right click puts it away\nOcarina: Space, 1 2 3 and Q (or the arrow keys)\nMenus: point and click, the wheel turns the page, right click goes back\nF2 frees or captures the mouse, Esc opens these settings", "Movimento: W A S D (tieni premuto Ctrl per camminare)\nTelecamera: mouse   Spada: clic sinistro   Aggancio: clic destro\nAzione / parla: E o Spazio   Scudo: Maiusc   Oggetti: 1 2 3\nVisuale in prima persona: Q o clic centrale   Mappa: M   Pausa: Tab o Invio\nArco, fionda, rampino: mira con il mouse, clic sinistro per tirare, clic destro per riporre\nOcarina: Spazio, 1 2 3 e Q (o le frecce)\nMenu: punta e clicca, la rotellina cambia pagina, clic destro per tornare indietro\nF2 libera o cattura il mouse, Esc apre queste impostazioni" },
    { "Move: left stick   Camera: right stick (press it for the first-person view)\nAction / talk: A (Cross)   Sword: B or X (Circle or Square)\nItems: LB, Y, RB (L1, Triangle, R1)   Target: LT (L2)   Shield: RT (R2)\nMap: View (Create or touchpad)   Pause: Menu (Options)\nOcarina: A plus the right stick or the D-pad for the C notes\nAiming: right stick, and gyro on PlayStation and Switch pads\nVibration and light bar follow the game (light colour: Settings > Controls)", "Movimento: levetta sinistra   Telecamera: levetta destra (premila per la prima persona)\nAzione / parla: A (Croce)   Spada: B o X (Cerchio o Quadrato)\nOggetti: LB, Y, RB (L1, Triangolo, R1)   Aggancio: LT (L2)   Scudo: RT (R2)\nMappa: Visualizza (Crea o touchpad)   Pausa: Menu (Options)\nOcarina: A pi" U_GRAVE " la levetta destra o la croce direzionale per le note C\nMira: levetta destra, e giroscopio sui controller PlayStation e Switch\nVibrazione e barra luminosa seguono il gioco (colore: Impostazioni > Controlli)" },
    { "Button Prompts", "Simboli dei pulsanti" },
    { "Which buttons the Modern interface shows (HUD, menus, title screen).\nAutomatic follows the device you used last.", "Quali pulsanti mostra l'interfaccia Moderna (HUD, menu, schermata del titolo).\nAutomatici segue il dispositivo che hai usato per ultimo." },
    { "Automatic (last device used)", "Automatici (ultimo dispositivo usato)" },
    { "Keyboard and mouse", "Tastiera e mouse" },
    { "Xbox", "Xbox" },
    { "PlayStation", "PlayStation" },
    { "Nintendo Switch", "Nintendo Switch" },
    { "Nintendo 64 (original)", "Nintendo 64 (originali)" },
    { "Camera Sensitivity", "Sensibilit" A_GRAVE " della telecamera" },
    { "Speed of the camera with the mouse or the right stick, and of aiming.", "Velocit" A_GRAVE " della telecamera con il mouse o con la levetta destra, e della mira." },
    { "Invert Vertical Camera", "Inverti l'asse verticale" },
    { "Moving the mouse or the stick up looks down (like the original first-person view).", "Muovere il mouse o la levetta in alto fa guardare in basso (come la visuale originale in prima persona)." },
    { "Mouse Pointer in Menus", "Puntatore del mouse nei menu" },
    { "In pause, file select, title screen and dialogue choices the mouse becomes a pointer: point to select,\nclick to confirm. Off: the mouse stays captured and only the keys move the menu cursor.", "Nella pausa, nella selezione partita, nel titolo e nelle scelte dei dialoghi il mouse diventa un puntatore:\npunta per selezionare, clicca per confermare. Disattivato: il mouse resta catturato e il cursore dei menu\nsi muove solo con i tasti." },
    { "Gyro Aiming", "Mira con giroscopio" },
    { "Aim the bow, slingshot and hookshot (and look around in first person) by tilting a PlayStation or Switch\ncontroller. Recalibrated when turned on: keep the controller still.", "Mira con arco, fionda e rampino (e guarda intorno in prima persona) inclinando un controller PlayStation o\nSwitch. Viene ricalibrato quando lo attivi: tieni fermo il controller." },
    { "No controller connected.", "Nessun controller collegato." },
    { "Controller connected:", "Controller collegato:" },
    { "Only with a modern control scheme.", "Solo con uno schema di controllo moderno." },
    { "Only with the Mouse & keyboard scheme.", "Solo con lo schema Mouse e tastiera." },
    { "Only with the Controller scheme.", "Solo con lo schema Controller." },
    { "Page", "Pagina" },
    { "Press to start", "Premi per iniziare" },
    { "Atmosphere", "Atmosfera" },
    { "Light shafts from the sky, windows and doors, dust floating in the light of rooms, and eyes that adapt:\n"
      "dark rooms and nights open up a little, bright scenes stay as they are.",
      "Raggi di luce dal cielo, da finestre e porte, pulviscolo che fluttua nella luce delle stanze e occhi che\n"
      "si adattano: stanze buie e notti un po' pi" U_GRAVE " leggibili, le scene luminose restano come sono." },
    { "Previous page", "Pagina precedente" },
    { "Next page", "Pagina successiva" },
} };

// Indexed by the DoAction enum (z64.h). Original English labels; Italian added for the new UI.
constexpr std::array<Entry, 29> kDoActions = { {
    { "Attack", "Attacca" },   { "Check", "Esamina" },     { "Enter", "Entra" },   { "Return", "Torna" },
    { "Open", "Apri" },        { "Jump", "Salta" },        { "Decide", "Conferma" }, { "Dive", "Tuffati" },
    { "Faster", "Accelera" },  { "Throw", "Lancia" },      { nullptr, nullptr },   { "Climb", "Sali" },
    { "Drop", "Lascia" },      { "Down", "Scendi" },       { "Save", "Salva" },    { "Speak", "Parla" },
    { "Next", "Avanti" },      { "Grab", "Afferra" },      { "Stop", "Fermati" },  { "Put Away", "Riponi" },
    { "Reel", "Riavvolgi" },   { "1", "1" },               { "2", "2" },           { "3", "3" },
    { "4", "4" },              { "5", "5" },               { "6", "6" },           { "7", "7" },
    { "8", "8" },
} };

Lang DetectSystemLanguage() {
#ifdef _WIN32
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ITALIAN) {
        return Lang::Italian;
    }
#else
    const char* envLang = std::getenv("LANG");
    if (envLang != nullptr && std::strncmp(envLang, "it", 2) == 0) {
        return Lang::Italian;
    }
#endif
    return Lang::English;
}

const char* Pick(const Entry& entry) {
    if (GetLanguage() == Lang::Italian && entry.it != nullptr) {
        return entry.it;
    }
    return entry.en;
}

} // namespace

Lang GetLanguage() {
    switch (GetLanguageSetting()) {
        case LanguageSetting::English:
            return Lang::English;
        case LanguageSetting::Italian:
            return Lang::Italian;
        default: {
            static const Lang systemLanguage = DetectSystemLanguage();
            return systemLanguage;
        }
    }
}

const char* Tr(Str id) {
    const size_t index = static_cast<size_t>(id);
    if (index >= kStrCount) {
        return "";
    }
    return Pick(kStrings[index]);
}

const char* DoActionLabel(uint16_t doAction) {
    if (doAction >= kDoActions.size() || kDoActions[doAction].en == nullptr) {
        return nullptr;
    }
    return Pick(kDoActions[doAction]);
}

} // namespace Modern
