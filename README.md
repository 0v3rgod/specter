# SPECTER

DAW/estação de áudio Linux construída **sobre o motor do Ardour** (`libardour`), com interface nativa GTK. Um único processo: o SPECTER sobe o motor de áudio, abre a sessão, mistura, grava e controla o hardware — sem abrir Ardour, Carla ou qualquer DAW externa.

![SPECTER — mixer da sessão](docs/screenshots/mixer.png)

## O que é

- **Motor próprio**: linka `libardour` e gerencia sessão, transporte, rotas e plugins.
- **Mixer e arranjo**: canais com fader/medidor, clipes na timeline, seções e marcadores.
- **Hardware**: controle da Scarlett Solo 4th Gen via ALSA UAPI (`snd_ctl`).
- **Plugins**: descoberta e uso de LV2/VST3 via `liblilv`/Carla.
- **Tudo local**: não abre porta, não fala com a rede, não tem telemetria.

## Stack

| Camada | Tecnologia |
|--------|------------|
| UI | C++ / gtkmm-3.0 (GTK3), Pango |
| Motor | `libardour` (Ardour 9.x), JACK/PipeWire |
| Hardware | ALSA UAPI (`mixer_scarlett2` do kernel) |
| Plugins | LV2 / VST3, `liblilv`, Carla |
| Build | shell + `g++` (`fase4/build-app.sh`) |

> gtkmm-3.0 e não gtkmm-4.0: o `libardour` é construído contra glibmm-2.4/sigc++-2.0. Misturar as duas famílias quebra o processo em runtime — o porquê está documentado no topo de `fase4/build-app.sh`.

## Requisitos

- Arch Linux (ou derivado) com PipeWire + JACK (`pipewire-jack`)
- `base-devel`, `gtkmm3`, `alsa-lib`, `pkgconf`
- Placa de áudio compatível com ALSA (testado com Focusrite Scarlett Solo 4th Gen)
- O runtime e os headers do Ardour já vêm no repositório (`fase4/vendor` e `fase4/src/ardour`); não é preciso instalar o pacote `ardour`

## Build e execução

```bash
git clone https://github.com/0v3rgod/specter.git
cd specter

./fase4/build-app.sh     # gera fase4/specter
./fase4/app.sh           # abre a janela
```

O `app.sh` exporta os caminhos do runtime embutido (`ARDOUR_DLL_PATH`, `ARDOUR_DATA_PATH`, `VAMP_PATH`) e executa o binário. Para testar sem GUI:

```bash
./fase4/specter --self-test
./fase4/specter --version
```

## Telas

| Arranjo | Mixer |
|---------|-------|
| ![Arranjo](docs/screenshots/arranjo.png) | ![Mixer](docs/screenshots/mixer.png) |

## Estrutura

```
specter/
├── fase4/
│   ├── spook/             # UI e núcleo do app (C++/gtkmm)
│   ├── engine/            # PoC do motor que linka libardour
│   ├── src/ardour/        # headers do Ardour embutidos no build
│   ├── vendor/ardour/     # runtime embutido (lib, share, etc)
│   ├── assets/            # ícones do app
│   ├── build-app.sh       # build do binário único
│   └── app.sh             # launcher com os paths do runtime
├── specter.desktop        # entrada de menu (com.taylor.specter)
└── docs/screenshots/      # capturas usadas neste README
```

## Decisões de segurança

- **Roda como usuário comum** — sem root, sem setuid, sem daemon privilegiado.
- **Sem superfície de rede** — o app não abre porta nem aceita conexão; áudio e MIDI são locais (ALSA/JACK).
- **Runtime controlado** — os caminhos do Ardour embutido são definidos pelo próprio app/launcher, sem herdar `LD_LIBRARY_PATH` arbitrário do ambiente.
- **Sem segredos no repositório** — nenhum token, chave ou credencial; as capturas usam uma sessão de demonstração em `/tmp`.
- **Licença em dia** — o binário linka `libardour` (GPL), então o projeto é GPL-3.0; o código de terceiros mantém sua licença original.
- **Build reproduzível no clone** — dependências de sistema declaradas acima; o que é vendorizado está versionado e não é baixado em tempo de execução.

Fora do escopo: comprometimento da conta do usuário ou de um plugin de terceiros malicioso (plugins rodam no processo do app).

## English summary

**SPECTER** is a Linux DAW/audio workstation built directly on Ardour's engine (`libardour`) with a native GTK UI. A single process handles session, transport, mixer, timeline, Scarlett hardware control and LV2/VST3 plugins — no external DAW. It runs unprivileged, opens no network ports, and keeps all audio local. The Ardour runtime and headers are vendored under `fase4/`, so the app does not depend on a system Ardour install. GPL-3.0 because it links `libardour`.

## Licença

GPL-3.0-or-later para o código próprio do SPECTER.

O SPECTER linka e distribui o runtime e os headers do **Ardour** (`libardour`), projeto licenciado sob **GPL-2.0-or-later** (https://ardour.org). O código do Ardour mantém sua licença e seus avisos de copyright originais. As duas licenças são compatíveis: o "or later" da GPL-2.0 permite usar o código sob GPL-3.0.

Dependências de terceiros mantêm suas licenças (GPL/LGPL/MIT).
