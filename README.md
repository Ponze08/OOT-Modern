# OOT Modern

Progetto amatoriale per Windows che porta *The Legend of Zelda: Ocarina of Time* a una qualità grafica di oggi,
partendo da [Ship of Harkinian](https://github.com/HarbourMasters/Shipwright) 9.3.0. Storia, enigmi, combattimento,
fisica e salvataggi restano quelli originali.

*An unofficial fan project that brings modern rendering to Ship of Harkinian 9.3.0 on Windows. Game logic and saves are
untouched. No ROM or game asset is included: you need your own copy of the game.*

> **Qui non c'è il gioco.** Il repository contiene solo codice sorgente. Serve una tua copia di Ocarina of Time; i file
> estratti dalla ROM restano sul tuo computer.

## Cosa cambia

- **Luce e ombre**: illuminazione per pixel, ombre del sole, occlusione, torce e fuochi che illuminano, raggi di luce.
- **Mondo**: erba che si muove e si piega al passaggio di Link, cielo con nuvole e tramonti, acqua con onde e riflessi,
  foglie mosse dal vento.
- **Immagini più nitide**: stanze disegnate, mappe, logo e testi ricostruiti a una risoluzione più alta partendo dalle
  immagini della tua copia del gioco.
- **Filmati**: profondità di campo con messa a fuoco automatica.
- **Interfaccia**: HUD, pausa, selezione partita e dialoghi ridisegnati, con i tasti che usi davvero (tastiera, mouse o
  controller). Si può tornare a quella originale da Impostazioni → OOT Modern.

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
- *The Legend of Zelda* è un marchio di Nintendo. Il progetto non è affiliato a Nintendo né approvato da Nintendo.
