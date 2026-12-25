# Android

O release 0.7.0 (rascunho/privado para teste) tem o APK Android 0.7.0 (`LondonRecompiled-v0.7.0-android.apk`) com os dados do jogo embutidos e o ícone do relógio do launcher. Ele aceita `.bin`, `.CHD` ou `LondonData.zip` e roda no aparelho sem PC. O 60 fps foi removido também no Android.

A recompilação local sem dados do jogo (APK sem ISO, exe, `program.inc` ou `libprogram.so`) ainda está pendente; o APK 0.7.0 é o build com dados embutidos.

## Pendente

- Remover os dados do jogo do APK.
- Incluir o recompilador, o patch de tradução e um compilador que rode no Android.
- Converter/ler `.CHD` no aparelho e gerar `program.inc`/`libprogram.so` localmente.
- Carregar o módulo compilado e testar `.bin`/`.CHD` no emulador e no aparelho.
