# Guia de Londres (registro de inimigos)

A página **Guia de Londres** no launcher registra os inimigos que o jogador
enfrenta, no estilo de uma Pokédex: o primeiro encontro anota nome e sprite com
o status "não derrotado"; a primeira derrota preenche as estatísticas do
inimigo. É só observação: não altera batalha, dificuldade, drops, economia nem
os saves do jogo.

## Escopo e persistência

- O guia é **por perfil**, não por save. Fica em `london-guide.json` na raiz do
  perfil (ao lado de `launcher.json`), com os sprites em `london-guide/spr_<id>.rgba`.
  Sobrevive a reiniciar o launcher/jogo, trocar de save, carregar outro save no
  mesmo perfil e abrir outra janela do jogo. Outro perfil começa vazio.
- Antes de regravar o JSON, o arquivo anterior é copiado para
  `london-guide.json.bak`; se o JSON principal estiver inválido, o loader usa o
  backup. Nenhum arquivo de save/memory card é tocado.
- O guia só grava quando há mudança real: primeiro encontro de uma espécie,
  primeira derrota ou inclusão do sprite. Encontros seguintes da mesma espécie
  não regravam nada e não mexem nas estatísticas já registradas.

## Modelo de dados

`london-guide.json` (schema `london-guide-enemies-v1`, `version: 2`,
`scope: "profile"`):

```json
{
  "schema": "london-guide-enemies-v1",
  "version": 2,
  "scope": "profile",
  "entries": [
    {
      "id": 14, "name": "Punguista",
      "seenAt": 1798071722, "seenChapter": 0,
      "defeated": true, "defeatAt": 1798071730, "defeatChapter": 0,
      "stats": { "hp": 30, "sp": 10, "atk": 18, "def": 5 },
      "spriteW": 38, "spriteH": 81
    }
  ]
}
```

- `id` é a chave estável: o índice da espécie em `BTL/D/MONS.DAT` (1..80).
  Uma entrada por id — variantes do mesmo inimigo que ocupam registros
  diferentes (por exemplo `#019` e `#020`, ambos "Vilão da Seita") continuam
  entradas separadas, distinguidas pelo número `#NNN` na lista.
- `seenAt`/`seenChapter` e `defeatAt`/`defeatChapter` usam o relógio local e o
  capítulo atual do jogo (`0xaa840`: 0 = Prólogo, 1..19 = capítulos).
- `stats` só existe depois da primeira derrota; `defeated` trava a entrada
  (derrotas seguintes não recalculam nem sobrescrevem os valores).
- `spriteW`/`spriteH` descrevem `london-guide/spr_<id>.rgba` (RGBA cru,
  `W*H*4` bytes, borda transparente de 1 px). Se o arquivo faltar ou o tamanho
  não bater, o sprite é descartado e a UI mostra "Sprite não disponível para
  este registro" em vez de placeholder.

## Como o jogo é observado

Tudo é lido da RAM e do disco originais; nada é escrito na máquina emulada.

| O quê | Onde | Como |
| --- | --- | --- |
| Modo de batalha | `0xaa85c` == 6 | um dos modos já usados pelo host (battle speed) |
| Registros de monstros da batalha | `0xbe3b0`, 8 × 84 B | cópias de `MONS.DAT`; compara os bytes 20..83 com o registro original antes de aceitar |
| Inimigo ativo | `0xb5d18` | id u16 em `+20`, HP s16 em `+30` (mesma unidade inimiga usada no teste de velocidade de batalha) |
| Nome | `BTL/D/MONS.DAT` | nome traduzido do pacote pt-BR (`ptPkg`), com fallback CP932; se não houver, "Inimigo #id" |
| Stats | `BTL/D/MONS.DAT`, registro 84 B | HP u16 `+24`, SP u16 `+26`, ATK u8 `+44`, DEF u8 `+52` |

- **Primeiro encontro**: no primeiro quadro em modo 6 em que a espécie aparece
  nos registros da batalha ou no inimigo ativo, cria a entrada com nome, sprite
  (se capturado) e status "não derrotado". Não exige stats.
- **Primeira derrota**: quando o HP do inimigo ativo chega a `<= 0` (ou a
  batalha termina logo depois disso com o HP ainda em `<= 0`), marca
  `defeated` e lê as stats uma única vez do `MONS.DAT` original.
- **Campos ausentes**: `MONS.DAT` não traz um campo de velocidade utilizável
  nesse registro; a UI mostra "Velocidade — não disponível" em vez de inventar
  um valor. SP é o máximo de SP da espécie e é exibido junto de HP/ATQ/DEF.
- **Sprite**: ao abrir `BTL/D/MONS.DAT`, o observador arma a captura; o próximo
  TIM lido diretamente do arquivo `SC.` (leitura de CD do próprio jogo) é
  decodificado (4 bpp ou 8 bpp). Para ter sempre um representante estável, é
  escolhido o maior componente opaco conexo que caiba em 160×180, com
  preferência para os que não encostam na borda do atlas (empate: mais acima,
  depois mais à esquerda), recortado com borda transparente de 1 px. Foi o que
  produziu o Punguista real de 38×81 no encontro do Prólogo.
  Limitação: se a espécie não disparar essa leitura (por exemplo, um save
  carregado direto no meio da batalha), a entrada fica sem sprite e a UI avisa.

## Interface

- Página **"Guia de Londres"** no menu do launcher (fica ao lado de Opções,
  Capítulos etc.). Todo o texto está em `locales/pt-BR.json` (29 chaves
  `guide*`); `en-US.json` tem as mesmas chaves para paridade. Os demais idiomas
  caem no fallback em inglês, como as demais chaves ainda não traduzidas do
  launcher.
- Barra de busca (ignora acentos e maiúsculas, procura por nome ou número) e
  filtros **Todos / Vistos / Não vistos / Derrotados**.
- Lista com 4 linhas visíveis por vez e rolagem própria; cada linha mostra
  `#NNN nome — status` (ou `??? — Não visto`).
- Detalhe: sprite real, nome, número, status, "Primeiro encontro" e "Primeira
  derrota" (capítulo + data/hora) e, após a derrota, "Estatísticas (primeira
  derrota)" em duas colunas (HP/SP, Ataque/Defesa, Velocidade) — ou uma coluna
  em janelas estreitas. Textos longos usam quebra de linha; nada vaza.
- Sem overlay dentro da janela do jogo nesta versão: o acesso é pela página do
  launcher. O registro em si continua acontecendo enquanto o jogo roda, então
  ao voltar ao launcher o guia já está atualizado.

## Verificação

Harness de QA (perfil privado, disco original): `guia-qa/guide_full_qa.py`
(`enc`, `fight`, `reload`, `profileB`). Resultados reais:

- **Primeiro encontro sem derrota** (`p22_backcentre`, andando até a padaria):
  batalha entra em modo 6 no tick 232; JSON com 1 entrada `id=14 Punguista`,
  `defeated=false`, sem `stats`, `spriteW=38 spriteH=81` e `spr_14.rgba` com
  12.312 bytes.
- **Reencontro antes da derrota** (novo processo): continua 1 entrada, mesmo
  `seenAt`, sem stats.
- **Primeira derrota**: vitória no mesmo combate; `defeated=true`,
  `stats={hp:30, sp:10, atk:18, def:5}`, sprite mantido, `london-guide.json.bak`
  guardando o estado anterior (não derrotado).
- **Reload/restart**: carregar o save pós-batalha e reiniciar o harness deixa o
  JSON byte a byte igual. Segundo encontro da mesma espécie (`p24_battle`) não
  duplica nem altera stats.
- **Novo save no mesmo perfil**: carregar outro save do Prólogo mantém o guia.
- **Outro perfil**: perfil novo com `pro_battle_probe` registra só `id=3 Gato de
  Rua` (`hp 15, sp 0, atk 17, def 5`, derrota detectada por HP<=0, sem sprite
  porque o save já estava no meio da batalha); não enxerga o Punguista do
  perfil A.
- **Launcher** (`LondonRecompiled --smoke`): `PASS London Guide page (1 entries
  in profile)` e todos os demais testes passam (exit 0); a página é capturada
  em pt-BR em `generated/ui-guide-*.bmp`. Página com perfil vazio também passa
  (0 entries).
- Prints finais em `~/.hermes/bug-reports/london/gui-londres/` (menu, detalhe
  ampliado, filtros e menu principal).

Sem overhead relevante: a observação só roda nos quadros de batalha (modo 6),
com laços fixos de 8 registros e comparação de 64 bytes; nomes/tabela são
carregados uma vez e só há I/O de disco na abertura do `MONS.DAT` e quando o
guia muda. A UI do guia só é desenhada quando a página está aberta.
