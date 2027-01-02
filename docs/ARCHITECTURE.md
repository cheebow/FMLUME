# FMLUME アーキテクチャ

最終更新: 2026-11-23（Phase 0〜7 実装時点）

## ターゲット構成

```text
FMLUMECore (static lib, JUCE非依存・標準C++20のみ)
 ├─ Source/Core         Model / Params / PatchCompiler / Templates / PatchController / Json / MidiFile / WavFile
 ├─ Source/DSP          FM/SynthEngine, Filter/Svf, Modulation/Lfo, FX/*, Sequencer/*, Util/*
 ├─ Source/Exploration  SoundExplorer
 └─ Source/Presets      PresetSerializer / PresetManager
        ▲                    ▲                   ▲                 ▲
 FMLUME (juce_add_plugin)   FMLUMETests     fmlume-render     fmlume-presetgen / fmlume-bench
 AU + VST3                  (CTest)         (MIDI→WAV)
 Source/Plugin, Source/UI
```

Core をホストやGUIなしでテストできるよう、JUCE に依存させていない（DECISIONS D-002）。プラグインは Core をリンクし、JUCE は `juce_audio_utils` 以下のみ使用する。

## データモデル（`Source/Core/Model.h`）

| 型 | 役割 |
|---|---|
| `PatchData` | 音声処理に必要な全データ。**trivially copyable（ヒープなし）**。`EngineSide a, b`（音源＋マクロ8＋Matrix8）、`PerformanceState`、`FxState`、`OutputState`、プリセット保存用ホスト値 |
| `PresetMeta` | 名前・タグ・マクロ表示名など文字列。オーディオスレッドへは渡らない |
| `Preset` | `PresetMeta + PatchData` = Canonical Model。`.fmlume` とDAW状態の内容そのもの |
| `HostParams` | ホスト公開値（APVTSが真実）のスナップショット。毎ブロック `process()` に渡す |
| `CompiledPatch` | 検証済み `PatchData` ＋ トポロジカル順・入力エッジ表・構造ハッシュ |

**パラメーターコード表**（`Source/Core/Params.h`）: パッチパラメーターに整数コード（0〜212）を割り当て、範囲・スケール（lin/log）・フラグを1か所で定義。マクロ、Mod Matrix、Explorer、JSONのターゲットID、UIのノブがすべてこの表を共有する。

```text
0..83     opN × 14フィールド          120..128  filter / lfo rate / modEnv
84..119   edge(from,to) index         129..131  pitch / master.level / master.pan（仮想: Mod用オフセット）
132..139  matrix depth                140..211  fx(type, param)        212  performance.portamento
```

## スレッドとデータの流れ

```text
メッセージスレッド                                          オーディオスレッド
────────────────                                           ─────────────────
UI ──edit()──▶ PatchController (Canonical Model, Undo)
                 │ validatePatch → 不正なら拒否（音は変わらない）
                 ▼
              SynthEngine::setPatch()
                 │ compilePatch（DAG検証・トポロジカルソート）
                 ▼
              メールボックス（4スロット, atomic {slot, generation}） ──▶ process() 冒頭で取得・PODコピー
                                                                         │ 構造同一 & 非強制 → 現行スロットをインプレース更新
                                                                         └ それ以外 → 次のリングスロットへ（新世代）
APVTS（ホスト公開24パラメーター） ──atomic読み出し──────────▶ HostParams（毎ブロック）
UI鍵盤 / 試聴 ──juce::AbstractFifo（ロックフリー）────────▶ MidiEvent（古い Note On は捨てる。Note Off は失わない）
状態保存/復元 ── modelMutex（非RT同士のみ）── その間のブロックは無音にして一括反映（MIDI は次のブロックへ持ち越す。D-100） ── ロックを離してからホストへ通知（HostNotifier）
```

### 状態とホストへの通知（State and host notification、D-064）

- **音色全体の入れ替え**（プリセットの読み込み、新しい音色、プロジェクトの状態の復元）は、`modelMutex` の中で、パッチと「プリセットが持つホストパラメーター」（APVTS の値まで）を確定する。`getStateInformation` も同じロックを取るので、読める状態は常に 1 つの音色で、2 つの音色の半分ずつにはならない。
- **`modelMutex` を持ったままホストを呼ばない。** プロセッサーは `addListener` / `removeListener` を上書きして、ホスト（ラッパー）のリスナーを中継 `HostNotifier`（`Source/Plugin/HostNotifier.*`）に預かる。ロックの中で JUCE が出した通知（ジェスチャーの開始・値の変更・ジェスチャーの終了）は、そのスレッドの `HostNotifier::Deferral` が貯め、**ロックを離したあとに、同じスレッドで、同じ順序・同じ値で**渡す。`Deferral` はロックより先に（外側で）作る（`withModel` と `setStateInformation`）。通常の編集やオートメーションの通知は、貯めずにその場で渡る。
- 貯めた通知を渡している途中で、別の入れ替えが確定していたら（別スレッドの復元、ホストが通知の中から呼び返した復元）、残りの値は渡さない（あとの入れ替えが全パラメーターを通知する。古い値を新しい状態のあとから渡さない）。開始を渡したジェスチャーの終了は渡す。
- 状態の復元は、検証をすべて終えてから適用し、通知も含めて呼び出したスレッドの中で終わる（メッセージループに頼らない）。拒否した理由の文字列は、ロックの中で写し取る（LEGACY-016）。
- 保存（`savePreset`）・Import・Export の**ファイル操作は `modelMutex` の外**で行う。保存は、音色を写し取ったときの `PatchController::soundGeneration()` を、書き終えたあとに比べ、進んでいたら（そのあいだに別スレッドが状態を復元した）、いまの音色に保存した名前や「保存済み」の印を付けない。
- 既知の制限は `docs/MAINTENANCE_REPORT.md` §6。

### ユーザープリセットのフォルダー（D-064）

- 製品版と「FMLUME Dev」、Standalone とホストの中のすべてのインスタンスが、1 つのフォルダーを共有する。フォルダーを変える操作（保存、削除、Import、お気に入り）は、`files::FolderLock`（フォルダーの中の `.lock` への `flock`）を取り、**その中でフォルダーのいまの状態を見てから**書く。ロックが取れなければ、何も変えずに理由を返す。
- 書き込みは `files::SafeFileWriter`（`Source/Presets/SafeFile.*`）: 同じフォルダーの自分だけの一時ファイル（`O_EXCL`）に書き、書き込み・`fsync`・クローズを確かめてから、1 回の操作で名前を与える。新規は何も置き換えない（`renamex_np` の `RENAME_EXCL`）。失敗しても既存のファイルはそのまま。
- Windows では `%APPDATA%\CHEEBOW\FMLUME\Presets`。同じ経路を通り、ロック（`LockFileEx`）と名前の変更は Shared の Windows の実装が行う。読み取り専用のファイルと、ほかのソフトが共有せずに開いているファイルは、置き換えず・消さない。Windows で使えない名前（`CON` など）は、ファイルの名前だけを `_CON.fmlume` にする。
- パスは、製品の中では UTF-8 の `std::string`。`std::filesystem::path` との変換は `Core/Utf8Path.*` だけで行う（Windows の `path(std::string)` は UTF-8 ではなくシステムの文字コードで読む。長いパスの `\\?\` もここで付ける）。
- 上書きと削除は、ユーザーが確認した時点のファイル（`files::FileStamp`: デバイス、inode、サイズ、更新時刻）と、実行の時点のファイルを、ロックの中で照合する。違えば何もしない（`SaveOutcome::changed`）。一覧の項目は、読んだ時点の `FileStamp` を持つ。

- オーディオスレッドは割当て・mutex・I/O・JSON・ログを行わない。テスト `Real-time safety` と `Five-minute stress` が `operator new` フックで検証している。
- `modelMutex` はメッセージスレッドと状態保存スレッドの間だけで使い、オーディオスレッドは触れない。
- 真実の所在: ホスト公開値 = APVTS、それ以外 = Canonical Model（`PatchController`）。プリセット読込時は `applyHostValues` でAPVTSへ書き戻す（対象は DECISIONS D-010）。

## オーディオ処理（`SynthEngine::process`）

```text
MIDI + UIノート ─▶ Performer（Chord → Arp → サンプルオフセット付きスケジューラ）
                       │
                 イベント境界 と 32サンプルのコントロールティック でチャンク分割
                       │
   コントロールティック（絶対サンプル位置に整列 → 出力はブロックサイズ非依存）
     ├ ホスト値スムージング（マクロ等 15ms）
     ├ LFO×2 / ModEnv 更新
     ├ 有効パラメーター = 基準値(正規化) + Σマクロデルタ + Σ Matrixデルタ → 物理単位 → clamp
     └ ランプ目標（level / carrier / feedback / edge index / 正規化）, フィルター, FX パラメーター
                       │
   ボイス（最大32ノート × Unison 8, 予算64 SubVoice）
     └ オペレーターをDAG順に、チャンク単位でバッファ計算（内部レート 1x/2x/4x）
          mod = Σ index·out[from] + feedback·(前2サンプル平均)
          out = env·level·wave(phase + mod)   ※ sine=4096点テーブル, 他=帯域制限Wavetable 11段
                       │
              ハーフバンドFIRデシメーション ─▶ DCカット(5 Hz) ─▶ グローバルフィルター(TPT SVF + Drive)
                       │   プリセットの level / pan
                 Trance Gate（ホストppq同期, FXの前）
                       │
                 FXチェーン（9種常駐・順序配列のみ変更, 固定レイテンシ7）
                       │
                 Master Gain / Pan → ソフトリミッター → 出力, メーター
```

### パッチ世代

- 10スロットのリング。新世代は「新ノートのみ新パッチ」、旧ノートは旧スロットを参照したままリリースまで鳴る。旧スロットのランプは凍結。
- リングが一周して使用中のスロットに当たると、そのボイスを10msでフェードし、空くまで適用を次ブロックへ延期。

### ボイス管理

- 予算超過時は「最古のRelease中 → 最古の発音中」の順にスチール。スチールされたボイスは5msフェードし、新ノートはそのボイスに予約されてフェード完了時に発音。
- モノ: last-note priority のノートスタック、Legato、Portamento。Sustain（CC64）、Pitch Bend（±1〜24）、Mod Wheel、Channel Aftertouch。

### レイテンシ

| Quality | エンジン | FXチェーン | 報告値 |
|---|---|---|---|
| Eco (1x) | 0 | 7 | 7 |
| Standard (2x) | 11 | 7 | 18 |
| High (4x) | 13 | 7 | 20 |

## 非リアルタイム側の主要クラス

| クラス | 役割 |
|---|---|
| `PatchController` | 編集の唯一の入口。編集→検証→Undo積み→エンジン送信。Explorer（生成/試聴/採用/履歴20）、Undo/Redo（64段、ノブドラッグは1段に集約） |
| `SoundExplorer` | PCG32による決定論的な8候補生成。Lock、方向バイアス、安全性チェック（オフラインレンダーで無音・過大・非有限を排除）、重複抑制、ラウドネス補正、フォールバック |
| `PresetSerializer` | `.fmlume` JSON の読み書き、厳格な検証、schema 0 / 1 → 2 マイグレーション、プロジェクト状態 |
| `PresetManager` | ファクトリー（埋め込み）＋ユーザーフォルダの走査、検索、タグ、お気に入り、保存/Import/Export。フォルダーを変える操作は `FolderLock` の中で、版（`FileStamp`）を照合して行う |
| `files::SafeFileWriter` / `FolderLock`（`Presets/SafeFile.*`） | 既存のファイルを壊さない書き込み、置き換えない新規作成、フォルダーの排他 |
| `HostNotifier`（`Plugin/HostNotifier.*`） | ホストへの通知の中継。`modelMutex` の中で出た通知を貯め、ロックを離してから渡す |
| `text::parseValueText`（`Core/NumberText.*`） | 数値の入力欄とホストのパラメーター文字列の厳密な解釈（全体が 1 つの数値でなければ値なし） |
| `FmlumeAudioProcessor` | APVTS、MIDI/トランスポート変換、状態保存、レイテンシ報告、CPUメーター |
| `FmlumeAudioProcessorEditor` | Header / SimplePage / AdvancedPage（5タブ）/ 画面鍵盤。30Hzタイマーでモデルのバージョン番号を監視して再描画 |

## UI 構成（`Source/UI`）

```text
Header        ロゴと製品名, Prev/Next, プリセット名（ブラウザーを開く）/編集マーク, Save, SIMPLE/ADVANCED, OUT（Master Gain）と出力メーター
SimplePage    BrowserPanel(Choose) | MacroPanel(Shape) / ExplorerPanel(Explore) + QuickFxPanel(Finish)
AdvancedPage  Operators(GraphView + 選択オペレーター, Expand で結線図を全面) | Modulation(LFO, ModEnv, Matrix, Macro Editor) | FX | Performance
```

- 共通の部品は CheebowAudioKit の共通 UI（`CheebowAudioKit::juce_ui`、名前空間 `cheebow::audio::ui`。段階 6E-2、D-071）。テーマ（`Theme::series` に FMLUME の色）、LookAndFeel、`ValueSlider`・`Knob`、ヘッダー（`kit::Header`。ロゴと製品名、SIMPLE / ADVANCED は FMLUME が設定する）、ホイール、出力メーター、フォーカス（`KeyboardFocusGuard`）、メニュー（`showMenu`）、確認と名前の入力（`DialogOwner`。ダイアログは開いた画面のもので、画面と一緒に閉じ、答えを届けない）、状態の行（`StatusLine`）。`UI/Common/*` は薄い層: FMLUME の色の定数とロゴ、入力された値の解釈（`setTypedValueRule`。`text::parseValueText`）、`HostKnob` / `ModelKnob` / `HostToggle`、配置の補助。FM のアルゴリズムの表示と編集、Sound Explorer、Sound Morphing、マクロ、プリセットブラウザーは製品のもの。
- `ModelKnob` はパラメーターコードに、`HostKnob` / `HostToggle` はAPVTSにバインド。`BoundSlider / BoundCombo / BoundToggle` は任意フィールドに getter/setter でバインド。
- Simple と Advanced は同じ `PatchController` を編集するので常に同じ状態を表示する。
- 未実装機能のボタンは置かない。
