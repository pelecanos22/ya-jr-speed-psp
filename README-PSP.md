# YA JR Speed Garotos 2 — versão PSP

Port nativo (C + pspsdk/GU) para PSP com CFW (testado alvo: PSP‑3000). Gráficos 100% procedurais, sem texturas.

## Instalar (1ª vez)
1. Faça push desta pasta `psp/` + `.github/workflows/build-psp.yml` no seu repositório.
2. Aba **Actions → Build PSP → Run workflow** (ou só dê push). Em ~2 min aparece a Release **psp-latest**.
3. Baixe `YAJR-PSP.zip` da Release, extraia e copie a pasta `PSP/GAME/YAJR` para o Memory Stick
   (`ms0:/PSP/GAME/YAJR/EBOOT.PBP`). Aparece em **Jogo → Memory Stick**.

## Atualização automática
- Cada push que mexe em `psp/` gera novo EBOOT e atualiza a Release `psp-latest`.
- Ao abrir o jogo (START no título), se a chave **WLAN** estiver ligada, ele conecta no **perfil 1‑3** salvo no XMB,
  compara o commit com o da Release e baixa o EBOOT novo sozinho (troca segura, mantém `save.dat`).
- Também dá para forçar em **ATUALIZAR JOGO** no menu. Desligue o automático em **SOBRE / OPÇÕES → △**.

## Controles
X acelera · □ freia/ré · O nitro · analógico/direcional dirige · SELECT câmera · START pausa.

## Regenerar pistas
`python3 psp/tools/gen_tracks.py` (usa as mesmas fórmulas do jogo web).

## Modelos 3D reais
`assets_cars.bin` contém os modelos reais do jogo (GT-R, R8, Mercedes 560, Supra, Ferrari F12, Jeep, Ninja H2 + piloto)
reduzidos para PSP (LOD 0 ~5-6 mil tris, LOD 1 ~2 mil) e embutidos no EBOOT via `assets.S`.
Para regenerar: `tools/convert_assets.py` (lê os modelos do index.html).

## Menus
Menu principal, preparação (pista/piloto/dificuldade), configurações e a vinheta "Mago Company" seguem o layout do jogo original.
Fonte: Inter Bold convertida em atlas (`font_atlas.bin`, gerado por `tools/gen_font.py`).
