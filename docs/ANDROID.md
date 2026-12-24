# Android

O release 0.6.0 tem o APK Android 0.6.0 (`LondonRecompiled-v0.6.0-android.apk`) com os dados do jogo embutidos. Ele aceita `.bin`, `.CHD` ou `LondonData.zip` e roda no aparelho sem PC.

O release 0.7.0 inclui apenas Windows e Linux. A versão Android 0.7.0 ainda não está publicada; o objetivo é um APK sem arquivos do jogo (sem ISO, exe, `program.inc` ou `libprogram.so`), que aceite o `.bin`/`.CHD` do usuário e recompile localmente no aparelho.

## Pendente

- Remover os dados do jogo do APK.
- Incluir o recompilador, o patch de tradução e um compilador que rode no Android.
- Converter/ler `.CHD` no aparelho e gerar `program.inc`/`libprogram.so` localmente.
- Carregar o módulo compilado e testar `.bin`/`.CHD` no emulador e no aparelho.
