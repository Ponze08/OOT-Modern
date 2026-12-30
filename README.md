# OOT Modern

Progetto amatoriale per Windows che porta *The Legend of Zelda: Ocarina of Time* a una qualità grafica di oggi,
partendo da [Ship of Harkinian](https://github.com/HarbourMasters/Shipwright) 9.3.0. Menu, comandi, storia, enigmi,
combattimento, fisica e salvataggi restano quelli del Nintendo 64: cambia il disegno, non il gioco.

*An unofficial fan project that brings modern rendering to Ship of Harkinian 9.3.0 on Windows. Game logic and saves are
untouched. No ROM or game asset is included: you need your own copy of the game.*

> **Qui non c'è il gioco.** Il repository contiene solo codice sorgente. Serve una tua copia di Ocarina of Time; i file
> estratti dalla ROM restano sul tuo computer.

## Cosa cambia

- **Luce e ombre**: illuminazione per pixel, ombre del sole, occlusione, torce e fuochi che illuminano, raggi di luce.
- **Mondo**: erba che si muove e si piega al passaggio di Link, cielo con nuvole e tramonti, acqua con onde e riflessi,
  foglie mosse dal vento.
- **Immagini ridisegnate**: lettere, icone, menu, personaggi, luoghi e stanze dipinte sono ridisegnati a una
  risoluzione quattro volte più alta, nello stesso stile, partendo dalle immagini della tua copia del gioco. Pareti,
  terreni e rocce che coprono grandi superfici arrivano a 8 e 16 volte, con dettagli fini di terra, pietra e legno. Il
  lavoro si fa sul tuo computer con `scripts/build-hd.ps1`.
- **Personaggi**: i modelli sono quelli originali, con i contorni curvi al posto degli spigoli. Pelle, capelli, stoffa,
  cuoio e metallo prendono la luce ognuno a modo suo, punto per punto.
- **Filmati**: profondità di campo con messa a fuoco automatica.
- **Interfaccia**: quella del Nintendo 64, senza i pixel. Da Impostazioni → OOT Modern se ne può scegliere un'altra,
  dal disegno più attuale, con i tasti che usi davvero (tastiera, mouse o controller).

Ogni effetto si può spegnere dal menu.

## Requisiti

- Windows x64 con scheda grafica compatibile con Direct3D 11
- Visual Studio 2022 (o Build Tools 2022) con "Sviluppo di applicazioni desktop con C++"
- Git, Python 3 e CMake 3.26 o più recente
- La ROM americana 1.2 come `roms/oot-usa-1.2.z64` (SHA-1 `41b3bdc48d98c48529219919015a1af22f5057c2`)

## Compilare e giocare

```powershell
git clone --recurse-submodules https://github.com/Ponze08/OOT-Modern.git
cd OOT-Modern
# copia la tua ROM in roms\oot-usa-1.2.z64
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\doctor.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\bootstrap.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run.ps1
```

La prima compilazione dura a lungo e scarica le dipendenze. `run.ps1` fa una copia dei salvataggi a ogni avvio.

Per le immagini ridisegnate (una volta sola; serve `numpy`: `python -m pip install numpy`):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-hd.ps1 -Download
```

`-Download` scarica le due reti che disegnano (23 MB, da [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN)) e ne
controlla l'impronta. Il risultato, `runtime/oot-modern-hd.bin` (circa 580 MB), nasce dalle immagini del gioco: resta sul tuo computer
e non va condiviso. Senza quel file il gioco funziona lo stesso, con le immagini originali.

## Come è organizzato

| Dove | Cosa |
| --- | --- |
| `docs/`, `scripts/`, `CHANGELOG.md` | documentazione, strumenti di compilazione e di prova (branch `main`) |
| `Shipwright/` | il gioco: branch [`shipwright`](https://github.com/Ponze08/OOT-Modern/tree/shipwright), da Ship of Harkinian 9.3.0 |
| `Shipwright/libultraship/` | il motore grafico: branch [`libultraship`](https://github.com/Ponze08/OOT-Modern/tree/libultraship) |

Il codice nuovo sta soprattutto in `Shipwright/soh/soh/Enhancements/Modern/` e in
`Shipwright/libultraship/src/fast/`. Per capire come funziona: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Crediti e licenze

- [Ship of Harkinian](https://github.com/HarbourMasters/Shipwright) di Harbour Masters, basato sulla decompilazione di
  [ZeldaRET](https://github.com/zeldaret/oot). Le risorse originali create per Ship of Harkinian sono coperte dalla loro
  [licenza](https://github.com/HarbourMasters/Shipwright/blob/develop/ASSETS-LICENSE.md) (CC BY-NC 4.0).
- [libultraship](https://github.com/Kenix3/libultraship), licenza MIT, e
  [Torch](https://github.com/HarbourMasters/Torch).
- [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) di Xintao Wang e altri, licenza BSD-3-Clause: le reti usate per
  ridisegnare le immagini. Non sono incluse nel repository.
- *The Legend of Zelda* è un marchio di Nintendo. Il progetto non è affiliato a Nintendo né approvato da Nintendo.
