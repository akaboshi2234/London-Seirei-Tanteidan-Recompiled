# QA pt-BR — diário de testes da jogabilidade e da tradução

Task: `t_f3f04058` (London — QA pt-BR). Documento privado de acompanhamento: registra o que
já foi coberto em jogo, como reproduzir, os achados (cada um vira tarefa no kanban) e o que
ainda falta.

## Ambiente

- Build de desenvolvimento `linux-port` (`build-linux/play`), executado a partir de uma cópia
  privada em `~/.hermes/cache/scratch/qa-london/play` com o pacote pt-BR do acervo
  (`~/projetos/lst-ptbr/translations/pt-BR`: 8.220 linhas) + `menus.json` (82 textos) do repo.
- Harness determinístico: `qa_play` (em `~/.hermes/cache/scratch/qa-london/qa_play.cpp`),
  compilado no lugar de `host.cpp` contra os objetos do launcher. Ele dirige o jogo pelo
  mesmo `dispatch("playTick", ...)` usado pela UI: máscara de botões por quadro, captura do
  RGB 320x240 (PPM/PNG), texto ativo do balão (`ptActiveDialogueBlock` + faixas
  `ptPatchedRanges`) e gravação de cada texto aplicado na RAM em `patched.tsv`.
- Perfil descartável (`LONDON_TEST_ROOT=.../qa-london/profile`, `disc.iso` -> cópia privada de
  `original.iso`), `game-language.txt = pt-BR`. Saves: slots 1 e 4 do perfil de teste.
- Mapa de botões do jogo (confirmado no `masks[]` do launcher): ○=0x20 (confirmar/falar),
  ×=0x40 (cancelar), △=0x10 (menu), □=0x80, ↑=0x1000, ↓=0x4000, ←=0x8000, →=0x2000,
  Start=0x800, Select=0x100, L1=0x4, R1=0x8, L2=0x1, R2=0x2.

## Cobertura desta rodada

### Jogo (jogado de fato, em pt-BR)

| Área | O que foi feito | Resultado |
|---|---|---|
| Abertura | boot → logos → título → Prólogo (cap. 0), ~3.500 quadros | narração de abertura em pt-BR ("Londres, século XIX..."), 3 blocos de narração; texto correto e acentuado |
| Cartão de capítulo | Prólogo | **em inglês** ("Prologue / The Birth of the Boy Detective") — achado 1 |
| Campo (Prólogo) | andar em 4 direções, falar com NPCs (○), menu (△) | campo "Viela" (beco) e "Esgoto"; 9 NPCs/diálogos pt-BR lidos via RAM |
| Menu principal | △ abre; 4 ícones com ajuda | "Ver status", "Usar itens", "Equipar", "Salvar jogo" (todos pt-BR; conferido em zoom: "Usar itens", não "items") |
| Diálogos | ~25 balões lidos | pt-BR com acentos aplicados por glifos (ã, é, ç, ê, á, í, ó, ú) |
| Itens / dinheiro | "Achou 5 libras.", "Você encontrou: Tralha.", "Ganhou pão." | mensagens do sistema em pt-BR |
| Salvar no prólogo | string residente | "Não pode salvar no prólogo." (bloqueio correto no cap. 0) |

### Pacote de tradução (varredura estática de todo o acervo)

- 8.220 linhas em `lines.json`; 0 acima de 280 px de largura (limite do runtime); 0 com
  espaços duplicados; 8 entradas com mais de 5 linhas (7 são listas de menu, 3 de narração
  com 6 linhas — conferir em tela).
- Nomes/termos próprios consistentes no acervo: Aries (17), Spectre (10), Everett (15),
  Miniprio (51; nunca "Mini Prio"), Sol Artificial (12), Young Ghost (17), Marca de Força
  (13), Assoc. de Detetives (19).
- Nomes de lugar misturam idioma entre superfícies (achado 2).

## Achados

### 1. [Tradução · imagem] Cartão de título do Prólogo em inglês (severidade: média)
- O cartão `T/00T.TIM` (Prólogo) aparece como **"Prologue — The Birth of the Boy Detective"**,
  em inglês, logo depois de o jogo já estar todo em pt-BR (abertura e menus).
- Evidência: `out/boot/boot_520.png` (cópia privada em
  `~/.hermes/cache/scratch/qa-london/out/boot/boot_520.png`).
- Provável efeito em todos os 20 cartões de capítulo (mesma família de arte). Relacionado à
  tarefa já aberta `t_ab251108` (textos em imagens e cenas), que segue sem execução.
- Encaminhamento: tarefa de tradução (arte) com a lista de cartões e evidência.

### 2. [Tradução · menus vs diálogos] Nomes de lugar divergem entre o menu de destino e os diálogos (severidade: baixa)
- O menu "Aonde vamos?" (`translations/pt-BR/menus.json`, id `a1.../531496` etc.) traz
  **"Bairro Chinês"** e **"Vapor Gigante"**; os diálogos do acervo usam **"Chinatown"**
  (25 linhas) e **"Giant Steam"/"Steam"** (11 + 6 linhas). "Associação de Detetives" no menu
  contra "Assoc. de Detetives" nos diálogos (19).
- Evidência: `tools/locations.pt-BR.json` (rótulos curtos: "China", "Beco", "Cem.", "Lazer",
  "Obras", ...) contra `lines.json`.
- Encaminhamento: tarefa de tradução para padronizar (ou documentar a diferença
  etiqueta curtíssima × nome falado).

### 3. [Guia · divergência] Rótulo do mapa vs. nome exibido no jogo (severidade: baixa)
- O guia (`docs/guide/guide.json`, `loc.back-alley.name`) chama a área de **"Beco dos
  Fundos"**; no jogo a placa que aparece ao entrar é **"Viela"** (bloco S/00) e o rótulo
  curto do menu é **"Beco"**. `loc.sewer.name` = "Esgoto Subterrâneo" contra "Esgoto" na
  placa.
- Encaminhamento: comentário no cartão do guia (`t_8423b76f`) e registro em
  `docs/guide/qa-observed.json`.

## O que ainda falta (prioridade)

1. Prólogo até o fim (pão na padaria, ladrão/batalha, Everett) e conferir batalha em pt-BR.
2. Capítulos 1..19 e 23 subcasos: sem snapshots reais de capítulo no perfil de teste, só é
   possível saltar capítulos com saves obtidos jogando; falta um meio determinístico de
   chegar a cada capítulo (ver proposta abaixo).
3. Menus restantes em jogo: status, equipar, itens, loja, salvar/carregar, autosave,
   replay de capítulo, rewind/acelerar (F2/F3) e launcher (páginas e diálogos).
4. Batalhas: janelas de resultado (EXP/nível/habilidade) e menu de batalha em pt-BR.
5. Textos em imagens (placas, cartões de capítulo, logos) e artworks.
6. Guia: itens perdidos e mapa do jogo real (ver `docs/guide/qa-observed.json`).

## Proposta para cobrir 1..19 rapidamente

- Gerar `chapters/<n>/quick.lstr` reais dirigindo o jogo (harness) até a transição de cada
  capítulo e salvar o snapshot (o próprio `host.cpp` já grava `saveChapterStart`), ou
  capturar saves de capítulo de uma partida completa e distribuí-los no perfil de teste.
- Com snapshots reais, o replay de capítulo do launcher vira o atalho determinístico para
  abrir cada capítulo em pt-BR e fazer a varredura de telas.
