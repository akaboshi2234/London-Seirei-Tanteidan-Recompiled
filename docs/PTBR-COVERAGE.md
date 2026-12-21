# London — inventário privado de texto visível

O relatório é uma fila de inspeção, **não** uma porcentagem global. Um ID de arte pode conter várias frases ou nenhuma. Uma entrada do executável pode ser interna. Uma tradução de legenda não garante que o jogo a substitui. Nem o pareamento nem a substituição na RAM comprovam a leitura na tela.

## Reprodução (Linux, raiz da árvore de desenvolvimento)

Usar uma cópia privada de `build-linux/play`, com `original.iso`, `generated`, bibliotecas, `locales` e `translations/pt-BR`. Para a sonda sem `LONDON_PORTABLE`, criar em `test-profile/disc.iso` um link para `../original.iso` na cópia. Nunca apontar o perfil para saves pessoais. O diretório de saída também deve ser privado. Não distribuir relatórios brutos, discos, TSV ou imagens.

```bash
umask 077
p=build-linux/map/local
c++ -std=c++20 -Wno-deprecated-declarations -Ivendor -Ivendor/imgui -Ivendor/imgui/backends tools/dev/test_visible_ram.cpp build-linux/CMakeFiles/LondonRecompiled.dir/{src/launcher/*.o,vendor/imgui/*.o,vendor/imgui/backends/*.o} -lSDL3 -o "$p/map_ram"
(cd "$p" && SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./map_ram)
python3 -B tools/dev/visible_text.py --play "$p" --work ../lst-ptbr --output build-linux/map
python3 -B tools/publish_coverage.py          # translations/pt-BR/coverage.json (só contagens)
python3 -B tools/publish_coverage.py --check  # falha se o pacote estiver desatualizado
python3 -B -m unittest discover -s tools/dev -p test_visible.py
python3 -B -m unittest discover -s tools/dev -p test_publish_coverage.py
```

Repetir sempre a sonda antes do relatório, inclusive ao trocar o pacote, pois o TSV é uma captura, não uma consulta ao jogo vivo. Usar `--strict` para retornar 1 com pendências. Para testar outra cópia, trocar `--play` e `--output` juntos. A leitura do clone de trabalho não gera nem reordena índices. Os relatórios desta rodada usam `build-linux/map/local` (jogo com menus) e `build-linux/map/clone` (lotes, sem menus), saídas `build-linux/map/` e `build-linux/map/work/`.

## Contrato dos dados

- `coverage.json`: contagens por grupo para relatórios e para o percentual do launcher (tarefa do launcher consome este arquivo). `dialogos` = dialogue+narration+choices; `menus-ui` = script-ui, páginas, documentos, créditos, recompensa e slots do EXE; `itens-habilidades` = campos DAT; `imagens-cenas` = arte e vídeo (fila de inspeção, **sem percentual** — não são unidades de texto). `translated_ids` é a união de substituições não ambíguas em qualquer cópia de pacote e **não** comprova leitura na tela; `tested_ids` exige captura aprovada. `overall_text.percent` é traduzido/total apenas sobre unidades de texto. Conflitos não contam como traduzidos. Rodada atual: 13.915 IDs de texto, 8.007 traduzidos (57,5%), 112 com conflito, 3.781 fora dos lotes. Este arquivo em `build-linux/map/` é privado; `tools/publish_coverage.py` publica só as contagens em `translations/pt-BR/coverage.json` (schema `london-ptbr-coverage-v1`), lido pelo launcher. Nunca copiar `inventory.jsonl`, `conflicts.json` nem caminhos para o pacote.
- `conflicts.json`: um objeto por ID com conflito (`conflict` em algum pacote). Cada par traz tamanho, `en_hex` do bloco inglês, `en_preview` (controles removidos; hex é a referência) e as traduções concorrentes em `options`. É dado de triagem: **não** escolher automaticamente; a resolução pertence ao trabalho de tradução, sem alterar os índices dos lotes.
- `summary.json`: diretórios dos dois discos por caminho, categorias, IDs sem ocorrência e legendas órfãs. `EXTRA/MANUAL.PDF` e `NOUSE/DMY.` são exclusivos de uma edição. `other-unchanged` não atesta ausência de texto.
- `inventory.jsonl`: um objeto por ID. `locations` liga caminho e deslocamento hexadecimal ao contexto; `indexes` referencia os conjuntos originais. `outside-index` pede triagem separada. O SHA do conteúdo A2 japonês preserva as chaves de tradução; variantes inglesas, cópias em vários capítulos e `SB.` não criam novos IDs. As páginas CB e M/ compartilham chaves, descontado espaço final. `category` é primária; usar `locations` para outras telas. IDs de campos DAT e de candidatos EXE são separados por tipo de fonte.
- `packages.{work,repo,play}`: `subtitle` = chave em lines; `runtime` = correspondência não ambígua para todas as variantes do ID no pacote, não aprovação. `warnings` inclui conflito quando há traduções diferentes para a mesma combinação de tamanho e bytes EN. Não escolher a primeira em silêncio. `widths_px` é triagem com larguras da fonte, 8 W para nome e expansão numérica conservadora. Não modela integralmente colunas, CR, altura ou quebra automática. A lista de avisos vazia não aprova a janela.
- `ram_matches`/`ram_misses` são ocorrências comparáveis da cópia `play`, não IDs. A sonda carrega arquivos individuais em RAM de teste, verifica cabeçalhos e finais e compara os bytes escritos. Não conta blocos conflitantes ou sem tradução como sucesso. Os ganchos de resultado de batalha em `program.cpp` não são entradas de menus e precisam do teste separado.
- `tested` exige imagem em `reviews.json` indexada por ocorrência, `id`, `revision` do pacote, `image` e `sha256` da captura, sem avisos e com correspondência na RAM. Só registrar depois de ler a redação e conferir acentos, controles, variáveis, limites reais e sobreposições. A aprovação não se propaga para outros locais. `video` registra a revisão do mosaico Bandai, não uma tradução. `pending` conserva revisão pendente por ID.

## Escopo e evidências locais

A2 usa tamanho em +4 e `00 0A` no original, não no inglês. CB usa +6 (documentos); CE usa +4 (recompensa e continuar). Os blocos são candidatos, inclusive scripts de depuração; não há prova de alcance de todos. O rastreio de EXE por ilhas de dados e CP932 não é exaustivo. DAT exclui o cabeçalho de nomes e separa campos de ajuda. SM e TP são indexados por setor até a próxima entrada, não por OCR. TIM, SAF, SC e cenários continuam como recursos a inspecionar. Priorizar as artes diferentes entre edições, sem descartar placas idênticas. Não confundir logotipos com instruções. `BANDAI.STR` foi inspecionado em mosaico de 180 quadros da cópia BIN; apenas a marca.

Na abertura, `test_script_ui.cpp capture` verificou escolhas e nomes na RAM. Nos quadros 1400 e 1800, a tinta clara da narração no recorte central do quadro de 320×240 ocupou respectivamente x=82–226/y=89–149 e x=76–242/y=108–129. A inspeção visual das cinco e duas linhas confirmou acentos e ausência de corte. A placa de cenário em inglês permanece para triagem. `test_battle.cpp` exercitou vitória, EXP, nível e habilidade em cinco casos; `results.png` é a montagem privada das janelas. Esses casos não validam todas as expansões possíveis. Não aprovar a tradução completa com dados parciais.
