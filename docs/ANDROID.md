# Android

A versão Android ainda não faz parte do release 0.7.0. O APK atual está em desenvolvimento e não deve ser publicado com dados do jogo.

O objetivo é um APK sem arquivos do jogo (sem ISO, exe, `program.inc` ou `libprogram.so`): o app aceita o `.bin` ou o `.CHD` do usuário, recompila localmente no aparelho e carrega o módulo gerado.

## Pendente

- Remover os dados do jogo do APK.
- Incluir o recompilador, o patch de tradução e um compilador que rode no Android.
- Converter/ler `.CHD` no aparelho e gerar `program.inc`/`libprogram.so` localmente.
- Carregar o módulo compilado e testar `.bin`/`.CHD` no emulador e no aparelho.

O release 0.7.0 inclui apenas Windows e Linux.
