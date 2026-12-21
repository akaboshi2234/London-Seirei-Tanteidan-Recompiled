# London — revisão de inconsistências da tradução pt-BR

Relatório da rodada de revisão do acervo (`~/projetos/lst-ptbr/work/translations/batch_001.json`), do pacote do clone (`ptbr-translation`) e do pacote do repositório (`translations/pt-BR`, montado com `tools/build_package.py`).

## Resultado

- **Conflitos de bloco inglês compartilhado**: 112 IDs em 49 blocos → **0**. Cada bloco inglês com mais de uma tradução concorrente foi unificado (um único texto por bloco, aplicado a todos os IDs do grupo); 66 registros mudaram de texto (os demais já usavam a opção escolhida). A tradução passa a ser determinística na RAM.
- **Acervo**: 249 registros corrigidos em 8.061 traduções (3,1%): 66 conflitos unificados, 51 termos/glossário, 32 itens/mensagens de aquisição, 28 rótulos de mapa alinhados ao pacote do repositório, 27 nomes próprios, 27 correções de ortografia/inglês vazando/pontuação e 18 telas de fim de capítulo (um grupo por registro; detalhe completo abaixo).
- **`script_ui.pt-BR.json`** sincronizado com a versão de 603 entradas do worker de menus (o clone tinha 159); 10 entradas foram normalizadas para o glossário/conflitos (Zuihel, London Times, Hã?, Aaaah!/Aaah!, Ah, é o mano!, Hã? O quê?, Então... é que...).
- **Verificação**: pacote do clone (`lst-ptbr`, 8.653 linhas) `--verify` = **8653/8653** registros no disco e **8653/8653** pareados com o inglês; pacote do repositório (830 linhas) = **830/830** e **82/82** menus; todos os registros cabem em `block_size`/largura (0 overflow, 0 width, 0 encode).
- **Cobertura** (`coverage.json` republicado): 8.545/13.915 IDs de texto (61,4%), diálogos 66,8%, menus/UI 70,8%, **0 conflitos** (antes: 8.007/57,5% e 112 conflitos). A sonda de cobertura foi repetida com a cópia `build-linux/map/local` atualizada para o pacote atual de 830 linhas.

## Glossário aplicado (referência)

| Japonês | pt-BR |
|---|---|
| 怪人 | vilão |
| スペクター | Specter (não "Spectre") |
| トマス | Tomas (não "Thomas") |
| クリスティー | Christie (não "Christy") |
| ズイッヒェル | Zuihel (não "Zweichel") |
| マシナリータ | Machinarita (não "Machinera") |
| ミス・マーガレット / ミス・ホルスタイン | srta. Margaret / srta. Holstein |
| 探偵協会 | Associação de Detetives (abrev. Assoc. de Det. em rótulos de mapa) |
| 蒸気管理局 | Agência do Vapor |
| 蒸気機関 / 蒸気機械 | máquina a vapor / máquinas a vapor |
| 巨大スチーム / マン・オブ・スチーム | Vapor Gigante / Homem do Vapor |
| 人工太陽 | Sol Artificial |
| 万博 | Expo (não "Exposição") |
| ペンダント | pingente (não "colar") |
| はにゃらげ | Hanyaragê |
| カンポウ | kanpô |
| ケンポー | kenpo |
| ロンドンタイムス | London Times |
| 〜をひろった | Achou: … |
| 〜を手に入れた | Pegou: … |
| 〜をもらった | Ganhou: … |
| 〜を渡した/わたした | Deu: … |
| 第N章 … 完 | Fim do Capítulo N |


## Correções de conteúdo (agrupadas)

### Conflitos (EN compartilhado) (66)

| ID | Japonês | Antes | Depois |
|---|---|---|---|
| `3780a186` | “ペンダント”をもらった | Ganhou: Colar. | Ganhou: Pingente. |
| `8a80ba76` | 「たいしょくの刻印」 / 　　　　　をひろった | Achou: Marca de / Retiro. | Achou: Marca de / Vigor. |
| `dbc6109e` | あ　そう / いらないの | Ah, é? / Não quer? | Aaah... é isso. |
| `1fbe07c0` | あのな | Sabe | Hm... |
| `3fa6e48a` | あの～ | Ei... | Hm... |
| `bf4cbd81` | あらー / かわいらしい探偵さんたちね | Que detetives mais / fofas, viu! | Que detetives mais / fofos, viu! |
| `9198ecd8` | あらー / かわいらしい探偵たちさんね | Ora, que / detetives / fofinhos, né. | Que detetives mais / fofos, viu! |
| `c0d4533c` | ありがとうよ | Obrigado. | Valeu! |
| `c458744a` | あれっ？ | Ora? | Hã? |
| `5378e5df` | あー / なによー | Aaah, o quê? | Hã? Quê? |
| `68b8d6dd` | あーあ / 逃げられちゃった | Ai... Fugiu. | Ah, fugiu! |
| `aa26eec0` | あーっ！ | Aah! | Ah!! |
| `5527fd59` | あ！ / 逃げられちゃった！ | Ah! Fugiu! | Ah, fugiu! |
| `90598664` | いいだよ | Pode! | Certo. |
| `b7ba4981` | うう～～っ | Uuuh! | Ufaaa... |
| `fdbf706d` | うーん | Hmm | Aham |
| `cb41d773` | う～～ん | Hmmm... | Aham! |
| `7a3df313` | ええ | Ok | Sim |
| `9e44549b` | えーいっ！ | Eia! | Ei! |
| `c20c0e46` | えーっ！ | Eeeh! | Uau! |
| `a46c6513` | えーー？ | Hãã? | Hã? |
| `aad930b6` | え？ | Ué? | Hã? |
| `4fcd5366` | え～～い！ | Eeeh! | Ei! |
| `516cb7d0` | おいかけるわよ！ | Vamos atrás! | Vamos nessa! |
| `ab74b5d8` | おいら　あにきのコブンだもん！ | Eu sou capanga / do chefe! | Sou capanga do / meu irmão! |
| `74b724c4` | おう | Ok | Ah |
| `7f030e50` | おや？ | Ora? | Hã? |
| `19c9171d` | おわっ！ | Uou! | Uau! |
| `395dbe47` | おーっ！ | Ooh! | Uau! |
| `bde7f25f` | お弁当持ってきてくれてのか / ありがとう | Valeu por / trazer o / lanche. | Você trouxe meu / almoço? Obrigado! |
| `bfc44a7d` | きゃあ！！ | Aaaah!! | Aaaah! |
| `ecfe98b2` | きゃー！ | Kyaa! | Aaah! |
| `964ce8a0` | げ！ | Ah! | Hã? |
| `b0995b1c` | これでガストンは一生 / 壁の外には出られないな | Agora o Gaston / não sai mais / do muro. | Agora o Gaston / não sai mais / da cadeia. |
| `c849028d` | さあ？ | Ué? | Ora. |
| `faefbe50` | さんきゅーっ！ | Valeu! | Obrigado! |
| `6225c887` | しかぁし！ | Mas! | Mas...! |
| `d48bfc76` | そう | Sim | Ok |
| `a6cdcc4c` | そうそう | Isso. | Certo. |
| `09e0bd05` | そうだな | Pois é. | Certo. |
| `fb5e0207` | そうですか | Entendo. | É mesmo? |
| `7ce2b5a5` | そうよ | Sim! | Ora. |
| `94a9cfb8` | そう！ | Sim! | Isso! |
| `f9b70c14` | ちがうわよー | Que nada! | Não é não! |
| `af843d11` | どうなってんだぁ！ | O que / rolou?! | Que é isso?! |
| `2910f719` | どーしてくれるんだよっ☆ | E agora, hein?! | O que você vai / fazer?! |
| `6d804c84` | なによー | Que é? | O quê? |
| `7d823d3e` | なにー？ | Quê? | O quê? |
| `58efc709` | なんでよー！ | Por quê?! | O quê?! |
| `f02743ab` | ねえ？ | Né? | Hã? |
| `6318aa28` | はあー / そうですかー | Aaah... é / isso. | Aaah... é isso. |
| `ea5eecfa` | やたっ！ | Ebá! | Eba! |
| `e5bba098` | やったっ！ | Eba!! | Eba! |
| `0caef0a6` | よかったわ | Que bom. | Que bom! |
| `93c8abb8` | んっ？ | Hm? | Hã? |
| `0869a772` | キャー！ | Kyaa! | Aaah! |
| `bc2f3ae4` | スゲーッ！ | Uau! | Incrível! |
| `f67903ab` | ハッハッハ～ | Hahaha! | Hahahaha! |
| `1dd831f2` | ユーたちっ！　 | Vocês! | Ei, vocês! |
| `63ae8700` | 一体なんなの？ | Que diabo é? | Que é isso?! |
| `3e4168e1` | 新聞も / 倫敦タイムズを / ちゃんと買ってきてる | Até o jornal / compro / direitinho. | E o jornal: / o London Times, / certinho. |
| `50bdf072` | 気合いいれてけよ | Se esforça aí! | Vamos nessa! |
| `4ec689ff` | 用件はなんでございますか？ | Qual é o assunto? | E então, o que / deseja? |
| `0074a97f` | 頼むよー！ | Te peço! | Por favor |
| `e6d8ff79` | 頼んだぞ | Confio! | Conto! |
| `55510e80` | ５ポンドでいいや | Por 5 libras. | São 5 libras. |

### Rótulos de local alinhados aos mapas (28)

| ID | Japonês | Antes | Depois |
|---|---|---|---|
| `a6b048dc` | ひよこレース場 | Pintinhos | Pista de aves |
| `128010cd` | エヴァレット探偵事務所 | Escritório de / Everett | Agência de Everett |
| `65b841a0` | カジノ | Jogo | Jogos |
| `acdb9280` | ラウンジ | Saguão | Salão |
| `dc9213cd` | 人工太陽頭頂部 | Topo do sol | Topo do Sol |
| `436bf71a` | 商店街の道具屋 | Ferramentas | Loja central |
| `810f1a5d` | 地下鉄チューブ内 | Metrô, tubo | Túnel do metrô |
| `7424d22b` | 地下鉄・万博会場前駅 | Metrô: Est. Expo | Metrô: Expo |
| `632db1c2` | 地下鉄・官庁街前駅 | Metrô: Est. Gov. | Metrô: Governo |
| `0f746a91` | 大ホール・人工太陽前 | Diante do sol | Sol artificial |
| `fc670451` | 大家さん宅・エヴァレット探偵事務所 | Casa da dona / Escritório Everett | Casa da dona: Agência Everett |
| `32115996` | 大家さん宅・台所 | Cozinha da / dona | Cozinha da dona |
| `e8406cf2` | 大家さん宅・大家寝室 | Quarto da / dona | Quarto da dona |
| `6ffeaf76` | 廃屋 | Csa | Ru. |
| `c057049c` | 機械の塔内部 | Torre int. | Na torre |
| `dfaa2523` | 歓楽街のパブ | Pub da zona | Bar da zona |
| `1bc83803` | 武器商人アジト | Armeiro | QG do armeiro |
| `f3bef08d` | 蒸気管 | Tubo | Vapor |
| `e52568b1` | 裏口 | Fds | Tr. |
| `c0f35ff0` | 鉱物学者の家・１Ｆ廊下 | Casa do / geólogo, 1 | Corredor térreo |
| `c0a4e5ca` | 鉱物学者の家・２Ｆ廊下 | Casa do / geólogo, 2 | Corredor de cima |
| `f858d7e7` | 鉱物学者の部屋 | Sala de / gemas | Sala de gemas |
| `69041241` | 開発地区のパブ | Pub das obras | Bar das obras |
| `bb67a1c4` | 開発地区の道具屋 | Loja da obra | Loja das obras |
| `a635b931` | 骨董屋 | Velho | Bazar |
| `80182873` | 骨董屋前 | Brechó | Bazar |
| `4519664a` | 高台のパブ | Pub alto | Bar alto |
| `b6281aaf` | 高台のパブ前 | Pub do alto | Bar do alto |

### Fim de capítulo (padrão único) (18)

| ID | Japonês | Antes | Depois |
|---|---|---|---|
| `823f0e4e` | 第１章　怪人からの挑戦状　完 | Cap. 1: Fim do / Desafio | Fim do Capítulo 1 |
| `f04af453` | 第１０章　虫入りコハク盗難事件　完 | Cap. 10 - Fim | Fim do Capítulo 10 |
| `e9bdf7c8` | 第１１章　精霊たちの集まる場所　完 | Cap. 11 - Fim | Fim do Capítulo 11 |
| `6a59a961` | 第１２章　空の大怪獣Ｐ　完 | Cap. 12 - Fim | Fim do Capítulo 12 |
| `9906406b` | 第１３章　先人の残した技術　完 | Cap. 13 - Fim | Fim do Capítulo 13 |
| `b766358a` | 第１４章　もうひとつの倫敦　完 | Cap. 14 - Fim | Fim do Capítulo 14 |
| `f513f2e9` | 第１５章　倫敦の夕日／植物園の歌声　完 | Cap. 15 - Fim | Fim do Capítulo 15 |
| `122f8add` | 第１６章　機械仕掛けの魂　完 | Cap. 16 - Fim | Fim do Capítulo 16 |
| `484cb597` | 第１７章　エヴァレット抹殺計画　完 | Cap. 17 - Fim | Fim do Capítulo 17 |
| `d48a4d33` | 第１８章　最後の事件　完 | Cap. 18 - Fim | Fim do Capítulo 18 |
| `8568aa32` | 第２章　倫敦の笛吹き男　完 | Cap. 2: O / Flautista - Fim | Fim do Capítulo 2 |
| `a427ee5d` | 第３章　怪人の復活　完 | Cap. 3: Fim do / Vilão | Fim do Capítulo 3 |
| `1ed1c106` | 第４章　万博の呪い　完 | Cap. 4: Fim | Fim do Capítulo 4 |
| `6d8c063d` | 第５章　ラットキングと６匹のネズミ　完 | Cap. 5: O Rei dos / Ratos - Fim | Fim do Capítulo 5 |
| `c821f877` | 第６章　ネコのお祭り　完 | Cap. 6: Fim | Fim do Capítulo 6 |
| `3b6ed5c6` | 第７章　地下鉄の幽霊事件　完 | Cap. 7 - Fim | Fim do Capítulo 7 |
| `cdeaa47b` | 第８章　蒸気の中でうごめくもの　完 | Cap. 8 - Fim | Fim do Capítulo 8 |
| `3fd0f356` | 第９章　屋根上の怪人　完 | Cap. 9 - Fim | Fim do Capítulo 9 |

### Nomes próprios (27)

| ID | Japonês | Antes | Depois |
|---|---|---|---|
| `caac878a` | あっ / クリスティー！ | Ah! / Christy! | Ah! / Christie! |
| `9a8b830d` | あなたがあの / 少年探偵でしょ？ / ミス・マーガレットの小説の！ | Você é o / menino detetive / do romance da / miss Margaret? | Você é o / menino detetive / do romance da / srta. Margaret? |
| `a4ade4bc` | うーい　ズイッヒェル様 | Okay, / sr. Zweichel. | Ok, / sr. Zuihel. |
| `295a651c` | ここで / トマスと遊んでただけなんです | Só brincando / com o Thomas / aqui. | Só brincando / com o Tomas / aqui. |
| `f0d5c903` | このミス・ホルスタインが / 相手になるワ！ | A miss Holstein / vai te enfrentar! | A srta. Holstein / vai te enfrentar! |
| `e7dc3530` | しかしスペクターは / 有名な宝石しか狙わないと / 聞いたのですがねぇ‥‥‥ | Mas ouvi dizer que / o Spectre só mira / joias famosas... | Mas ouvi dizer que / o Specter só mira / joias famosas... |
| `6f7821e5` | そういやあ / スペクターに / 相棒がいたって話だな | Dizem que o Spectre / tinha um parceiro, / né. | Dizem que o Specter / tinha um parceiro, / né. |
| `3406bfdc` | そうよ　マシナリータ様や / ズイッヒェル様まで / 来てるっていうから | É, dizem que até / o sr. Machinera / e o sr. Zuihel / vieram. | É, dizem que até / o sr. Machinarita / e o sr. Zuihel / vieram. |
| `94da774d` | はーい　ズイッヒェル様 | Sim, / sr. Zweichel. | Sim, / sr. Zuihel. |
| `184c346d` | ほ　本物のスペクターからの / 手紙★ | Uau! Carta do / Spectre de verdade! | Uau! Carta do / Specter de verdade! |
| `b7977539` | ぼくのママと / クリスティーのママは / とっても仲が悪いんだ | Minha mãe e a mãe / da Christy se / odeiam muito. | Minha mãe e a mãe / da Christie se / odeiam muito. |
| `da2f7033` | スペクターから / 挑戦状が来たんだって？ / スッゲー話だよなー | Spectre mandou uma / carta de desafio? / Que demais, hein! | Specter mandou uma / carta de desafio? / Que demais, hein! |
| `5464d414` | スペクターさまに比べたら / 月とスッポンだわ！ | Perto do Spectre, / é lua e sapo! | Perto do Specter, / é lua e sapo! |
| `a01275d5` | スペクターの挑戦状は / にせものだったようだね / 本人に聞いたよ | A carta do Spectre / era falsa. Perguntei / direto pra ele. | A carta do Specter / era falsa. Perguntei / direto pra ele. |
| `ffaf1c29` | スペクター以上に / かっこいい怪人はいないが | Vilão mais legal / que o Spectre / não tem... | Vilão mais legal / que o Specter / não tem... |
| `e9bc9417` | スペクター級の怪人が / あらわれて / くれないものかねえ | Ah, se aparecesse / um vilão do nível / do Spectre... | Ah, se aparecesse / um vilão do nível / do Specter... |
| `01edd2c3` | ホルスタインさん / 何かあったのかな？ | Miss Holstein / teve algo? | Srta. Holstein / teve algo? |
| `080b9820` | ミス　ヤング・ゴーストは / まだまだ　ムネとパワーが / たりまセンネー | A miss Young / Ghost ainda não / tem peito nem / força! | A srta. Young / Ghost ainda não / tem peito nem / força! |
| `29918dc5` | ミス・ホルスタイン　ネ！ | Miss Holstein, / hein! | Srta. Holstein, / hein! |
| `f27cd55d` | ミス・マーガレットさんの / おつきあいも大変ね | Acompanhar a / miss Margaret / deve ser duro. | Acompanhar a / srta. Margaret / deve ser duro. |
| `83b088d8` | ロンドンのカイジン / オソレるに / タらずデース | Um gringo em / Londres não / me assusta! | Estrangeiro em / Londres não me / assusta! |
| `0f4ca5e2` | ロンドンのカイジン / ヤング・ゴースト‥‥‥ | O gringo de / Londres: Young / Ghost... | O estrangeiro de / Londres: Young / Ghost... |
| `4db9a009` | 偽物の原石で / スペクターをあざむけますかな？ | Será que a pedra / falsa engana o / Spectre? | Será que a pedra / falsa engana o / Specter? |
| `75c95e3c` | 大変な事件ではあるが / カイジンとは / 関係ないと思うぞ | Caso grave, mas / acho que não / é com o / Kaijin. | Caso grave, mas / não deve ter a / ver com / estrangeiro. |
| `9ae435fd` | 本当はスペクター役を / やりたかったんだけど / いつも探偵役だったね | Eu queria / ser o Spectre, / mas sempre fazia / o detetive. | Eu queria / ser o Specter, / mas sempre fazia / o detetive. |
| `58abe96f` | 本物の / スペクターに会ったの？ | Viu o Spectre / de verdade? | Viu o Specter / de verdade? |
| `b01cbd59` | 結局トマス君は / 見つからなかったみたいね | Pelo visto o Thomas / não foi achado. | Pelo visto o Tomas / não foi achado. |

### Termos e glossário (51)

| ID | Japonês | Antes | Depois |
|---|---|---|---|
| `4f85f4d7` | ‥‥‥探偵協会って / 幽霊とかも扱ってるの？ | A Assoc. trata / de fantasma / também? | A Associação / trata de fantasma / também? |
| `ffd9713c` | あなたたちが / 探偵協会から来た探偵さん？ | Vocês são as / detetives da Agência? | Vocês são as / detetives da / Associação? |
| `fd633c12` | いや　マン・オブ・スチームは | Digo: o Man of / Steam... | Digo: o Homem / do Vapor... |
| `aa2109d2` | うーん　いつも / 巨大スチームの前で遊んでいる / 子供のひとりじゃなかったかな？ | Hmm... não seria / uma das crianças que / brincam na frente / da Giant Steam? | Hmm... não seria / uma das crianças que / brincam na frente / do Vapor Gigante? |
| `be7955ad` | えーん　えーん / スチームにラクガキしたら / おこられちゃったあ | Buá, buá! / Pichar o Steam / me rendeu bronca! | Buá, buá! / Pichar o vapor / me rendeu bronca! |
| `1c0f61b0` | え？ / 探偵協会で依頼を受けた？ | Hã? Da Agência / de Detetives? | Hã? Pedido / da Associação? |
| `1589ab9f` | え？　探偵協会？ | Hã? A Assoc.? | Hã? Associação? |
| `e056e5c9` | ここの探偵協会には / ウデキキ探偵が / 集まるって話だな | Dizem que na / associação vêm / detetives / habilidosos. | Dizem que na / Associação vêm / detetives / habilidosos. |
| `4b826007` | このスチームこそ / 倫敦の蒸気の / 発生源なのでーす | Este Steam é a / fonte do vapor de / Londres, sabe. | Este vapor é a / fonte do vapor de / Londres, sabe. |
| `57d614f2` | このスチームなくしては / 今の倫敦は / 語れないのでーす | Sem este Steam, a / Londres de hoje / não se explica. | Sem este vapor, a / Londres de hoje / não se explica. |
| `ebdaf407` | このスチームはね / とってもだいじなもの / なんだって | Dizem que esse / Steam é muito / importante. | Dizem que esse / vapor é muito / importante. |
| `eb17fce4` | これはウワサだが / 万博にあわせて / 駅を造っているらしいねえ | Boato: vão fazer / uma estação para a / Exposição. | Boato: vão fazer / uma estação para a / Expo. |
| `c2e0c2ae` | こんなときこそ / すぽぽんはにゃらげ教！ | É hora da seita / Spopon Hanyarage! | É hora da seita / Spopon Hanyaragê! |
| `ba143350` | さ！ / 探偵協会のお姉さんトコに / つれていきましょ！ | Vamos levar até / a Agência de / Detetives! | Vamos levar até / a Associação de / Detetives! |
| `affa2c03` | すぽぽんはにゃらげ神のご加護を | Bênção do / Hanyarage! | Bênção do / Hanyaragê! |
| `9c0c68c0` | はにゃらげっ！ | Hanyarage! | Hanyaragê! |
| `00f1e07d` | はにゃらげっ！ / すぽぽんはにゃらげ神のご加護を | Hanyarage! A / bênção de / Spopon em / vocês! | Hanyaragê! A / bênção de / Spopon em / vocês! |
| `e8ac32b1` | ふふん　何が楽しみったって / 万博ほど楽しみなことはないよ | Hunf! Nada é mais / esperado que a / Exposição! | Hunf! Nada é mais / esperado que a / Expo! |
| `697b8d95` | へぇ～！ / これが大スチームだか？ / でっかいなあ | Ora! Isso é o / Grande Vapor? Que / enorme! | Ora! Isso é o / Vapor Gigante? Que / enorme! |
| `03b9c5ac` | もしキョウミがあったら / 探偵協会に行ってみるといいよ | Se tiver interesse, / tente a Assoc. de / Detetives. | Se tiver interesse, / tente a Associação. |
| `dcda49b8` | キョウミがあったら / 探偵協会に行ってごらんよ | Se interessar, vá / na Assoc. de / Detetives. | Se quiser, vá à / Associação de / Detetives. |
| `699a9987` | ココは探偵協会 / 探偵のための / 仕事の紹介所よ | Assoc. de Det.: / indicamos / trabalho aqui. | Associação de / Detetives: / indicamos aqui. |
| `05ec54c2` | スチームにさわると / おこられちゃうから / さわっちゃダメなんだよ | Não pode mexer no / Steam: você vai / levar bronca! | Não pode mexer no / vapor: você vai / levar bronca! |
| `a4c852d9` | マン・オブ・スチームについて / 調べてくれないか | Pode investigar o / Man of Steam? | Pode investigar o / Homem do Vapor? |
| `c5e1f6f1` | マン・オブ・スチーム？ | Man of Steam? | Homem do Vapor? |
| `ced61bf9` | ワタシ拳法きわめたネ / ワタシ強いアル | Domino o kung fu: / sou forte, né. | Domino o kenpo: / sou forte, né. |
| `f99ab083` | 万博が始まっちまうと / このホテルも満員に / なるべなあ | Com a Exposição / começando, o hotel / vai lotar! | Com a Expo / começando, o hotel / vai lotar! |
| `16ceea26` | 万博が近づいたおかげで / 何とか仕事に / ありつけましたよ | Com a Exposição / chegando, consegui / um trabalho! | Com a Expo / chegando, consegui / um trabalho! |
| `46ac7a64` | 万博開催が近くなるって / もんだぁ～ね | A Exposição tá / quase aí, né! | A Expo tá / quase aí, né! |
| `f615a136` | 乗り物酔いには / カンポウがきくあるよ！ | Pro enjoo, / kanpo resolve! | Pro enjoo, / kanpô resolve! |
| `dbd349eb` | 事件については / 探偵協会に行けば / 詳しく説明してくれるよ | Sobre o caso, a / Assoc. explica / certinho. | Sobre o caso, a / Associação explica / certinho. |
| `ec772ba9` | 人工太陽が暴走したのです！ | O Sol saiu do / controle! | Sol Artificial / em fúria! |
| `0de2dd39` | 人工太陽のバクハツで / 崩れるかも知れないんだって！ | Se o Sol explodir, / pode desabar, / dizem! | Se o Sol Artificial / explodir, pode / ruir, dizem! |
| `b9418b98` | 人工太陽の出力を上げた | Aumentei o / Sol! | Reforcei o Sol! |
| `a2e59e90` | 今日は / 探偵協会の中が / 静かだな | Hoje tá quieto / na agência. | Hoje tá quieto / na Associação. |
| `ee9846d9` | 今日は / 探偵協会の中が静かだな | Hoje tá quieto / na agência. | Hoje tá quieto / na Associação. |
| `ea8d71b9` | 君たちヒトが作ったキカイ / 人工太陽から生まれた精霊だ | É um espírito do / Sol: a máquina / de vocês. | Nasci do Sol / Artificial: a / máquina de / vocês. |
| `62ffb811` | 報酬は探偵協会に / 払っておくよ！ | O prêmio eu pago / à Agência! | O prêmio eu pago / à Associação! |
| `f57600cd` | 巨大スチーム | Giant Steam | V. Gigante |
| `4887a054` | 巨大スチームに / ボスなんていたかしら？ | Será que num vapor / gigante tem / chefe? | Será que no Vapor / Gigante tem / chefe? |
| `33b2fd13` | 探偵協会から来た探偵？ | Detetive da / Agência? | Detetive da / Assoc.? |
| `a616f5a2` | 探偵協会に入ってない / 探偵もいるらしいのぉ | Parece que há / detetives fora da / Assoc. | Há detetives / fora da Associação. |
| `8d5136a9` | 探偵協会の事務所に現れる / 怪人がいるそうですなあ | Dizem que um vilão / aparece na Assoc. | Dizem que um vilão / aparece na / Associação. |
| `f7e546f6` | 探偵協会事務所なら / ホレ　目の前だよ | A Assoc. de Det. / é logo ali, ó! | A Associação é / logo ali, ó! |
| `a892669a` | 残念だけど / 探偵協会の手柄ではないわ | Pena: não foi / mérito da / Assoc. | Pena: não foi / mérito da / Associação. |
| `658c3516` | 現在マン・オブ・スチームが / 動力源の確保にあたっています | No momento, o Man / of Steam cuida da / fonte de energia. | No momento, o / Homem do Vapor / cuida da fonte / de energia. |
| `2aafd0d9` | 生きた機関として / 自分の体をつないで / 人工太陽を暴走させたのか‥‥‥ | Usou o próprio / corpo vivo / como motor / pra soltar o / Sol... | Usou o próprio / corpo vivo / como motor / pra soltar o / Sol Artificial... |
| `0f0f7baf` | 盗難等に関しては / 探偵協会の方にお願いします | Fale com a Assoc. / de Detetives. | Fale com a / Associação de / Detetives. |
| `5dd1309e` | 裏通りの大スチーム見た？ | Viu o vapor / do beco? | Viu o Vaporzão / do beco? |
| `2dfd1f4b` | 詳しいことは / 探偵協会で調べるといい / ちゃんと資料があるはずだよ | Pesquise os / detalhes na / Agência. Deve ter / os dados lá. | Pesquise os / detalhes na / Associação. Deve / ter os dados lá. |
| `51f3424c` | ４年前にあの大スチームを作って / それからどんどん / 蒸気機械を作りだして | Há 4 anos fez / aquele vaporzão / e, desde / então, só / fabrica / máquinas. | Há 4 anos fez / aquele Vapor / Gigante; desde / então, só faz / máquinas. |

### Itens e mensagens de aquisição (32)

| ID | Japonês | Antes | Depois |
|---|---|---|---|
| `c85137fe` | “古い写真”をあずかった | Recebeu: Foto / antiga. | Pegou: Foto / antiga. |
| `a7dc7f2e` | 「お買い物メモ」を手に入れた | Pegou a Lista de / Compras. | Pegou: Lista de / Compras. |
| `d6f33896` | 「かしこさの刻印」 / 　　　　　　　をひろった | Achou: Marca / da Sabedoria. | Achou: Marca de / Sabedoria. |
| `9fc5763e` | 「ごつい石」 / 　　　　をひろった | Pegou Pedra / grande. | Pegou: Pedra / grande. |
| `6db278dc` | 「たましいのおり」 / 　　　　　　　をひろった | Achou: Gaiola / da alma. | Achou: Gaiola / da Alma. |
| `4804ee9a` | 「ちからの刻印」を手に入れた | Ganhou: Marca / de Força. | Pegou: Marca de / Força. |
| `0c57d305` | 「ガストンの手紙」を渡した | Deu a Carta / do Gaston. | Deu: Carta do / Gaston. |
| `5f6d268b` | 「ガストンの手紙」を預かった | Pegou: Carta de / Gaston. | Pegou: Carta do / Gaston. |
| `cd0f5937` | 「キドニーパイ」を手に入れた | Ganhou: Torta / de Rim. | Pegou: Torta / de Rim. |
| `de326e98` | 「サカナ」を手に入れた | Pegou: Peixe | Pegou: Peixe. |
| `d6fdfeb4` | 「ラブレター」を手に入れた | Recebeu: Carta / de amor. | Pegou: Carta de / amor. |
| `21c9d654` | 「予告状」を手に入れた | Ganhou: Aviso. | Pegou: Aviso. |
| `9e1d6fa3` | 「人形」をうけとった | Recebeu a Boneca. | Ganhou: Boneca. |
| `1fe1e1e7` | 「日記」を手に入れた | Pegou o Diário. | Pegou: Diário. |
| `f513e349` | 「石像の破片」を手に入れた | Pegou: Pedaço | Pegou: Pedaço. |
| `430849ae` | 「身代わり人形」を手に入れた | Ganhou: Boneco / substituto. | Pegou: Boneco / substituto. |
| `787515de` | 「遺言状」を手に入れた | Pegou o / Testamento. | Pegou: / Testamento. |
| `ce7b051d` | 「鉄のパイプ」を手に入れた | Pegou o Tubo de / Ferro. | Pegou: Tubo de / Ferro. |
| `d2e84612` | 『ネコの特徴メモ』をもらった | Pegou: Nota do / gato. | Ganhou: Nota do / gato. |
| `014a4daa` | パンをあげた | Deu pão. | Deu: pão. |
| `dd19b93a` | パンをもらった | Ganhou pão. | Ganhou: pão. |
| `025b49b3` | ピーチパイを５つもらった | Ganhou: 5 peach / pies. | Ganhou: 5 tortas! |
| `a696c89c` | ブツをもらった | Ganhou item. | Ganhou: item. |
| `b1238e9b` | ミニプリオのブロマイドをわたした | Deu a foto do / Miniprio. | Deu: Foto do / Miniprio. |
| `2134d2e1` | 写真をわたした / ペンダントをかえした | Entregou a foto; / devolveu o / colar. | Deu a foto; / devolveu o / pingente. |
| `eea3d211` | 名探偵のコート / 名探偵の帽子 / 名探偵の靴　　　をもらった！ | Recebeu: casaco, / chapéu e / sapato de / detetive! | Ganhou: casaco, / chapéu e / sapato de / detetive! |
| `157f8827` | 機械部品をもらった | Pegou: peça. | Ganhou: peça. |
| `3650a27a` | 歯車をもらった | Pegou a peça | Ganhou a peça |
| `45330a45` | 王家の首飾りを受け取った | Pegou o colar / real. | Pegou: Colar / real. |
| `30159cfd` | 首飾りをわたした | Deu o colar. | Deu: Colar. |
| `1ab1706a` | １０ポンドひろった | Achei 10 libras | Achou 10 libras. |
| `d8bb65d0` | １００ポンドもらった | Ganhou 100 libras. | Ganhou: 100 libras. |

### Ortografia, acentos, inglês vazando e pontuação (27)

| ID | Japonês | Antes | Depois |
|---|---|---|---|
| `c432299f` | あにきー　ケエサツだ！ | Irmão, é a / polícia! | Mano, é a / polícia! |
| `c012076c` | あのさー | Ei... | Hm... |
| `c4e25796` | あ！　あにきだ！ | Ah, é o irmão! | Ah, é o / mano! |
| `643ab74b` | きゃああああああ～～っっ！ | Kyaaaaaaaah! | Aaaaah!! |
| `b8c0640c` | こちら　探偵の / ミス・ホルスタインさん | A detetive miss / Holstein. | A detetive srta. / Holstein. |
| `71f76a56` | こっちは相変わらずだ / なにも変わりはねえよ | Por aqui tá tudo / gual. Nada / mudou. | Por aqui tá tudo / igual. Nada / mudou. |
| `d5d2f287` | ご苦労様でありますっ！ | Bom trabalho, / sir! | Bom trabalho, / senhor! |
| `9a33af24` | じゃあ今日はのこってる / 探偵協会の依頼をこなしましょ | Hoje vamos / despachar os / pedidos que / sobraram. | Vamos despachar / os pedidos da / Associação hoje. |
| `c62fc557` | そっ　そうなの？ | S-sim? É / isso? | S-sim? / É isso? |
| `0aefbbf2` | どうかな？ / なにかわかったかな？ | E então? Descobri / ram algo? | E então? / Descobriram / algo? |
| `bb7f5bda` | なんか用？ | Precisa? | Que quer? |
| `701e0f96` | のこってる / 探偵協会の依頼をこなしましょ | Vamos fazer os / pedidos que / sobraram. | Vamos fazer os / pedidos da / Associação. |
| `d9085e79` | アリエス君も | Aries, tb! | E o Aries! |
| `a321ecca` | カンポウはココでしか / てにはいらないある！ | Kanpo só tem / aqui, em lugar / nenhum! | Kanpô só tem / aqui, em lugar / nenhum! |
| `b6d7f6e8` | グッバーイ！！ | Goodbye!! | Tchau!! |
| `1df4527c` | ドラ‥‥‥ / なんだろう？ | Dra... o que / será? | Dragão...? / O que será? |
| `f5d6d0d4` | ノーノーノー | No no no! | Nada disso! |
| `37965e39` | ノープロブレム / ミスター　エヴァレット | No problem, / mr. Everett! | Sem problema, / sr. Everett! |
| `0f63b91b` | プリティーボーイ / エ～ンド　ガールね！ | Pretty boy e / end girl, né! | Que garoto lindo / e que garota, hein! |
| `3d38c7b0` | ホルスタインさんに / 仕返しするって言ってましたー | Disse que vai / se vingar do / Holstein! | Disse que vai / se vingar da / srta. Holstein! |
| `471f9786` | ミス・マーガレットさん！ | Sra. Margaret! | Srta. Margaret! |
| `35cb9598` | ミス・マーガレットとか / いったっけなぁ | Acho que miss / Margaret... | Acho que srta. / Margaret... |
| `4ff704d6` | 停止チェック | Stop check | Parar teste |
| `59c2be86` | 停止チェック２ | Stop check 2 | Parar teste 2 |
| `67fba3a7` | 夜はいいあるよ / 誰もいないから / ノンビリできるある | Noite é boa: sem / inguém, dá pra / relaxar. | Noite é boa: sem / ninguém, dá pra / relaxar. |
| `61e181ce` | 見てくれよ　この客足！ / まったく誰もここに / よりつきゃしねえ | Olha isso: / inguém encosta / aqui! Nem um / cliente! | Olha isso: / ninguém encosta / aqui! Nem um / cliente! |
| `d9c8dd55` | 警備には / ホルスタインさんが当たるから / ボクらは補欠ってとこかな | O sr. Holstein / fica na guarda, / então somos só / reserva. | A srta. Holstein / fica na guarda, / então somos só / reserva. |

## Observações

- Os 28 rótulos de local foram alinhados ao conjunto curado em `tools/locations.pt-BR.json` (pacote do repositório); o pacote do clone agora mostra os mesmos textos de mapa.
- As telas de fim de capítulo seguem o texto inglês (`Chapter N Ends`), que não traz título; foram padronizadas como "Fim do Capítulo N" (o bloco de 12 bytes de "第８章終わり" mantém "Fim Cap. 8" por tamanho).
- Acentos/ortografia: "inguém"→"ninguém", "gual"→"igual", "Descobri/ram"→"Descobriram", "Ebá"→"Eba", "Aries, tb!"→"E o Aries!", "Okay"→"Ok", "No problem, mr. Everett!"→"Sem problema, sr. Everett!", "Goodbye!!"→"Tchau!!", "No no no!"→"Nada disso!", "5 peach pies"→"5 tortas", "Pretty boy e end girl"→"Que garoto lindo e que garota, hein!", "Stop check"→"Parar teste", "sir"→"senhor", "Dra..."→"Dragão...?"
- Itens: colchetes/parênteses de mensagem de aquisição padronizados ("Pegou: ….", "Achou: ….", "Ganhou: ….", "Deu: …."); "Carta de Gaston"→"Carta do Gaston"; "Marca da Sabedoria"→"Marca de Sabedoria"; "Marca de Retiro"→"Marca de Vigor"; "Gaiola da alma"→"Gaiola da Alma"; "Colar"/"colar" (ペンダント)→"Pingente"/"pingente".
- Não modificados (fora do escopo/precisam de decisão): textos de itens/habilidades em tabelas DAT (`itens-habilidades` 0%), imagens/cenas, e a arte de título; `tools/menus.pt-BR.json` e o restante do trabalho de menus seguem com o worker de menus (t_093969df).
- Bairro: nome canônico **Chinatown** (como já diziam 25 diálogos, o rótulo de mapa "China" e o guia); o menu "Aonde vamos?" (`e007d210`) deixou "Bairro Chinês". Associação: diálogos e menu usam **Associação de Detetives**; só os rótulos de mapa mantêm a abreviação ("Assoc. Det." / "Assoc. de Det."). Duas linhas que ainda diziam "Assoc." (`33b2fd13`, `8cb8ef15`) foram ajustadas para caber no mesmo bloco.
