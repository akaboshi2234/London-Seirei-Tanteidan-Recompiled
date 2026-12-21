# Guia do Detetive — dados e tela original do London Seirei Tanteidan

Este diretório guarda o **guia próprio** do jogo feito para o launcher: roteiro
capítulo a capítulo (Prólogo + Capítulos 1–19), lista de itens perdidos (itens
no chão e itens encontrados nas áreas) e os dados do mapa de Londres — e também
os textos de interface e as capturas da seção **Guia** do launcher, que lê tudo
daqui.

Todo o conteúdo foi escrito pelo projeto a partir do próprio jogo (cartões de
título lidos do disco, execução real do build recompilado, dados de localização
já traduzidos pelo projeto e anotações de QA feitas jogando em pt-BR). Guias
externos foram usados **somente como conferência** — nada de texto, imagem ou
mapa deles foi copiado, e o mapa é um desenho esquemático nosso. A tabela de
conferência e as divergências encontradas estão em [`verification.md`](verification.md).

## Arquivos

| Arquivo | Conteúdo |
| --- | --- |
| `guide.json` | Estrutura em `schema: london-guide-v1`: capítulos, passos, casos paralelos, itens, itens perdidos, itens de área, nós/arestas/POIs do mapa. Só referências de chave e IDs — nenhum texto. |
| `locales/pt-BR.json` | Língua de referência (430 chaves: conteúdo do guia + `ui.*` da tela, mapa plano chave → texto, igual aos `locales/*.json` do launcher). |
| `locales/<lang>.json` | Traduções para as 10 línguas do launcher: `pt-BR`, `en-US`, `es-ES`, `fr-FR`, `de-DE`, `it-IT`, `ja-JP`, `ko-KR`, `zh-CN`, `zh-TW`. |
| `screenshots/` | Capturas da seção Guia no launcher (roteiro, itens perdidos e mapa, incluindo japonês, coreano e chinês) geradas pelo `--smoke`. |
| `qa-observed.json` | Observações primárias do worker de QA jogando o build pt-BR (dados de origem, não editados aqui). |
| `evidence/` | Evidências da conferência: log do `--verify` com o jogo real, capturas do launcher/jogo, hashes e leituras dos cartões de título. |
| `verification.md` | Tabela de conferência contra os guias públicos de referência + divergências e correções. |

O validador é [`tools/guide_validate.py`](../../tools/guide_validate.py):

```sh
python3 tools/guide_validate.py
# PASS guide: 430 keys x 10 locales, 20 chapters, 23 side cases, 43 lost items,
#             57 area pickups, 61 map nodes, 38 map edges
```

## `guide.json` (schema `london-guide-v1`)

```jsonc
{
  "schema": "london-guide-v1",
  "version": 1,
  "languages": ["pt-BR", "en-US", "..."],
  "chapterCount": 20,
  "chapters": [{
    "id": "ch01", "number": 1,
    "titleKey": "chapter.1.title", "summaryKey": "chapter.1.summary",
    "tipKey": "chapter.17.tip",                    // opcional
    "steps": [{"id": "ch1.1", "textKey": "chapter.1.step.1",
               "locations": ["agency"]}],          // ids de nós do mapa
    "sideCases": ["purse-snatcher"]                // ids de sideCases
  }],
  "sideCases": [{
    "id": "purse-snatcher", "chapter": 1,
    "titleKey": "side.purseSnatcher.title", "howKey": "side.purseSnatcher.how",
    "reward": {"pounds": 100}                      // ou {"item": "rockSalt", "qty": 1} ou {}
  }],
  "items": ["junk", "..."],                        // ids; nome em item.<id>.name
  "lostItems": [{                                  // itens no chão (chão/rua/casa)
    "id": "c0-back-alley-junk", "chapter": 0, "location": "back-alley",
    "item": "junk", "howKey": "lost.c0BackAlleyJunk.how"
    // ou "money": 5 para libras soltas
  }],
  "pickups": [{                                    // itens encontrados dentro de áreas
    "chapter": 8, "location": "steam-pipes", "item": "rustSource", "qty": 1
  }],
  "map": {
    "canvas": {"width": 1000, "height": 700},
    "nodes": [{"id": "agency", "kind": "district", "gameLabel": "Agência de Everett",
               "parent": null, "x": 520, "y": 520}],
    "edges": [["agency", "shopping"], "..."],
    "metro": [{"id": "metro-govt", "node": "govt", "nameKey": "loc.metroGovt.name"}],
    "metroEdges": [["metro-govt", "metro-chinatown"], "..."],
    "pois": [{"id": "poi-bakery", "node": "back-alley", "nameKey": "poi.bakery.name", "chapter": 0}]
  }
}
```

### Nós do mapa

- `kind`: `district` (rua/praça ao ar livre), `room` (interior ou subárea,
  normalmente com `parent`), `underground` (esgoto/túneis), `other` (outro plano).
- `gameLabel`: rótulo curto observado no jogo (pt-BR), quando existe; serve para
  ligar o nó à placa/menu do jogo. `null`/ausente quando o jogo não mostra placa.
- `x`/`y`: posição **esquemática** no canvas 1000×700, desenhada pelo projeto
  para o mapa próprio do launcher (não é extração de coordenadas do disco).
- `edges`: ligações visuais sem direção entre nós de superfície. São um auxílio
  de leitura; no jogo você escolhe destinos pelo menu de lugares.
- `metro`/`metroEdges`: as cinco estações citadas no roteiro e as linhas entre elas.

## Chaves de texto

Todas as línguas têm exatamente o mesmo conjunto de chaves (o validador falha se
faltar, sobrar ou ficar vazia alguma):

| Prefixo | Exemplo | Uso |
| --- | --- | --- |
| `ui.*` | `ui.tab.lostItems` | Textos de interface da seção Guia (abas, busca, legenda, recompensa, progresso). |
| `chapter.<n>.title` / `.summary` / `.step.<m>` / `.tip` | `chapter.1.step.8` | Roteiro (n = 0 é o Prólogo). |
| `side.<id>.title` / `.how` | `side.twentyYears.how` | Casos paralelos; o passo a passo fica em uma frase encadeada com `;`. |
| `item.<id>.name` | `item.vitalitySeal.name` | Nome dos itens (usado por itens perdidos, áreas e recompensas). |
| `lost.<id>.how` | `lost.c12PortBullet.how` | Onde/como achar o item perdido. |
| `loc.<id>.name` | `loc.great-hall.name` | Nomes dos nós do mapa, das estações e das salas. |
| `poi.<id>.name` | `poi.tailor.name` | Pontos de interesse do mapa. |

Marcadores: `{n}` em `ui.rewardPounds` e `ui.chapterOf`; nenhum outro texto usa
marcadores. O validador compara os marcadores com o pt-BR em todas as línguas.

## Seção Guia no launcher

A seção é a página **Guia** do menu principal (`src/launcher/guide.inc`, aberta
com o botão `Guia`/`Guide`/… em qualquer uma das 10 línguas). O launcher procura
`docs/guide/guide.json` ao lado do executável (ou em `../docs/guide`,
`../../docs/guide` nos builds de desenvolvimento), carrega
`docs/guide/locales/<lang>.json` na língua ativa e usa os textos `ui.*` para
todo o texto da tela; se uma chave faltasse em runtime, cai para o `pt-BR`.

O visual segue a paleta do jogo: fundo verde-escuro, molduras e destaques em
dourado, ícones vetoriais desenhados no drawlist do ImGui e a mesma fonte do
launcher (com fallback CJK). As capturas ficam em [`screenshots/`](screenshots/).

### Roteiro

- Coluna com os 20 capítulos (Prólogo + Capítulos 1–19); o capítulo aberto fica
  destacado.
- **Meu capítulo** (lista suspensa) define em que ponto da campanha você está:
  os capítulos seguintes aparecem esmaecidos e abrem com um aviso de spoiler.
- A caixa **Mostrar possíveis spoilers** libera o conteúdo de qualquer capítulo.
- Cada capítulo mostra título, resumo, dica (quando existe), passos numerados
  com os locais do mapa (botões que levam à aba Mapa) e os casos paralelos com a
  recompensa (`£N`, item ou indefinida).
- Botões **Anterior / Próximo** percorrem os capítulos na ordem.
- O estado (capítulo atual e a opção de spoilers) é salvo no perfil.

### Itens perdidos

- **Buscar** procura por nome, descrição, local ou capítulo sem diferenciar
  acentos (`relogio` acha "Relógio de Bolso"); a lista suspensa filtra por
  capítulo (**Todos** ou um capítulo).
- Cada linha traz caixa de seleção, nome, capítulo, botão do local (abre o mapa
  já no lugar) e a descrição de como achar.
- A lista cobre os 43 itens no chão e os 57 itens de área (grupo **Itens das
  áreas**); itens de área sem sala fixa aparecem como "Capítulo N".
- **Progresso: X / 43** com barra de progresso; **Limpar progresso** zera as
  marcações. As marcações ficam salvas no perfil (`guide.found`).

### Mapa

- Desenhado em vetor (ImGui drawlist), sem nenhuma imagem de guia externo:
  61 locais (27 de superfície, subterrâneo ou outro plano + 34 salas/subáreas),
  38 ligações, 5 estações de metrô com linhas tracejadas, 8 pontos de interesse
  em losango, grade, rosa dos ventos e moldura decorativa.
- As formas e cores seguem a legenda (rua/praça, interior/subárea, subterrâneo,
  outro plano, estação de metrô); o local selecionado pulsa e destaca as
  próprias ligações.
- **Zoom** pelos botões Aproximar/Afastar, pela roda do mouse (no ponto do
  cursor) ou pelas teclas `+`/`-` com o mapa focado; **arrastar** com o mouse
  move o mapa; **Centralizar mapa** volta ao enquadramento inicial (70%–500%).
- Passar o mouse sobre um local mostra o nome, o tipo e os pontos de interesse;
  clicar seleciona o local.
- O painel lateral mostra nome, tipo, local pai, **Ligações** (botões que
  pulam para o lugar vizinho), **Pontos de interesse**, os **Passos do guia
  neste local** (respeitando o bloqueio de spoilers; o botão do capítulo abre o
  Roteiro já no passo) e os itens perdidos/área do lugar com caixa de seleção.
- **Anterior / Próximo** percorrem os 61 locais; sem seleção, o painel explica
  os controles.

### Mouse, teclado e gamepad

- Mouse em tudo (abas, listas, botões, mapa, rolagem).
- Gamepad: direcional/analógico move o foco pelas abas e controles, **A**
  confirma, **B** volta para o menu, **L1/R1** trocam de aba. O teste
  `gamepad-only launcher from boot` do `--smoke` passa pela página Guia.
- O progresso do guia é estado do launcher (arquivo de configuração do perfil,
  campo `guide` com `chapter`, `spoilers` e `found`), separado dos saves do jogo.

### Testes

```sh
python3 tools/guide_validate.py                 # 430 chaves × 10 línguas + referências
cd build-linux/play
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
./LondonRecompiled --smoke                      # inclui verifyGuide(true)
./LondonRecompiled --verify                     # jogo real: boot, saves, replay, música
```

O `--smoke` confere: 20 capítulos, 43 itens perdidos, 57 de área, 61 nós,
38 arestas e 8 POIs; cobertura das 430 chaves nas 10 línguas; presença de todos
os glifos usados (acentos latinos e CJK) na fonte do launcher; bloqueio de
spoiler; busca com dobra de acentos; persistência do progresso no perfil; e
renderiza a seção nas 10 línguas gravando `generated/ui-guide-<lang>-*.bmp`
(converta para PNG ou veja as capturas em `screenshots/`). O `--verify` passa
com o disco original (log em [`evidence/verify-2026-12-21.log`](evidence/verify-2026-12-21.log)).
Nenhum arquivo de guia externo é usado em tempo de build nem de execução.

## Línguas e revisão

- `pt-BR` é a língua de referência; `en-US` foi escrita junto com ela.
- As outras oito línguas foram geradas por tradução automática em lote a partir
  do inglês e passaram por uma revisão de consistência com glossário próprio:
  nomes de lugares, salas, itens e personagens foram normalizados para bater
  com `loc.*.name`, `item.*.name` e com os nomes usados no roteiro (por exemplo
  `Aries`, `Virgil`, `Everett`, `Young Ghost`; títulos como "O Homem de Vapor" e
  "Alfaiate" foram traduzidos em cada língua).
- Para a tela do Guia foram acrescentadas 14 chaves `ui.*` (navegação do mapa,
  aviso de spoiler, ligações, pontos de interesse etc.) traduzidas nas 10
  línguas; na revisão foram corrigidos termos que a tradução automática
  resolveu literalmente, entre eles `ui.sideCases` ("Maletas laterales" →
  "Casos secundarios", "Valises latérales" → "Affaires annexes", "Nebenkoffer" →
  "Nebenaufgaben", "Valigie laterali" → "Casi secondari"), `ui.legend.other`
  ("Outro aereo/avião" → "Outro mundo/異界"), `ui.legend.underground` em
  italiano ("Metropolitana" → "Sotterraneo"), `ui.located`, `ui.reset`,
  `ui.guideSource` e `ui.rewardPounds` (marcador de libras `£{n}` no chinês). O
  validador confirma cobertura total (430 chaves × 10 línguas).
- A tela do Guia foi renderizada e conferida nas 10 línguas no `--smoke`
  (incluindo japonês, coreano e chinês simplificado/tradicional): os glifos CJK
  usam a mesma pilha de fontes do launcher (UI + MS Gothic/Yu Gothic/Malgun no
  Windows, Noto CJK no Linux), com quebra por largura e rolagem, sem clipping de
  acentos. As capturas estão em `screenshots/`.

## Capturas

| | |
| --- | --- |
| ![Roteiro em pt-BR](screenshots/ui-guide-pt-BR-walkthrough.png) | ![Itens perdidos em pt-BR](screenshots/ui-guide-pt-BR-lost.png) |
| Roteiro (pt-BR) | Itens perdidos (pt-BR) |
| ![Mapa em pt-BR](screenshots/ui-guide-pt-BR-map.png) | ![Mapa em inglês](screenshots/ui-guide-en-US-map.png) |
| Mapa (pt-BR) | Mapa (en-US) |
| ![Mapa em japonês](screenshots/ui-guide-ja-JP-map.png) | ![Roteiro em japonês](screenshots/ui-guide-ja-JP-walkthrough.png) |
| Mapa (ja-JP) | Roteiro (ja-JP) |
| ![Mapa em chinês simplificado](screenshots/ui-guide-zh-CN-map.png) | ![Roteiro em chinês tradicional](screenshots/ui-guide-zh-TW-walkthrough.png) |
| Mapa (zh-CN) | Roteiro (zh-TW) |
| ![Mapa em coreano](screenshots/ui-guide-ko-KR-map.png) | ![Roteiro em alemão](screenshots/ui-guide-de-DE-walkthrough.png) |
| Mapa (ko-KR) | Roteiro (de-DE) |

## Editar o guia

- Texto novo em pt-BR: adicione a chave em `locales/pt-BR.json`, use-a em
  `guide.json` (ou em outra chave) e replique em `en-US`; depois rode o
  validador — ele lista todas as chaves que faltam nas outras línguas.
- Ao acrescentar um lugar, item ou passo, use `tools/guide_validate.py` para
  conferir se todos os IDs referenciados existem.
- Registre em `verification.md` qualquer mudança feita por causa de observação
  no jogo real (com a evidência).

## Limites conhecidos

- O mapa é esquemático: as ligações (`edges`) ajudam a ler a cidade, mas no jogo
  a navegação é feita pelo menu de lugares. `qa-observed.json` anota que o
  contador de mapa em RAM ficou em 0 no Prólogo; coordenadas de tela por área
  ainda não foram levantadas.
- Os nomes de algumas salas usam o rótulo curto do jogo (`gameLabel`) como
  referência; quando o jogo não mostra placa, o nome é descritivo do projeto.
- O roteiro não resume o texto das cenas nem diálogos: só objetivos, lugares,
  itens e chefes, para não redistribuir dados do disco.
- Oito `pickups` usam `location: ""` porque a fonte não fixa a sala: os seis
  itens do telhado do cap. 9 e dois itens do cap. 15 (bala de canhão na estação
  de metrô e espelho da verdade na entrada da fábrica). A interface trata
  `location` vazio como "área do capítulo" (mostra o capítulo no lugar do local,
  sem destaque no mapa).
- Recompensas de casos paralelos e valores em libras vêm da conferência com o
  guia de referência (ver `verification.md`); os nomes de itens em pt-BR seguem
  o que o jogo mostra em pt-BR quando observado (ex.: `Tralha`, `Martelo do Mestre`).
