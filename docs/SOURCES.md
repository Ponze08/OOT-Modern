# Official sources checked 2026-10-10
- Repository: https://github.com/HarbourMasters/Shipwright
- Release 9.3.0: https://github.com/HarbourMasters/Shipwright/releases/tag/9.3.0
- Build instructions: included Shipwright/docs/BUILDING.md (authoritative for baseline)
- ROM hashes: included Shipwright/docs/supportedHashes.json
- Setup guide: https://www.shipofharkinian.com/setup-guide
- FAQ: https://www.shipofharkinian.com/faq

Drawing networks used by scripts/build-hd.ps1 (checked 2026-12-28)
- Real-ESRGAN by Xintao Wang and others, BSD-3-Clause: https://github.com/xinntao/Real-ESRGAN
- RealESRGAN_x4plus_anime_6B.pth (release v0.2.2.4) and realesr-general-x4v3.pth (release v0.2.5.0). They are
  downloaded by the script, checked by SHA-256 and not included here. scripts/hd/hd_net.py runs them with numpy and
  reads their files without executing anything they contain.

Preserve upstream licensing and notices in source/dependencies. New asset
manifests should specify authorship, source, permission/license and modifications.
No ROM and no file extracted from the game is part of this repository.
