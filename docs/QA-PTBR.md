# QA pt-BR — diário de testes da jogabilidade e da tradução

Task: `t_f3f04058` (London — QA pt-BR). Documento privado de acompanhamento: registra o que
já foi coberto em jogo, como reproduzir, os achados (cada um vira tarefa no kanban) e o que
ainda falta.

## Ambiente

- Build de desenvolvimento `linux-port` (`build-linux/play`), executado a partir de uma cópia
  privada em `~/.hermes/cache/scratch/qa-london/play` com o pacote pt-BR do acervo
  (`~/projetos/lst-ptbr/translations/pt-BR`, 8.653 linhas na revisão do worker de tradução)
  + `menus.json` (82 textos) do repo.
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
- Para ler texto pequeno: aumento 6x–8x por `crop.py` antes de conferir a grafia. Em 2x–3x a
  fonte de pixel engana (ex.: "itens" parece "items", "chegou ao" parece "chego au").

## Cobertura desta rodada

### Jogo (jogado de fato, em pt-BR)

| Área | O que foi feito | Resultado |
|---|---|---|
| Abertura | boot → logos → título → Prólogo (cap. 0), ~3.500 quadros | narração de abertura em pt-BR ("Londres, século XIX..."), 3 blocos; texto correto e acentuado |
| Cartão de capítulo | Prólogo | **em inglês** ("Prologue / The Birth of the Boy Detective") — achado 1 |
| Campo (Prólogo) | andar em 4 direções, falar com NPCs (encostando), menu (△) | área "Viela" (beco) e "Esgoto"; 9 NPCs/diálogos pt-BR lidos via RAM |
| Diálogos | ~25 balões lidos (inclusive bolha flutuante "O que quer?") | pt-BR com acentos aplicados por glifos (ã, é, ç, ê, á, í, ó, ú) |
| Menu principal | △ abre; 4 ícones com ajuda | "Ver status", "Usar itens", "Equipar", "Salvar jogo" (conferido em zoom 6x: "Usar itens", não "items") |
| Salvar no prólogo | "Salvar jogo" (↓ + ○) | mensagem "Não pode salvar no prólogo." (acentos corrigidos em 1x por `t_4db592f6`; ver achado 4) |
| Itens / dinheiro | "Achou 5 libras.", "Você encontrou: Tralha.", "Você encontrou: Martelo do Mestre.", "Ganhou pão." | mensagens do sistema em pt-BR |
| Batalha (janelas de resultado) | `tools/dev/test_battle.cpp` na cópia privada (vitória, EXP, nível, habilidade) | "Vitória!", "Lad ganhou 6 EXP!", "Lad chegou ao nível 4!", "\"Tiro à Distância\" ficou mais forte!" — hex e tela conferem, acentos í/à/â/ç sem corte |
| Cenário (arte) | fachada da padaria nos quadros do teste de batalha | letreiro "BACK street" / "DUSTBIN" em inglês — achado 1 |

### Pacote de tradução (varredura estática de todo o acervo)

- 8.220 linhas em `lines.json` na abertura da rodada (o worker de tradução `t_2f97cc3e`
  fechou em 8.653 linhas, 249 registros corrigidos, 112 conflitos → 0, cobertura publicada
  8.545/13.915 IDs = 61,4%): 0 acima de 280 px de largura, 0 com espaços duplicados, 8
  entradas com mais de 5 linhas (7 são listas de menu; 3 narrações com 6 linhas).
- Nomes/termos próprios consistentes no acervo: Aries (17), Spectre (10), Everett (15),
  Miniprio (51; nunca "Mini Prio"), Sol Artificial (12), Young Ghost (17), Marca de Força
  (13), Assoc. de Detetives (19), Vapor Gigante ×2 nos diálogos.
- Única divergência de nome achada: "Chinatown" (25 linhas de diálogo) × "Bairro Chinês"
  (1 linha de menu) — achado 2.
- Launcher `locales/pt-BR.json` (184 chaves): sem inglês vazando (só "Volume" e "Start",
  legítimos).

### Guia consolidado (recebido do worker `t_8423b76f`, commit 54dd72f)

- `docs/guide/guide.json` (20 capítulos, 23 subcasos, 43 itens perdidos, 57 pickups, mapa de
  61 nós) + 10 idiomas. Conferido contra o jogo só no Prólogo: ver achado 3 e
  `docs/guide/qa-observed.json`.

## Achados

### 1. [Tradução · imagem] Cartões de título e letreiros em inglês (severidade: média)
- O cartão `T/00T.TIM` (Prólogo) aparece como **"Prologue — The Birth of the Boy Detective"**,
  em inglês, depois de o jogo já estar todo em pt-BR.
- A arte da padaria tem letreiro **"BACK street"** e **"DUSTBIN"** em inglês.
- Evidência: `~/.hermes/bug-reports/london/qa-t_f3f04058/ch00-title-card-en.png` (cartão),
  `.../battle-levelup-pt.png` (letreiro "BACK street / DUSTBIN" ao fundo).
- Provável efeito em todos os 20 cartões `T/xxT.TIM`. Relacionado a `t_ab251108` (textos em
  imagens e cenas), ainda em `todo`.
- Encaminhamento: tarefa de tradução/arte (lista de TIMs + evidência).

### 2. [Tradução · menus vs diálogos] "Chinatown" × "Bairro Chinês" (severidade: baixa)
- O menu de destino é um bloco de texto de `lines.json` (id `e007d210`):
  "Aonde vamos?\nMetrô\nPrefeitura\nVapor Gigante\nBairro Chinês\nAssociação de Detetives\n
  Espere".
- Nos diálogos o mesmo lugar aparece 25 vezes como **"Chinatown"** (e "Assoc. de Detetives"
  19 vezes contra "Associação de Detetives" no menu). "Vapor Gigante" está alinhado nos dois
  (2 linhas de diálogo + menu).
- Ainda presente depois da revisão do worker de tradução (`lines.json` em `lst-ptbr`).
- Encaminhamento: tarefa de tradução (escolher um nome e alinhar; sugestão: manter
  "Chinatown" nos diálogos e "China"/"Chinatown" no menu, ou "Bairro Chinês" em ambos).

### 3. [Guia · divergência] Rótulo do mapa vs. nome exibido no jogo (severidade: baixa)
- O guia chama a área de **"Beco dos Fundos"** (`loc.back-alley.name`); no jogo a placa que
  aparece ao entrar é **"Viela"** (bloco S/00) e o rótulo curto do menu é **"Beco"**.
- `loc.sewer.name` = "Esgoto Subterrâneo" contra "Esgoto" na placa e "Boca do esgoto" no
  menu.
- Encaminhamento: comentário em `t_923a7b3f` (QA do guia) e registro em
  `docs/guide/qa-observed.json`.

### 4. [Tradução · render] Acento colado à letra no menu residente (severidade: baixa)
- Em "Não pode salvar no prólogo." o "ó" (código de acento do pacote) encosta na letra e, em
  3x, a palavra é lida como "pr'dogo"; o "ã" de "Não" fica comprimido.
- Em zoom 7x a grafia está correta (á/ó/ã/ç certos), então é qualidade de glifo do pack
  (12 linhas) no tamanho do menu, não erro de tradução.
- Encaminhamento: tarefa de tradução/render (ajustar linhas do glifo ou base do acento).
- **Corrigido em `t_4db592f6`**: os glifos acentuados agora são compostos a partir da própria
  letra do FNT (base ASCII correta → avanço de 5 px em vez de 4 px) com o acento em duas linhas
  (0-1) e respiro na linha 2. Conferido em 1x no `qa_play` com o mesmo save: "Não pode salvar
  no prólogo." legível, sem sobreposição. Evidência em
  `~/.hermes/bug-reports/london/t_4db592f6/compare-old-new-6x.png`.

## Tarefas criadas (gated por esta)

- `t_08286e82` — Tradução: cartões de título dos capítulos e letreiros em inglês (imagens) — achado 1.
- `t_070c04f0` — Tradução: padronizar "Chinatown" × "Bairro Chinês" (menu × diálogos) — achado 2.
- `t_4db592f6` — Tradução: legibilidade dos glifos acentuados no menu residente — achado 4.
- Comentários deixados em `t_923a7b3f` (QA do guia — achado 3) e `t_37500a5b` (QA jogo inteiro — harness e limitações).

## O que ainda falta (prioridade)

1. Prólogo até o fim jogando (pão na padaria, ladrão/batalha em campo, Everett) — a
   exploração por script achou os NPCs e as mensagens de pickup, mas não o gatilho da padaria.
2. Capítulos 1..19 e 23 subcasos: sem snapshots reais de capítulo no perfil de teste não há
   como saltar; precisa de uma partida completa (ou de saves de capítulo) para gerar
   `chapters/<n>/quick.lstr` e então usar o replay do launcher como atalho determinístico.
3. Menus restantes em jogo: status, equipar, itens, loja, salvar/carregar de verdade (em
   capítulo que permita), autosave, replay de capítulo, rewind/acelerar (F2/F3) e launcher
   (páginas, diálogos, guia novo).
4. Textos em imagens (placas, cartões, logos) e artworks.
5. Guia: conferir itens perdidos e mapa contra o jogo real (só o Prólogo foi conferido).

## Proposta para cobrir 1..19 rapidamente

- Gerar `chapters/<n>/quick.lstr` reais dirigindo o jogo (harness) até a transição de cada
  capítulo e salvar o snapshot (o próprio `host.cpp` já grava `saveChapterStart`), ou
  capturar saves de capítulo de uma partida completa e distribuí-los no perfil de teste.
- Com snapshots reais, o replay de capítulo do launcher vira o atalho determinístico para
  abrir cada capítulo em pt-BR e fazer a varredura de telas.

## Rodada 2 — 2026-12-22 — QA pt-BR pós-integração (t_37500a5b)

Ambiente: `linux-port` local `f5813e1` + `243f951` (aviso de IA no launcher; launcher/locales
recompilados e smoke/verify repetidos sobre esse HEAD), sem push. Cópia limpa por
`git archive` em
`~/.hermes/cache/scratch/qa-london/qa2/src`; launcher, `libprogram*.so` e o harness
`qa_play` (o mesmo `dispatch("playTick")` do launcher; comandos new/edition/load/save/
replay/stop/tick/tap/seq/move/wander/shot/state/poke/peek/ramdump/savechap) compilados ali.
Perfil descartável com os 20 snapshots de capítulo (`chapters/0..19`, `chapters.json` com
0..19 liberados para replay). Pacote pt-BR do repositório: 12.418 falas, 12.398 entradas
estáticas, 100 menus, 131 páginas, 690 itens e 794 habilidades.

### Verificações (todas verdes)

- `--verify`: 12.418/12.418 registros casados no disco e pareados ao inglês; 100/100 menus;
  131/131 páginas; todos os PASS de execução.
- `--smoke`: PASS; cobertura publicada 13.826/13.915 IDs (99%; diálogos 99,7%, menus/UI 93,3%,
  itens 100%); `ptCount=12418`.
- `test_script_ui`: PASS S/00 (abertura, escolhas e controles de nome — inclusive os dois
  blocos dinâmicos de S/00@0x54a0/0x64ec mantendo 1 token `0x0F`); 12.398/12.398 entradas
  estáticas trocadas em RAM descartável (zero-fill e trailer `00 0A` preservados).
- `test_results`: 9 janelas de resultado de batalha (vitória, EXP, nível, habilidade) em
  pt-BR, 0 falhas; `test_battle`: exit 0.
- Varredura estática do disco inglês (`S/*`, blocos A2): 80.246 blocos; 79.136 cobertos por
  entradas estáticas; 4 templates dinâmicos de nome (cobertos pelo patch de template com
  token `0x0F`); 28 blocos únicos de créditos/final em `S/19.`/`SSXBASE.` (fora de escopo
  declarado); 1.052 falsos positivos binários. Nenhum bloco de fala/menu traduzível fora do
  pacote.
- Auditoria do acervo (12.561 chaves em `lines.json` + 12.402 capítulos + 100 menus + itens
  + skills): sem inglês residual, sem largura > 280 px fora de páginas/documentos (que têm
  janela própria e são multi-linha por natureza), sem caracteres não codificáveis.
  Termos: "Chinatown" (97; 0 "Bairro Chinês"), "Associação de Detetives" (5; 0 "Assoc. de
  Detetives"), "Specter" (0 "Espectro"/"Spectre").
- `locales/pt-BR.json` (205 chaves): nenhuma chave por traduzir (só "Volume", marcas e nomes
  de teclas/botões).

### Jogo em pt-BR (harness determinístico)

- Os 20 capítulos (0 = Prólogo, 1..19) carregam no replay do capítulo com `rc=0`, sem crash
  nem exceção, ~13 mil quadros por capítulo (andar, falar, abrir/fechar menu).
- Prólogo: narração de abertura em pt-BR com acentos ("Londres, século XIX..." e "Enquanto
  essa esperança nascia, um menino vivia como bem entendia..."); balões de NPC em pt-BR
  ("E aí, garoto?", "Olá, garoto. / Que energia, hein!", "Se mexerem com você, / não chore.",
  "Sai fora!", "Tem algo na / minha cara?", "Cuidado com os / batedores de carteira!",
  "Quer um leite?", "Por aqui tem muito / sem-teto, sabe..."); "Achou 5 libras."; menu (△):
  "Ver status", "Usar itens", "Equipar", "Salvar jogo"; status/equipamento ("Arma 1
  Estilingue Caseiro", "Cab. Chapéu Sujo", "Acess. Broche Simples", "For. 15" etc.); "Itens
  curativos"/"Nenhum item."; salvar no prólogo: "Não pode salvar no prólogo."; opções
  "Não"/"Sim".
- Capítulos 1/4/9/13/14/18/19: aberturas com balões em pt-BR (cap. 4 com escolhas
  "Examinar"/"Não quero"; cap. 13 "Carta de / vilão!", "Pegou: Aviso."; cap. 18 "A gente é /
  aprendiz do sr. / Everett, né?" etc.); 0 balão em inglês/japonês.
- Batalha em campo: o cap. 18 disparou uma batalha (modo 6 → `BATTLE END`) sem crash ou
  softlock.
- Textos aplicados em RAM durante a varredura: 2.995 textos únicos; 0 vazamento de inglês,
  0 estouro de largura/linhas em balões.
- Save pelo menu do jogo no cap. 1 (snapshot carregado como save no slot 1): "Salvar jogo" →
  lista do cartão ("Sem uso") → "Deseja salvar o jogo? Não/Sim" → gravação no cartão emulado
  (`profile/memcards/card1.mcd`, 128 KiB, atualizado).
- Fora de escopo reconfirmado: cartões de título ("Prologue / The Birth of the Boy Detective",
  "Phantom Thief's Challenge / Episode 1") e letreiros de cenário ("BACK street", "DUSTBIN")
  continuam em inglês (imagens/cenas). Créditos/final (`S/19.`/`SSXBASE.`) também.
- Observação (tela de sistema, não é texto do jogo no acervo): ao abrir/gravar no cartão, as
  telas transitórias da biblioteca PS1 do cartão aparecem em inglês ("Checking Memory
  Card...", "Saving data... Please do not remove the Memory Card or turn off the PlayStation
  console."). O texto não existe como bloco A2/CB/CE no disco nem no pacote; a tradução de
  fã não o trata como texto extraído. Registrado, não bloqueia.
- `card eada not exist` (stderr): mensagem de depuração do executável inglês ao não achar o
  arquivo-sonda do cartão; não aparece na tela.

### Achados

- Nenhum bug novo de pt-BR em escopo: 0 vazamento EN/JP em diálogos/menus/batalhas/itens,
  0 crash/softlock, 0 overflow. Itens já tratados nas rodadas anteriores continuam
  confirmados (glifos acentuados, "Chinatown", "Associação de Detetives").

### Limites desta rodada

- A varredura em jogo por capítulo cobre abertura + exploração aleatória/teclas (~13 mil
  quadros) com captura de balões e de todo texto aplicado em RAM; não é uma jogatina
  completa rota a rota até os finais. Falas coletadas no sweep: cap. 0 (89), 4 (49),
  13 (11), 18 (7), 14 (3), 1/9/19 (2 cada); nos demais só a abertura/primeiro mapa foi
  exercitada.
- `README.md` ainda cita "6,020 of 8,061 dialogue lines": atualizar na tarefa de release
  v0.5 (t_2911d89a).
- Evidências privadas (fora do repositório): `~/.hermes/cache/scratch/qa-london/qa2/out/`
  (`verify.log`, `smoke.log`, `test_*.log`, `sweep3/`, `prologue1/`, `narr2/`, `card5/`,
  `audit_package.txt`, `sweep3_analysis.txt`).
