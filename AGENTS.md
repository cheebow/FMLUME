# FMLUME: 開発の指示（AI のセッション向け。Claude Code は `CLAUDE.md` からこのファイルを読む）

FMLUME（エフエムリューム）: 直感的に音作りできる macOS の FM シンセ（AU / VST3 / スタンドアロン）。このリポジトリーは公開されている。

## 最初に読むもの

`SPEC.md`（製品要件の正本）、`docs/IMPLEMENTATION_STATUS.md`（現在の状態）、`docs/ARCHITECTURE.md`、`docs/DECISIONS.md`。作業の前に `git status` と対象のコミットを確かめ、利用者の未コミットの変更を上書きしない。

## 製品と共通基盤の役割

- **この製品のもの**: FM の音源エンジンと DSP（`FMLUMECore`）、パラメーターの表、プリセットの形式と Factory 音色、画面のレイアウトと見た目、0.1.x の文面。製品固有の見た目・操作性・音は、共通化のために変えない。
- **共通基盤（CheebowAudioKit-Shared）のもの**: ファイルの安全な保存とロック、JSON の数値の検査、シリーズ共通の UI 部品（テーマ、ノブ・スライダー・選択・トグル、ヘッダー、メニューとダイアログ、フォーカスの見張り）、ビルドの検査（`cmake/CheebowProductBuild.cmake`）など。`CMakeLists.txt` で公開した Shared の完全なコミットを固定して取得する。**Shared の側を直接直さない**（Shared は、保守者の開発リポジトリー CheebowAudioKit から生成される）。共通の部品を製品の中で作り直さない。
- 共通の部品の不具合・不足に当たったら、製品の中で回避の実装を作らず、何が足りないかを記録して利用者に伝える。共通基盤の変更は、利用者の承認を得て、開発リポジトリーの側で行う。その後、その製品だけが新しい Shared の版を固定する（全製品を一斉に更新しない）。

## 日常の開発

1. 枝を作る（`main` へ直接コミットしない）。小さな単位で、テスト → 実装 → ビルド → 回帰テスト。
2. ビルドとテストは README の手順。下の「この製品の決まり」のビルドと検証の安全を必ず守る（自動コピー `OFF`、`CMakeCache.txt` の確認、検証は空の `HOME`・`CFFIXED_USER_HOME`・`TMPDIR`）。
3. 変更に合った深さで検証する（下）。
   ビルドのフォルダー（`build*/`）は、消しても何も失わない一時領域にする。残す配布物・検証の証跡を置かない（保守者は CheebowAudioKit の `artifacts/`・`evidence/` に置く）。安全に再利用できるビルドは再利用し、作業の終わりに不要なものを消す。
4. コミット、push、CI。合格したら `main` へ統合し、統合した枝を消す（どれも利用者の指示・承認の範囲で）。
5. **製品だけの変更では、ほかの製品のビルドや検証、Shared の更新をしない。**
6. 判断と互換性への影響は `docs/DECISIONS.md` に、今の状態は `docs/IMPLEMENTATION_STATUS.md`（あれば）に書く。失敗と未実施を隠さない。実行していない検証を確認済みと書かない。

## 検証の深さ（変更に応じて選ぶ）

| 深さ | いつ | すること |
|---|---|---|
| Quick | 通常の変更 | 差分と影響範囲の確認、arm64 のビルド、変更箇所に関係するテスト、CI |
| Standard | DSP、ホストのパラメーター、状態の復元、ファイル管理、RT 処理に触れた | 影響に応じて必要なものだけ: 全テスト、x86_64（Rosetta 2）、pluginval、PluginLab の音声・状態・パラメーターの比較、サニタイザー。選んだ理由と省いた理由を報告に書く |
| Deep | 正式リリースの前 | 全テスト、両アーキテクチャー、pluginval 強さ 10、配布用ビルドの検証、PluginLab、auval |

- 先送りしない: データの消失、互換性（パラメーターの ID・順序・範囲・既定値・versionHint、プリセットと DAW の状態の保存形式）、RT 安全性は、その変更の工程で確かめる。
- 既存のプリセット・DAW のプロジェクトとの互換性を保つ。前の版で保存したものが同じ音・同じパラメーターで開けることを、自動検証（製品のテスト、PluginLab の公開版との比較）で確かめる。公開版から採った比較の基準（fixture・baseline）を書き換えない。
- 同じコミット・同じバイナリーの合格済みの検証を繰り返さない。DSP に影響しない変更では、全音色の比較を省く。
- 利用者に頼む手動確認は、実際の DAW でしか確かめられず、リリースの判断に重要なもの（既存のプロジェクトを開く、実際の操作感）だけ。自動で確かめられることを頼まない。利用者が持っていない DAW・機材での確認を求めない。

## 保守者の道具（`scripts/kit.sh`）

保守者の環境では、検証・PluginLab・リリースの道具（開発リポジトリー CheebowAudioKit にある。Private）を、このフォルダーから `scripts/kit.sh` で使う。Kit の場所は `CHEEBOW_KIT_DIR`、なければこのリポジトリーの隣の `../CheebowAudioKit`。詳しい手順は `scripts/kit.sh doc` が示す文書。

| コマンド | すること |
|---|---|
| `scripts/kit.sh where` | Kit と製品のコミット、版、固定した Shared |
| `scripts/kit.sh check quick` / `standard --items …` / `deep` | この製品だけのビルドとテスト（`--dry-run` で内容だけ。`--kit local` で手元の Kit の変更を試す） |
| `scripts/kit.sh release plan` / `notes` / `build` / `verify …` / `pluginlab` / `record …` / `status` | リリース候補の作成と検証（記録は Kit の側。このリポジトリーには書かない） |
| `scripts/kit.sh release package` / `dist-check` / `install-check` / `publish` | 署名・公証・配布物の検証・公開（下の承認が要る） |

Kit がない環境（一般の開発者）では、README の手順でビルドとテストを行う。製品のビルドとテストに Kit を必要とする変更をしない。

## 利用者の承認が要る操作

- commit・push・`main` への統合・枝の削除（利用者の指示の範囲を超えて行わない）。force push はしない。
- 署名、公証、インストール、リリースのタグ、GitHub Release、製品ページ・総合サイトの更新。リリースの道具の `--approve-sign`、`--approve-notarize`、`--approve-publish` は、利用者がその操作を明示して承認した後でだけ付ける（動作の確認のために付けない）。インストールは利用者が行う。
- Shared の新しい版の固定、共通基盤の変更、依存（JUCE など）の版の変更。
- 既存のタグ・Release・公開した pkg を消したり上書きしたりしない。

## リリースの流れ（保守者の環境）

1. 版を上げる（`CMakeLists.txt`）。README と `README.md` と `site/`（GitHub Pages。`main` の最上位を公開） の版の表記は、公開の後に直す。
2. 枝 → CI → `main` へ統合。
3. `scripts/kit.sh check deep`、`release build`、`release verify --items static,pluginval,tests,gui --attach-series <Deep の記録>`、`release pluginlab` の手順 → `release record pluginlab …`。ここまでが署名前のリリース候補。
4. リリースノート（利用者に見える変更。内部の整理は書かない。日本語と英語）。
5. 承認の後: `release package`（署名・公証）→ `release dist-check` → 利用者がインストール → `release install-check` → 必要最小限の DAW の確認 → `release publish` → 公開の後の作業。

## 公開リポジトリーへの注意

- 開発者の手元の絶対パス、開発リポジトリーの内部の文書の中身、署名・公証の情報（ID・プロファイル名）、個人の情報を、コード・文書・コミットのメッセージ・CI に書かない。
- 一般の開発者がこのリポジトリーをビルドするのに、Private のリポジトリーを必要としない状態を保つ。

## この製品の決まり（ビルドと検証の安全を含む）

### 実装の方針

- DSP処理はホスト非依存の`FMLUMECore`でテスト可能にする。
- オーディオスレッドではメモリ割当て・mutex・I/O・JSON・ログは禁止。
- ホストパラメーターID、Preset schema、FM内部計算単位（indexはradian）、DAGルールを変更しない。
- 変更の際は`docs/DECISIONS.md`に理由と後方互換性の影響を書く。
- `docs/IMPLEMENTATION_STATUS.md`に実際のビルド結果、実装済み機能、次のタスク、未検証機能を更新する。
- 未実装ボタンは動くように見せない。将来機能は非表示か「Coming later」と明示する。
- 音質・動作の確認にはオフラインMIDI→WAVレンダラーと自動テストを優先して作る。

### ビルドと検証: インストール済みプラグインを変えない（最重要）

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

#### 検証で守ること

- JUCE は取得し直さない（`external/JUCE` の submodule をそのまま使う。更新しない）。
- ユーザーの実際のデータ（`~/Library/Application Support/FMLUME`）を使わない・変えない。プロセッサーは `HOME` の下のユーザープリセットのフォルダーを読むので、テストや開発ツール（`fmlume-qa`、`fmlume-uisnap`、`fmlume-render`）を実行するときは `HOME` と `CFFIXED_USER_HOME` を一時フォルダーに向ける。`FMLUMEPluginTests` は起動時に自分で `HOME` を一時フォルダーに向ける。テストの一時ファイルの場所は `FMLUME_TEST_TEMP_DIR` で変えられる。
- 開発ツールは、既にあるファイルを置き換えない。`fmlume-uisnap` と `fmlume-qa` には毎回新しい出力先を指定する（`fmlume-uisnap` は、既にある名前の画像を書かずに報告する）。
- 事故や意図しない変更が起きたら、それ以上の操作を止めて、状況を報告する。
