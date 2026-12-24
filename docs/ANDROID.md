# Android

A versão Android deve manter a paridade com a versão PC: as mesmas funções do launcher e do jogo, com diferenças só quando o sistema exige. As atualizações entram em `main` e são compiladas para PC e Android; o Android não fica atrasado por um caminho separado.

## Uso

Baixe `LondonRecompiled-v0.6.0-android.apk` no release, instale (permitindo fontes desconhecidas se o Android pedir) e abra. Toque em **Escolher arquivo** e selecione o `.bin`, o `.chd` ou o `LondonData.zip`. O APK leva os dados do jogo embutidos (disco original, patch English e exes/JSONs); o arquivo selecionado é aceito como a fonte do disco do usuário e o jogo abre sem PC.

A versão de desktop não é mais necessária para gerar o zip. O Android tem builds `arm64-v8a` e `x86_64`; foi testado em emulador Android 15 (x86_64), com `.bin` e `.chd`, com boot no título.

## Escopo

- APK com os dados do jogo embutidos (disco original, patch English, exes/JSONs), gerados no build a partir do private root. Aceita `.bin`, `.chd` ou `LondonData.zip` como fonte do disco do usuário; o launcher, o runtime e as traduções também ficam no APK.
- Launcher: importação, idiomas, controles, vídeo, áudio, guia de Londres, página de atualizações, música e ações de save compatíveis com o PC.
- Jogo: a mesma build de runtime do PC, incluindo 60 fps, velocidade de batalha/autobattle, áudio 48 kHz/limitador quando aplicável, saves e tradução pt-BR/inglês/japonês conforme o dado importado.
- Controles: toque e gamepad, landscape, área segura e respostas rápidas. A UI pode ter ajustes de telefone, mas não pode perder função.
- Atualizações: verificação opcional no GitHub, mesma lógica de versão e link de release. No Android usa HTTPS do sistema/openssl, sem WinHTTP.
- Saves: perfil privado do app e importação/exportação por seleção de arquivos. Sem depender de memória card externa.

## Controles de toque

Sem controle conectado, o Android mostra 15 botões na tela com o layout do controle do PS1: D-pad (4 direções), triângulo, quadrado, círculo, cruz, L1, L2, R1, R2, Start, Select e o pause (II). Eles aparecem no título/atrativo e durante o jogo, e o toque gera o mesmo mapeamento do gamepad (o Start funciona no título).

Quando um gamepad é detectado, todos os botões de toque somem da tela, inclusive o pause (II). Ao desconectar o controle, os 15 botões voltam. Em Controles dá para ligar/desligar os botões de toque e ajustar tamanho, transparência e posição vertical; o ajuste fica salvo no perfil. O smoke test (`verifyTouch`) cobre os limites dos botões, a visibilidade com e sem pad e o toque no pause.

## Construção

- Builds `arm64-v8a` e `x86_64`; a rolagem de dispositivos usa o ABI correspondente.
- O `libSDL3.so` vai em `lib/<abi>/` junto com `libmain.so` e os módulos: o Android só extrai bibliotecas desse nível, e uma subpasta deixa o app sem abrir em instalação nova.
- O pacote é assinado para uso direto; publicação em loja fica fora do escopo atual.
- CI deve gerar o APK a partir de `main`, com os mesmos testes do PC e um smoke do importador/launcher.
- O build copia os dados do private root para `assets/` e o APK os contém; o repositório não guarda disco, ISO ou `recompdata`.

## Regra de paridade

Uma feature só está concluída quando existe no PC e no Android, ou quando há um registro explícito do que não existe e por quê. Não vale uma versão Android com launcher reduzido enquanto o PC continua com o conjunto completo.