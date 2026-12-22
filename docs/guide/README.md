# Guia do Detetive — dados originais do London Seirei Tanteidan

Este diretório guarda o **guia próprio** do jogo feito para o launcher: roteiro
capítulo a capítulo (Prólogo + Capítulos 1–19), lista de itens perdidos (itens
no chão e itens encontrados nas áreas) e os dados do mapa de Londres.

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
| `locales/pt-BR.json` | Língua de referência (416 chaves, mapa plano chave → texto, igual aos `locales/*.json` do launcher). |
| `locales/<lang>.json` | Traduções para as 10 línguas do launcher: `pt-BR`, `en-US`, `es-ES`, `fr-FR`, `de-DE`, `it-IT`, `ja-JP`, `ko-KR`, `zh-CN`, `zh-TW`. |
| `qa-observed.json` | Observações primárias do worker de QA jogando o build pt-BR (dados de origem, não editados aqui). |
| `evidence/` | Evidências da conferência: log do `--verify` com o jogo real, capturas do launcher/jogo, hashes e leituras dos cartões de título. |
| `verification.md` | Tabela de conferência contra os guias públicos de referência + divergências e correções. |

O validador é [`tools/guide_validate.py`](../../tools/guide_validate.py):

```sh
python3 tools/guide_validate.py
# PASS guide: 416 keys x 10 locales, 20 chapters, 23 side cases, 43 lost items,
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

## Como o launcher deve consumir

1. Escolher a língua ativa (ex.: `pt-BR`) e carregar `docs/guide/locales/<lang>.json`
   (ou o caminho equivalente no pacote) como um mapa plano de strings.
2. Carregar `guide.json`.
3. Renderizar `tr(key)` com as chaves; se uma chave faltar em runtime, cair para
   `pt-BR` (o validador garante que não deve faltar).
4. Abas sugeridas: Roteiro (`ui.tab.walkthrough`), Itens perdidos
   (`ui.tab.lostItems`) e Mapa (`ui.tab.map`). Os `locations` de cada passo e o
   `location` de cada item perdido apontam para ids de `map.nodes` (dá para
   destacar o local no mapa e abrir os detalhes).
5. Progresso (itens marcados como encontrados, capítulo atual) é estado do
   perfil do usuário — o guia em si é somente leitura.

## Línguas e revisão

- `pt-BR` é a língua de referência; `en-US` foi escrita junto com ela.
- As outras oito línguas foram geradas por tradução automática em lote a partir
  do inglês e passaram por uma revisão de consistência com glossário próprio:
  nomes de lugares, salas, itens e personagens foram normalizados para bater
  com `loc.*.name`, `item.*.name` e com os nomes usados no roteiro (por exemplo
  `Aries`, `Virgil`, `Everett`, `Young Ghost`; títulos como "O Homem de Vapor" e
  "Alfaiate" foram traduzidos em cada língua). O validador confirma cobertura
  total (416 chaves × 10 línguas).
- Caracteres CJK estão em UTF-8; o launcher já usa fonte com cobertura CJK nas
  demais páginas (o teste de renderização das 10 línguas na UI do Guia é da
  tarefa de interface `t_f5f33c97`).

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
  de metrô e espelho da verdade na entrada da fábrica). A interface deve tratar
  `location` vazio como "área do capítulo" (sem destaque no mapa).
- Recompensas de casos paralelos e valores em libras vêm da conferência com o
  guia de referência (ver `verification.md`); os nomes de itens em pt-BR seguem
  o que o jogo mostra em pt-BR quando observado (ex.: `Tralha`, `Martelo do Mestre`).
