# FMLUME ユーザーガイド

FMLUME（エフエムリューム）は、FM 音源の音を、オペレーターやアルゴリズムを知らなくても作れるようにした macOS 用のシンセサイザーです。6 オペレーターの FM 音源に、マクロ、Variations（音色の候補づくり）、モジュレーション（16 ルートの Mod Matrix）、エフェクト、トランスゲート、アルペジエーターを備えています。
このガイドは v0.2.1 に対応しています。0.2.0 で広がったモジュレーションの使い方は 16 章にまとめています。

## 1. 動作環境

| 項目 | 内容 |
|---|---|
| OS | macOS 12 以降 |
| CPU | Apple Silicon / Intel（Universal） |
| 形式 | Audio Unit（Logic Pro など）、VST3（Cubase など）、Standalone アプリ |
| 入出力 | MIDI 入力、ステレオ出力（音声入力なし） |
| サンプルレート | 44.1〜192 kHz |
| 動作確認済みの DAW | Cubase |

Cubase は Audio Unit に対応していないため、Cubase では VST3 を使います。
ライセンスは GNU AGPL v3.0 です。

## 2. インストール

[GitHub のリリースページ](https://github.com/cheebow/FMLUME/releases/latest)からインストーラー（`.pkg`）をダウンロードして開き、画面の案内に沿って進めてください。VST3、Audio Unit、Standalone アプリの中から、入れたいものを選べます。次の場所に入ります。

| 形式 | 場所 |
|---|---|
| VST3 | `/Library/Audio/Plug-Ins/VST3/FMLUME.vst3` |
| Audio Unit | `/Library/Audio/Plug-Ins/Components/FMLUME.component` |
| Standalone | `/Applications/FMLUME.app` |

インストーラーは Apple の公証を受けています。

インストール後、DAW でプラグインを再スキャンしてください。メーカー名は **CHEEBOW**、種類はインストゥルメントです。

**アンインストール**

FMLUME を消す前に、残したい User プリセットがあれば、下の `Presets` フォルダーを別の場所にコピーしてバックアップしてください（ブラウザーの **Show Folder** で開けます）。

- **本体だけを消す**（User プリセットや設定を残す）: 上の表の 3 つ（`FMLUME.vst3`、`FMLUME.component`、`FMLUME.app`）を削除します（インストールしなかった形式は、もともとありません）。あとで入れ直すと、残したプリセットをそのまま使えます。
- **ユーザーデータも消す**: 本体の 3 つに加えて、次を削除します。

| 場所 | 中身 |
|---|---|
| `~/Library/Application Support/FMLUME/` | `Presets` フォルダー（User プリセットの `.fmlume` ファイル、お気に入りの `favorites.json`、書き込みの排他に使う隠しファイル `.lock`） |
| `~/Library/Application Support/FMLUME.settings` | Standalone アプリのオーディオ / MIDI の設定（Standalone アプリを使ったときだけ作られます） |

`~` はホームフォルダーです。Finder で **移動** メニューの **フォルダへ移動...** に `~/Library/Application Support/` と入れると開けます。DAW のプロジェクトに保存された音色は、プロジェクトの側に残ります。

## 3. 最初の音を出す

E.Piano の Factory プリセット **Classic Tines** を鳴らして、ノブ 2 つで音の変化を確かめます。

1. DAW でインストゥルメントトラックを作り、FMLUME を挿します（Standalone アプリなら起動して、左上の **Options** からオーディオ / MIDI デバイスを選びます）。
2. 画面上部のプリセット名をクリックしてブラウザーを開き、カテゴリの **E.Piano** を選んで、**Classic Tines** をクリックします。もう一度プリセット名をクリックすると、ブラウザーが閉じます。
3. 鍵盤で和音を弾きます。画面下の鍵盤（88 鍵）をクリックしても鳴ります。強く弾くと、アタックの硬い成分が強くなります。
4. **Macros** の **Brightness** を、50 % から 80 % くらいまで右に回します。FM の変調が深くなって倍音が増え、明るく硬い音になります。左に回すと、倍音が減って丸い音になります。
5. **FX** の **Space** を右に回すと、リバーブ（Reverb）の量と長さが増えます。

終わったら、Option を押しながらノブをクリックすると 50 %（初期値）に戻ります。ほかの音色は、`<` `>` で前後に切り替えて試せます。

鍵盤の左にある **BEND**（ピッチベンド。上下にドラッグし、離すと中央へ戻ります）と **MOD**（モジュレーションホイール。離した位置に残ります）もマウスで動かせます。どちらもダブルクリックで 0 に戻ります。外部の MIDI キーボードのホイールを動かすと、画面のホイールも一緒に動きます。

## 4. 画面の構成

上部のバーは常に表示されます。

![上部のバー。左からプリセットの切り替え、プリセット名、Save、表示の切り替え、OUT](../site/assets/guide/header.jpg)

| 部品 | 働き |
|---|---|
| `<` `>` | 前 / 次のプリセット（一覧の端まで行くと反対の端へ戻ります） |
| プリセット名 | クリックでブラウザーを開く（もう一度クリック、Close、または SIMPLE / ADVANCED を押すと閉じる）。変更があると名前の後ろに `*` が付く |
| Save | いまの音を User プリセットとして保存（名前を入れるダイアログが開きます。7 章） |
| SIMPLE / ADVANCED | 表示の切り替え。**切り替えても音は変わりません**（同じ設定を 2 通りに見せているだけです） |
| ロゴと製品名 | クリックすると **About** の画面が出ます（版、ビルドの種類、形式、ライセンス、製品サイトとこのガイドへのリンク、アップデートの確認。下の「About とアップデートの確認」） |
| OUT | 全体の出力音量（−60〜+12 dB）。**プリセットを切り替えても変わりません**（音色には含まれません）。DAW のプロジェクトには保存されます。スライダーの下の 2 本の細い線は出力メーター（上が左、下が右）です。出力のピークが 0 dBFS の近く（約 −0.4 dBFS 以上）に達すると、赤くなって `LIMIT` と出ます。このとき、出力の安全用のリミッター（約 −0.9 dBFS より上で働き、0 dBFS を超えないようにする）が働いて、ピークが抑えられています |

鍵盤のすぐ上の行（ステータス行）には、操作の結果やエラーが短く表示されます。部品にマウスを置くと、説明（ツールチップ）が出ます。

ウインドウの右下をドラッグすると、大きさを変えられます（960×660 〜 1920×1240）。

### ノブの操作

- 上下（または左右）にドラッグで変更、**Shift を押しながら**で微調整
- **Option を押しながらクリック**で初期値に戻す
- **ダブルクリック**、またはノブの下の値をクリックすると、数値を直接入力できる
- **右クリック**で「Reset to default」（初期値に戻す）と「Type a value...」（数値入力）のメニュー。Advanced 表示の、変調できるノブでは、同じメニューにモジュレーションの項目も出ます（16 章）

OUT スライダーだけは、ダブルクリックで 0 dB に戻ります（数値の入力は値の表示をクリックします）。

### About とアップデートの確認

上部のバーの**ロゴか製品名をクリック**すると、About の画面が出ます（Esc、画面の外のクリック、Close で閉じます）。

- **版とビルドの種類**: `Version 0.2.1` と、正式版（Release）、試用版（Trial build）、開発版（Dev build）の別。試用版と開発版には、ビルドを特定する記号も出ます。
- **動作中の形式**（VST3 / AU / Standalone）、Mac の種類（arm64 / x86_64）、macOS の版。
- ライセンス、著作権、使っているライブラリー、**Product Site**（製品サイト）と **User Guide**（このガイド）へのリンク。
- **Copy Version Info**: 上の情報をクリップボードにコピーします（不具合の報告に貼れます）。
- **Check for Updates**: 押したときだけ、シリーズの公開情報をインターネットから取得して、新しい版があるかを確かめます。新しい版があれば、今の版と最新の版、入手のページとリリースノートへのボタンが出ます。

知っておくこと:

- FMLUME が自分からインターネットに接続するのは、**Check for Updates を押したときだけ**です。起動したとき、画面を開いたときには接続しません。
- 取得するのは、全製品に共通の公開情報のファイル 1 つだけです。お使いの環境、音色、音声などの情報は送りません。
- 新しい版を自動でダウンロードしたり、インストールしたりはしません。
- インターネットにつながっていなくても、演奏・編集・保存にはまったく影響しません。

![About の画面。版、動作中の形式と Mac の種類、ライセンス、リンク、Check for Updates と Copy Version Info](../site/assets/guide/about.jpg)

確認の結果は、ボタンの下に 1 行で出ます（最新なら `You have the latest version (0.2.1).`、新しい版があれば `Version … is available. You have 0.2.1.`、つながらないときは `Could not check for updates. …`）。押すまでは `Updates are checked only when you press the button.` と出ています。

## 5. Simple 表示

普段はここだけで足ります。

![Simple 表示（音色は E.Piano の Classic Tines）](../site/assets/guide/simple.jpg)

- **Macros**: 大きな 4 つのノブ（マクロ 1〜4）。すべての音色で **Brightness**（明るさ）、**Attack**（立ち上がり）、**Release**（余韻）、**Character**（音の癖）です。
- **Character**: マクロ 5〜8。名前と効き方は音色のカテゴリごとに違います（例: E.Piano なら Tine / Body / Bell / Tremolo。7 章の表）。

マクロが 50 % のとき、割り当てた設定は Advanced 表示に出ている値（音色の基準の値）のままで鳴ります。50 % から左右に回すと、その分だけ基準から増減した値で鳴ります。マクロを回しても、Advanced 表示の値（基準）は変わりません。基準を変えるのは、Advanced 表示で設定を直接変えたときです。Factory プリセットは、マクロがすべて 50 % の状態で収録しています。User プリセットとして保存すると、マクロの位置も一緒に保存され、読み込むとその位置に戻ります（基準の値も保存されるので、保存したときと同じ音になります）。何も割り当てられていないマクロは薄く表示されます。ノブにマウスを置くと、そのマクロが動かす設定の一覧が出ます。割り当ては Advanced の Filter & Mod タブ（Macro Editor）で変えられます。

- **FX**: 4 つのノブで、エフェクトをまとめて動かします。マクロと同じく、50 % のときは FX タブの設定のままで、そこから左右に回すと変わります。Factory プリセットでは 4 つとも 50 % です。

| ノブ | 動かすもの |
|---|---|
| Warmth | Drive と、EQ の低域・高域のバランス |
| Width | Chorus の量とステレオの広がり |
| Space | Reverb の量と長さ |
| Echo | Delay の量と繰り返し |

  対応するエフェクトが Advanced の FX タブで OFF になっているときは効きません（収録音色では、この 4 つに関係するエフェクトは ON になっています）。**FX Bypass** を ON にすると、すべてのエフェクトを通さなくなります（各エフェクトの ON / OFF の設定は残ります）。

- **Trance Gate**: **Gate** スイッチで ON。**Pattern**（パターン）と **Rate**（1 ステップの長さ）を選べます。ウインドウに余裕があれば、**Stereo** と **Width** も表示されます。細かい編集は Advanced の Rhythm タブで行います。
- **Arpeggiator**: **Arp** スイッチで ON。**Mode**（順番）と **Rate** を選べます。
- 最下行に、カテゴリ、タグ、音色の説明が表示されます。

### Variations

いまの音を元に、少しずつ違う音色の候補を 8 つ作ります。

![Variations。候補 B を試聴しているところ](../site/assets/guide/variations.jpg)

1. **Generate** を押すと、候補 A〜H が作られます。候補はできた順にタイルに現れます（待っている間もほかの操作はできます）。
2. タイルをクリックすると、その候補で短い和音（C4 と G4）が鳴ります。別のタイルを選ぶまでは、鍵盤もその候補の音で鳴ります。**Original** を押すと、元の音に戻ります。
3. 気に入ったら **Keep this sound** で、いまの音として採用します。近いけれど少し違う、というときは **More like this** で、その候補を元に新しい 8 つを作ります。

| 部品 | 働き |
|---|---|
| 方向（Any direction） | Brighter / Darker / Warmer / More Metallic / Softer / Punchier / More Motion の中から、候補を寄せる方向を選ぶ。必ずそう聞こえるとは限らない目安です |
| 変化の大きさ | Subtle changes / Medium changes / Wild changes。Wild では結線やモジュレーターの比率も変わることがある |
| Keep unchanged... | 変えたくない部分を選ぶ（Operator routing and waveforms、Pitch ratios、Envelopes、Effects、各マクロ）。選んだ数がボタンに `(2)` のように出る |
| New set | 同じ元の音から、別の 8 つを作り直す（Generate を押したあとはこの名前になります） |
| Previous set | 1 つ前の候補の組に戻る（20 組まで） |
| Done | 候補を閉じて、いまの音に戻る |

- **Keep this sound を押すまで、いまの音は変わりません**。押すと元の音は置き換わります。元の音を残したいときは、先に Save で保存してください。採用した音はまだ保存されていないので、残すなら Save します。
- 採用しても、Rhythm タブの設定（Arp、Chord、Trance Gate）、マクロの位置、Unison などは変わりません。
- 候補は、元の音と同じくらいの大きさに聞こえるように、音量（Performance タブの Preset Level）を合わせてあります。合わせきれない候補は出しません。
- タイルの説明に `(safe fallback)` と出る候補は、条件に合う候補が作れなかったときに代わりに作った、小さな変化の候補です。
- 候補を試聴している途中でノブなどを動かすと、試聴は終わり、元の音への編集になります。プリセットを読み込むと、候補は閉じます。

## 6. Advanced 表示

5 つのタブで、すべての設定を編集できます。

### Operators

FM の音は、6 つのオペレーター（OP 1〜6）のつなぎ方で決まります。**キャリア**（Carrier）は直接聞こえる音、**モジュレーター**（Modulator）は、つないだ先の音色を変える（明るさや金属っぽさを足す）役目です。上段が結線図（Routing）、下段が選んだオペレーターの設定です。

![Operators タブ（Classic Tines。結線は Algorithm 9 Twin Stacks）](../site/assets/guide/operators.jpg)

**結線図**

- 箱をクリックすると、そのオペレーターを選びます。下段と右側の表示が切り替わります。
- 箱から別の箱へドラッグすると、つながります（ドラッグ元が、ドラッグ先を変調します）。ループになる接続と、すでにある接続はできません。
- 線をクリックすると、その接続を選びます。右側に `Connection 1 > 2` と **FM Amount**（変調の深さ、0〜16）、**Remove**（接続を消す）が出ます。
- キャリアは下の段に並び、`OUT` の線につながります。箱の中の数字は Ratio（Fixed のときは Hz）です。OFF のオペレーターは薄く表示されます。
- 見出しの行に、凡例（Carrier (heard) / Modulator (shapes the tone) / Feedback）と、いまの結線に当たるテンプレートの名前（`Algorithm 5  Dual Carrier` など。どれにも当たらなければ `Custom routing`）が出ます。

**右側**

- 選んだオペレーターの番号と役割（carrier / modulator / off）、**On** スイッチ（オペレーターの ON / OFF）、役割の説明。
- **Fit macros 1-4 to routing**: マクロ 1〜4（Brightness / Attack / Release / Character）が、いまの結線に合わせて働くように割り当て直します。手で結線を変えたあとに使います。確認のダイアログで **Fit** を押すと実行します。Macro Editor でマクロ 1〜4 に設定した割り当ては置き換わります（マクロ 5〜8 とノブの位置は変わりません）。割り当て直しても何も変わらないときは、押せない状態になります。

**Templates... / Expand**

- **Templates...**: 18 種類の結線のテンプレートから選びます（一覧では、いまの結線に当たるテンプレートが枠で示されます）。変わるのは、つなぎ方、使うオペレーター（使わないものは OFF）、どれがキャリアか、フィードバックの有無です。各オペレーターの比率やエンベロープなどはそのまま残り、すでにあった接続の深さも引き継がれます。マクロ 1〜4 も自動で割り当て直されます。
- **Expand**: 結線図をタブ全体に広げます。テンプレートが上に一列で並び、右側に選んだオペレーターの Ratio / Level / Output / Feedback が出ます。**Collapse** で元に戻ります。

![Expand で結線図を広げたところ。上の列が 18 種類のテンプレート](../site/assets/guide/operators_expanded.jpg)

**下段（OP n）**

| パネル | 設定 |
|---|---|
| Oscillator | 波形の図（表示のみ）、波形（Sine / Triangle / Saw / Pulse）、音程の決め方（Ratio (follows the key) / Fixed Hz。Fixed Hz にすると鍵盤に関係なく同じ高さ）、**Key sync**（ON: 弾くたびに Phase の位置から始まる。OFF: 位相は止まらずに回り続け、Phase は使わない。そのとき Phase のノブは薄く表示され、波形の図も Phase でずれない。値は残る）、**Snap ratio**（ON: Ratio のノブが 0.5 刻み、1 未満では 1/8 刻みに止まる。数値入力には効きません）。ノブは **Ratio**（または **Fixed Hz**）、**Detune**（±100 セント）、**Feedback**（自分自身への変調）、**Phase** |
| Envelope | 音量（モジュレーターなら音色）の時間変化。図の点をドラッグして変えられます（1 つ目: Attack の時間、2 つ目: 左右で Decay の時間・上下で Sustain の高さ、3 つ目: Release の時間）。下の 4 つのノブでも同じ値を変えられます |
| Level & Response | **Level**（キャリアなら音量、モジュレーターなら掛かる強さ）、**Output**（そのオペレーターを直接聞かせる量。0 より大きいとキャリアになる）、**Vel > Level**（弱く弾くと音量が下がる度合い）、**Vel > Tone**（弱く弾くと、このオペレーターが掛ける変調が弱まる度合い）、**Key Track**（音程が鍵盤にどれだけ付いていくか） |

### Filter & Mod

上の **Global Sources / Voice Sources / Matrix / Macros** のボタンで、4 つのページを切り替えます（スクロールはありません）。

- **Global Sources**: フィルター、LFO 1 / LFO 2、Mod Envelope 1 / 2（全部の音に共通のソース）。
- **Voice Sources**: Voice LFO と Voice Mod Envelope（音ごとに動くソース。16 章の「Global と Voice」）。
- **Matrix**: Mod Matrix の 16 本のルート（16 章）。
- **Macros**: Macro Editor（マクロの中身）。

![Filter & Mod タブの Global Sources ページ。下に変調のソースのチップが GLOBAL / VOICE / MACRO に分かれて並ぶ](../site/assets/guide/filter_mod.jpg)

**Filter**: 種類（Off / Low-pass 12 dB / Low-pass 24 dB / High-pass 12 dB / Band-pass 12 dB）と、**Cutoff**、**Resonance**、**Drive**。Off のときノブは薄く表示されます。フィルターは全部の音に 1 つだけ掛かります（音ごとではありません）。

**LFOs**（LFO 1 / LFO 2）: 周期的に揺れる信号です。それだけでは音は変わらず、Mod Matrix で行き先を決めて使います。

| 設定 | 内容 |
|---|---|
| 波形 | Sine / Triangle / Saw / Square / Random |
| Rate | 速さ（0.02〜20 Hz） |
| Tempo sync / 分割 | ON にすると、テンポに合わせた長さ（1/1〜1/64、付点と 3 連を含む）で揺れる |
| Retrigger | 弾くたびに Start phase の位置から始める |
| Start phase | 揺れの開始位置 |

**Mod Envelope 1 / Mod Envelope 2**: 弾くたびに動く、音量とは別のエンベロープです（2 つあり、それぞれ別の形にできます）。図の点のドラッグ、または Attack / Decay / Sustain / Release のノブで変えます。これも Mod Matrix で行き先を決めて使います。

**Mod Matrix**（Matrix ページ）: 16 本のルートで、「何で（ソース）」「何を（行き先）」「どれだけ」動かすかを決めます。使い方は 16 章です。

**Macro Editor**（Macros ページ）: マクロの中身を編集します。マクロが Mod Matrix で動かされているときは、マクロ名の右に「Moved by: …」と出ます。

- 左のメニューでマクロ（Macro 1〜8）を選び、右の欄に名前を入れて Return（24 文字まで）。名前は Simple 表示のノブに出ます。DAW のオートメーションでの名前は「Macro 1」などのままです。
- 空いている行で **Target**（動かす設定）を選ぶと、割り当てが増えます。1 つのマクロに 8 つまでです。外すときは Target を `(none)` にします。
- **Amount**: マクロを端まで回したときに、どれだけ動かすか（−1〜+1。1 で設定の範囲いっぱい）。
- **Range**: 動かせる範囲を、設定の範囲の何 % から何 % までに制限します（両端をドラッグ）。
- **Curve**: Linear / Exp / S-Curve。**Polarity**: Bipolar / Unipolar。
- どの割り当ても、マクロが 50 % のときは何も動かしません（設定は Advanced 表示の値のままです）。Amount と Range は、50 % から回したときの変化の量と範囲を決めます。
- 割り当てられるのは連続的に変わる設定だけです（波形、結線、エフェクトの種類などは対象外）。

### FX

![FX タブ](../site/assets/guide/fx.jpg)

9 種類のエフェクトが、左の一覧の上から順に掛かります。

- 行をクリックすると、そのエフェクトの設定が右に出ます。行の左のスイッチで ON / OFF します。OFF のエフェクトは処理されません。
- 行を上下にドラッグすると、順番を入れ替えられます。入れ替えの瞬間は、ノイズを避けるために音が一瞬小さくなります。
- 一覧の見出しの **Bypass all** は、Simple の FX Bypass と同じスイッチです。

| エフェクト | 設定 |
|---|---|
| EQ | Low Gain / Low Freq、Mid Gain / Mid Freq / Mid Q、High Gain / High Freq |
| Drive | Gain、Tone、Wet、Trim |
| Chorus / Ensemble | Rate、Depth、Width、Wet、Voices（1〜4） |
| Phaser | Rate、Depth、Feedback、Wet |
| Flanger | Rate、Depth、Feedback、Wet |
| Compressor | Threshold、Ratio、Attack、Release、Makeup、Wet |
| Bitcrusher | Bits、Downsample、Wet |
| Delay | Time、Feedback、Stereo、Wet、**Tempo sync**（ON にすると Time の代わりに、その下のメニューの長さを使う） |
| Reverb | Size、Decay、Pre Delay、Damping、Wet |

Delay と Reverb の余韻は、音を離したあとも、Trance Gate が閉じたあとも鳴り続けます。

### Rhythm

![Rhythm タブ。Trance Gate のパターンに Stereo の「Split Gallop」を選んだところ（上段が左、下段が右）](../site/assets/guide/rhythm.jpg)

**Trance Gate** は、音量を 16 ステップのパターンで刻みます。

- **Power** で ON。Simple の Gate スイッチと同じです。
- グリッドを**クリック**（またはなぞる）とステップの ON / OFF、**Option を押しながら上下にドラッグ**（または右ボタンでドラッグ）すると、そのステップの高さ（音量）を変えられます。
- **Rate**（1 ステップの長さ。1/4〜1/64、付点と 3 連を含む）、**Depth**（刻みの深さ）、**Smooth**（切り替わりのなめらかさ、0〜30 ms）、**Swing**（0〜60 %）。
- **Stereo** を ON にすると、グリッドが上下 2 段（上が左、下が右）になり、左右で別のパターンを組めます。**Width** を下げると左右の差が小さくなり、0 % では左右とも同じ動きになります。
- **Pattern**: 52 種類のパターン（Basic / Straight / Trance / Fast 1/32 / Syncopated / Accent / Fill / Stereo）。選ぶと Rate もそのパターンに合う値になり、Stereo グループを選ぶと Stereo が ON になります。手で編集すると `Custom` と表示されます。
- **Random**（ランダムなパターン。1 ステップ目は必ず開く）、**Clear**（全部開く）、**Invert**（開閉を反転）。元に戻す機能はありません。
- Gate はエフェクトの手前に掛かります。FX Bypass では切れません。

**Arpeggiator** は、押さえた和音を 1 音ずつ順に鳴らします。

- **Power** で ON。Simple の Arp スイッチと同じです。
- **Mode**: Up / Down / Up-Down / Random / As played（押した順）
- **Rate**: 1/4〜1/32T。**Octaves**（1〜4）、**Gate Length**（1 音の長さ、5〜100 %）、**Swing**（0〜60 %）
- **Octave Order**: Across range（すべてのオクターブを通して順に。ド ミ ソ ド' ミ' ソ'）/ Step up / Step down / Step up-down（1 オクターブの中で一回り弾いてから、オクターブを移る）
- **Reset**: ON にすると、DAW を止めたときにパターンを最初からにします。
- 鍵盤をすべて離すと止まります（押さえたままにする Latch はありません）。

**Chord** は、1 つの鍵盤で和音を鳴らします。

- **Chord**: Off / Major / Minor / Sus2 / Sus4 / Dim / Aug / 7 / m7 / maj7
- **Voicing**: Root position / 1st inversion / 2nd inversion
- **Octave**（和音全体を −2〜+2 オクターブ移す）、**Strum**（構成音を少しずつずらして鳴らす、0〜100 ms）
- Arpeggiator と一緒に使うと、和音に広げた音がアルペジオになります。

### Performance

![Performance タブ](../site/assets/guide/performance.jpg)

**Voices**

| 設定 | 内容 |
|---|---|
| Polyphony | 同時に鳴らせる音の数（1〜32） |
| Unison | 1 音に重ねる数（1〜8） |
| Detune / Spread | 重ねた音のずれ（0〜50 セント）と、左右の広がり |
| Glide | 前に弾いた音から、音程がなめらかに移る時間（0〜2 秒） |
| Bend Range | ピッチベンドの幅（1〜24 半音、上下同じ）。音色に保存されます |
| Mono | 1 音ずつ鳴らす（後から弾いた音が優先） |
| Legato | Mono のとき、鍵盤を押さえたまま次を弾くと、アタックし直さずに音程だけ移る |

下に、いまの設定で同時に鳴らせる最大の音の数が表示されます。Unison を重ねた合計は 64 までなので、Unison を増やすと同時に鳴らせる数が減ることがあります。

**Output**

- **Master**: 上部の OUT と同じ設定です。**Pan**: 全体の左右の位置。
- **Preset Level**: その音色の音量の補正（−24〜+12 dB）。プリセットに保存されます。自分で作った音色がほかより大きい / 小さいときは、OUT ではなくこちらで合わせます。0.2.0 から DAW のオートメーションの対象です（名前は「Preset Level」）。プリセットを読み込むと、そのプリセットの値に変わります（OUT は変わりません）。ダブルクリックで 0 dB。
- **Quality**: FM 音源の内部処理の細かさ。Eco (1x) / Standard (2x) / High (4x)。上げると、高い音域で起きやすい濁り（折り返しノイズ）が減り、CPU の負荷と遅れ（数サンプル。DAW に報告されます）が増えます。切り替えるとき、鳴っている音は短くフェードします。

Master、Pan、Quality はプロジェクトの設定で、プリセットを切り替えても変わりません。

**Preset Level と OUT の違い**

| | Preset Level | OUT（Master） |
|---|---|---|
| 役目 | 音色ごとの音量をそろえる | 曲の中での FMLUME 全体の音量を決める |
| 範囲 | −24〜+12 dB | −60〜+12 dB |
| 保存される場所 | プリセット（音色）と、DAW のプロジェクト | DAW のプロジェクトだけ |
| プリセットを切り替えると | そのプリセットの値に変わる | 変わらない |
| DAW のパラメーター名 | Preset Level（0.2.0 で追加） | Master Gain |
| モジュレーションの行き先 | ならない | ならない |

2 つは別々に効き、両方を通った音が出ます。音色を作るときは Preset Level でほかの音色と大きさをそろえ、ミックスでは OUT（または DAW のフェーダー）で調整する、と使い分けます。Factory 音色には、音色ごとの Preset Level の値が入っています。

## 7. プリセット

![プリセットブラウザー](../site/assets/guide/browser.jpg)

ブラウザーでは次のことができます。

| 操作 | 内容 |
|---|---|
| 検索 | 名前・説明・タグ・カテゴリ・作者から探す（複数の語はすべてを含むものに絞る）。Esc でブラウザーを閉じる |
| カテゴリ / Favorites | カテゴリやお気に入りで絞り込む |
| タグのボタン | 音色に付いているタグで絞り込む（一度に 1 つ）。**Clear** で解除 |
| 行の左端の ★ | クリックでお気に入りに入れる / 外す（音色は切り替わりません） |
| 行のクリック | その音色を読み込む |
| Init... | カテゴリを選んで、そのカテゴリの出発点の音色（`Init Bell` など）から作り始める。一覧の音色ではないので、作った音は保存する |
| Save As... | 名前を付けて User プリセットとして保存（上部の Save と同じ） |
| Delete | 選んでいる User プリセットを削除（Factory は削除できません）。確認のダイアログで Delete を押すと消えます |
| Import... | `.fmlume` ファイルを User プリセットとして取り込み、読み込む |
| Export... | いまの音を `.fmlume` ファイルに書き出す |
| Show Folder / Rescan | User プリセットのフォルダーを Finder で開く / フォルダーを読み直す |

**保存について**

- Save（Save As...）では名前だけを入れます。カテゴリ、タグ、説明は、いまの音色のものを引き継ぎます。
- 同じ名前の User プリセットがあるときは、上書きしてよいか確認します。Factory プリセットが上書きされることはありません。
- 新しいバージョンの FMLUME で作ったプリセットも開けます。このバージョンにない設定（新しいエフェクトなど）は使わずに読み込み、そのことをステータス行で知らせます。そのため、作ったときと同じ音にならないことがあります。
- 取り込んだファイルは、元のファイルとは別の User プリセットになります。同じ名前がすでにあれば、`名前 2` のように番号が付きます。古い形式のファイル（以前のビルドの、2 つの音を切り替える Morph 機能を使ったもの）は、1 つ目の音だけを読み込み、そのことをステータス行で知らせます。
- exFAT・FAT32 や一部のネットワーク共有のディスクへ新しい名前で Export するときは、書き出し先のフォルダーに `.lock` というファイルができることがあります。ほかの FMLUME が同じフォルダーへ同時に書き出しても、既にあるファイルを置き換えないためのものです。ほかの FMLUME がそのフォルダーを使っているときは、何も書かずに理由を表示します。

**プリセットを切り替えたときに変わるもの**: 音色のすべての設定に加えて、マクロと FX（Warmth など）のノブの位置、Polyphony / Unison / Detune / Spread、Arp と Gate の ON / OFF。**変わらないもの**: OUT（Master）、Pan、Quality、FX Bypass。

収録している Factory プリセットは 176 音色です（0.2.0 で 24 音色を足しました。それまでの 152 音色は、名前も音も変えていません）。マクロ 1〜4 はすべての音色で共通、マクロ 5〜8 はカテゴリごとに違います（下の表は主な名前で、音色によって一部違うことがあります）。**Arp** カテゴリの音色は、読み込むと Arpeggiator が ON になり、和音を押さえるだけでアルペジオが鳴ります（DAW を再生していなくても、Standalone でも動きます）。

| カテゴリ | 数 | マクロ 5〜8 |
|---|---|---|
| Arp | 33 | 音色の種類による（Snap / Body / Damping / Space など） |
| E.Piano | 15 | Tine / Body / Bell / Tremolo |
| Bell | 16 | Metallic / Shimmer / Decay / Motion |
| Bass | 15 | Growl / Punch / Weight / Drive |
| Lead | 15 | Bite / Glide / Edge / Width |
| Pad | 15 | Softness / Width / Movement / Air |
| Poly | 13 | Sweep / Detune / Sub / Motion |
| Pluck | 15 | Snap / Body / Damping / Space |
| Brass | 15 | Bite / Body / Attack Shape / Ensemble |
| Keys | 12 | Digital / Body / Ring / Width |
| SFX | 12 | Chaos / Pitch Sweep / Texture / Tail |

**0.2.0 で足した 24 音色**は、弾き方や音域、鳴らしている間の動き、モジュレーションホイールで表情が変わる音色です（各カテゴリの一覧の最後に並びます）。

| カテゴリ | 音色 | 表情の付け方 |
|---|---|---|
| E.Piano | Crystal Cascade EP / Wheel Suitcase EP / Living Tines | 強く弾くと、ガラスのような高い倍音が少し遅れて広がる / ホイールでトレモロが掛かる / 音ごとに tine の響きが消えていく |
| Bell | Touch Carillon / Beating Glass Bells / Rosewood Marimba | 弱いと丸く、強いと金属的に / 音ごとにうなりが動く（ホイールで広いホール）/ 低い音は木の響き、高い音は澄む |
| Pluck | Steel Pick Pluck / Ping Pong Pulse Pluck / Tremolo Mandolin | 強いピックで倍音が鳴る / 8 分で左右に跳ねる（ホイールでエコー）/ 押さえている間、トレモロで弾き続ける |
| Bass | Dynamic Finger Bass / Wheel Growl Bass / Sixteenth Pulse Bass | 強く弾くとうなる、低い音ほど太い / ホイールで歪んだうなりに / 長い音が 16 分で刻まれる |
| Lead | Wheel Vibrato Lead / Vocal Bloom Lead / Sync Sweep Lead | ホイールでビブラート、アフタータッチで明るく / 伸ばすと後からビブラートが掛かる / 弾くたびに倍音が駆け下りる |
| Brass | Crescendo Brass / Accent Horns / Ballad Trumpet | ホイールでクレッシェンド / 音程をしゃくり上げ、アクセントでオクターブが加わる / 伸ばした音に後からビブラート |
| Pad | Staggered Pad / Bloom Pad / Tide Pad | 音ごとに別の周期でゆっくり動く / 押さえていると明るく開き、オクターブ上が加わる / とても遅い LFO が Brightness のマクロを動かす |
| Arp | Fading Stairs Arp / Wheel Build Arp / Bloom Triplet Arp | 上のオクターブほど小さく澄んで遠ざかる / ホイールで暗い刻みから開いたリフへ / 3 連符の 1 音ずつが後からふくらむ |

DAW のプロジェクトには、プリセット名だけでなく**すべての設定**が保存されます（編集済みの `*` も残ります）。プリセットファイルを消しても、プロジェクトの音色は変わりません。

## 8. MIDI

| MIDI | 働き |
|---|---|
| ノート | Polyphony の数まで（最大 32）。足りなくなると、離したあと余韻が残っている音、次に最も古い音から止めます |
| ベロシティ | 各オペレーターの Vel > Level / Vel > Tone の量だけ、音量と音色が変わる。Mod Matrix のソース Velocity（最後に弾いた音の強さ）と Voice Velocity（音ごとの強さ）にもなる |
| ピッチベンド | Performance タブの Bend Range の幅で上下 |
| CC1（モジュレーション） | Mod Matrix のソース Mod Wheel。何に効くかは音色ごとで、割り当てのない音色では変化しません（収録音色では 22 音色が使っています。0.2.0 で足した音色では、名前に Wheel の付くものなど 14 音色） |
| アフタータッチ（チャンネルプレッシャー） | Mod Matrix のソース Aftertouch（収録音色では Wheel Growl Bass、Wheel Suitcase EP、Wheel Vibrato Lead の 3 音色が使っています） |
| CC64（サステイン） | 音を伸ばす |
| CC120 / CC123 | すぐに消音 / すべての音をリリース |

ほかの CC とプログラムチェンジには反応しません（MIDI でマクロを動かすには、DAW 側でマクロのパラメーターに割り当ててください）。MPE には対応していません。MIDI チャンネルは区別しません。

## 9. DAW との連携

- Trance Gate、Arpeggiator、LFO と Delay の Tempo sync は DAW のテンポに合います。テンポが得られない場合は 120 BPM で動きます。DAW を止めている間も、内部の時計で動き続けます（Arpeggiator は最初の鍵盤で、すぐにパターンの頭から始まります）。
- DAW に公開しているパラメーターは 23 個です: Master Gain、Master Pan、Polyphony、Unison Voices、Unison Detune、Stereo Spread、Quality、Macro 1〜8、FX Bypass All、FX Warmth / Width / Space / Echo、Arp Enabled、Trance Gate Enabled、Preset Level。最後の Preset Level は 0.2.0 で一覧の最後に足したもので、それまでの 22 個は変えていません（記録済みのオートメーションはそのまま働きます）。オペレーターなどの細かい設定を DAW で動かしたいときは、マクロに割り当てて、そのマクロをオートメーションします。
- FMLUME の中には、編集を取り消す機能（Undo）はありません。DAW の取り消し（Undo）で FMLUME の操作を戻せるかどうかは、DAW によります。DAW が記録できるのは、上の 23 個のパラメーターの変化です。それ以外の設定（Advanced 表示の多くの設定、結線、プリセットの読み込み、Variations の採用など）は DAW のパラメーターとして公開していないので、DAW の取り消しで戻ることは期待できません。
- Quality に応じた遅れ（レイテンシー）を DAW に報告しています。

## 10. 困ったとき

| 症状 | 確認すること |
|---|---|
| 音が出ない | OUT の値。Operators タブでキャリア（Output が 0 より大きいオペレーター）が On になっているか。Filter の Cutoff が極端に低くないか。Gate が閉じたパターンになっていないか |
| プラグインが一覧に出ない | DAW の再スキャン。Cubase では VST3 フォルダー、Logic では Audio Unit の検証結果を確認 |
| 鍵盤を離しても音が続く | Delay / Reverb の余韻、Release の長さ、サステインペダル（CC64）を確認 |
| 編集を元に戻したい | FMLUME の中に取り消し（Undo）の機能はありません。プリセットを読み直すか、Variations の試聴中なら **Original** で元の音に戻ります。DAW の取り消しは、DAW に公開している 23 個のパラメーター（9 章）の変化にだけ効くことがあります（DAW によります）。大きく変える前に **Save** で保存しておくと安心です |
| DAW のキー操作（スペースキーでの再生など）が効かない | FMLUME は、文字の入力欄（検索、マクロ名、ノブの数値入力、保存のダイアログ）にカーソルがある間だけキーを受け取ります。Esc か Return で入力を終えるか、入力欄の外をクリックすると、キーは DAW に戻ります |
| 音が歪む | OUT の下のメーターに `LIMIT` が出ていたら、OUT を下げる（和音や Unison を重ねたときに出やすくなります）。出力の安全用のリミッターが働いて、ピークが 0 dBFS を超えないように抑えられている状態です。音色そのものの歪みなら、Drive、Filter の Drive、Feedback、FM Amount を下げる |
| 音色によって音量がばらつく | 自分の音色は Performance タブの Preset Level で合わせる |
| プロジェクトを開いたら音色が違う | ステータス行に理由が表示されます（保存されていたデータを読めなかった場合、いまの音色のまま残します） |

## 11. 現在の制限

- Windows、AAX、CLAP、AUv3 には対応していません。
- FMLUME の中に、編集の取り消し（Undo / Redo）はありません（DAW の取り消しについては 9 章）。
- MPE、ポリフォニックアフタータッチ、MIDI ラーン、アルペジオの MIDI 出力はありません。
- フィルター、LFO 1 / 2、Mod Envelope 1 / 2 は全部の音で共通の 1 系統です（音ごとに別々には動きません）。Mod Matrix のソース Velocity と Key Track は、最後に弾いた音の値です。音ごとに動かすには、Voice のソース（Voice Velocity / Voice Key Track / Voice LFO / Voice Mod Envelope）を使います。音ごとに働く行き先は、オペレーターの Ratio・Fixed Hz・Detune・Level・Feedback・Output、FM Amount、Pitch です（16 章）。
- Mod Matrix のルートは 16 本までです。オペレーターのエンベロープの時間（Attack など）、上部の OUT、Preset Level は、モジュレーションの行き先になりません。
- Mod Matrix のルート 9〜16、Polarity、Mod Envelope 2、マクロを行き先にしたルート、Voice のソースは、0.1.x の FMLUME では読まれません（16 章の「前の版との互換性」）。
- Arpeggiator に Latch（離しても鳴り続ける機能）はありません。
- プリセットを切り替えた瞬間、前の音の余韻にも、新しいプリセットの音量やフィルターがすぐに掛かります。
- エフェクトの並べ替えは、クロスフェードではなく一瞬音量を下げて行います。

## 12. FM 合成の基礎

FMLUME の音は、FM（周波数変調）という方法で作られます。ここでは、Advanced 表示の Operators タブで使う言葉と、その関係を説明します。Simple 表示だけで音を作るときは、読まなくても困りません。

### オペレーター、キャリア、モジュレーター

**オペレーター**（OP 1〜6）は、1 つの波形を鳴らす音源の部品です。波形（Sine / Triangle / Saw / Pulse）と、音の高さ（Ratio）、大きさ（Level）、時間変化（Envelope）を持ちます。

オペレーターには、2 つの役割があります。

- **キャリア**（Carrier）: その音が、そのまま聞こえるオペレーターです。**Output** が 0 より大きいオペレーターがキャリアになり、結線図では下の段に並んで `OUT` につながります。
- **モジュレーター**（Modulator）: ほかのオペレーターへの線を持ち、つないだ先のオペレーターを変調して、その音色を変えるオペレーターです。変調によって新しい周波数成分が加わります。加わる成分は、音の高さの整数倍（倍音）のこともあれば、整数倍でないこともあります。

1 つのオペレーターが両方を兼ねることもあります（Output が 0 より大きく、ほかのオペレーターも変調している場合）。Output が 0 のモジュレーターは、それ自体の音は聞こえず、変調だけを受け持ちます。

![2 オペレーターの FM。OP 1（モジュレーター）が OP 2（キャリア）を変調し、OP 2 の音が聞こえる](images/guide/fmlume-fm-2op.svg)

いちばん簡単な形は、上の図のように、モジュレーター 1 つがキャリア 1 つを変調する 2 オペレーターの FM です（**Templates...** の `Algorithm 2  Stack 2`）。モジュレーターの波形が、キャリアの波形の進み方（位相）を周期的にずらします。その結果、キャリアの正弦波（Sine）に新しい周波数成分が加わり、明るい音や金属的な音になります。

### 各設定の働きと範囲

Operators タブの設定のうち、FM の音色に直接かかわるものです。値の範囲は、画面のノブで設定できる範囲です。

| 設定 | 範囲 | 働き |
|---|---|---|
| **Ratio** | 0.125〜32 倍 | オペレーターの音の高さを、弾いた鍵盤の音の高さの何倍にするか。1 で鍵盤と同じ、2 で 1 オクターブ上、0.5 で 1 オクターブ下。**Fixed Hz** にすると、鍵盤に関係なく決まった高さ（0.1〜16000 Hz）になります |
| **Level** | 0〜1 | オペレーターの出力の大きさ。キャリアでは音量に、モジュレーターでは変調の強さ（加わる成分の量）に効きます |
| **Output** | 0〜1 | そのオペレーターの音を、どれだけ直接聞かせるか。0 より大きいとキャリアになります |
| **FM Amount** | 0〜16 rad | 接続（線）ごとの変調の深さ。結線図で線をクリックすると、右側に出ます |
| **Feedback** | 0〜1.5 rad | オペレーターが自分自身を変調する量。結線図では、箱の Feedback の印で示されます |

FM Amount と Feedback の単位 rad（ラジアン）は、波形の進み方をどれだけずらすかの量です。数値の大きさの目安として見てください。

**変調の強さ**は、1 つの設定では決まりません。モジュレーターの出力（**Level** と **Envelope** の掛け算）に、接続の **FM Amount** を掛けたものが、変調の強さになります。

- **FM Amount** を 0 にすると、その接続の変調はなくなります。キャリアが Sine で、ほかの接続からの変調も Feedback もなければ、正弦波そのものの音になります。
- **FM Amount** やモジュレーターの **Level** を上げるほど、加わる成分が増えて、明るく硬い音になります。上げすぎると、耳に痛い、ざらついた音になることがあります。
- モジュレーターの **Envelope** は、音色（明るさ）の時間変化になります。例えば Decay を短く、Sustain を 0 にすると、弾いた瞬間だけ明るく、すぐ丸い音に落ち着きます。エレピやベルのアタックは、この形です。
- **Vel > Tone** を上げると、弱く弾いたときに、そのオペレーターが掛ける変調が弱まります。強く弾くほど明るくなる音色を作れます（Vel > Level など、ほかのベロシティの設定とは別に働きます）。

**Feedback** は、オペレーターの出力を自分自身に戻して変調します。上げるほど倍音が増え、Sine の音が、のこぎり波のような明るい音に近づきます。Feedback の効き方も、そのオペレーターの Level と Envelope に応じて変わります。

**Output** と **Level** の関係: キャリアの聞こえる大きさは、Level と Output の両方で決まります。Level はそのオペレーターの出力そのもの（モジュレーターとして使うときの強さにも効く）、Output は聞かせる量です。キャリアの音量だけを変えたいときは Output を、音色全体の音量を合わせたいときは Performance タブの **Preset Level** を使います。

### Ratio と倍音の並び

モジュレーターの **Ratio** は、加わる成分の並び方を決めます。ここでは、正弦波（Sine）どうしの単純な 2 オペレーター（モジュレーター 1 つがキャリア 1 つを変調し、Feedback もない形）で考えます。キャリアの Ratio が 1 のとき、成分は「1 ± モジュレーターの Ratio の整数倍」の位置にできます（マイナスになったものは、その絶対値の位置）。

![モジュレーターの Ratio が 2 なら成分は整数倍に並び、2.76 なら整数倍からずれて並ぶ](images/guide/fmlume-ratio.svg)

- Ratio が **整数**（1、2、3 …）のとき: 成分が鍵盤の音の高さの整数倍に並び、音程がはっきりした音になります。1 なら 1、2、3 … 倍のすべてが並び、2 なら 1、3、5 … 倍の奇数倍だけが並びます。それぞれ、のこぎり波と矩形波に含まれる倍音と同じ並び方ですが、成分の強さや波形まで同じになるわけではありません。
- Ratio が **1.5 のような単純な整数比**（3 : 2）のとき: 成分は 0.5、1、2、2.5 … 倍のように、0.5 倍の整数倍に並びます。整数でなくても調和的に響くことがあり、1 オクターブ下に基音があるように聞こえることもあります。
- Ratio が **単純な整数比から外れた値**（2.76、7.07 など）のとき: 成分が整数倍からずれ、ベルや金属を叩いたような響きになりやすくなります。Factory の Bell カテゴリの音色は、この性質を使っています。

Ratio のノブをドラッグすると、**Snap ratio** が ON（初期状態）のときは 0.5 刻み（1 未満は 1/8 刻み）に止まります。2.76 のような値は、ノブの下の値をクリックして数値で入力します。

### 結線（アルゴリズム）

FMLUME には 6 つのオペレーターがあり、つなぎ方は自由に変えられます（ループになる接続はできません）。代表的な形は **Templates...** から選べます。

- **Stack**（`1>2>3` など）: モジュレーターを直列に重ねます。変調された音で、さらに変調するので、成分の多い、複雑な音になります。
- **Twin Stacks**（`1>2 + 3>4`）: 2 オペレーターの組を 2 つ並べ、2 つのキャリアの音を混ぜます。Classic Tines は、高い倍音のアタック（OP 1 > OP 2）と、柔らかい胴鳴り（OP 3 > OP 4）を、この形で重ねています。
- **Bell Pair**（`(1,2)>3 + 4>5`）: 整数倍からずれた成分を作る Ratio のモジュレーターを組み合わせて、ベルの響きを作る形です。Crystal Bell が使っています。
- **Organ**（`1+2+3+4+5+6`）: 変調を使わず、6 つのキャリアの音を足します（Ratio を 1、2、3 … にすると、オルガンの音栓のように倍音を足せます）。

### 試してみる: 2 オペレーターの変化を聴く

E.Piano の **Classic Tines** で、OP 1 > OP 2 の組を動かして、FM の変化を確かめます。

1. **Classic Tines** を読み込み、**ADVANCED** を押して **Operators** タブを開きます。
2. 結線図で、OP 1 から OP 2 への線をクリックします。右側に `Connection 1 > 2` と **FM Amount**（`1.40 rad`）が出ます。
3. 鍵盤を弾きながら、**FM Amount** を 0 まで下げます。高い倍音のアタックが消え、OP 2 自身の正弦波と、OP 3 > OP 4 の丸い音が残ります。次に 4 くらいまで上げると、アタックが硬く、きらびやかになります。
4. OP 1 の箱をクリックして、**Level & Response** の **Vel > Tone**（`0.800`）を 0 にすると、OP 1 が OP 2 に掛ける変調の深さが、弾く強さで変わらなくなります。ほかのベロシティの働き（各オペレーターの **Vel > Level** による音量の変化など）はそのまま残るので、弾く強さで音量は変わります。
5. 試し終わったら、プリセットを読み直して元に戻します（FMLUME の中に Undo はありません）。

## 13. 音作りの考え方

FMLUME では、次の順に進めると、迷わずに音を作れます。

1. **近い音色から始める**: ブラウザーで、目的に近いカテゴリと音色を選びます。ゼロから作るより、Factory プリセットから始めるほうが早く、音量も整っています。カテゴリの出発点の音色（**Init...**）から始めることもできます。
2. **マクロで大まかに寄せる**: Simple 表示の **Brightness**（明るさ）、**Attack**（立ち上がり）、**Release**（余韻）、**Character**（音の癖）と、カテゴリごとのマクロ 5〜8 で、方向を決めます。マクロは、FM Amount やエンベロープなど、関係する複数の設定をまとめて動かします。
3. **Variations で候補を探す**: 方向は決まったけれど、決め手がないときは、**Generate** で 8 つの候補を作って聴き比べます（5 章）。変えたくない部分は **Keep unchanged...** で守れます。
4. **Advanced で仕上げる**: 気になる部分だけを、Advanced 表示で直します。音色の性格は Ratio、明るさは FM Amount とモジュレーターの Level、明るさの時間変化はモジュレーターの Envelope、音量の時間変化はキャリアの Envelope、と分けて考えると、どこを触ればよいかが分かります。
5. **エフェクトとリズムを加える**: Simple の **FX**（Warmth / Width / Space / Echo）で空間を、必要なら **Trance Gate** や **Arpeggiator** でリズムを加えます。
6. **保存する**: **Save** で User プリセットとして保存します。音量がほかの音色と揃わないときは、保存の前に Performance タブの **Preset Level** で合わせます。

FM の音作りでは、次のことを覚えておくと便利です。

| したいこと | 触るところ |
|---|---|
| 明るく / 暗くする | Brightness マクロ。細かくは、接続の FM Amount、モジュレーターの Level |
| アタックだけ明るくする | モジュレーターの Envelope（Decay を短く、Sustain を下げる） |
| 金属的にする / 素直にする | モジュレーターの Ratio を単純な整数比から外れた値（2.76 など）に / 整数や 1.5 のような単純な比に |
| 弾く強さで音色を変える | モジュレーターの Vel > Tone |
| 1 オクターブ下の音を足す | Ratio 0.5 のキャリアを足す（Output を上げる） |
| ざらつき、荒さを足す | Feedback、Character マクロ |
| 揺らぎを足す | Mod Matrix で LFO 1 / LFO 2 を FM Amount や Pitch へ（16 章） |
| 強く弾いた音だけ、高い音だけを変える | Voice Velocity / Voice Key Track を、モジュレーターの Level や FM Amount へ（16 章の「音作りの例」） |
| ホイールで表情を付ける | Mod Wheel を、FM Amount、エフェクト、マクロへ（16 章） |

## 14. 実践的な音作りのレシピ

それぞれのレシピは、Factory プリセットを出発点にします。表の「元の値」は Factory プリセットに保存されている値、「例」はこのガイドが勧める操作の一例です。耳で確かめながら、好みの値を探してください。どのレシピも、終わったら **Save** で別の名前を付けて保存すると、元の Factory プリセットは変わりません。

オペレーターの設定は、Advanced 表示の **Operators** タブで、結線図の箱（オペレーター）か線（接続）をクリックしてから変えます。数値は、ノブの下の値をクリックして入力できます。

### ベル: Crystal Bell

Bell カテゴリの **Crystal Bell** は、整数倍からずれた成分を作る Ratio（2.76、7.07 など）のモジュレーターで、ベルの響きを作っています（結線は `Algorithm 15  Bell Pair`）。

| オペレーター | 役割 | 元の値 |
|---|---|---|
| OP 1 | モジュレーター（OP 3 へ、FM Amount 2.20 rad） | Ratio 3.50、Level 0.800、Decay 1.80 s |
| OP 2 | モジュレーター（OP 3 へ、FM Amount 1.00 rad） | Ratio 7.07、Level 0.500、Decay 0.600 s |
| OP 3 | キャリア | Ratio 1.00、Output 1.00、Decay 3.50 s |
| OP 4 | モジュレーター（OP 5 へ、FM Amount 1.60 rad） | Ratio 2.76、Level 0.700 |
| OP 5 | キャリア | Ratio 1.00、Detune 6 ct、Output 0.700、Decay 4.50 s |

1. 中音域から高音域で、単音を長めに弾きます。弾いた瞬間の金属的な成分が、時間とともに消えていきます（モジュレーターの Sustain が 0 で、Decay で減っていくため）。
2. Simple 表示の **Metallic**（マクロ 5）を 75 % くらいにします。3 つの接続の FM Amount が上がり、打った瞬間の金属的な響きが強くなります。
3. **Decay**（マクロ 7）を右に回すと、キャリアの Decay と Release が延びて、余韻が長くなります。
4. Advanced 表示で OP 4 を選び、**Ratio** を `2.76` から `2` に変えます（数値で入力）。OP 4 > OP 5 の組の成分が整数倍に並び、ベルらしさが減って、音程のはっきりした音になります。違いを聴いたら `2.76` に戻します。
5. OP 1 から OP 3 への線をクリックし、**FM Amount** を `2.20` から `4` くらいに上げると、打撃音が硬く、にぎやかになります（範囲は 0〜16 rad）。

### FM エレピ: Classic Tines

E.Piano カテゴリの **Classic Tines** は、2 オペレーターの組を 2 つ重ねたエレピです（`Algorithm 9  Twin Stacks`）。

| オペレーター | 役割 | 元の値 |
|---|---|---|
| OP 1 | モジュレーター（OP 2 へ、FM Amount 1.40 rad） | Ratio 14.0、Level 0.550、Decay 0.250 s、Sustain 0、Vel > Tone 0.800 |
| OP 2 | キャリア（アタックの成分） | Ratio 1.00、Output 1.00、Decay 2.20 s |
| OP 3 | モジュレーター（OP 4 へ、FM Amount 1.80 rad） | Ratio 1.00、Level 0.750、Vel > Tone 0.700 |
| OP 4 | キャリア（胴鳴り） | Ratio 1.00、Detune 3 ct、Output 0.900 |
| OP 5 | 鳴っていない（Bell マクロ用） | Ratio 4.00、Output 0 |

OP 1 の Ratio 14 と短い Decay が、エレピ特有の「コーン」という硬いアタックを作っています。

1. 和音を、強弱を付けて弾きます。強く弾くとアタックが硬くなるのは、OP 1 の **Vel > Tone** が 0.800 と大きいためです。
2. **Tine**（マクロ 5）を右に回すと、OP 1 > OP 2 の FM Amount と OP 1 の Decay が増え、アタックが強く長くなります。**Body**（マクロ 6）は、OP 3 > OP 4 の胴鳴りの明るさです。
3. **Bell**（マクロ 7）を右に回すと、OP 5（Ratio 4、2 オクターブ上の正弦波）の Output が 0 から最大 0.6 まで上がり、ベルのような高い音が重なります。50 % より左では変わりません。
4. **Tremolo**（マクロ 8）を右に回すと、Mod Matrix の 1 番（LFO 1 → Pan、LFO 1 は 4.5 Hz）の Amount が上がり、音が左右に揺れます。50 % より左では変わりません。
5. もっと柔らかいエレピにするときは、Advanced 表示で OP 1 の **Level** を `0.550` から `0.35` くらいに下げます。アタックの成分が弱まり、丸い音になります。

### ベース: FM Bass One

Bass カテゴリの **FM Bass One** は、モジュレーターを直列に 2 つ重ねたベースです。**Mono** が ON で、1 音ずつ鳴ります。

| オペレーター | 役割 | 元の値 |
|---|---|---|
| OP 1 | モジュレーター（OP 2 へ、FM Amount 1.60 rad） | Ratio 1.00、Level 0.800、Feedback 0.400 rad、Decay 0.250 s、Sustain 0.200 |
| OP 2 | モジュレーター（OP 3 へ、FM Amount 2.20 rad） | Ratio 1.00、Level 0.900、Decay 0.350 s、Sustain 0.300 |
| OP 3 | キャリア | Ratio 1.00、Output 1.00、Sustain 0.700 |
| OP 4 | 鳴っていない（Weight マクロ用） | Ratio 0.500、Output 0 |

1. 低音域（C1〜C3 あたり）で、短い音を弾きます。
2. **Punch**（マクロ 6）を右に回すと、OP 2 > OP 3 の FM Amount が上がり、OP 2 の Decay が短くなって、アタックが締まります。
3. **Growl**（マクロ 5）を右に回すと、OP 1 > OP 2 の FM Amount と OP 1 の Feedback が上がり、うなるような荒い音になります。
4. **Weight**（マクロ 7）を右に回すと、OP 4（Ratio 0.5、1 オクターブ下）の Output が上がり、EQ の低域も持ち上がります。低域が出すぎるときは控えめにします。
5. もっと短く弾むベースにするときは、Advanced 表示で OP 2 の Envelope の **Decay** を `0.350 s` から `0.15 s` くらいにします。明るさがすぐに引いて、短く弾む音になります。
6. スライドさせたいときは、Performance タブで **Legato** を ON にし、**Glide** を 0 から `0.08 s` くらいにします（範囲は 0〜2 秒）。

### ブラス: FM Brass Section

Brass カテゴリの **FM Brass Section** は、モジュレーターの立ち上がりをキャリアより少し遅くして、吹き始めに明るさが開いていく金管らしさを作っています。

| オペレーター | 役割 | 元の値 |
|---|---|---|
| OP 1 | モジュレーター（OP 2 へ、FM Amount 2.60 rad） | Ratio 1.00、Level 0.850、Feedback 0.700 rad、Attack 0.060 s、Vel > Tone 0.700 |
| OP 2 | キャリア | Ratio 1.00、Output 1.00、Attack 0.040 s、Sustain 0.900 |
| OP 3 | モジュレーター（OP 4 へ、FM Amount 1.40 rad） | Ratio 1.00、Level 0.600、Attack 0.080 s |
| OP 4 | キャリア | Ratio 2.00、Detune 4 ct、Output 0.500 |

1. 和音を伸ばして弾きます。強く弾くと明るく、弱く弾くと柔らかくなります（OP 1 の Vel > Tone が 0.700）。
2. **Bite**（マクロ 5）を右に回すと、OP 1 > OP 2 の FM Amount と OP 1 の Feedback が上がり、鋭い音になります。
3. **Attack Shape**（マクロ 7）を右に回すと、OP 1 と OP 3（モジュレーター）の Attack が延び、明るさがゆっくり開くようになります。
4. 同じことを Advanced 表示で細かく決めるなら、OP 1 の Envelope の **Attack** を `0.060 s` から `0.15 s` くらいにします（範囲は 0.001〜20 s）。キャリアの Attack（OP 2）より長くすると、音が出てから明るさが追いかけてくる、ゆっくりした吹き方になります。
5. **Ensemble**（マクロ 8）で Chorus と OP 4 の Detune が増え、人数の多いセクションのような広がりになります。

### パッド: Warm FM Pad

Pad カテゴリの **Warm FM Pad** は、ゆっくり立ち上がる 2 組のオペレーターに、フィルターとユニゾンを組み合わせたパッドです（`Algorithm 9  Twin Stacks`）。

| 部分 | 元の値 |
|---|---|
| OP 1 > OP 2 | OP 1: Level 0.600、Attack 0.800 s。FM Amount 1.50 rad。OP 2: Detune −6 ct、Output 1.00 |
| OP 3 > OP 4 | OP 3: Ratio 2.00、Level 0.500、Attack 1.20 s。FM Amount 1.20 rad。OP 4: Detune 6 ct、Output 0.900 |
| Filter | Low-pass 12 dB、Cutoff 5200 Hz、Resonance 0.150 |
| Performance | Unison 2、Detune 12 ct、Spread 80 % |
| Mod Matrix | 1 番: LFO 1（0.25 Hz）→ FM 1>2（OP 1 > OP 2 の FM Amount）、Amount 4 %。2 番: LFO 2（0.13 Hz）→ Filter Cutoff、Amount 0 %（Movement マクロが上げる） |

1. 和音を長く伸ばします。
2. **Softness**（マクロ 5）を右に回すと、2 つの接続の FM Amount と Filter の Cutoff が下がり、暗く柔らかい音になります。
3. **Movement**（マクロ 7）を右に回すと、LFO による揺れが深く、速くなります（Mod Matrix の 1 番と 2 番の Amount と、LFO 1 の Rate を上げます）。**Air**（マクロ 8）は、EQ の高域とリバーブの量です。
4. 揺れを自分で決めるなら、Filter & Mod タブの **Matrix** ページの 1 番で、Amount を `4 %` から `15 %` くらいに上げます（範囲は −100〜+100 %）。明るさがゆっくり波打つように変わります。Operators タブで OP 1 から OP 2 への線をクリックし、FM Amount のノブのリングの上のつまみを上にドラッグしても、同じ Amount を変えられます（16 章）。
5. 響きの色を変えるなら、OP 3 の **Ratio** を `2` から `3` にします。OP 3 > OP 4 の組の成分の並びが変わり、響きの色が変わります（整数なので、音程ははっきりしたままです）。

### アルペジオ: Triad Stairs Arp と One Key Minor 7

Arp カテゴリの音色は、読み込むと Arpeggiator が ON になります。

**Triad Stairs Arp** の元の設定（Rhythm タブ）: **Mode** Up-Down、**Octave Order** Step up、**Rate** 1/16、**Octaves** 3、**Gate Length** 70 %。

1. 3 音の和音を押さえたままにします。1 オクターブの中を上り下りしてから、次のオクターブへ移るパターンが鳴ります。
2. **Gate Length** を 70 % から 30 % くらいに下げると、1 音ずつが短く切れ、歯切れのよいフレーズになります（範囲は 5〜100 %）。
3. **Rate** を 1/16 から 1/8T（8 分の 3 連）に変えると、ハネたノリになります。
4. **Snap**（マクロ 5）を右に回すと、アタックの FM Amount が上がって硬い音に、**Space**（マクロ 8）を右に回すと、リバーブとディレイが増えます。

**One Key Minor 7** は、**Chord** が m7 に設定されていて、1 つの鍵盤でマイナーセブンスのアルペジオが鳴ります（Mode Up、Rate 1/16、Octaves 2、Gate Length 50 %）。

1. 単音で鍵盤を弾きます。弾く鍵盤を変えると、和音の根音が変わります。
2. **Chord** を m7 から maj7 や 7 に変えると、和音の種類が変わります。

### Variations を使ったレシピ

Variations（5 章）は、元の音を少しずつ変えた候補を作る機能です。目的に合わせて、設定を組み合わせます。

**似た方向の音を増やす（Classic Tines から明るいエレピ）**

1. **Classic Tines** を読み込みます。
2. **Keep unchanged...** で **Pitch ratios** と **Envelopes** を選びます。比率と時間変化を守るので、エレピらしさが残ります。
3. 方向に **Brighter**、変化の大きさに **Subtle changes** を選び、**Generate** を押します。
4. タイルをクリックして聴き比べ、近いものがあれば **More like this** でさらに 8 つ作ります。
5. 気に入ったら **Keep this sound** で採用し、**Save** で保存します。

**大きく変えて新しい音を探す（Crystal Bell から）**

1. **Crystal Bell** を読み込みます。
2. **Keep unchanged...** で **Effects** だけを選び、方向は **Any direction**、変化の大きさは **Wild changes** にします。Wild では、結線やモジュレーターの比率も変わることがあります。比率を守るには **Pitch ratios** を、結線を守るには **Operator routing and waveforms** を選びます（Pitch ratios かマクロのどれかを選んだときも、結線は変わりません）。
3. **Generate** を押し、意外な候補を探します。気になる候補は **More like this** で育てます。

**パッドに動きを足す（Warm FM Pad から）**

1. **Warm FM Pad** を読み込みます。
2. 方向に **More Motion**、変化の大きさに **Medium changes** を選び、**Generate** を押します。
3. 和音を伸ばしながら、タイルを切り替えて聴き比べます。

Variations で採用しても、Rhythm タブの設定、マクロの位置、Unison などは変わりません。採用した音は、**Save** するまでプリセットとして残りません。

## 15. 楽曲制作での活用例

### コード伴奏のエレピ

**Classic Tines** や **Soft Suitcase** などの E.Piano の音色は、コード伴奏に向いています。弾く強さで明るさが変わるので、MIDI のベロシティで表情を付けます。サビで明るくしたいときは、DAW で **Macro 1**（Brightness）をオートメーションします。DAW のオートメーションの一覧では、マクロは「Macro 1」〜「Macro 8」の名前で出ます。

### ベースとキックを両立させる

FM のベースは倍音が多く、ミックスの中で輪郭が聞こえやすい音です。**FM Bass One** では、**Punch** で輪郭を、**Weight** で低域の量を決めます。キックと低域がぶつかるときは、Weight を下げて、低域を DAW の EQ で整理します。**Mono** が ON なので、和音を弾いても 1 音しか鳴りません。

### メロディにベルを重ねる

リードやピアノのメロディに、**Crystal Bell** などのベルを 1 オクターブ上で重ねると、輪郭がはっきりします。ベルは余韻が長いので、速いフレーズでは **Release**（マクロ 3）や **Decay**（マクロ 7）を左に回して短くすると、音が重なりすぎません。

### ブラスのヒット

**Stab Brass** や **FM Brass Section** を短い音符で弾くと、ファンクやポップスのブラスのヒットになります。和音の頭をそろえて強めのベロシティで弾くと、明るく鋭い音になります。

### パッドで空間を作る

**Warm FM Pad** のようなパッドは、曲の後ろで和音を長く伸ばして、空間を埋めます。ほかのパートとぶつかるときは、**Softness** で明るさを抑えるか、**Space** を下げてリバーブを減らします。ユニゾンを重ねた音色は、同時に鳴らせる音の数が減ることがあります（6 章の Performance）。

### テンポに合ったリズムを作る

Arpeggiator と Trance Gate は DAW のテンポに合わせて動きます（9 章）。**Gated Trance Pad** は、16 分音符のトランスゲートが ON になったパッドで、和音を押さえるだけでリズムが刻まれます。曲の展開に合わせて、DAW で **Arp Enabled** や **Trance Gate Enabled** をオートメーションすると、セクションごとに ON / OFF を切り替えられます。

FMLUME はアルペジオを MIDI として出力しません。アルペジオのフレーズを細かく編集したいときは、オーディオに書き出してから編集します。

### 書き出しの前に

- 高い音域で濁り（折り返しノイズ）が気になるときは、Performance タブの **Quality** を **High (4x)** にします。CPU の負荷と遅れ（レイテンシー）が増えるので、制作中は初期値の **Standard (2x)** のままにして、書き出しの前だけ上げる使い方もできます。Quality はプロジェクトに保存され、プリセットを切り替えても変わりません。
- OUT のメーターに `LIMIT` が出ていないかを確かめます。出ていたら、OUT か、音色ごとの **Preset Level** を下げます。

## 16. モジュレーション（Mod Matrix）

**モジュレーション**は、ノブを手で回す代わりに、LFO やエンベロープ、弾く強さ、ホイールなどに「回してもらう」仕組みです。たとえば、LFO にフィルターの Cutoff を回させれば音がゆっくりうねり、弾く強さに FM Amount を回させれば、強く弾いた音だけ明るくなります。FMLUME では、この割り当てを **Mod Matrix** で行います。割り当て 1 つを**ルート**と呼び、16 本まで作れます（0.1.x では 8 本でした）。

モジュレーションで動くのは、鳴っている音だけです。ノブの位置（設定した値）は変わりません。

**いまの割り当てを確かめる近道**

Factory の音色の多くには、はじめからルートが入っています。ルートを作る前に、まず次の 2 つで、いまの割り当てを見られます（詳しくは、この章の「ソースを選んで編集する」と「ソースの行き先をまとめて見る」）。

- **このソースは何を動かしている？** Advanced 表示の Operators、Filter & Mod の Global Sources、FX の下に並ぶソースの**チップ**（`LFO 1`、`Env 1` など）で、右上の数字の印をクリックします。そのソースのルートが、ほかのタブにある行き先も含めて一覧に出ます。**Go** のある行は、そこからそのノブのある画面へ移れます。
- **このノブを動かしているのは何？** ノブの右上に数字の印が出ていたら、クリックします。そのノブに届いているルートが並ぶので、変えたい行の **Amount** だけを調整できます（ルートが 1 つだけのノブには、数字ではなく、リングの上につまみが出ます）。

数字は、Off にしたルートも数えます。いまの画面にノブがない行き先は、一覧に `Matrix only` と出ます。その行の **Matrix** を押すと、Matrix ページのそのルートの行へ行けます。

### ソース、行き先、Amount

ルートは、次の 3 つで決まります。

| | 意味 | 例 |
|---|---|---|
| **Source**（ソース） | 何で動かすか | LFO 1、Mod Env 1、Velocity、Mod Wheel、Voice LFO … |
| **Destination**（行き先） | 何を動かすか | Filter Cutoff、Op 1 Level、FM 1>2、Pitch、Macro 1 … |
| **Amount** | どれだけ動かすか | −100〜+100 %。100 % で行き先の範囲いっぱい。マイナスは逆向き |

行き先の `FM 1>2` は、**OP 1 が OP 2 に掛ける FM の深さ**（OP 1 から OP 2 への接続の **FM Amount**）です。結線図の線は「どのオペレーターがどのオペレーターを変調するか」という音の接続で、ルートは「その深さのノブを何で動かすか」という割り当てです。ルートを作っても、結線は変わりません。

**Level** という名前の行き先は 2 種類あります。`Op 1 Level` のように番号が付くのは**オペレーターごとの Level**、番号のない `Level` は**音色全体の音量**です（ノブはなく、行き先としてだけ選べます）。

ノブの値が出発点で、ソースの値 × Amount の分だけ、そこから動きます。同じ行き先に複数のルートがあれば、全部の量が足されます。範囲の端を超える分は、端で止まります。

**Polarity**（向き）は、ソースを「片側へ」読むか「上下に」読むかです。

- **Unipolar**（片側）: ソースが 0〜1 として働きます。ノブの値から、Amount の向きにだけ動きます。エンベロープ、ベロシティ、ホイールなどが、もともとこの形です。
- **Bipolar**（上下）: ソースが −1〜+1 として働きます。ノブの値を中心に、上下に動きます。LFO と Key Track が、もともとこの形です。
- **Auto**（初期値）: そのソースのもともとの形のまま読みます。迷ったら Auto のままで構いません。

Unipolar のソースを Bipolar にすると、ソースが半分のところでノブの値どおり、それより小さいと下へ、大きいと上へ動きます（例: ベロシティで「弱いと暗く、強いと明るく」）。Bipolar のソースを Unipolar にすると、ノブの値から片側にだけ揺れます（例: LFO で、いまの音量から下げる方向にだけ揺らすトレモロ）。

### ソースの一覧

ソースは 20 個あり、3 つのグループに分かれます。

| グループ | ソース（チップの表記） | 値 | Auto の向き |
|---|---|---|---|
| **GLOBAL** | LFO 1 / LFO 2 | 周期的な揺れ（Filter & Mod の Global Sources ページで設定） | 上下 |
| | Mod Env 1 / Mod Env 2（Env 1 / Env 2） | 弾くと始まるエンベロープ（同じページで設定） | 片側 |
| | Velocity（Vel） | 最後に弾いた音の強さ | 片側 |
| | Key Track（Key） | 最後に弾いた音の高さ。真ん中の C（画面の鍵盤の C3）で 0、高いとプラス、低いとマイナス。5 オクターブで ±1 | 上下 |
| | Mod Wheel（Wheel） | モジュレーションホイール（MIDI CC1。画面の MOD） | 片側 |
| | Aftertouch（AT） | アフタータッチ（チャンネルプレッシャー） | 片側 |
| **VOICE** | Voice LFO（LFO） | 音ごとに 1 つずつ動く LFO（Voice Sources ページで設定） | 上下 |
| | Voice Mod Env（Env） | 音ごとのエンベロープ（同じページで設定） | 片側 |
| | Voice Velocity（Vel） | その音の強さ | 片側 |
| | Voice Key Track（Key） | その音の高さ（Key Track と同じ目盛り） | 上下 |
| **MACRO** | Macro 1〜8（M1〜M8） | マクロのノブの値 | 片側 |

LFO と Mod Envelope は、それだけでは音を変えません。ルートで行き先を決めたときに、はじめて働きます。

### Global と Voice

ソースには、**全体で 1 つ**のもの（Global）と、**和音の 1 音ごとに別々**のもの（Voice）があります。

- **Global のソース**（LFO 1 / 2、Mod Env 1 / 2、Velocity、Key Track、Mod Wheel、Aftertouch、マクロ）は、鳴っている全部の音に同じ値を送ります。Velocity と Key Track は、最後に弾いた音の値です（0.1.x と同じ）。和音を弾くと、全部の音が同じように動きます。
- **Voice のソース**は、音ごとに別の値を持ちます。**Voice Velocity**（その音の強さ）、**Voice Key Track**（その音の高さ）、**Voice LFO**（音ごとに 1 つ）、**Voice Mod Envelope**（その音を弾くと始まり、離すとリリースへ進む。レガートでは続く）。和音の中の強く弾いた音だけ、高い音だけ、あとから弾いた音だけ、というように、1 音ずつ別の変化を付けられます。

たとえば、Velocity を FM Amount へつなぐと、和音の全部の音が「最後に弾いた音の強さ」で同じ明るさになります。Voice Velocity をつなぐと、強く弾いた音だけが明るく、弱く弾いた音は丸いまま、同時に鳴ります。

![Voice Sources ページ（Factory の Staggered Pad）。Voice LFO と Voice Mod Envelope の設定と、いま表示している音](../site/assets/guide/mod_voice.jpg)

- Voice のソースを、オペレーターごとの **Ratio・Fixed Hz・Detune・Level・Feedback・Output**（Level は `Op 1 Level` のような、オペレーターごとのもの）、接続の **FM Amount**、**Pitch** へつなぐと、**音ごと**に働きます（Matrix の Scope が **Voice**）。
- フィルター、エフェクト、LFO の Rate、音色全体の **Level**（番号のない `Level`）、Pan、マクロは全部の音で 1 つなので、Voice のソースをつないでも音ごとには分かれません。このときは、**いちばん新しく鳴っている音**の値で動きます（Scope は **Global**。Effect の列に `newest note`）。どちらになるかは、チップの右クリックのメニューとノブの右クリックのメニューにも出ます。
- **Voice LFO**: 波形、Rate、Tempo sync、Start phase は LFO 1 / 2 と同じです。**Retrigger** が ON のとき、音ごとに Start phase から始まるので、ずらして弾いた音は互いにずれて揺れ、同時に弾いた和音は一緒に揺れます。OFF のときは、全部の音が共通の時計に合った位置から始まります（同時に鳴っている音は同じ位置で揺れます）。
- Voice Sources のページの下に、いまリングと値に表示している音（いちばん新しく鳴っている音）の名前が出ます。
- 同じ行き先に Global と Voice のルートがあるときは、両方の量が足されます。
- 既存のルートが自動で Voice に変わることはありません。音ごとにしたいときは、ソースを Voice のものに選び直します。

### ルートを作る

画面の上で作る方法は次の 3 つです。Matrix ページの空いている行からも作れます。どの方法でも同じルートができ、できた直後の Amount は +25 % です。

- **ドラッグ & ドロップ**: Advanced 表示の Operators、Filter & Mod の Global Sources、FX の下に、`MODULATE` の列があり、ソースのチップが **GLOBAL / VOICE / MACRO** の 3 つのグループで並びます。チップを、動かしたいノブまでドラッグして離します。
- **チップの右クリック**: 行き先の一覧が出ます。選ぶとルートができます。ドロップするノブのない行き先（Pitch、音色全体の Level、Pan、Macro 1〜8）も、ここから選べます。
- **ノブの右クリック**: 「Add modulation」からソースを選びます。

**Matrix ページの空いている行**では、Source と Destination を選びます。どちらかを選んだところで、その行は On になり、Amount に +25 % が入ります。0 % から始めたいとき（マクロで深さを動かすルートなど）は、Amount を 0 に戻します。

![チップをドラッグしている間の表示（Filter & Mod の Global Sources で、LFO 2 をドラッグ中）。枠のあるノブにドロップできる。置けないノブは暗くなる](../site/assets/guide/mod_drag.jpg)

チップの操作は 3 つです。**ドラッグ**は新しいルートの割り当て、**チップ本体のクリック**はソースの選択（そのソースのルートだけを見て変える）、**右上の数字の印のクリック**は、そのソースのルートの一覧です。右クリックでは、行き先の一覧が出ます。

- ドラッグしている間、置けるノブには枠が付き、置けないノブは暗くなります。置けないノブの上に来ると、その理由がステータス行に出ます（行き先にならない設定、オフのオペレーター、ループになる、16 本すべて使っている、など）。上の画面では、LFO 2 自身の Rate（ループになる）と、エンベロープの時間のノブ（行き先にならない）が暗くなっています。
- ルートができると、ステータス行に `Route 2: Mod Env 1 > Filter Cutoff +25 %.` のように出ます。
- チップの下の細い線は、そのソースのいまの値です。使っているソースのチップは枠が光り、右上にルートの数が出ます。
- チップの列は、ドロップできるノブのある画面にだけ出ます（Rhythm、Performance、Filter & Mod の Voice Sources・Matrix・Macros には出ません）。

### リング

![ルートのあるノブ（Factory の Staggered Pad）。Detune のノブにリングとつまみ、ルートが 3 つある FM Amount のノブに数の印](../site/assets/guide/mod_rings.jpg)

ルートのあるノブには、外側に細いリングが出ます。リングは動く範囲、リングの上の小さな点は、いま鳴っている値です。点は、音が出ていて値が動いているときだけ出ます（止まっているときは出ません）。ルートが働いていない（Off、Amount が 0、下の「効かない理由」に当たる）ときは、リングは出ません。

ルートが 1 つだけのノブには、リングの上にその**つまみ**（小さな輪）が出ます（2 つ以上あるノブは、下の「ソースを選んで編集する」）。位置はそのルートの量の端（ノブの値 + Amount）です。つまみを上下にドラッグすると、そのルートの Amount だけが変わります（上へ 200 px で +100 %。Shift を押すと細かく）。ノブの値とほかのルートは変わりません。マウスを乗せると、どのルートかが出ます。つまみの外をドラッグすると、ノブはこれまでどおり回ります。

### ソースを選んで編集する

1 つのノブに複数のソースを送ると、リングの上のどのつまみがどのソースのものか分かりにくくなります。そこで、チップの列で**ソースを選ぶ**と、そのソースのルートだけを見て、変えられます。

![Voice の LFO のチップを選んだところ（Factory の Staggered Pad）。このソースが動かすノブだけが強く表示され、つまみが付く](../site/assets/guide/mod_focus.jpg)

- **選んでいないとき（左端の `ALL` が点いています）**: リングは、全部のルートを合わせた範囲です。ルートが 1 つだけのノブには、つまみがそのまま出ます。2 つ以上あるノブには、つまみを重ねずに、リングの右上に**ルートの数**の丸い印（`3` など）が出ます。
- **チップをクリックして選ぶと**: そのソースが動かしているノブと、そのソースの範囲が強く出て、つまみが付きます。ほかのリングは薄くなります。つまみを上下にドラッグすると、**選んだソースのルートの Amount だけ**が変わります。
- **解除**: `ALL` をクリック、同じチップをもう一度クリック、または Esc キー。
- **数の印をクリック**すると、そのノブの全部のルート（Off のものも）が小さな画面に並びます。行ごとに、Amount のスライダーと数値、Pol、On / Off、**Matrix**（Matrix ページで、そのルートの行を見せます）、**x**（削除）があります。Pol のボタンは今の設定（**Auto** / **Uni** / **Bi**）を示し、押すたびに Auto → Uni → Bi → Auto と切り替わります。Auto のときにそのソースが実際にどう読まれるか（両方向か、片方向か）は、ボタンにマウスを置くと出ます。Esc、画面の外のクリック、Close で閉じます。
- 選んでいるソースは、画面の表示だけの状態です。音色にも DAW のプロジェクトにも保存されず、音は変わりません。

![ノブの数の印をクリックしたところ（Factory の Staggered Pad）。FM 1>2 の FM Amount へのルート 3 本（LFO 1、Voice LFO、Voice Key Track）が並ぶ](../site/assets/guide/mod_knob_routes.jpg)

**同じ「3」でも、数えているものが違います。** Staggered Pad では、VOICE の **LFO** のチップにも、接続 1 > 2 の **FM Amount** のノブにも `3` が出ます。

- **ノブの `3`** は、そのノブ（FM 1>2）に**届いている**ルートの数です。開くと、LFO 1（+4 %）、Voice LFO（+7 %）、Voice Key Track（−20 %）の 3 本が並びます（上の画面）。
- **チップの `3`** は、そのソース（Voice LFO）が**動かしている**行き先の数です。開くと、FM 1>2（+7 %）、FM 3>4（−6 %）、Op 4 Detune（+3 %）の 3 つが並びます（次の節の画面）。

Voice LFO → FM 1>2 の 1 本は、どちらの一覧にも出ます。FM 1>2 の揺れのうち、Voice LFO の分だけを変えたいときは、どちらの一覧からでも、その行（ノブの側では `Voice LFO` の行、チップの側では `FM 1>2` の行）の Amount を調整します。LFO 1 と Voice Key Track のルートは変わりません。

### ソースの行き先をまとめて見る

ルートを持っているソースのチップには、右上に**そのソースのルートの数**の丸い印が出ます（Off のルートも、ほかのタブにある行き先も、全部数えます。ルートがなければ印は出ません）。

![チップの数の印をクリックしたところ（Factory の Staggered Pad）。Voice LFO の行き先 3 つ（FM 1>2、FM 3>4、Op 4 Detune）が、場所と一緒に並ぶ](../site/assets/guide/mod_source_routes.jpg)

- **数の印をクリック**すると、そのソースの全部のルートが小さな画面に並びます。行は行き先（`Op 1 Level` など）で、その下に、行き先のある場所（`Operators > OP 1`、`FX > Chorus`、`Filter & Mod > Macros` など）が出ます。行ごとの Amount、Pol（Auto / Uni / Bi）、On / Off、**Matrix**、**x**（削除）は、ノブの側の一覧と同じです。同じソースと行き先のルートが 2 本あっても、操作した行のルートだけが変わります。
- **Go** を押すと、その行き先のあるタブ（必要なら、オペレーター、接続、エフェクト、マクロ）を開き、ノブを少しの間だけ枠で示します。音もパラメーターも変わらず、選んでいるソースもそのままです。
- 行き先のノブが画面にないルートには、場所の代わりに、理由と `Matrix only` が出て（オフにしたオペレーターは `OP 3 is off: Matrix only`、いまの結線にない接続は `Not in this routing: Matrix only`、Pitch・音色全体の Level・Pan は `No knob: Matrix only`）、**Go** はありません。**Matrix** で、Matrix ページのその行へ行けます。
- チップの**印以外の場所**のクリックはソースを選びます。ドラッグ（印の上から始めても）はノブへの割り当て、右クリックは行き先の一覧です。
- Esc は、一覧が開いていれば一覧を閉じ、開いていなければソースの選択を解除します。

### ノブの右クリックメニュー

Advanced 表示の、行き先になるノブを右クリックすると、「Reset to default」「Type a value...」の下に、次の項目が出ます。

- **Macro assignments**: そのノブに掛かっているマクロの割り当て（マクロ名と量）。表示だけで、編集は Macros ページで行います。
- **Modulation**: いまのルートが、`Route 3: Voice LFO (each note)   +7 %` のように、ソースと Amount と一緒に並びます。それぞれのサブメニューで、**Amount**（±100 %、±50 %、±25 %、±10 %）、**Polarity**（Auto / Unipolar / Bipolar）、**On**（一時的に止める）、**Show in the Matrix**、**Remove** を選べます。働いていないルートには、理由が括弧で出ます。ルートがなければ `No modulation yet` と出ます。
- **Add modulation**: ソースを、Global / Voice / Macros のグループから選びます。Voice の見出しは、そのノブで音ごとに働くなら `Voice: each note by itself`、そうでなければ `Voice: reads the newest note` です。16 本すべて使っているときは選べません。

### Matrix ページ

Filter & Mod タブの **Matrix** ページには、16 本のルートが 1 画面に並びます。

![Matrix ページ。右端に効き方と、効かない理由が出る（説明のために、いろいろなルートを並べた例）](../site/assets/guide/mod_matrix.jpg)

| 列 | 内容 |
|---|---|
| On | ルートの ON / OFF |
| Source | ソース。LFO 1 / LFO 2 / Mod Env 1 / Mod Env 2 / Velocity / Key Track / Mod Wheel / Aftertouch / Macro 1〜8 / Voice Velocity / Voice Key Track / Voice LFO / Voice Mod Env |
| Scope | **Voice**: 音ごとに働く。**Global**: 全部の音に同じ値（上の「Global と Voice」） |
| Destination | 行き先（下の表）。いまある接続と、ON のオペレーターだけが選べます |
| Amount | −100〜+100 %。100 % で行き先の範囲いっぱい。マイナスは逆向き |
| Polarity | **Auto** / **Unipolar** / **Bipolar**（上の「ソース、行き先、Amount」） |
| Curve | Linear / Exp / S-Curve |
| × | ルートを消す |
| Effect | 効き方（`±25 % of the range`、マクロなら `+50 % of the macro` など）。働いていないときは、黄色でその理由 |

**行き先**

| グループ | 行き先 |
|---|---|
| オペレーター | Ratio、Fixed Hz、Detune、Level、Feedback、Output |
| FM | いまある接続の FM Amount（一覧では `FM 1>2` のように出ます。Mod Matrix が新しい接続を作ることはありません） |
| フィルター・LFO | Cutoff、Resonance、Drive、LFO 1 Rate、LFO 2 Rate |
| 全体 | Pitch（−12〜+12 半音）、Level、Pan |
| エフェクト | 各エフェクトの Wet、Drive の Gain / Tone、Chorus の Rate / Depth / Width、Phaser と Flanger の Rate / Depth / Feedback、Delay の Feedback / Stereo、Reverb の Size |
| マクロ | Macro 1〜8（マクロの値を動かす。マクロの割り当てがすべて一緒に動く） |

行き先にならないもの: オペレーターのエンベロープの時間（Attack / Decay / Sustain / Release）、Vel > Level・Vel > Tone・Key Track・Phase、Mod Envelope の時間、EQ の設定、コンプレッサーと Bitcrusher の Wet 以外の設定、Drive の Trim、Delay の Time、Reverb の Decay / Pre Delay / Damping、上部の OUT、Performance タブの Preset Level。

**効かない理由**（Effect の列とメニューに出る）: Off、ソースや行き先が未選択、ループ（マクロでマクロを動かす、LFO で自分の Rate を動かす、ほかのルートやマクロを通って元のソースへ戻る。例: LFO 1 → LFO 2 Rate と LFO 2 → LFO 1 Rate）、オペレーターが OFF、Ratio / Fixed Hz のモードが違う、FM の接続がない、フィルターが Off、LFO がテンポ同期中（Rate は効かない）、エフェクトが OFF・FX Bypass、マクロに割り当てがない、Amount が 0。

### マクロやベロシティの設定との関係

FMLUME には、Mod Matrix のほかにも、前からある「決まった形のモジュレーション」があります。どれも 0.1.x のまま働き、Mod Matrix のルートは、その上に足されます。

| 前からある仕組み | 働き | Mod Matrix との関係 |
|---|---|---|
| オペレーターの **Vel > Level** / **Vel > Tone** | 弾く強さで、そのオペレーターの音量と、掛ける変調の強さが変わる（音ごと） | そのまま働きます。ベロシティでほかの設定（Feedback、Ratio、エフェクトなど）を動かしたいとき、効き方を細かく決めたいときに、Velocity / Voice Velocity のルートを足します |
| オペレーターの **Key Track** | 音程が鍵盤にどれだけ付いていくか | 別のものです。ソースの Key Track / Voice Key Track は、鍵盤の高さで「ほかの設定」を動かします |
| **マクロ**（Macro Editor の割り当て） | マクロのノブを 50 % から回すと、割り当てた設定がまとめて動く | 同じ設定にマクロの割り当てとルートの両方があれば、両方が効きます。マクロはルートのソースにも行き先にもなります（下） |
| **FX** の Warmth / Width / Space / Echo | エフェクトをまとめて動かす 4 つのノブ | そのまま働きます。エフェクトの設定には、ルートを別に足せます |
| **LFO 1 / 2**、**Mod Envelope** | 行き先は決まっていません | ルートを作るまで、何も動かしません。Factory 音色の揺れ（Pan、FM Amount、Pitch など）は、すべて Mod Matrix のルートで作ってあります |
| Trance Gate、Arpeggiator | リズム（Rhythm タブ） | Mod Matrix とは別に働きます |

**マクロとルート**

- マクロは、ソースにも行き先にもなります。マクロを**行き先**にすると、マクロのノブの位置は変わらず、マクロが動かす割り当て全部が一緒に動きます（Effect の列は `+50 % of the macro`）。Macros ページでは、マクロ名の右に `Moved by: LFO 2 +30 % (route 3)` のように出ます。
- マクロを**ソース**にしたルートは、その動いた後の値を読みます。
- マクロでマクロを動かすルートは作れません（ループになるため）。
- Macro Editor の Target には「Mod matrix depths (routes 1-8)」のグループがあり、`Mod 1 Depth`〜`Mod 8 Depth` を選ぶと、マクロがルート 1〜8 の Amount を動かせます（0.1.x からの機能。ルート 9〜16 は対象外です）。このとき、ルートの Amount が 0 % でも、マクロを回した分だけ働きます。Factory 音色の Movement、Tremolo、Vibrato などのマクロは、この形です。

### FM 音源ならではの使い方

FMLUME のモジュレーションは、フィルターやエフェクトだけでなく、FM の音色を決めている設定そのものを動かせます。

- **FM Amount**（接続ごと）と、モジュレーターの **Level**: 明るさ（倍音の量）が動きます。LFO なら明るさのうねり、Voice Velocity なら弾く強さでの明るさ、Voice Key Track なら音域ごとの明るさ、Voice Mod Envelope なら音ごとのアタックや「あとから開く」動きになります。FM Amount の範囲は 0〜16 rad と広いので、Amount は小さめ（数 %〜10 % くらい）から試すと扱いやすくなります。
- キャリアの **Level** / **Output**: そのキャリアの音量が動きます。あるキャリアだけを強く弾いたときに足す（Voice Velocity → Output）、押さえている間に重ねていく（Voice Mod Envelope → Output）、といった使い方ができます。Output が 0 のオペレーターでも、ルートで上がれば聞こえます。
- **Ratio**: モジュレーターの Ratio を動かすと倍音の並びが動き、キャリアの Ratio を動かすと音程が動きます。大きく動かすと音程感がなくなるので、効果音や、弾いた瞬間だけの小さな動き（数 %）に向きます。Fixed Hz のオペレーターでは、Ratio ではなく **Fixed Hz** が行き先になります。
- **Detune**: 音ごとの Voice LFO でわずかに動かすと、和音の中でうなりがゆっくり変わります。
- **Feedback**: ざらつきや、のこぎり波のような明るさが動きます。Mod Wheel やアフタータッチで「うなり」を足すのに向きます。
- **Pitch**: 全体の音程です（行き先の範囲は −12〜+12 半音の 24 半音分なので、Amount 1 % が約 0.24 半音。上下に揺れる LFO なら、Amount 1 % で ±0.24 半音ほどのビブラートです）。ビブラートや、弾いた瞬間のしゃくり上げに使います。ノブはないので、チップの右クリックか Matrix ページで選びます。
- フィルターは全部の音に 1 つだけ掛かります。Cutoff を Voice のソースで動かしても、音ごとには分かれません（いちばん新しく鳴っている音の値で動きます）。音ごとに明るさを変えたいときは、フィルターではなく FM Amount やモジュレーターの Level を行き先にします。

### 音作りの例

どの例も Factory プリセットから始めます。終わったら **Save** で別の名前を付けて保存すると、元のプリセットは変わりません（FMLUME の中に Undo はないので、戻したいときはプリセットを読み直します）。数値は一例です。耳で確かめながら決めてください。

**例 1: 弾くたびにフィルターが開いて閉じる（Dyno Bark、Mod Env 1 → Cutoff）**

基本の形です。エンベロープ（Global）でフィルターを動かします。

1. E.Piano の **Dyno Bark** を読み込み、**ADVANCED** を押して **Filter & Mod** タブの **Global Sources** ページを開きます。
2. Filter の **Cutoff** の値をクリックして `800` と入れます（元は 4200 Hz）。音がこもります。
3. **Mod Envelope 1** の **Decay** を `0.3` s、**Sustain** を `0` にします。
4. 下の列の GLOBAL の **Env 1** のチップを、**Cutoff** のノブまでドラッグして離します。Cutoff にリングとつまみが出て、ステータス行に `Route 2: Mod Env 1 > Filter Cutoff +25 %.` と出ます。
5. リングの上の**つまみ**を上へドラッグして、`+40 %` くらいにします。
6. 鍵盤を弾きます。弾いた瞬間にフィルターが開き、0.3 秒ほどで閉じる、ワウのようなアタックになります。Decay を延ばすとゆっくり閉じ、つまみを下げると変化が小さくなります。

![例 1 の結果。Cutoff のノブのリングが、800 Hz から上へ開く範囲を示す](../site/assets/guide/mod_example_env_cutoff.jpg)

Mod Env 1 は全体で 1 つなので、和音に音を弾き足すと、鳴っている全部の音のフィルターが一緒に開き直します。

**例 2: 強く弾いた音だけ金属的にする（Crystal Bell、Voice Velocity → FM Amount）**

Voice のソースで、和音の 1 音ずつに別の明るさを付けます。

1. Bell の **Crystal Bell** を読み込み、**ADVANCED** の **Operators** タブを開きます。
2. 結線図で、OP 1 から OP 3 への線をクリックします。右側に `Connection 1 > 3` と **FM Amount**（`2.20 rad`）が出ます。
3. 下の列の **VOICE** の **Vel** のチップ（GLOBAL の Vel ではなく、緑の VOICE のほう）を、FM Amount のノブまでドラッグして離します。
4. できた直後の +25 % は、この行き先には強すぎます（最大で +4 rad）。つまみを下へドラッグするか、ノブを右クリックして、ルートのサブメニューの Amount から `+10 %` を選びます。
5. 和音を、1 音だけ強く、ほかは弱く弾きます。強く弾いた音だけ、打った瞬間の金属的な響きが強くなります。

![例 2 の結果。接続 1 > 3 の FM Amount に、Voice Velocity のルート（+10 %）のリングとつまみが付く](../site/assets/guide/mod_example_voice_velocity.jpg)

同じことを GLOBAL の Vel でやると、和音の全部の音が、最後に弾いた音の強さで一緒に変わります。聴き比べると、Global と Voice の違いが分かります。Matrix ページでは、このルートの Scope が **Voice** になっています。

**例 3: 低い音は太く、高い音は澄ませる（Classic Tines、Voice Key Track → モジュレーターの Level）**

鍵盤の高さで、FM の変調の強さを変えます。

1. E.Piano の **Classic Tines** を読み込み、**ADVANCED** の **Operators** タブで、結線図の OP 1 の箱をクリックします（OP 1 は、アタックの硬い成分を作るモジュレーターです）。
2. 下の列の **VOICE** の **Key** のチップを、**Level & Response** の **Level** のノブ（`0.550`）までドラッグして離します。
3. つまみを下へドラッグして、Amount をマイナスの `−30 %` くらいにします（Matrix ページの Amount のスライダーでも変えられます）。
4. 低い音域と高い音域を弾き比べます。真ん中の C（画面の鍵盤の C3）より高い音ほど OP 1 の Level が下がってアタックが丸く、低い音ほど上がって硬く、太くなります。−30 % のとき、1 オクターブにつき Level の範囲の 6 % ずつ変わります。

![例 3 の結果。OP 1 の Level に、Voice Key Track のルート（−30 %）。Key Track は上下に働くので、リングはノブの値の両側に伸びる](../site/assets/guide/mod_example_key_track.jpg)

プラスの Amount にすると逆に、高い音ほど明るくなります。

**例 4: ホイールでビブラートを掛ける（Wheel Vibrato Lead の仕組み）**

Factory の **Wheel Vibrato Lead**（Lead）は、モジュレーションホイールを上げたときだけビブラートが掛かります。Filter & Mod タブの Matrix ページと Macros ページを見ると、3 つの組み合わせでできています。

![Wheel Vibrato Lead の Matrix ページ（ホイールを上げ、1 音を押さえているところ）](../site/assets/guide/mod_example_wheel_vibrato.jpg)

- ルート 2: **LFO 1 → Pitch**、Amount 0 %。ビブラートの通り道です。このままでは掛かりません。
- マクロ 8（**Vibrato**）: Target が `Mod 2 Depth`（ルート 2 の Amount）。マクロを 50 % から右に回すと、ビブラートが深くなります。
- ルート 3: **Mod Wheel → Macro 8**、Amount +50 %。ホイールがマクロ 8 を右へ回すのと同じ働きをします（ノブの位置は変わりません）。

ルート 4 と 5 は別の表情です（アフタータッチと、音ごとの弾く強さで、FM 1>2 が明るくなります）。ルート 1 は使っていない行です（Amount が 0 で、マクロも動かしていないので `Amount is 0` と出ます）。

自分の音色に同じ仕組みを作る手順:

1. **Matrix** ページの 1〜8 番の空いている行で、Source に **LFO 1**、Destination に **Pitch** を選び、Amount を 0 % にします（選んだ直後は +25 % が入っていて、そのままでは深すぎるビブラートが常に掛かります。Amount の数値をクリックして `0` と入れるか、スライダーで 0 に戻します）。Global Sources ページで LFO 1 の Rate を 5〜6 Hz にします。
2. **Macros** ページで Macro 8 を選び、空いている行の Target で、その行の番号の `Mod n Depth` を選びます。Amount は `0.01` くらいから試します（Wheel Vibrato Lead は 0.009 です。Pitch の範囲は広いので、小さな値で十分です）。名前の欄に `Vibrato` と入れておくと、Simple 表示のノブにその名前が出ます。
3. **Matrix** ページの別の空いている行で、Source に **Mod Wheel**、Destination に **Macro 8** を選び、Amount を +50 % にします。
4. 音を伸ばして、画面の MOD（または MIDI キーボードのホイール）を上げます。ビブラートが掛かります。Simple 表示の Vibrato のノブを右に回しても、同じビブラートが掛かります。

**例 5: とても遅い LFO で、マクロごと動かす（Tide Pad の仕組み）**

Factory の **Tide Pad**（Pad）は、LFO 2（0.06 Hz。1 周に約 17 秒）が **Macro 1（Brightness）** を動かします。Brightness には FM Amount 2 つ、Filter Cutoff、Level が割り当てられているので、音色とフィルターと音量が、潮の満ち引きのように一緒に動きます。

![Tide Pad の Macros ページ。マクロ名の右に「Moved by: LFO 2 +30 % (route 3)」と出る](../site/assets/guide/mod_example_macro_lfo.jpg)

自分の音色で試す手順（例: Pad の **Warm FM Pad**）:

1. **Filter & Mod** タブの **Global Sources** ページで、LFO 2 の **Rate** を `0.06` Hz くらいにします。
2. 下の列の GLOBAL の **LFO 2** のチップを**右クリック**し、一覧の Macros から **Macro 1** を選びます（マクロは Advanced 表示にノブがないので、ドラッグではなくメニューで選びます）。
3. **Matrix** ページで、できたルートの Amount を `30 %` くらいにします。
4. 和音を長く伸ばします。明るさ、フィルター、音量がゆっくり一緒に動きます。Simple 表示の **Brightness** のノブは動きませんが、ノブを回すと、うねりの中心が変わります。

### 前の版との互換性

- 0.1.x で保存したプリセットと DAW のプロジェクトは、同じ音で開きます。既存のパラメーターとプリセットの形式は変えていません。0.1.x からの 152 の Factory 音色は、名前も音もそのままです。
- Global のソース（LFO 1 / 2、Mod Envelope 1、Velocity、Key Track など）の働きは 0.1.x と同じです。既存のルートが自動で Voice に変わることはありません。
- DAW のパラメーターは、一覧の最後に「Preset Level」が 1 つ増えました。それまでの 22 個は変えていないので、記録済みのオートメーションはそのまま働きます。
- **0.2.0 で作った音色やプロジェクトを 0.1.x で開いた場合**: 新しい機能（ルート 9〜16、Polarity、Mod Envelope 2、マクロを行き先にしたルート、Voice のソース）を使った部分だけが無視されて鳴ります。ルート 1〜8 の、0.1.x にもある部分はそのまま鳴ります。0.1.x で保存し直すと、無視された部分は失われます。Preset Level のオートメーションも 0.1.x では使われません（音色に保存された値で鳴ります）。0.2.0 で足した 24 音色は新しい機能を使っているので、0.1.x では同じ音になりません。
