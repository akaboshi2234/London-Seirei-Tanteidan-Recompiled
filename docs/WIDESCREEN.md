# Panorama experimental

Em Configurações → Proporção, 4:3 mantém o caminho original. 16:10, 16:9 e 21:9 pedem 384, 427 e 560 colunas de 240 linhas. Adaptativa arredonda a largura disponível à coluna mais próxima, entre 320 e 560. O SDL usa a mesma escala nos dois eixos e respeita a área segura. O escalonamento inteiro pode deixar margens adicionais. Configurações antigas de esticamento são ignoradas.

## Como o jogo desenha o mapa

Na revisão japonesa SLPS-01787, o código em 0x80026b50 lê o ponteiro de 0x800aa8b0. No mapa observado, 0x8013d628 contém nove IDs, índices de residência em +10, câmera em +20 e +22 e blocos de 160 × 128 pixels em +24. Cada bloco ocupa 40960 bytes organizados em faixas de 16 colunas. O cabeçalho indicado por 0x800aa8b4 contém tipo, colunas e linhas. A origem observada é (cx − 159, cy − 128). As transferências GP0 A0 em 0x800772f4 formam 38 ou 57 faixas.

Em src/runtime/gpu/panorama.inc, o renderizador espelha as duas páginas sem gravar na memória da partida. Para blocos ausentes, executa a rotina recompilada 0x8002743c com interrupções DMA em uma cópia isolada. O cache guarda até doze blocos por conteúdo comprimido. A renderização adicional lê as texturas e paletas originais. A janela de recorte é ampliada e as máscaras laterais são deslocadas para as novas bordas. O centro jogável de 289 × 210 é comparado palavra por palavra com a página exibida antes de apresentar cada quadro.

O motor continua a decidir eventos, colisões, IA e quais entidades emite. A expansão revela sprites já enviados fora do quadro. Uma entidade descartada antes do envio pode aparecer tardiamente. O carregamento extra só cobre o fundo. Nas bordas, a faixa adicional diminui dos dois lados sem mover a câmera original. Se o mapa for menor que a largura pedida, o desenho for desconhecido ou a comparação falhar, o launcher usa 4:3. A troca de página ou proporção pode levar alguns quadros.

## Verificações locais

Execute a partir da raiz com o módulo nativo compilado e os dados privados preparados. Python serve apenas para diagnóstico.

```powershell
python -m scripts.check_widescreen build-fast/win-wide/program.dll (Get-Item ../*.cue).FullName
python -m scripts.check_widescreen build-fast/win-wide/program_en.dll generated/english/disc.iso --english --output generated/widescreen/en
```

O teste repete as mesmas entradas por proporção. Compara SHA-256 do estado inteiro, PCM e posição do disco por quadro e verifica o centro RGB e a presença de cenário lateral na rua. As capturas ficam em generated/widescreen, fora do repositório. Para repetir outros pontos locais, use --snapshots seguido de estados brutos privados compatíveis do laboratório. Não use arquivos de terceiros.

| Situação observada | Tratamento |
| --- | --- |
| Rua e esgoto | Mais cenário, incluindo blocos além do anel residente |
| Movimento para a esquerda | 148 (JP) ou 147 (EN) de 150 quadros expandidos após inicializar a segunda saída |
| Batalha de rua | HUD ancorado no quadro central, extensão do cenário |
| Diálogo e menu sobre a rua | Conteúdo central deslocado pela margem, sem mudar dimensões |
| Introdução com mapa | Camada de escurecimento acompanha a largura |
| Título e clarão da batalha | 4:3 |
| FMV | Sem expansão de vídeo. A rota de diagnóstico pula o filme e não valida a reprodução |

Ainda faltam cobertura da campanha, transições em todos os mapas e validação visual em aparelhos Android e Linux. Uma captura do módulo não mede a área segura física nem a escala final da janela.

## Referências técnicas

Foram consultados o [guia do psxrecomp](https://github.com/RetroPortingToolKit/psxrecomp/blob/master/docs/WIDESCREEN.md) e o [scanner de recorte](https://github.com/RetroPortingToolKit/psxrecomp/blob/HEAD/recompiler/src/widescreen_scan.cpp). A separação entre apresentação e estado original orientou o desenho. Os endereços de London vieram do disco local.

- [Tomba game.toml](https://github.com/mstan/TombaRecomp/blob/HEAD/game.toml) e [tomba_widescreen_camera.h](https://github.com/mstan/TombaRecomp/blob/HEAD/src/mods/tomba_widescreen_camera.h), [tomba_widescreen_hud.h](https://github.com/mstan/TombaRecomp/blob/HEAD/src/mods/tomba_widescreen_hud.h), [tomba_widescreen_residency.c](https://github.com/mstan/TombaRecomp/blob/HEAD/src/mods/tomba_widescreen_residency.c). Câmera, HUD e residência de cenário separados.
- [Tomba2 game.toml](https://github.com/mstan/Tomba2Recomp/blob/HEAD/game.toml) e [tomba2_widescreen_plugin.c](https://github.com/mstan/Tomba2Recomp/blob/HEAD/src/mods/tomba2_widescreen_plugin.c). Projeção GTE e limites de recorte em 3D.
- [ApeEscape game.toml](https://github.com/mstan/ApeEscapeRecomp/blob/HEAD/game.toml) e [ape_widescreen_plugin.c](https://github.com/mstan/ApeEscapeRecomp/blob/HEAD/src/mods/ape_widescreen_plugin.c). Projeção adaptativa, fundo e interface.
- [MegaManX4 game.toml](https://github.com/mstan/MegaManX4Recomp/blob/HEAD/game.toml) e [mmx4_widescreen_plugin.c](https://github.com/mstan/MegaManX4Recomp/blob/HEAD/src/mods/mmx4_widescreen_plugin.c). Limites de câmera e terreno em 2D.
- [MegaManX5 game.toml](https://github.com/mstan/MegaManX5Recomp/blob/HEAD/game.toml) e [mmx5_widescreen_plugin.c](https://github.com/mstan/MegaManX5Recomp/blob/HEAD/src/mods/mmx5_widescreen_plugin.c). Retenção de blocos adjacentes e dados temporários de desenho.
- [MegaManX6 game.toml](https://github.com/mstan/MegaManX6Recomp/blob/HEAD/game.toml) e [mmx6_widescreen_plugin.c](https://github.com/mstan/MegaManX6Recomp/blob/HEAD/src/mods/mmx6_widescreen_plugin.c). Câmera negativa, interface e ciclo de vida de entidades.

