# FMLUME — Claude Code 作業指示

このリポジトリは **FMLUME（エフエムリューム）**、直感的に音作りできるmacOS AU/VST3 FMシンセの開発用です。

## 読む順序

1. `SPEC.md` — 全製品要件と受入条件。**必ず全文読む**。
2. `docs/IMPLEMENTATION_STATUS.md`（存在すれば） — 実装進捗・未解決事項。
3. `docs/ARCHITECTURE.md`（存在すれば） — 構造の最新決定。
4. 使用するJUCEバージョンの `external/JUCE/LICENSE.md` — **全文読む**。配布形態に応じ商用ライセンスが必要となり得る点を利用者へ示す。

## 実行方針

- 仕様に書いたフェーズ順を守り、**まずPhase 0を実装**。初回から巨大な完成版を一括生成しない。
- 各フェーズで必要最低限の実装を行い、`cmake`ビルドと`ctest`を実行してから次へ進む。
- DSP処理はホスト非依存の`FMLUMECore`でテスト可能にする。
- オーディオスレッドではメモリ割当て・mutex・I/O・JSON・ログは禁止。
- ホストパラメーターID、Preset schema、FM内部計算単位（indexはradian）、DAGルールを変更しない。
- 変更の際は`docs/DECISIONS.md`に理由と後方互換性の影響を書く。
- `docs/IMPLEMENTATION_STATUS.md`に実際のビルド結果、実装済み機能、次のタスク、未検証機能を更新する。
- 未実装ボタンは動くように見せない。将来機能は非表示か「Coming later」と明示する。
- 音質・動作の確認にはオフラインMIDI→WAVレンダラーと自動テストを優先して作る。

## ビルドと検証: インストール済みプラグインを変えない（最重要）

`FMLUME_COPY_PLUGIN` の既定値は `OFF` です（2026-12-07、Kit 段階 6H の H-7。それまでは `ON`）。コピーするのは、`FMLUME_DEV_BUILD=ON` と `-DFMLUME_COPY_PLUGIN=ON` を明示した開発用ビルドだけです。配布用ビルド、CI（環境変数 `CI`）、`-DCHEEBOW_FORBID_PLUGIN_COPY=ON` を付けた検証用ビルドでは、`ON` は構成が止まります。**既定値を変えても、前に構成したビルドフォルダーのキャッシュに残った `ON` は `ON` のままです**（下の 3 の確認は、今までどおり毎回行う）。`ON` のままビルドすると、ビルドの最後に `~/Library/Audio/Plug-Ins` へ AU と VST3 がコピーされ、そこにある「FMLUME Dev」が置き換わります。FXtend では 2026-12-01 に、引数の渡し方の誤りでこの種の事故が起きました（`../FXtend/docs/MAINTENANCE_COMPLETION_REPORT.md` §8）。

検証用のビルドでは、必ず次の順に行います。

1. **CMake の引数は、配列または個別の引数として渡す。** 複数の `-D…` を 1 つの文字列の変数にまとめない。zsh は引用符のない変数を分割しないので、全体が 1 つ目のオプションの値になり、`OFF` のつもりが「有効」と解釈される。

   ```sh
   args=(-G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release -DFMLUME_COPY_PLUGIN=OFF -DJUCE_COPY_PLUGIN_AFTER_BUILD=OFF)
   cmake -S . -B "$build" "${args[@]}"
   ```

   検証用のビルドのジェネレーターは **Unix Makefiles** にします（下の手順 3 の検索が、この形式の生成物を前提にしているため）。

   `CMakeLists.txt` は、次の 3 つで構成を止めます（どれも JUCE の取り込みより前）。ただし、これは最後の歯止めです。手順 2〜3 の確認は、必ず行います。

   - `FMLUME_COPY_PLUGIN` が厳密に `ON` か `OFF` でない（`OFF -DFOO=…` のような値を「有効」として通さない）。
   - どれかの変数の値に、ほかの `-D名前=…` が紛れ込んでいる（1 つの文字列にまとめた引数。`FMLUME_COPY_PLUGIN` が先頭でなくても止まる。`-D 名前=…` のように、`-D` のあとに空白がある形も止まる。例: `CMAKE_BUILD_TYPE` が `Release -DFMLUME_COPY_PLUGIN=OFF`）。止まったあとのビルドフォルダーは、消してから構成し直す。
   - 製品版の識別子（`FMLUME_DEV_BUILD=OFF`）と自動コピー `ON` の組み合わせ。製品版の識別子でビルドするときは、`-DFMLUME_COPY_PLUGIN=OFF` を必ず付ける（`scripts/package.sh` は付けている）。

   この検査は `scripts/test_cmake_guards.sh` で確かめられます（構成だけを行い、ビルドはしない）。 検査の本体は、シリーズ共通の CheebowAudioKit-Shared の `cmake/CheebowProductBuild.cmake` と、その検査のテスト `cmake/cheebow_product_guards.sh` です（Kit 段階 6H の H-7）。検証用のビルドには `-DCHEEBOW_FORBID_PLUGIN_COPY=ON` も付けます（コピーの指定がキャッシュに残っていれば、構成が止まる）。検証のコマンドは `HOME`・`CFFIXED_USER_HOME`・`TMPDIR` を空のフォルダーにして実行します（`HOME` だけでは、JUCE は本来のホームを使う）。

2. **ビルドの前に `CMakeCache.txt` を確かめる。** 次の行が、厳密にこのとおりであること。

   ```
   FMLUME_COPY_PLUGIN:BOOL=OFF
   ```

   **決め手は、この `FMLUME_COPY_PLUGIN` の行です。** コピーの手順を生成するかどうかは、この値だけで決まります（`juce_add_plugin` の `COPY_PLUGIN_AFTER_BUILD` に渡している）。`JUCE_COPY_PLUGIN_AFTER_BUILD:BOOL=OFF` の行は安全の根拠にはなりません（`ON` になっていれば、意図しない指定があったということなので、やはり中止する）。

3. **厳密に `OFF` でなければ、ビルドを中止する。** 値のあとに余分な文字がある、行がない、`ON` である、のどれでも中止する。ジェネレーターが Unix Makefiles であることと、生成されたビルド設定にコピーの手順（`copyDir.cmake`、`Audio/Plug-Ins`）がないことも確かめる。

   ```sh
   grep -qx 'FMLUME_COPY_PLUGIN:BOOL=OFF' "$build/CMakeCache.txt" \
     && ! grep -qx 'JUCE_COPY_PLUGIN_AFTER_BUILD:BOOL=ON' "$build/CMakeCache.txt" \
     || { echo "auto-copy is not OFF: stop"; exit 1; }
   grep -qx 'CMAKE_GENERATOR:INTERNAL=Unix Makefiles' "$build/CMakeCache.txt" \
     || { echo "not a Unix Makefiles build folder (the search below would see nothing): stop"; exit 1; }
   ! grep -rl -e 'copyDir.cmake' -e 'Audio/Plug-Ins' "$build" --include='*.make' --include='Makefile' \
     || { echo "a plug-in copy step was generated: stop"; exit 1; }
   ```

   コピーの手順が生成された場合、Unix Makefiles では `CMakeFiles/FMLUME_AU.dir/build.make` と `CMakeFiles/FMLUME_VST3.dir/build.make` に現れます。Ninja や Xcode の生成物（`build.ninja`、`*.pbxproj`）は、この検索の対象外です。それらのジェネレーターを使う場合は、同じ 2 つの文字列を、その生成物の中で探してください。

4. **検証の前後で、インストール済みプラグインが変わっていないことを確かめる。** システム側とユーザー側の両方を見る。ファイルの一覧、更新時刻、サイズ、SHA-256 を前後で比べ、違えば作業を止めて報告する（独断で戻したり消したりしない）。

   - `/Library/Audio/Plug-Ins/VST3/FMLUME.vst3`、`/Library/Audio/Plug-Ins/Components/FMLUME.component`、`/Applications/FMLUME.app`（製品版。インストーラーが入れる場所）
   - `~/Library/Audio/Plug-Ins/VST3/FMLUME Dev.vst3`、`~/Library/Audio/Plug-Ins/Components/FMLUME Dev.component`（開発用。自動コピーの行き先）
   - `~/Library/Application Support/FMLUME`（ユーザープリセットとお気に入り。製品版と開発用が共有する）、`~/Library/Application Support/FMLUME.settings`、`FMLUME Dev.settings`（Standalone の設定）

5. **明示的な許可なしに、プラグインをインストールしない。** コピー、上書き、削除、インストーラーの実行のどれも、その都度の許可が要る。以前の許可は、次の作業には及ばない。製品版だけでなく、既存の「FMLUME Dev」にも触れない。ビルド成果物を、インストール済みプラグインの場所へコピーしない。

6. **既存の `build`（Xcode）、`build-dist`、`build-core`、`build-asan`、`build-tsan`、`build-x86` は検証に使わない。** `build` は自動コピーが `ON` で構成されている。検証には別のビルドフォルダー（`build-qa/…`。`build-*/` は Git 管理外）を新しく構成する。README の「ビルドとテスト」の手順（Xcode、自動コピー `ON`）は開発用のインストールを伴うので、検証には使わない。

テストだけが必要な場合は、`--target FMLUMETests`（Core。JUCE 不要）や `--target FMLUMEPluginTests` でテストだけをビルドする（プラグインのコピーは走らない）。

### 検証で守ること

- JUCE は取得し直さない（`external/JUCE` の submodule をそのまま使う。更新しない）。
- ユーザーの実際のデータ（`~/Library/Application Support/FMLUME`）を使わない・変えない。プロセッサーは `HOME` の下のユーザープリセットのフォルダーを読むので、テストや開発ツール（`fmlume-qa`、`fmlume-uisnap`、`fmlume-render`）を実行するときは `HOME` と `CFFIXED_USER_HOME` を一時フォルダーに向ける。`FMLUMEPluginTests` は起動時に自分で `HOME` を一時フォルダーに向ける。テストの一時ファイルの場所は `FMLUME_TEST_TEMP_DIR` で変えられる。
- 開発ツールは、既にあるファイルを置き換えない。`fmlume-uisnap` と `fmlume-qa` には毎回新しい出力先を指定する（`fmlume-uisnap` は、既にある名前の画像を書かずに報告する）。
- 事故や意図しない変更が起きたら、それ以上の操作を止めて、状況を報告する。

## 最初のタスク

1. プロジェクトディレクトリ・Git・`.gitignore`を構築。
2. CMakeでJUCE **9.0.6**（固定タグ）を取り込み、`FMLUMECore`、AU、VST3、テスト実行体のターゲットを構成。
3. `Source/Plugin/PluginProcessor`と`PluginEditor`で最小シンセを実装。
4. 440Hz基準サイン発音・MIDI Note On/Off・ステレオ出力を確認。
5. `docs/ARCHITECTURE.md`、`docs/IMPLEMENTATION_STATUS.md`、`docs/DECISIONS.md`、`README.md` を生成。
6. 実行結果をユーザーに報告してから次フェーズの実装を進める。

## 受入報告フォーマット

- 対象フェーズ
- 作成/変更ファイル
- 実装した機能
- ビルドコマンドと結果
- テストコマンドと結果
- 実機で確認できたこと/できなかったこと
- 残る問題
- 次フェーズの着手候補
