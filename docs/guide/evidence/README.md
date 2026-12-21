# Evidências do guia (2026-12-21)

Estes arquivos registram como o guia foi conferido contra o jogo real e servem de
ponto de partida para quem for revalidar.

## `verify-2026-12-21.log`

Execução do teste `--verify` do build Linux (`linux-port`, `build-linux/play`)
com o disco original, perfil descartável e vídeo/áudio fictícios:

```sh
R=$PWD  # cópia com links para original.iso, libprogram*.so, locales e generated/
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy LONDON_TEST_ROOT=$R/test-profile \
  ./LondonRecompiled --verify
```

O log mostra o jogo carregando o Prólogo (`Btl New Chapter! chp:0`,
`Load File :..\BTL\P\00.`) e os testes passando (runtime, saves, rewind,
música, idioma). Saída: `PASS` em todos os blocos; `exit 0`.

## `game-title-screen-2026-12-21.png`

Quadro renderizado pelo jogo real durante o `--verify` (tela de título
"London — Spirit Detectives / ロンドン精霊探偵団 / PRESS START"). É a prova de que
o runtime recompilado executa o jogo de verdade; a imagem é captura do nosso
build, não do guia de referência.

## `launcher-chapters-2026-12-21.png`

Página de capítulos do launcher gerada no mesmo teste (20 capítulos, 0..19).
Mostra o formato de índice que o Guia segue (Prólogo = 0, Capítulos 1..19).

## `chapter-title-cards.tsv`

Leitura dos 20 cartões de título do disco original (`T/00T.TIM` … `T/19T.TIM`)
feita localmente: capítulo, SHA-256 e tamanho do arquivo original e o título
transcrito. Os cartões em si são arte do disco e **não** são redistribuídos no
repositório; guardamos só o hash e o título, que é um fato usado para nomear os
capítulos do nosso roteiro.

## Observação de escopo

- O `--verify` é um teste automatizado, não uma jogatina completa capítulo a
  capítulo; a cobertura de jogo (rotas/subcasos) vem das anotações do worker de
  QA em `qa-observed.json` e da conferência com o roteiro de referência.
- O mapa é um desenho esquemático do projeto; as posições `x`/`y` não foram
  extraídas do disco nem de imagem de terceiros.
