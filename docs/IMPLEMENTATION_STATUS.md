# FMLUME 実装状況

最終更新: 2027-01-02（Windows への移植を `main` へ統合。公開はまだ）／ 以前: 2026-12-29（0.2.1 を正式公開した）、2026-12-28（0.2.1 のリリース候補を準備）、2026-12-15（0.2.0 を正式公開した）、2026-12-12（Factory 音色を 24 足した。Voice 単位のモジュレーション、Preset Level のパラメーター）、2026-12-05

## Windows（x64、VST3）への移植（2027-01-02、D-097・D-098。未公開）

公開しているのは macOS 版の 0.2.1 だけ。Windows 版は、実装と自動検証、macOS 版との互換性の確認まで済んでいる。

- **実装済み**: MSVC でのビルド（`scripts/build-win.ps1`）、ユーザープリセットの保存（`%APPDATA%\CHEEBOW\FMLUME\Presets`）、Shared 0.18.0 への更新、OS ごとのテストの部分、保存のテスト `paths`。版は 0.2.1 のまま。DSP、パラメーター、プリセットと状態の形式、Factory 音色は変えていない。
- **Windows での検証（検証済み。Windows 11 x64、Release、開発用と製品版の識別子の両方）**: `FMLUMETests` 141 件と `FMLUMEPluginTests` 69 件が失敗 0（プラグインのテストは日本語の名前のユーザーフォルダーで実行）、pluginval 強さ 10（VST3）、注入口がないことの検査、識別子。PluginLab（製品版の識別子）は 9 シナリオ 94 ケースと Factory 176 音色が合格。macOS で採った音の指紋との差は、14 音色のすべての区間で 0.1 dB 以下。
- **macOS での回帰（検証済み。arm64、Release）**: AU・VST3・スタンドアロンのビルド、`FMLUMETests` 137 件（Windows だけの 4 件を除く全部）と `FMLUMEPluginTests` 69 件が失敗 0、pluginval 強さ 10（VST3、画面のテストを除く）、PluginLab 9 シナリオ 96 ケースと Factory 176 音色が合格。公開版 0.2.1 と、音・状態がすべてビット一致（許容差なし）。Windows で保存した状態とプリセットは、macOS で同じ音・同じ値に戻る。
- **macOS 0.2.1 のデータの Windows での復元（検証済み。M10-4D）**: 状態 191 件を復元でき、23 パラメーターの互換性を保つ。ユーザープリセット 7 件の保存と読み込みに成功。製品のコードは変えていない。
- **macOS の 0.2.1 と Windows の波形の直接の比較（検証済み）**: Factory 176 音色を含む 205 本を比べ、互換性を妨げる差はないと判断した。差の原因は、arm64 のコンパイラーが使う積和演算。大きいのは Robot Voice（-34.7 dBFS、0.13 ms）と Classic Poly Saw（-41.3 dBFS）。受け入れる基準と、それを使える測定の条件は D-098。条件を変えた参考の測定では、1,232 件のうち 12 件が基準の値を超えた。
- **未実施**: x86_64 のビルド、macOS と Windows の DAW での確認、シンボリックリンクを使うテストの一部（Windows の権限がないため。macOS では合格）、Windows の Standalone、インストーラー、Windows 版の公開。
- **分かっていること**: AU では、起動や状態の復元の直後にホストから読むパラメーターの一部が、読み込まれている音色の値でなく既定値になる（音と、保存した状態は正しい）。公開版 0.2.1 のソースでも同じで、移植によるものではない。修正の要否は、正式公開の前の DAW の検証で判断する（D-098）。

## 現在の状態（2026-12-29）: 0.2.1 を正式公開した

- **公開している版: 0.2.1**（タグ `v0.2.1` = `5bb6ea3`、2026-12-29。リリースノートは GitHub の Release）。その前は 0.2.0（2026-12-15）、0.1.2（2026-12-08）。
- **0.2.1 の内容（実装済み・公開済み）**: アルペジエーターの Rate の変更の修正（D-092）、Key sync が OFF のときの波形の図の修正、ルートの一覧のボタンで落ちることがある不具合の修正（D-095）、インストーラーの検査（D-094）。パラメーター、状態とプリセットの形式、Factory 176 音色、Shared の固定（0.15.0）は 0.2.0 と同じ。
- **0.2.1 の検証（検証済み）**: 製品のテスト（arm64、Rosetta 2 の x86_64）、pluginval 強さ 10（VST3 の両アーキテクチャー、AU）、auval、PluginLab（9 シナリオ・96 ケース。0.2.0 との比較で音声 325 本がビット一致、状態 21 件は版の番号だけ）、署名・公証した pkg を 0.2.0 の上へインストールした後の照合。
- **DAW の確認**: Cubase 16.0.5（VST3）で、画面の操作と表示で確かめた（0.2.0 のころのプロジェクトの複製の復元、再生中の Rate の変更で出力のメーターが続くこと、Key sync OFF の表示）。**音は耳で確かめていない**（製作者の判断で合格として記録）。Logic Pro と Intel Mac の実機は未確認。
- **公開の後（公開済み）**: 公式サイト（製品ページ、ユーザーガイド、`versions.json`）を 0.2.1 に更新した（2026-12-29）。アップデートの確認は、0.2.1 が「最新」と判定されることを実機（インストール済みの Standalone）で確かめた。0.2.0 から 0.2.1 が案内されることは、公開中のデータと比較の規則からの静的確認（0.2.0 の実機では確かめていない）。
- **外部バックアップ**: 完了（公開の前。D-096）。
- 下の「以前の状態（2026-12-15）」は、0.2.0 を公開した時点の記録。

## 以前の状態（2026-12-15）: 0.2.0 を正式公開した

- 公開した版: 0.2.0（タグ `v0.2.0`、2026-12-15。リリースノートは GitHub の Release）。その前は 0.1.2（2026-12-08）。
- 0.2.0 の内容（下の 3 つの節の作業）は、`main` に統合済みで、公開した版に入っている: Mod Matrix の拡張（16 ルート）、Voice 単位のモジュレーション、Preset Level、Factory 音色 176、About とアップデートの確認。下の節の「未コミット」「未統合」「枝 `feature/…`」は、その作業をした時点の記録。
- 共通基盤は CheebowAudioKit-Shared 0.15.0（公開済み）に固定。
- 確認した範囲: 自動検証（製品のテスト、pluginval、PluginLab、auval）、署名・公証したインストーラーのインストール後の確認、Cubase での動作。Logic Pro と Intel Mac の実機は未確認（Intel 向けのコードは Rosetta 2 でテスト）。
- 公開の後（2026-12-15）: ユーザーガイド・README・第三者ライセンスの文書を更新した。文書と画像だけの変更では CI のビルドを実行しないようにした（ガイドの検査は `docs.yml`）。
- 次の版を出すときは、`licenses/ADDITIONAL_THIRD_PARTY_NOTICES.txt`（版に結び付いた文書）をその版のものに置き換える。

## 0.2.1 の準備（2026-12-28、D-093。枝 `release/0.2.1`。2026-12-29 に `main` へ統合して公開した）

- 0.2.1 は不具合の修正だけの版: アルペジエーターの Rate の変更の修正（D-092。下の節）と、Key sync が OFF のときの波形の図の修正。`CMakeLists.txt` の版を 0.2.1 にした。
- インストーラーに、インストールの前の検査を足した（D-094）: 入れ先に FMLUME でないもの（別の Bundle ID のバンドル、ただのフォルダー）があれば、何も変えずに止まる。`scripts/installer_check.js`、テストは `scripts/test_installer_check.sh`。
- ルートの一覧の On / Off・Polarity・×で、処理の途中に行を作り直して解放済みのメモリーへ戻る不具合を直した（D-095。0.2.0 にもあった。検証で見つけた）。
- この節は準備の時点の記録。公開の結果は、一番上の「現在の状態」。

## アルペジエーターの Rate の変更の修正（2026-12-28、D-092。`main` に統合。0.2.1 で公開した）

- 和音を押さえたまま Arp の Rate を変えると無音になる（遅い側）・同じ位置で二重に鳴る（速い側、ステップの頭での変更）不具合を直した。0.2.0 には入っていない。0.2.1 で公開した。
- 実測（arm64、Release）: `FMLUMETests` 130 件・37,400 検査が合格。`FMLUMEPluginTests` 62 件・3,533 検査が合格（状態の保存と復元を含む）。pluginval 強さ 5（VST3、GUI のテストは省略）が合格。PluginLab の 9 シナリオ（公開版 0.1.0 の状態の復元と音声の比較を含む。Dev 版の識別子）が合格。
- 未実施: x86_64（Rosetta 2）、auval、配布用ビルドの検証、実際の DAW での確認。

## Factory 音色を 24 足した（2026-12-12、D-087。枝 `feature/mod-matrix-m2`、未コミット）

Factory は 176 音色（0.1.x の 152 音色はファイルをそのまま。0.2.0 で Arp・E.Piano・Bell・Bass・Lead・Pad・Pluck・Brass に各 3）。足した音色は、Voice のソース、Mod Envelope 2、マクロと FX へのルートを、弾き方・音域・1 音の中の動き・ホイールの操作のために使う。生成の道具に `--added`（足した音色だけを書く）を足した。

検証（Quick + 音色の測定。arm64 Release、手元の共通基盤でのビルド、自動コピー OFF、空の HOME・CFFIXED_USER_HOME・TMPDIR）: `FMLUMETests` 126 件・37,354 項目 失敗 0、`FMLUMEPluginTests` 55 件・3,342 項目 失敗 0。`Resources/Presets` の変更は 24 ファイルの追加だけ（既存の 152 ファイルは変更なし）。全 176 音色のスクリーニング（`scripts/audition.py`）で「ほぼ同じ音」の組は 0。足した 24 音色: フレーズのピーク −9.2〜−0.5 dBFS、クリップ 0、余韻は単調に減衰、テンポに同期する 5 音色は 90〜180 BPM で正常。**未実施**: 耳での試聴、DAW での確認、x86_64、pluginval、配布用ビルド。

## Voice 単位のモジュレーションと Preset Level のパラメーター（2026-12-12、D-082 / D-083。枝 `feature/mod-matrix-m2`、未統合）

Voice のソース 4 つ（Voice Velocity / Voice Key Track / Voice LFO / Voice Mod Envelope）、音ごとの行き先、新しい音を読む Global の行き先、間接のループの防止、Voice Sources のページ（D-082）。ホストのパラメーター `preset.level` を末尾に追加（versionHint 2。D-083）。

検証（Standard。最後の状態で 1 回。arm64 Release、自動コピー OFF、空の HOME・CFFIXED_USER_HOME・TMPDIR）: `FMLUMETests` 126 件・36,320 項目 失敗 0、`FMLUMEPluginTests` 49 件・3,224 項目 失敗 0、Factory 152 音色 × 2 通りが変更前（`ff34e9c`）とビット一致、PluginLab（Dev 版の識別子）9 シナリオ 96 ケース合格・プリセットの照合 5/5・0.1.2 の候補との比較 346 項目で違い 0、pluginval 強さ 5 合格、公開版 0.1.2 のソースの描画の道具で Voice のルートを含む音色を読む確認、負荷の比較（D-082 (8)）。未実施: x86_64、サニタイザー、Deep、CI、配布用ビルド、DAW での確認（M6 の前に行う）。

## Mod Matrix の拡張（2026-12-12、D-081。枝 `feature/mod-matrix-m2`、未統合）

16 ルート、Mod Envelope 2、Polarity、マクロを行き先に、FM と FX の行き先の追加、ソースのチップ・ドラッグ & ドロップ・右クリック・リング・効かない理由、Filter & Mod のサブページ。保存は足すだけ（`schemaVersion` 2 のまま）。版は 0.1.2 のまま（上げるのはリリースのとき）。

検証（Standard。arm64 Release、自動コピー OFF のビルド、空の HOME・CFFIXED_USER_HOME・TMPDIR）: `FMLUMETests` 113 件・36,207 項目 失敗 0、`FMLUMEPluginTests` 37 件・2,934 項目 失敗 0、`fmlume-uisnap --check-keys` 問題 0、Factory 152 音色 × 2 通りの書き出しが変更前とビット一致、PluginLab（Dev 版の識別子）9 シナリオ 96 ケース合格・プリセットの照合 5/5・0.1.2 の候補の実行との比較 346 項目で違い 0、pluginval 強さ 5 合格。未実施: x86_64、サニタイザー、Deep、CI、DAW での確認（理由は D-081 と開発リポジトリーの報告）。

## CheebowAudioKit SDK 0.8.0 と厳密な数値の解析（2026-12-06、D-072）

Kit の段階 6F-4。SDK を 0.6.0 → 0.8.0（`3341602`。無効な値の欄は操作で何もしない）、数値の解析を Kit の strict の上の薄い層に（`1f7bf91`）、`fmlume-uisnap --check-edited` の期待値を D-060 に（`6ac5e94`）。版（0.1.1）、識別子、パラメーター、形式、音色、DSP は変えていない。リリース、署名、公証、インストールはしていない。検証（移行前と移行後の数値の解析の直接比較、テスト arm64 / x86_64、PluginLab、`fmlume-qa`、画面、pluginval）は `../CheebowAudioKit/docs/COMMONIZATION_6F_4_FMLUME_REPORT.md`。

## CheebowAudioKit の共通 UI（2026-12-05、D-071）

Kit の段階 6E-2。SDK を 0.1.0 → 0.5.0（コミット `3a488a7`、Core の変更の確認だけ）→ 0.6.0（`4fc25d3`、共通 UI）に上げ、`Source/UI/Common` を Kit の共通 UI の上の薄い層にした。版（0.1.1）、識別子、パラメーター、形式、音色、DSP は変えていない。リリース、署名、公証、インストールはしていない。詳細は `../CheebowAudioKit/docs/COMMONIZATION_6E_2_FMLUME_REPORT.md`。

| 項目 | 結果（ビルドは `../CheebowAudioKit/evidence/s6e2/`、Unix Makefiles、自動コピー OFF を確認） |
|---|---|
| `FMLUMETests` | arm64、x86_64（Rosetta 2）とも 97 ケース・18,258 件、失敗 0 |
| `FMLUMEPluginTests` | arm64、x86_64（Rosetta 2）とも 27 ケース・2,516 件、失敗 0（新しい `uikit` の 5 ケース。ダイアログは子プロセス） |
| 画面（`fmlume-uisnap`） | SDK の更新だけ: 20 枚が移行前と同じ。UI の移行: 無効なボタンの縁だけが違う（意図した変更）。`--check-keys` 問題 0、`--check-fit` 移行前と同じ |
| PluginLab（製品版の識別子） | 10 シナリオ・全 152 音色で、移行前 / SDK だけ / UI の音声・状態・パラメーターの一覧がビット一致 |
| `fmlume-qa` | 移行前と UI の 13 ファイルがバイト単位で一致 |
| pluginval（VST3、強さ 10） | SUCCESS |
| `scripts/test_cmake_guards.sh` | 24 / 24 |
| 未実施 | DAW での確認（ダイアログとメニューの見た目、キー入力）、AU の auval、署名・公証、インストール |

## 0.1.1 のリリース候補（2026-12-03、D-066 / D-067）

版の番号を 0.1.1 にし（`CMakeLists.txt` の 1 行）、x86_64 で不合格だった状態の復元テストの期待値を見直した（製品の動作は変えていない。D-066）。ビルドと検証は CheebowAudioKit の `build/rc011/`（今は `evidence/rc011/`）（Universal、製品版の識別子、自動コピー OFF を確認）。詳細は `../CheebowAudioKit/docs/FMLUME_RELEASE_CANDIDATE_011_REPORT.md`。

| 項目 | 結果 |
|---|---|
| `FMLUMETests` | arm64、x86_64（Rosetta 2）とも 90 ケース・18,156 件、失敗 0 |
| `FMLUMEPluginTests` | arm64、x86_64（Rosetta 2）とも 22 ケース・2,443 件、失敗 0（D-066 の負の対照を含む） |
| `fmlume-presetgen --check`、`fmlume-uisnap --check-keys`、`build_guide.py --check` | 問題 0、問題 0（1,945 部品）、最新 |
| pluginval（VST3、strictness 10） | arm64 と x86_64（Rosetta 2）で SUCCESS |
| 識別子、パラメーター、最低 macOS | 0.1.0 と同じ（版の値だけが 0.1.1。AU の `version` は 257） |
| 未実施 | DAW での確認、AU の auval / pluginval、署名・公証、インストール、Intel Mac の実機 |


## 0. 品質改善（2026-12-01、D-064 / D-065）

公開済みの 0.1.0 に対するメンテナンス。製品バージョン、パラメーター、プリセット形式、状態形式、ファクトリープリセットは変更なし。詳細・測定・判断事項・未検証事項・DAW での手動確認の一覧は **`docs/MAINTENANCE_REPORT.md`**。独立レビューは `docs/MAINTENANCE_REVIEW.md`（コミット前の必須修正なし、D-065 は採用）、その指摘 N-1〜N-4 への対応と、対応後の検証結果は **`docs/MAINTENANCE_FIX_REPORT.md`**。対応に限った最終レビューは `docs/MAINTENANCE_FINAL_REVIEW.md`（コミット前の必須修正なし）。コミット、コミットごとの検証、push、持ち越し課題、リリースノート案は **`docs/MAINTENANCE_COMPLETION_REPORT.md`**。下の表は、対応後の結果（コミット後の検証でも同じ件数）。

| 項目 | 結果（実測。検証用のビルドは `build-qa/…`、Unix Makefiles、自動コピー OFF を確認） |
|---|---|
| 対応した課題 | LEGACY-004 / 006 / 009 / 012 / 014 / 016、状態のロックを持ったままホストを呼ぶ構造（`HostNotifier`）、ユーザープリセットの保護（`SafeFile`、フォルダーのロック、版の照合）、同じ位置の Note On / Off の鳴りっぱなし、画面鍵盤のあふれ、有限でないホストの値、モノラルの大きなブロック、無音時の音色切り替えのフィルター（D-065）。レビューのあと: 処理できる量を超える MIDI 入力からの回復（N-1）、macOS の付属ファイル `._*.fmlume` を一覧の走査から外す（N-2）、確保の計測を `malloc` / `free` まで広げる（N-3） |
| 自動テスト（Release、arm64） | `FMLUMETests` 90 ケース・18,156 件成功、`FMLUMEPluginTests` 21 ケース・2,416 件成功、失敗 0。`ctest` 12 / 12 |
| サニタイザー | ASan + UBSan（全テスト）: 失敗 0、検出 0。TSan（`files` `presetguard` `numbertext` `statesafety` `midi` `realtime` `unit` `integration` と `FMLUMEPluginTests` 全部）: 失敗 0、警告 0 |
| 基準コミット `d835936` との比較（`fmlume-qa`） | パラメーター定義 22 個、152 音色の状態、レンダリング 152 × 4 条件、テンポ同期 152 × 12 条件、WAV 152 本、状態のバイナリー 8 個が**バイト単位で一致**。プラグイン識別子も一致。画面の画像は、レビュー前の時点で 20 枚のうち 19 枚が一致（残り 1 枚は基準どうしでも一致しない途中のコマ。N-1〜N-4 の対応では UI を変えていないので、撮り直していない） |
| pluginval（VST3、開発用、厳しさ 10） | SUCCESS（`HOME` を一時フォルダーに向けて実行） |
| 構成の検査 | `scripts/test_cmake_guards.sh`: 17 通りすべて期待どおり |
| インストール済みプラグイン・ユーザーデータ | 作業の前後で一致（一覧、更新時刻、サイズ、SHA-256） |
| 未実施 | DAW での確認、聴感での確認、AU の `auval` / pluginval（インストールが要る）、配布ビルド（`scripts/package.sh`）、x86_64 の実行。GitHub Actions の結果は `docs/MAINTENANCE_COMPLETION_REPORT.md` |

新しいターゲット: `FMLUMEPluginTests`（プロセッサーを使う回帰テスト。`ctest` の `fmlume_plugin`）、`fmlume-qa`（2 つのビルドを比べる記録ツール）。どちらもテスト用で、製品には入らない。検証の手順と、インストール済みプラグインを変えないための決まりは `CLAUDE.md` の「ビルドと検証」。

## 1. ビルド・検証結果（実測）

環境: Apple M1 Max / macOS 26 (Darwin 25.6) / Xcode 27.2 / CMake 4.4.5 / JUCE 9.0.6（`external/JUCE`、タグ固定）

| 項目 | コマンド | 結果 |
|---|---|---|
| 構成 | `cmake -S . -B build -G Xcode` | 成功 |
| ビルド | `cmake --build build --config Release --parallel` | **BUILD SUCCEEDED**。`FMLUME.component`（AU）、`FMLUME.vst3`、`FMLUME.app`（Standalone）を生成、いずれも Universal 2（arm64 + x86_64）、アドホック署名 |
| 自動テスト | `ctest --test-dir build -C Release` | **4/4 グループ通過**（61テストケース、失敗0。2026-11-24、互換性のテスト D-062 を含む） |
| Standalone | `open build/FMLUME_artefacts/Release/Standalone/FMLUME.app` | 起動しエディタが表示されること、正常終了することを確認（クラッシュなし）。**発音・MIDI入力・Audio設定ダイアログは人手で未確認** |
| x86_64（Intel 向け） | `cmake -S . -B build-x86 -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release -DFMLUME_BUILD_PLUGIN=OFF -DCMAKE_OSX_ARCHITECTURES=x86_64` → `ctest --test-dir build-x86` | 54ケース全通過（2026-11-24、Morph 削除後。Rosetta 2 上。Intel実機は未検証） |
| AU 検証 | `auval -v aumu Fmld Chbw`（開発用。製品版は `Fmlu`） | **AU VALIDATION SUCCEEDED** |
| VST3 検証 | `pluginval --strictness-level 10 --validate FMLUME.vst3`（GUIテスト含む） | **SUCCESS** |
| AU を pluginval | `pluginval --strictness-level 10 --validate FMLUME.component` | SUCCESS（警告1件: "Current program is -1"。AUラッパー由来で実害なし） |
| サニタイザー | `-fsanitize=address,undefined` / `-fsanitize=thread` で Core とテストをビルド（`build-asan` / `build-tsan`） | ASan / UBSan: dsp・unit・integration 全通過、検出 0。TSan: integration（裏側での Variations 生成を含む）全通過、検出 0（2026-11-24、D-060） |
| JSON Schema | Draft 2020-12 バリデーターで照合 | ファクトリー152＋フィクスチャ2を受理、schemaVersion 2 のスキーマで再照合（2026-11-24）: ファクトリー152＋新形式フィクスチャ2を受理、破損フィクスチャ21のうち15を構造で拒否（残り6はローダー専用規則で拒否）。旧形式（schemaVersion 1）のフィクスチャはスキーマでは拒否され、ローダーがマイグレーションして読む |

### 性能（`fmlume-bench`、48 kHz / 256 frames / 単一スレッド / Release / M1 Max、実時間1コア比）

| ケース | 平均 | 最悪ブロック |
|---|---|---|
| **基準（SPEC §17.3）**: Standard 2x、16ノート×Unison 1、5オペE.Piano、EQ+Chorus+Delay+Reverb | **7.1 %** | 12.1 % |
| 同 Eco 1x | 3.8 % | 6.0 % |
| 同 High 4x | 14.0 % | 21.0 % |
| Standard 2x、16ノート、6オペ全使用 | 9.5 % | 13.8 % |
| Standard 2x、32ノート、6オペ | 11.6 % | 17.2 % |
| Standard 2x、8ノート×8 Unison（64 SubVoice）、6オペ | 19.0 % | 27.1 % |
| 最悪: 8×8 Unison、6オペ、全9 FX、2x | 19.5 % | 25.2 % |
| 最悪: 同 4x | 40.0 % | 52.8 % |

2026-11-24 に Morph を削除した後の計測。削除前の最悪ケース（Dual Morph、4x）は平均 56.1 % / 最悪 86.1 % だった。

基準ケースは目標「20%未満」を満たす（7.1%）。数値はエンジン単体の計測で、ホストやGUIのオーバーヘッドを含まない。機種・負荷状況で変わる設計目標値であり性能保証ではない。

## 2. 実装済み機能

### Phase 0 — 基盤
- Git、JUCE 9.0.6 submodule、CMake（`FMLUMECore` / `FMLUME` AU+VST3 / `FMLUMETests` / ツール群）、`CMakePresets.json`、GitHub Actions ワークフロー定義（`.github/workflows/build.yml`）。
- オフライン MIDI→WAV レンダラー `fmlume-render`（SMF読込、プリセット/テンプレート/マクロ指定、検証モード）。

### Phase 1 — FMエンジン
- 6オペレーター位相変調、DAG検証とトポロジカルソート、エッジ最大30、セルフフィードバック（前サンプル参照）、指数ADSR、Ratio/Fixed、detune、key tracking、key sync/フリーラン位相、velocity→level/index。
- アルゴリズムテンプレート18種。ポリフォニー1〜32、ボイススチール（5msフェード）、モノ/レガート/ポルタメント、Pitch Bend、CC1、CC64、Channel Aftertouch、All Notes/Sound Off。
- 品質 Eco/Standard/High（1x/2x/4x）、線形位相デシメーション、正確なレイテンシ報告。

### Phase 2 — Simple / Advanced とマクロ
- Canonical Model、`PatchCompiler`、パッチ世代管理（インプレース更新／新世代）、ロックフリーのパッチ受け渡し。
- 8マクロ（正規化ドメイン合成、最大8マッピング、linear/exp/sCurve、bipolar/unipolar、min/max）、カテゴリテンプレート11種。
- UI: Simple（Macros / Character / FX / Trance Gate / Arpeggiator / Variations）と Advanced（Operators / Filter & Mod / FX / Rhythm / Performance。Algorithm は Operators に統合、D-057）。両モードは同一モデルを編集。プリセットブラウザはヘッダーのプリセット名から開く独立ページ。2026-11-23 に POLYBRISK とシリーズ共通の外観へ全面改訂（D-028）。

### Phase 3 — 音色拡張と基本FX
- 帯域制限Wavetable（triangle/saw/pulse）、TPT SVF（LP12/LP24/HP12/BP12＋Drive）、Unison（1〜8、detune、spread）、LFO×2（5波形、テンポ同期）、グローバルModEnv、Mod Matrix 8スロット。
- EQ / Drive（2x OS）/ Chorus / Delay / Reverb、FXクイックコントロール4種。

### Phase 4 — Preset / State
- `.fmlume` JSON（schemaVersion 2）、厳格な検証、schema 0 / 1 のマイグレーション（1 は Morph 用の 2 音目を捨てて読む）、`schemas/fmlume-preset.schema.json`、`docs/PRESET_SCHEMA.md`。
- DAW状態にCanonical Model全体＋ホスト値を保存。プリセットブラウザ（カテゴリ、タグ、フリーワード、お気に入り、Prev/Next、編集マーク、Save/上書き確認、Import/Export）。

### Phase 5 — Sound Explorer
- seed固定の8候補、方向8種、強度3段、Lock（graph / ratios / envelopes / FX / 個別マクロ）、安全性検証、重複抑制、ラウドネス補正、フォールバック、Preview/Cancel/Use/Explore From This/Regenerate/履歴20。

### Phase 6 — 演奏機能・全FX
- Morph（A/B スロット、Compatible / Dual）は実装後、2026-11-24 に削除した（D-055）。
- Arpeggiator、Chord Mode、Trance Gate（16ステップ、パターン/Randomise/Clear/Invert）。
- Phaser / Flanger / Compressor / Bitcrusher、FXの自由な並べ替え・個別バイパス・全バイパス。

### Phase 7 — 安定性・最適化・プリセット
- ファクトリープリセット**152音色**（11カテゴリ。Arp 30、Bell と Poly は13、他は各12。`fmlume-presetgen` で生成・検証）。
- 出力メーター（ヘッダーの OUT スライダー下）、実効最大ノート数表示（Performance タブ）、Dual×4x の負荷制御。CPU / Voice の数値表示は UI から削除（D-028。エンジン側の計測値は残存）。
- 5分ストレステスト、RT割当て検査、44.1〜192 kHz・ブロック32〜2048・0フレームの検証、x86_64 スライスのテスト実行。
- ツールチップとステータス行による操作ヘルプ、リサイズ（960×660〜1920×1240）。

## 3. ホスト公開パラメーター（不変）

`master.gainDb` `master.pan` `master.polyphony` `master.unison` `master.detune` `master.spread` `master.quality` `macro.1`〜`macro.8` `fx.bypassAll` `fx.quick.warmth` `fx.quick.width` `fx.quick.space` `fx.quick.echo` `arp.enabled` `tranceGate.enabled` `preset.level`（計23。`preset.level` は 0.2 で末尾に追加、versionHint 2、D-083。`morph.amount` と `morph.enabled` は D-055 で廃止）。プラグインID: manufacturer `Chbw` / plugin `Fmlu` / bundle `info.cheebow.fmlume`（D-048 で確定。公開後は変更しない: `docs/COMPATIBILITY.md`）。

## 4. 未検証・未実施（重要）

| 項目 | 状態 |
|---|---|
| **実DAWでの確認（HOST-01）** | **Cubase は確認済み**（VST3、開発用ビルド、利用者による確認）。2026-11-23: 読み込み・演奏・保存は問題なし。2026-11-24（Morph 削除後）: オートメーションの記録と再生は問題なし、スペースキーや Cmd+S などのキー操作がホストに届くことも問題なし、オフライン書き出し（オーディオミックスダウン）も利用者が聴いて「大丈夫そう」と確認。Morph 削除前に保存したプロジェクトの読み込みは、該当するプロジェクトが無いため実機では確認できない（旧形式の状態を読む経路は自動テストで確認済み）。Logic Pro（AU）は利用者が動作を確認し「問題なし」（2026-11-24）。REAPER / Ableton Live は**未実施**（手順は `docs/TEST_PLAN.md`）。自動検証は auval と pluginval |
| **耳による音質確認（§17.4）** | **利用者が全音色を 2 回試聴し「問題なし」**（音楽的な作り込みは今後も調整の余地あり）。`python3 scripts/audition.py` が全音色の数値スクリーニング（`build/audition/report.md`）と試聴ページ（`build/audition/index.html`。1音色ずつ再生し、キー操作で評価を付けて結果をテキストにまとめる）を作る。2026-11-23 の実行で DC オフセットを発見し修正（D-051）。利用者の1回目の試聴で「他と似すぎ」等と指摘された 22 音色を作り直した（D-052）。2回目の試聴で残った指摘 4 件も修正し、利用者が「問題なし」と確認（D-053）。マクロの数値上の問題（リミッター・効きが聞こえない・音量が跳ねる）は生成時の自動ガード等で解消（D-054）。現在の指摘は 29 音色（主に A 特性で見たカテゴリ内の音量差 19 件と左右の偏り 4 件。壊れているものはない）。152音色とFXはFM設計の知識に基づいて作成し、自動検査（発音・レベル・全マクロの可聴性・非有限値なし）のみ通過。音楽的な良し悪し、マクロの効き方の自然さ、Explorer候補の「意味のある違い」は試聴と調整が必要 |
| Intel Mac 実機 | 未検証（配布用の Universal ビルドと、x86_64 でビルドしたテストの Rosetta 上での実行のみ） |
| GitHub Actions | `main` への push ごとに実行され成功（Morph 削除後の `53fe9af` を含む 3 回）。`actions/checkout` を v7 に更新した変更は push 後に確認する |
| 実機GUI操作 | 利用者が実際に操作して「大丈夫そう」と確認（2026-11-24、Morph 削除後のビルド）: エンベロープのドラッグ編集、アルゴリズム図のドラッグ接続、ゲートのステップ描画、ブラウザーの Delete / Import / Export。自動では `fmlume-uisnap`（全ページ・最小サイズの描画、キー操作の検査）と pluginval の GUI テストで確認。キーボードの Tab 移動と HiDPI 以外の表示は未確認 |
| コード署名・公証・インストーラー | **署名・公証済み**の `FMLUME-0.1.0-macOS.pkg` を作成（2026-11-24、`scripts/package.sh` に `SIGN_APP` / `SIGN_PKG` / `NOTARY_PROFILE`）。Apple の公証は Accepted、チケット添付済み。`spctl --assess --type install` は「Notarized Developer ID」、Standalone も「Notarized Developer ID」。VST3 / AU / Standalone とも Universal、最低 macOS 12.0。製品版 VST3 は pluginval 厳しさ 10 に arm64 と x86_64（Rosetta）の両方で合格。インストーラーでのインストールの実行と、別の Mac での確認は未実施 |

## 5. 仕様との差異・既知の制約

- **Poly Aftertouch / MPE**、**Per-Voice Filter**、**MIDI出力**、Shimmer Reverb 等は仕様どおり将来項目で未実装。UIには置いていない。
- Mod ソース（LFO/ModEnv/Velocity/Keytrack）はグローバル（D-004）。
- FXチェーンの再構成はクロスフェードではなく約10msのディップ（D-012）。
- ボイス終了判定はキャリアのみ（D-008）。パッチ受け渡しはFIFOではなく最新優先メールボックス（D-005）。
- Quality 切替時、発音中の音は短くフェードする。
- プリセット読込はマスター音量/パン/Quality/全FXバイパスを変更しない（D-010）。
- 操作マニュアルは `docs/USER_GUIDE.md`（日本語のみ。画面の中のヘルプはツールチップとステータス行）。

## 6. 次のタスク候補

1. **HOST-01 の残り**（人手、任意）: Logic Pro（AU）と REAPER。Cubase は確認済み。
2. 製品ページからのダウンロード案内（GitHub Releases を作るときに）。
3. ロゴの文字のアウトライン化（現在はシステムフォント依存）。
4. 次の版のリリース: `docs/RELEASE_CHECKLIST.md`。
5. 任意: 数値スクリーニングに残る 29 音色の指摘（主にカテゴリ内の音量差）、Variations の方向づけの調整。
