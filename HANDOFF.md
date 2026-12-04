# Passagem — fork da mikayla-fox (Rx3-flx4-Pi4-7inch) com coisas do rbpi4b-flx4

Escrito em 2026-12-04 para continuar num chat novo. Projeto **pessoal**.

## Objetivo

Seguir com o projeto da mikayla-fox como base (LEDs da FLX4 e VU meter funcionam
muito melhor que no nosso) e trazer para ele, do nosso `~/rbpi4b-flx4`:

1. **Tamanho de tela 1024x600** (painel HDMI com touch por USB, o do usuário);
2. **Touch UI** ("full touch": barra persistente de navegação + VINYL/SLIP/MT por deck,
   e o painel de configurações do Pi — mixer/USB/VNC);
3. **RX3 toolkit** (Tratosca/rx3-toolkit: KEY shift/sync, key match, colunas no BROWSE,
   busca sem acento, beat jump 32, samples, stems, tema, logo, now playing...).

## Restrições (valem sempre)

- Nunca commitar nem distribuir firmware Pioneer, `aes256.key`, `rbp`/`rbp-pi`.
  `~/rx3-v120` fica fora do git. O `handoff/` daqui tem `aes256.key` e o zip v1.19:
  se isto virar repositório, `.gitignore` neles antes de tudo.
- Nunca gravar (flash) em nenhum aparelho.
- Não misturar ferramentas só-de-PC com o que vai para o Pi.
- Perguntar antes de downloads novos (downloads para o build já foram liberados).
- E-mail do usuário é privado.
- Commits terminam com `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Decisões

- **Sistema do Pi: 64 bits** (Raspberry Pi OS arm64 no Pi 4, como ela). O player é ARM
  32 bits no chroot com as libs do próprio firmware; o kernel arm64 do Pi 4 (páginas de
  4 KB) roda 32 bits nativo. Os helpers dela foram feitos/testados em 64 bits.

## O que existe aqui (`~/rx3-mikayla`, fora do git)

| Caminho | O que é |
| --- | --- |
| `handoff/` | Cópia do rx3-handoff dela (fontes: `fbshim.c`, `control-shim.c`, `fb-present.c`, `touch-bridge.c`, `controller-bridge.py`, `patch-player.py`, `build-rootfs.sh`, `PI-SETUP-NOTES.md`...) + `XDJ-RX3_v119.zip` (sha256 ccef2b98…) e `extracted/`. |
| `rootfs/` | Chroot gerado pelo `build-rootfs.sh` dela, com o `rbp-pi` **v1.19** patcheado (o v1.20 é incompatível com os patches dela). |
| `bin/arm-linux-gnueabi-gcc` | Wrapper que roda o cross-gcc da imagem docker `rbpi4b-build`. Compilar como ela: `-march=armv7-a -shared -fPIC -O2 -fno-builtin -nostdlib`. |
| `hostbin/` | `rx3-fb-present` e `rx3-touch-bridge` dela compilados para x86 (container bookworm). |
| `pc/` | **Emulação no PC** (só PC, nada disto vai para o Pi). |
| `usb-cow/` | Cópia gravável do `PIONEER/` do pendrive (gerada sozinha). |
| `run/` | Logs da última execução (`rx3-player.log`, `present.log`, `touch.log`, `controller.log`, `container.log`). |

### Rodar no PC

```sh
sh ~/rx3-mikayla/pc/run.sh               # painel 800x480 (o 7" dela)
sh ~/rx3-mikayla/pc/run.sh --size 1024x600   # o painel do usuário
sh ~/rx3-mikayla/pc/run.sh --usb DIR | --no-usb
sh ~/rx3-mikayla/pc/run.sh --size 1024x600 --fit --touch mt   # proporção 16:10, touch USB multitouch
RX3_TOUCH_SWAP_XY=1 sh ~/rx3-mikayla/pc/run.sh --size 1024x600 --fit --touch mt-swap
sh ~/rx3-mikayla/pc/build-hostbin.sh     # recompila presenter/touch-bridge do PC depois de mexer em handoff/
gcc -O2 -Wall -Wno-misleading-indentation -Wno-unused-function -o /tmp/test-layout pc/test-layout.c -lm && /tmp/test-layout
```

Funciona: imagem, DDJ-FLX4 (bridge rawmidi dela, LEDs e VU acendem), mouse como touch,
pendrive com biblioteca rekordbox. **Sem som** (saídas null).

Como a emulação funciona (para não redescobrir):
- `pc/inner.sh`: metade no container (`rbpi4b-build`, qemu-arm via binfmt do host);
  faz o que o `mount-rx3.sh`/`rx3-start.sh` dela fazem. Precisa de `SYS_PTRACE` para ver
  os fds do player (senão nunca anuncia o pendrive).
- `pc/pcfake.c`: LD_PRELOAD x86 para o presenter/touch-bridge dela: painel = arquivo,
  touch = FIFO com ioctls evdev falsos.
- `pc/pcaudio.c` (ARM, carregado depois do `fbshim.so` dela, em `/tmp/pcaudio.so`):
  placa de som falsa (ctl/pcm_info/2 canais, escrita cadenciada) e **redireciona
  `/hostproc/self/maps` → `/proc/self/maps`** — sob qemu o primeiro é o mapa x86 do
  emulador e a busca de LEDs dela derrubava o player com SIGSEGV.
- Pendrive: o v1.19 abre `export.pdb` para escrita; somente-leitura = só modo FOLDER.
  No Pi ela usa fuse-overlayfs; aqui o `PIONEER/` é copiado para `usb-cow/` e o resto
  do pendrive fica read-only por bind.
- `pc/viewer.py`: janela GTK; touch em `struct input_event` nativo (24 bytes).

## Por que os LEDs/VU dela funcionam (resumo de `rbpi4b-flx4/docs/17-rx3-flx4-comparison.md`)

`control-shim.c` acha o `LedManager` do firmware varrendo a memória (vtable
`PanelComController`, `+88`, validação), lê o `LedStat` que o firmware recalcula a cada
20 ms e publica em `/tmp/rx3-leds`; `controller-bridge.py` manda para a FLX4. VU:
`DjEngineIF::getInputChLevelMono` (0x50170) + tabela de `MonoLvMeter::calcLedValue`.
Endereços fixos dela são **v1.19**.

## As três tarefas — por onde começar

### 1. Tela 1024x600
O presenter dela já escala para qualquer painel (`make_layout` em `pi-controls.h`:
lógico = painel em pé, sidebar, firmware 1280x800 encaixado). Provavelmente é só
config (`RX3_FB`, `RX3_ROTATE=0` em `rx3-env.sh`) + touch USB (não DSI): checar
`input-hotplug.sh`/udev rules (`97-rx3-input.rules.in`) e o mapeamento de eixos do
touch-bridge para um touch HDMI-USB. Testar com `run.sh --size 1024x600`.
No nosso: `docs/superpowers/specs/2026-12-03-rbpi4b-flx4-1024x600-design.md`.

### 2. Touch UI
Nosso: `rbpi4b-flx4/docs/23-full-touch-ui.md`, código `scripts/shims/full_ui.c`,
`full_ui_runtime.c`, `pointsrc.c` (pipeline de ponteiro do *nosso* fbshim, que é
outro, DirectFB). Origem: salesforcedoc/full-touch-ui-xdj-rx3. Ela desenha no
**presenter** (sidebar com rótulos, `fb-present.c`) e manda teclas pelo FIFO
`rx3-control` — o caminho natural é implementar a barra/botões lá e mandar as teclas
nativas (BACK, SOURCE, BROWSE, MENU, hold 500 ms = UTILITY, SHORTCUT, VINYL/SLIP/MT)
pelo protocolo dela, em vez de portar nosso fbshim. Conferir quais códigos de tecla
ela já usa em `keycodes.txt`/`controllers.py`. O estado azul dos botões de deck vem do
player — ver se a tabela de LEDs dela já dá isso.

### 3. RX3 toolkit
Upstream suporta **1.19 e 1.20** (`rbpi4b-flx4/work/rx3-toolkit/README.md`). Nosso
port: `docs/21-rx3-toolkit.md`, `scripts/build-rx3-toolkit.py` (hoje checa o SHA1 do
stock **1.20** — precisa aceitar o 1.19), saída em `work/rx3-toolkit-pi/`
(`librx3_core.so` + assets, carregado por LD_PRELOAD). Conflitos a checar: o toolkit
hooka funções que o `fbshim.so`/`patch-player.py` dela também tocam (patch words,
DirectFB/flip, pads, input) — rodar o builder contra o `rbp` stock v1.19 e depois
contra o `rbp-pi` patcheado dela.

## Pendências antigas do nosso projeto (não esquecer)

- `rbpi4b-flx4/work/rbpi4b-pi4.tgz` está desatualizado (antes dos remaps de 03/12 e do
  fix do ctrlshim).
- Instalar no Pi (task 9) foi adiado pelo usuário.
