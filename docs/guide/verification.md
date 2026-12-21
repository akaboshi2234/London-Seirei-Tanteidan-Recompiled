# Conferência do guia contra fontes externas

Nosso guia foi escrito com palavras próprias e dados do próprio jogo. Os guias
públicos abaixo foram consultados **apenas para conferir** se faltava algo ou se
algum passo estava errado; nenhum trecho, imagem ou mapa deles foi copiado para o
repositório.

## Fontes usadas na conferência

| Fonte | Uso |
| --- | --- |
| Cartões de título do disco original (`T/00T.TIM` … `T/19T.TIM`) | Ler os 20 títulos oficiais capítulo a capítulo (ver `evidence/chapter-title-cards.tsv`, com SHA-256 de cada arquivo; as imagens não são redistribuídas). |
| Build recompilado rodando de verdade (`--verify` com o BIN real) | Confirmar que o jogo sobe o Prólogo, renderiza a tela de título e passa pelos testes de runtime (ver `evidence/verify-2026-12-21.log` e `evidence/game-title-screen-2026-12-21.png`). |
| `qa-observed.json` (worker de QA, jogatina pt-BR) | Nomes de áreas e itens como aparecem no jogo em pt-BR (ex.: placa "Viela"/menu "Beco"; "Tralha"; "Martelo do Mestre"; cartão do Prólogo em inglês). |
| `tools/locations.pt-BR.json` | Rótulos curtos do jogo em pt-BR usados em `gameLabel`. |
| GameFAQs: walkthrough, lost-items-list e map (faqs/80841, map/19199) | Conferência de capítulos, itens perdidos, recompensas de casos paralelos e topologia do mapa. Acesso via renderização da página; texto só lido. |
| Walkthrough japonês de referência (nofunomono, base do guia do GameFAQs) | Conferência dos itens no chão e dos itens encontrados dentro das áreas (o equivalente japonês foi usado para desempatar erros de tradução do texto em inglês). |

## Capítulos (0–19)

Todos os 20 títulos foram lidos nos cartões do disco. O guia público (GameFAQs)
segue os mesmos 20 capítulos e os mesmos nomes em japonês; nossa tradução pt-BR
é própria.

| # | Título no cartão (JP) | Título no GameFAQs (EN) | Nosso título (pt-BR) | Situação |
| --- | --- | --- | --- | --- |
| 0 | 少年探偵の誕生 | The birth of a detective boy (Prologue) | Prólogo — O nascimento do detetive-mirim | Confere (título do cartão no build pt-BR aparece em inglês: "Prologue / The Birth of the Boy Detective", achado de QA) |
| 1 | 怪人からの挑戦状 | A letter of challenge from a Man of Mystery | Capítulo 1 — A carta de desafio do Homem Misterioso | Confere |
| 2 | 倫敦の笛吹き男 | The Pied Piper of London | Capítulo 2 — O flautista de Londres | Confere |
| 3 | 怪人の復活 | The Man of Mystery's Resurrection | Capítulo 3 — O retorno do Homem Misterioso | Confere |
| 4 | 万博の呪い | The Curse of the Exhibition | Capítulo 4 — A maldição da Grande Exposição | Confere |
| 5 | ラットキングと6匹のネズミ | The Rat King and the Six Mice | Capítulo 5 — O Rei dos Ratos e os seis ratos | Confere |
| 6 | ネコのお祭り | The Cat Festival | Capítulo 6 — O festival dos gatos | Confere |
| 7 | 地下鉄の幽霊事件 | The Underground Ghost Incident | Capítulo 7 — O fantasma do metrô | Confere |
| 8 | 蒸気の中でうごめくもの | The Things Moving Amongst the Steam | Capítulo 8 — O que se agita entre o vapor | Confere |
| 9 | 屋根上の怪人 | The Man of Mystery on the Roof | Capítulo 9 — O Homem Misterioso no telhado | Confere |
| 10 | 虫入りコハク盗難事件 | The Insect in Amber Incident | Capítulo 10 — O roubo do âmbar com inseto | Confere |
| 11 | 精霊たちの集まる場所 | The Place where Spirits Gather | Capítulo 11 — O lugar onde os espíritos se reúnem | Confere |
| 12 | 空の大怪獣P | The Sky Beast Ms P | Capítulo 12 — A megabesta do céu, P | Confere |
| 13 | 先人の残した技術 | Our Predecessor's Techniques | Capítulo 13 — A técnica deixada pelos antepassados | Confere |
| 14 | もうひとつの倫敦 | Another London | Capítulo 14 — A outra Londres | Confere |
| 15 | 倫敦の夕日／植物園の歌声 | London's Sunset / The Singing in the Botanical Gardens | Capítulo 15 — O pôr do sol de Londres / O canto no Jardim Botânico | Confere |
| 16 | 機械仕掛けの魂 | The Mechanical Soul | Capítulo 16 — A alma mecânica | Confere |
| 17 | エヴァレット抹殺計画 | The Plan to Eliminate Everett | Capítulo 17 — O plano para eliminar Everett | Confere (o cartão confirma "エヴァレット抹殺計画"; uma página japonesa de walkthrough traz o título com variação) |
| 18 | 最後の事件 | The Last Incident | Capítulo 18 — O último caso | Confere |
| 19 | 滅び行く世界 | The World heads towards Ruin | Capítulo 19 — O mundo caminhando para a ruína | Confere |

Passos: comparamos os 20 capítulos passo a passo com o roteiro do GameFAQs e
com a fonte japonesa. O conteúdo bate (lugares, ordem dos eventos, chefes,
ingredientes dos casos paralelos). Reescrevemos tudo em passos curtos e
associamos cada passo aos nós do nosso mapa.

## Casos paralelos

O GameFAQs cita 23 casos paralelos; nosso `guide.json` também tem 23
(`sideCases`), com capítulo, recompensa e um resumo próprio de como completar.
Conferem: 1 (cap. 1), 3 (cap. 3), 1 (cap. 6), 2 (cap. 7), 4 (cap. 8), 4 (cap. 9),
1 (cap. 10), 1 (cap. 11), 1 (cap. 12), 3 (cap. 13), 2 (cap. 14).

## Itens perdidos (no chão)

O total e a distribuição por capítulo batem: 43 entradas no nosso guia e 43 no
guia público — cap. 0 (3), 1 (3), 2 (0), 3 (7), 4 (3), 5 (4), 6 (4), 7 (4),
8 (0), 9 (0), 10 (4), 11 (1), 12 (4), 13 (2), 14 (2), 15 (1), 16 (0), 17 (1),
18 (0), 19 (0).

Além disso, o nosso guia traz 57 registros de **itens encontrados dentro das
áreas** (`pickups`), que o guia público não lista (só aparecem no roteiro
japonês, em japonês). Eles ficam separados dos itens de chão para não misturar
as duas coisas.

### Divergências encontradas e corrigidas

| Onde | O que o guia público dizia | O que o jogo/fonte japonesa mostra | O que o nosso guia usa |
| --- | --- | --- | --- |
| Cap. 5, Rua do Governo | "English seal" | たいりょくの刻印 (selo de vitalidade) | Selo da Vitalidade |
| Cap. 10, Salão Principal e Salão dos Dinossauros | "Kai / Chu Clock" (nome quebrado em duas linhas) | かいちゅう時計 = relógio de bolso (o mesmo item do cap. 4) | Relógio de Bolso |
| Cap. 12, Porto e entrada da Expo | "Accented bullet" | なまりの弾 = bala de chumbo (なまり = chumbo; "accent" é outro sentido de なまり) | Balas de Chumbo |
| Cap. 12, Porto | "Giant sea bream" | 巨大フナムシ = tatuzinho-do-mar gigante (フナムシ é o crustáceo de praia, não o peixe タイ) | Tatuzinho-do-Mar Gigante |
| Cap. 14, Pensões Velhas | "Kicken pot" | きけんなツボ = pote perigoso | Pote Perigoso |
| Cap. 15, Casas da Colina | "Lollipop" | かしのぼう (do japonês; mantido como pirulito, com nota) | Pirulito |
| Cap. 8, caso "A religião estranha" | "você recebe £500 por ouvir a pregação" | 500￡払う = **pagar** £500 ao culto | "Ouça a pregação… doe £500 ao culto" (recompensa sem libras) |
| Cap. 1, pedra verdadeira | "Aries gives you the real stone" | A fonte japonesa nomeia アイヴォリー (Ivory) para quem entrega a pedra e アリエス (Aries) para a garota que sai; a tradução pt-BR do jogo usa "Quarto Aries" | Mantemos "Aries" (nome usado pelo jogo/localização) e registramos a diferença |
| Mapas: agências | Um único nó "Detective Agency Office" | No jogo há dois lugares distintos: 探偵事務所 (Agência de Everett) e 探偵協会 (Associação de Detetives) | Dois nós: `agency` e `assoc` |

### Coisas que o guia público não tinha

- Nomes de salas e interiores (o mapa público só tem 23 lugares de superfície):
  nosso mapa tem 61 nós (27 de superfície/subterrâneo/outro plano + 34 salas e
  subáreas), usando os rótulos curtos do próprio jogo quando existem.
- Itens de área (`pickups`), estações de metrô e pontos de interesse (padaria,
  balcão de casos, alfaiate, banco etc.).
- Aviso do alfaiate: o guia público só diz que o alfaiate deixa de vender depois
  do cap. 17; isso virou a dica `chapter.17.tip`.

## Mapa

| Aspecto | GameFAQs (referência) | Nosso guia |
| --- | --- | --- |
| Lugares rotulados | 23 | 27 nós externos + 34 salas/subáreas = 61 |
| Junções sem rótulo | 4 círculos | Viraram nós com nome (ex.: `clothesline`, ligação `pub-hill`–`big-steam`) |
| Arestas | 28 | 38 (inclui ligações com esgoto, Mundo dos Espíritos, banco e Agência de Vapor) |
| Coordenadas | desenho à mão | `x`/`y` esquemáticos no canvas 1000×700, definidos pelo projeto |
| Metrô | não mostra | 5 estações (`metro`) com linhas (`metroEdges`) |
| POIs | não mostra | 8 (`pois`) |

Conferimos a topologia de superfície com o mapa público e mantivemos as ligações
principais (cemitério → estrada → ruínas → casas da colina → rua residencial →
comercial; parque → hotel Hyde Park → rua da diversão; beco ↔ antiquário ↔ rua
residencial; rua comercial → agência; ciclo rua da diversão/Chinatown/obras/
grande caldeira/pub da colina). As diferenças são só de nomenclatura e de
detalhamento; o desenho é nosso e não usa a imagem de referência.

## Observações de QA (jogatina pt-BR)

O arquivo `qa-observed.json` (worker de QA, harness `qa_play`) registrou:

- Cap. 0: placa da área "Esgoto" e "Viela" (menu "Esgoto" e "Beco"); cartão de
  título do Prólogo aparece em inglês no build pt-BR ("Prologue / The Birth of
  the Boy Detective") — achado de tradução, fora do escopo desta tarefa de dados.
- Itens encontrados no Prólogo aparecem em pt-BR como "Tralha" e "Martelo do
  Mestre"; alinhamos `item.junk.name` e `item.mastersHammer.name` para esses
  nomes (antes eram "Sucata" e "Martelo do Chefe").
- O jogo recusa salvar no Prólogo ("Não pode salvar no prólogo.").
- Sem coordenadas numéricas de mapa no Prólogo (contador de mapa em RAM = 0);
  por isso as coordenadas do nosso mapa são esquemáticas.

## Evidências

- `evidence/chapter-title-cards.tsv`: título lido de cada um dos 20 cartões do
  disco + SHA-256 e tamanho do arquivo original.
- `evidence/verify-2026-12-21.log`: saída do `LondonRecompiled --verify` rodado
  com o disco original (sobe o Prólogo, testa runtime, saves, rewind, música).
- `evidence/game-title-screen-2026-12-21.png`: quadro do jogo real rodando no
  build (tela de título).
- `evidence/launcher-chapters-2026-12-21.png`: página de capítulos do launcher
  no teste `--verify`.
- `qa-observed.json`: observações da jogatina pt-BR (fonte externa a esta tarefa,
  mantida como está).

## Interface do guia no launcher

A tela do Guia (`src/launcher/guide.inc`) foi verificada em 2026-12-21 sobre os
dados deste diretório, sem nenhuma fonte externa:

- `python3 tools/guide_validate.py` → `PASS guide: 430 keys x 10 locales,
  20 chapters, 23 side cases, 43 lost items, 57 area pickups, 61 map nodes,
  38 map edges`.
- `LondonRecompiled --smoke` (build Linux, drivers dummy) → todas as linhas
  `PASS`, incluindo `PASS guide data: 20 chapters, 43 lost items, 57 area
  pickups, 61 map nodes, 38 edges, 8 POIs`, `PASS guide locales: 430 keys x 10
  languages, font glyphs incl. CJK`, `PASS guide UI: walkthrough, lost items
  and map rendered in 10 languages; progress saved in profile` e os testes de
  gamepad/cliques que agora percorrem a página Guia. O teste confere ainda o
  bloqueio de spoiler, a busca com dobra de acentos (`relogio` → "Relógio de
  Bolso") e a persistência de `guide.chapter`, `guide.spoilers` e `guide.found`
  no perfil.
- `LondonRecompiled --verify` (com o disco original) → exit 0, todos os PASS
  (o guia não interfere no boot, saves, replay ou música).
- Capturas das 10 línguas em `screenshots/` (geradas pelo smoke em
  `generated/ui-guide-<lang>-*.bmp`): roteiro, itens perdidos e mapa, incluindo
  japonês, coreano, chinês simplificado e tradicional, sem glifos faltando nem
  clipping de acentos.
- Revisão das traduções de interface: 14 chaves `ui.*` novas nas 10 línguas e
  correção de termos literais da tradução automática (`ui.sideCases`,
  `ui.legend.other`, `ui.legend.underground` em it-IT, `ui.located`,
  `ui.reset`, `ui.rewardPounds`, `ui.guideSource`, entre outros).
- O `ui.legend.underground` em pt-BR foi conferido contra o mapa: o nó do
  esgoto usa o hexágono laranja da legenda "Subterrâneo"; "Outro plano" é o
  losango roxo do Mundo dos Espíritos.
- Divergência de nomes apontada pelo QA pt-BR (ficha em `docs/QA-PTBR.md`,
  achado 3): o jogo mostra "Viela"/"Esgoto" nas placas do Prólogo, enquanto os
  nós do mapa usam os nomes descritivos `Beco dos Fundos` e `Esgoto
  Subterrâneo` (o campo `gameLabel` guarda "Beco"/"Esgoto"). Os nomes do mapa
  não foram alterados aqui; ficam para a QA de conteúdo do guia (t_923a7b3f)
  decidir se padroniza com o jogo.
