# Android

A versão Android deve manter a paridade com a versão PC: as mesmas funções do launcher e do jogo, com diferenças só quando o sistema exige. As atualizações entram em `main` e são compiladas para PC e Android; o Android não fica atrasado por um caminho separado.

## Uso

Baixe `LondonRecompiled-v0.6.0-android.apk` no release, instale (permitindo fontes desconhecidas se o Android pedir) e abra. Toque em **Import game**, selecione o `LondonData.zip` gerado pelo PC e espere a cópia terminar. O app guarda o jogo e os saves no privado; o APK não leva arquivos do jogo.

A versão de desktop continua sendo o caminho para gerar esse zip. O Android tem builds `arm64-v8a` e `x86_64`; foi testado em emulador Android 15 (x86_64), com import e boot no título.

## Escopo

- APK sem arquivos do jogo. O usuário importa um `LondonData.zip` com o disco/jogo e os dados gerados, pelo seletor de arquivos do Android. O APK só leva launcher, runtime e traduções.
- Launcher: importação, idiomas, controles, vídeo, áudio, guia de Londres, página de atualizações, música e ações de save compatíveis com o PC.
- Jogo: a mesma build de runtime do PC, incluindo 60 fps, velocidade de batalha/autobattle, áudio 48 kHz/limitador quando aplicável, saves e tradução pt-BR/inglês/japonês conforme o dado importado.
- Controles: toque e gamepad, landscape, área segura e respostas rápidas. A UI pode ter ajustes de telefone, mas não pode perder função.
- Atualizações: verificação opcional no GitHub, mesma lógica de versão e link de release. No Android usa HTTPS do sistema/openssl, sem WinHTTP.
- Saves: perfil privado do app e importação/exportação por seleção de arquivos. Sem depender de memória card externa.

## Construção

- Builds `arm64-v8a` e `x86_64`; a rolagem de dispositivos usa o ABI correspondente.
- O pacote é assinado para uso direto; publicação em loja fica fora do escopo atual.
- CI deve gerar o APK a partir de `main`, com os mesmos testes do PC e um smoke do importador/launcher.
- Nenhum arquivo de disco, ISO ou `recompdata` entra no repositório nem no APK.

## Regra de paridade

Uma feature só está concluída quando existe no PC e no Android, ou quando há um registro explícito do que não existe e por quê. Não vale uma versão Android com launcher reduzido enquanto o PC continua com o conjunto completo.