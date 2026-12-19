# London Seirei Tanteidan Recompiled

Kit experimental de compilação local. Cada jogador fornece sua cópia do disco japonês SLPS-01787. Não inclui o jogo, BIOS, tradução aplicada, código recompilado nem saves. A compilação e o jogo usam C++20, sem Python.

**Tradução inglesa por Cabal Translations.** Consulte [créditos completos](CREDITS.md). O CMake obtém o [patch 1.2.2](https://github.com/bigbanana23/london-seirei-tanteidan/releases/tag/1.2.2) diretamente da equipe. Para instalar offline no Windows, coloque o patch com o nome `english.xdelta` ao lado de Build.cmd. As duas edições são preparadas juntas.

## v0.1

Primeira prévia pública do kit. Inclui launcher em dez idiomas, saves compartilhados entre japonês e inglês e widescreen experimental. A campanha completa e os dispositivos Linux e Android ainda precisam de validação. Para relatar um problema, informe plataforma, idioma, cena e passos para reproduzir. Não anexe arquivos do jogo ou chaves de perfil.

## Entrada

Use o BIN original limpo do conjunto BIN/CUE, com 273721056 bytes e SHA-256 `c0924299959a03393bab8d0aa986456135a098d9b3a402ba8a9347cdcc1eab5f`. O patch depende dos setores brutos. Uma ISO de 2048 bytes por setor não serve para essa etapa. A verificação falha em revisões incompatíveis. Reserve alguns GB de espaço e memória para preparação e compilação.

## Windows 10 e 11 x64

1. Extraia o kit em uma pasta gravável. Instale Visual Studio Build Tools com C++ x64, Windows SDK, CMake 3.22+ e Ninja.
2. Arraste o BIN sobre **Build.cmd** ou execute no terminal de desenvolvimento x64 os comandos abaixo.
3. Nas próximas sessões, abra `build-fast/windows/play/LondonRecompiled.exe`. Escolha o disco da pasta no launcher para importar os dados locais. Preserve a pasta play inteira.

```powershell
cmake -S . -B build-fast/windows -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TRY_COMPILE_CONFIGURATION=Release "-DBIN=C:/Discos/Japan.bin"
cmake --build build-fast/windows --parallel 4
```

## Linux x86-64 e ARM64

Use um compilador C++20 recente, CMake, Ninja, SDL3 de desenvolvimento 3.2 ou posterior, fontes DejaVu e Noto CJK. Compile diretamente na arquitetura de destino.

```sh
cmake -S . -B build-fast/linux -G Ninja -DCMAKE_BUILD_TYPE=Release -DBIN="$HOME/Discos/Japan.bin"
cmake --build build-fast/linux --parallel 4
./build-fast/linux/play/LondonRecompiled
```

## Android ARM64 e x86-64

A preparação é feita primeiro no Windows. Use PowerShell 7, Android NDK r27d em build-fast/android-ndk-r27d, SDK em build-fast/sdk com plataforma 35 e Build Tools 35.0.0 e JDK 17 em build-fast/jdk-17.0.21.1+2. Use os pacotes oficiais após aceitar os termos dos respectivos fornecedores. O CMake obtém o SDL 3.2.28 e verifica o arquivo por SHA-256.

```powershell
foreach ($abi in 'arm64-v8a','x86_64') {
  cmake -S . -B "build-fast/android-$abi" -G Ninja "-DCMAKE_TOOLCHAIN_FILE=$PWD/build-fast/android-ndk-r27d/build/cmake/android.toolchain.cmake" "-DANDROID_ABI=$abi" -DANDROID_PLATFORM=android-26 -DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON -DCMAKE_BUILD_TYPE=Release "-DLOCAL=$PWD/build-fast/windows/private"
  if ($LASTEXITCODE) { throw 'CMake' }
  cmake --build "build-fast/android-$abi" --parallel 4
  if ($LASTEXITCODE) { throw 'NDK' }
}
./scripts/package-android.ps1
```

Instale o APK de desenvolvimento gerado em build-fast no seu dispositivo e selecione LondonData.zip sem extraí-lo. O botão II pausa o jogo. Preserve a chave de desenvolvimento local para suas atualizações. A instalação diretamente do BIN no celular ainda não está implementada.

## Uso e limites

Enter, seta para baixo e Z no título. Esc retorna ao menu. F5 e F9 salvam e restauram o primeiro espaço. F6 e F10 usam a reserva. O jogo inicia em inglês, exceto em sistemas com japonês como idioma principal. O menu Idioma permite mudar e salvar a preferência independentemente do idioma do launcher. Uma cena em andamento pode manter o texto anterior até a próxima transição. Guarde uma cópia do perfil completo, incluindo profile.key.

Para diagnóstico no desktop, execute o programa com `--smoke` e depois `--verify` usando um perfil de teste separado automaticamente. A campanha completa e o funcionamento em dispositivos Android e Linux permanecem em validação.

**Mantenha privados** o BIN, o diretório build-fast inteiro, as imagens, o código gerado, os módulos compilados, o APK local e o pacote LondonData.zip. Consulte LICENSE e CREDITS.md antes de compartilhar o kit.

## Imagem e acessibilidade

Abra **Configurações**. Em **Exibição**, ajuste a intensidade do CRT. A imagem mantém os pixels originais em todos os modos. Em Proporção, escolha 4:3, 16:9, 16:10, 21:9 ou Adaptativa. A expansão é experimental e depende do mapa.

No desktop, a resolução personalizada define o tamanho da janela. Escolha Personalizada, informe largura e altura e pressione Aplicar. Em tela cheia o aplicativo usa o tamanho da tela.

As legendas disponíveis aparecem automaticamente. Os controles usam as referências do PlayStation e aceitam remapeamento por teclado e gamepad. Em **Controles** no Android, ajuste tamanho, opacidade e posição vertical dos botões.



## Configuração rápida

Em **Configurações**, escolha uma configuração. As mudanças são salvas automaticamente e podem ser feitas com a partida pausada.

- **Clássico** preserva 4:3.
- **Moderno** adapta a proporção à janela nos mapas compatíveis, até 21:9.
- **Personalizada** restaura a última combinação manual de imagem. Todos os modos usam escala inteira quando a imagem cabe na tela.

Os dois modos usam VSync por padrão. CRT e proporção são opções individuais. A janela, o áudio, os controles, a economia de energia do menu, os idiomas e as partidas salvas são independentes da configuração rápida. Em Android é possível ocultar os botões de jogo e manter o botão de pausa acessível.

