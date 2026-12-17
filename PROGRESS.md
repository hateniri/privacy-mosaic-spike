# PROGRESS — プライバシーモザイクフィルタ最小スパイク

担当: Claude Code（dev-01）、2026-12-17 01:55〜02:06 JST。Codex が使用上限に達したため、翔太さんの指示で担当を切り替えた。
この記録は実装セッションでの実測と自己確認であり、**独立レビューではない**（独立レビューは別のセッションで行う）。
外部への送信: **なし**（GitHub repoの作成、push、リリース、フォーラムへの投稿はしていない）。ネットワークは読み取りだけ使った: テンプレートと OBS 33.0.3 の `git clone`、GitHub archive の取得（ハッシュ計算のため）、obs-deps URL への HEAD 確認、Ubuntu アーカイブからの `apt-get download`。

## 0. 環境とゲート

| 項目 | 実測 |
|---|---|
| ホスト | dev-01、Ubuntu 26.04.1 LTS、8コア、メモリ 61GiB |
| load（開始時） | 12.05 / 11.16 / 12.67（16以下なので開始） |
| load（ビルド中の最大） | 10.95（libobsビルド直後）。16は一度も超えていない |
| load（終了時） | 8.43 / 9.16 / 10.93 |
| ツールチェーン | gcc 15.2.0、cmake 4.2.3、ninja、Xvfb |
| TMPDIR | /tank/userdata/codex-tmp。生成物はすべて /tank 配下（`ref/` 165MiB、`build_x86_64/` 762KiB） |
| 並列度 | libobs は `-j3`、プラグインは `-j2`（負荷を抑えるため） |

## 1. テンプレートの一次確認（やること1）

- `git clone --depth 1 https://github.com/obsproject/obs-plugintemplate` → HEAD `3e7d7ac3b5342cd7d9b88890b9c70b472d1520fc`（2025-12-09、"Fix typo of Visual Studio in README"）。
- テンプレートの既定の `buildspec.json` は **OBS 31.1.1 / obs-deps 2025-07-11** で、33系ではない。
- OBS の最新安定タグは `git ls-remote` で確認して **33.0.3**（このほかに 33.1.0-beta1 がある）。`git clone --branch 33.0.3` → `f2aa9ce69caa…`（2026-11-21）、`libobs/obs-config.h` が `LIBOBS_API 33.0.3`。
- OBS 33.0.3 の依存バージョンは `CMakePresets.json` の vendor.dependencies に書かれていた（旧来の `buildspec.json` は obs-studio 本体にはもう無い）。prebuilt / qt6 は **2026-10-23** で、ハッシュのキーは `macos-universal`（テンプレート側のキーは `macos`。キー名は違うがファイル名は同じになる）。
- `buildspec.json` を更新した内容:
  - obs-studio 33.0.3: `33.0.3.tar.gz` の sha256 `b0eff217…4659`、`33.0.3.zip` の sha256 `85a9d6d3…dce7`（実際にダウンロードして計算した。それぞれ 16,258,068 / 18,897,886 バイト）
  - prebuilt / qt6 2026-10-23: OBS 33.0.3 の CMakePresets.json に書かれたハッシュをそのまま使った。`macos-deps-2026-10-23-universal.tar.xz` などの4ファイルは、URL に HEAD を送って 200 が返ることを確認した（中身のダウンロードとハッシュの照合は CI で行う）
  - name `privacy-mosaic-spike`、displayName `Privacy Mosaic Filter (spike)`、version 0.1.0、bundleId `com.example.privacy-mosaic-spike`（仮）、author/website/email は仮の値（判断待ち）
- 配置パスはテンプレートの実装から確認した（古い記事は参照していない）:
  - macOS: `.pkg` は `~/Library/Application Support/obs-studio/plugins/<name>.plugin`（`create-package.cmake.in` と `distribution.in` の `enable_currentUserHome=true`）
  - Windows: ZIP の中身は `<name>/bin/64bit/<name>.dll` と `<name>/data/`（`cmake/windows/helpers.cmake`）。展開先は `%ProgramData%\obs-studio\plugins\`
  - Linux: `lib/x86_64-linux-gnu/obs-plugins/<name>.so` と `share/obs/obs-plugins/<name>/`

## 2. 実装（やること2・3・6）

| ファイル | 内容 |
|---|---|
| `src/mosaic-filter.c` / `.h` | `OBS_SOURCE_TYPE_FILTER`（id `privacy_mosaic_spike_filter`、flags `OBS_SOURCE_VIDEO \| OBS_SOURCE_SRGB`）。プロパティは X/Y/幅/高さ（0〜16384）と粗さ（2〜512、既定24）。`update()` で値を atomic に保存し、`video_render()` で毎フレーム読む。矩形はソースのサイズに切り詰め、空なら `obs_source_skip_video_filter`。色空間は SRGB / SRGB_16F / 709_EXTENDED に対応 |
| `data/mosaic.effect` | 矩形の外は `Sample(uv)` をそのまま返す。矩形の中は、矩形の原点を基準にセルへ分け、矩形の境界で切ったセル内の4×4点（バイリニア補間）の平均を返す |
| `src/plugin-main.c` | 登録と、ロード／アンロードのログ |
| `data/locale/en-US.ini`, `ja-JP.ini` | 表示名「Privacy Mosaic (spike)」／「プライバシーモザイク（スパイク）」。「OBS」は含まない |

- CPU への書き戻しがないことの確認: `.so` が import しているシンボルを `nm -D --undefined-only` で全件確認した。`gs_stage*`、`gs_stagesurface_map`、`gs_texture_map` は**無い**。使っている gs_* は `gs_effect_*`、`gs_blend_*` だけ。
- 入れていないもの: AI顔認識、外部通信（socket/HTTP系のシンボルは無い）、Qt（`ENABLE_QT=OFF`）、課金、自動更新、秘密情報。
- ログ: すべて `obs_log`（テンプレートの blogva ラッパ）経由で出す。設定のログは1インスタンスあたり8行までで、超えたら抑止の通知を1行出す。render のエラーは1インスタンスにつき1回だけ。フレームごとのログは無い。プラグインがファイルを作ることは無い（OBS 本体のログファイルの世代管理は OBS 側が行う）。

## 3. Linux ビルド（やること7）

### 3-1. libobs 33.0.3 のローカルビルド（プラグインのリンク先）

システムに libobs-dev が無かった（apt 候補は 32.1.0 で33系ではないので不採用）。**apt install はせず**、33.0.3 をソースからビルドした。

| ステップ | コマンド | 結果 |
|---|---|---|
| 不足ヘッダの確認 | `pkg-config` と `/usr/include` の確認 | 不足: FFmpeg 開発ヘッダ、jansson、uthash、SIMDe、pulse、xcb-xinput |
| ヘッダの取得 | `apt-get download libav{codec,format,util}-dev libsw{scale,resample}-dev libjansson-dev uthash-dev libsimde-dev` → `dpkg -x` で `ref/localdeps/root` に展開。`.so` のシンボリックリンクはシステムのランタイム（同じ 8.0.1-3ubuntu2）に張り直し、`.pc` の prefix を書き換えた | 成功 |
| 構成 1回目 | `cmake -S . -B build_libobs -G Ninja … -DENABLE_PLUGINS=OFF -DENABLE_FRONTEND=OFF -DENABLE_SCRIPTING=OFF -DENABLE_PULSEAUDIO=OFF -DENABLE_WAYLAND=OFF` | **失敗**: `Could not find a package configuration file provided by "ECM"`（cmake/linux/ecmconfig.cmake:5） |
| 対処 | `apt-get download extra-cmake-modules` → 展開して `-DECM_DIR` を指定（`build-aux/configure-libobs.sh`） | 構成に成功（XCB_XINPUT は任意依存なので見つからなくてよい） |
| ビルド | `cmake --build build_libobs --target libobs -j3` | 成功。31.7秒（real）、警告1件（OBS 本体の `util/buffered-file-serializer.c:167` の -Wmaybe-uninitialized） |
| インストール | `cmake --install build_libobs --component Development` | libobs のヘッダ、`libobsConfig.cmake`、`libobs.so.30`（5,967,712 バイト）は入った。終了コードは 1: 未ビルドの obs-frontend-api のファイルが無いためのエラー（本プラグインは frontend-api を使わないので影響なし） |
| libobs-opengl | `cmake --build build_libobs --target libobs-opengl -j3` | 成功。7.4秒、1,418,896 バイト（テスト用） |

### 3-2. プラグインのビルド

コマンド: `build-aux/local-linux-build.sh`（テンプレートの `ubuntu-x86_64` プリセット + `-DCMAKE_COMPILE_WARNING_AS_ERROR=ON` + `CMAKE_PREFIX_PATH=ref/libobs-33.0.3-prefix`）

| 項目 | 実測 |
|---|---|
| 結果 | **成功**（configure + build + install、3.4秒） |
| コンパイラの警告 | **0件**（`-Werror` 付き。テンプレートの警告セット -Wextra ほか） |
| CMake の警告 | 0件 |
| 成果物 | `build_x86_64/privacy-mosaic-spike.so` **57,056 バイト**（デバッグ情報付き。strip 後は 23,360 バイト） |
| sha256 | `7fa23dac002d4a2be8746a83a696c2e04d9b30df926b3437f61631deb4c4a073` |
| インストール先（検証用 prefix） | `build_x86_64/install/lib/x86_64-linux-gnu/obs-plugins/privacy-mosaic-spike.so`、`build_x86_64/install/share/obs/obs-plugins/privacy-mosaic-spike/{mosaic.effect,locale/*.ini}` |
| 動的依存 | `libobs.so.30`、`libc.so.6` だけ |
| 前提とした libobs | 33.0.3（ビルド時のヘッダ API 33.0.3。ロード時のログ `built against libobs 33.0.3`） |

## 4. ヘッドレスのレンダーテスト（実際に GPU パスを通した確認）

コマンド: `tests/run-render-test.sh`（`tests/render-test.c` を libobs にリンクし、`xvfb-run` で libobs-opengl（EGL/X11、Mesa llvmpipe）を起動する。ビルドしたプラグインを `obs_open_module` でロードし、合成テストパターン 320×180 にフィルタを掛け、texrender に描いてから**テスト側だけで** stagesurface で読み戻して検査する）

最終結果: **RESULT: PASS（0 failures）**、libobs のログ 50行、エラー0行、leak の行0行、120秒のタイムアウト付き。

| # | 検査 | 実測 |
|---|---|---|
| T1 | モジュールのロード、id の登録 | PASS（open rc=0、表示名 'Privacy Mosaic (spike)'） |
| T2 | 矩形の外が元の画像とビット単位で一致 | PASS（diff=0 px） |
| T3 | 矩形の中のセルが均一で、元の画像と違う | PASS（セル内の最大差 0、10800/10800 px が変化） |
| T4 | プロパティ変更が次の tick で反映される | PASS（rect2 は端数サイズ 101×77、cell 24。7777/7777 px が変化。旧矩形の領域は元に戻った: diff=0） |
| T4 | ソースからはみ出す矩形の切り詰め | PASS（280,150 500×500 → 40×30 に切り詰め、1200/1200 px が変化、外側 diff=0） |
| T5 | フィルタ無効時に元の画像と一致 | PASS |
| T6 | 幅0の矩形で素通し | PASS |
| ログ | 200回更新したときのログ行数 | PASS（増えたのは5行。インスタンス全体で settings 8行 + 抑止の通知1行） |
| T7 | `obs_shutdown()` 後の `bnum_allocs()` | **0**（bmem のリークなし） |
| 参考 | 描画 + テスト側の読み戻し、60回の平均 | 4.6〜6.0 ms/回（llvmpipe のソフトウェアGL。実GPUの性能を表す値ではない） |

証跡の画像（Xvfb 上の libobs の描画結果で、**OBS の実画面ではない**）: `docs/evidence/reference.png`（フィルタなし）、`docs/evidence/mosaic-rect1.png`（rect 40,30 120×90、cell 16。2倍に拡大）。

テストの試行の記録（失敗理由を後から追えるように残す）:
1. 1回目: `os_dlopen(libobs-opengl->libobs-opengl.so): cannot open shared object file` → rundir には `.so.30` しか無かった。`LD_LIBRARY_PATH` にビルドディレクトリを追加して解決。
2. 2回目: T4/T6 の8項目が FAIL。原因: libobs は `OBS_SOURCE_VIDEO` を持つソースの `update()` を次の `obs_source_video_tick` まで遅らせる（`obs_source_update` の `defer_update_count`、obs-source.c:1104-1116）。テストが更新した直後に描画していたのが原因で、プラグインの不具合ではない。テストに約3フレーム分（100ms）の待ちを入れて解決。実際のOBSでも、プロパティの反映は次のフレームになる。
3. 3回目: ログ上限の検査だけ FAIL（期待値を2行以下としていたが、仕様は8行 + 通知1行）。テストの閾値の誤りなので仕様どおりに直した。プラグインのコードは変えていない。
4. 4回目: 全項目 PASS。

## 5. CI、ライセンス、署名（やること4・5・8）

- `.github/` はテンプレートのものをそのまま使う。スコープに合わせて **Ubuntu のビルドジョブを削除**し（build-project.yaml）、push.yaml のリリース対象からも ubuntu を外した。macOS（macos-15、Universal、.pkg）と Windows x64（windows-2022、ZIP）だけが残っている。YAML として読み込めることは `python3 yaml.safe_load` で確認した。**CI は実行していない**（repo が無いため）。
- LICENSE: テンプレートの GPLv2 全文。依存の一覧と非互換ライセンスの確認結果は `LICENSES.md` にまとめた（Apache-2.0 は0件。リンク先は libobs と libc だけ）。
- macOS の署名・公証の手順: `docs/macos-signing-notarization.md`（Developer ID Application / Installer、codesign、productsign、notarytool、stapler、spctl。CI の Secret 名の一覧も載せた）。実際の署名と証明書の操作はしていない。
- Windows は未署名のクローズドβで配る前提であることを、README と手順書に書いた。

## 6. 未確認・未達（できていないこと）

| 項目 | 状態 |
|---|---|
| 受け入れ基準2: GitHub Actions で macOS / Windows のビルドが成功すること | **未達（次フェーズ）**。repo の作成と push が必要で、翔太さんの確認待ち。テンプレートの `_setup_obs_studio` が OBS 33.0.3 のソースで通るかどうかも未検証 |
| 受け入れ基準4: macOS 実機の OBS 33 での認識・適用・変更・解除・終了と、実画面のスクリーンショット | **未達（次フェーズ）**。dev-01 は Linux で、OBS 本体（UI）もない。上のテストは libobs を直接使ったもので、OBS の実画面ではない |
| Windows / macOS でのシェーダの変換（HLSL / Metal） | 未検証。effect は既存のフィルタと同じ構文の範囲で書いた（ループを使わず16タップを展開、if で早期 return）。Linux の GLSL 変換とコンパイルだけ実際に動かして確認した |
| clang-format / gersemi の書式チェック | dev-01 に clang-format-19 / gersemi が無いので実行していない（CI の check-format でも未実行） |
| 性能 | 実 GPU では測っていない（参考値は llvmpipe のものだけ） |

## 7. 判断待ち

1. GitHub repo（Private）の作成と push の可否、repo の名前（「OBS」を含まない名前）。これが受け入れ基準2の前提になる。
2. macOS 実機での OBS 33 検証の時期と、使う Mac。
3. 公開時の名称、author、bundleId（今は `com.example.privacy-mosaic-spike` と仮の author）。
4. 公証の方式（テンプレートの Apple ID + アプリ用パスワード方式か、API キー方式か）と、CI に Secret を入れる時期。
5. Windows の署名ルート（今は未署名のクローズドβ前提）。

## 8. 再現の手順

```sh
cd /tank/userdata/obs-privacy-filter-spike
export TMPDIR=/tank/userdata/codex-tmp
build-aux/configure-libobs.sh && cmake --build ref/obs-studio-33.0.3/build_libobs --target libobs libobs-opengl -j3
cmake --install ref/obs-studio-33.0.3/build_libobs --component Development   # frontend-api のエラーは無視してよい
build-aux/local-linux-build.sh
tests/run-render-test.sh
```
（`ref/` は git に含めない。テンプレートと OBS ソースの clone、ローカルの依存、ログが入っている: `ref/libobs-*.log`、`ref/plugin-build.log`、`ref/render-test.log`）

## 9. CI修正バッチ（2026-12-17 08:25〜 JST）

翔太さんが repo（hateniri/privacy-mosaic-spike、Public）の作成、push、CI の実行を承認済み。指示書は `CI_FIX_INSTRUCTION.md`。

### 9-1. 初回 CI（run 49993746070、commit cfa7a38）

| ジョブ | 結果 | 原因 |
|---|---|---|
| Build for Windows | 成功（1分41秒） | - |
| Build for macOS | **失敗** | OBS 33.0.3 本体の `cmake/macos/compilerconfig.cmake:24` が `obs_macos_minimum_sdk 26.5` を要求する。ランナー macos-15（Xcode 16.1）の SDK は 15.1 で足りない: "Your macOS SDK version (15.1) is too low. The macOS 26.5 SDK (Xcode 26.5) is required to build OBS." |
| clang-format | **失敗** | `src/mosaic-filter.c` と `tests/render-test.c` の整形が必要だった |
| gersemi | 成功 | - |

### 9-2. 修正内容

1. **macOS ランナー**: `runs-on: macos-15` を `macos-26` に変え、`xcode-select` の切り替え先を `/Applications/Xcode_26.5.app/Contents/Developer` にした。根拠は次の一次情報:
   - obs-studio 33.0.3 の `.github/workflows/build-project.yaml` が `runs-on: macos-26` で、`sudo xcode-select --switch /Applications/Xcode_26.5.app/Contents/Developer` を実行している
   - actions/runner-images の README では、`macos-26` ラベルは macOS 26 Arm64 イメージ。そのイメージの Readme（Image Version 20261207.0551.1）に Xcode 26.5（17F42、`/Applications/Xcode_26.5.app`）と SDK macosx26.5 が載っている
   - obs-plugintemplate の HEAD は 3e7d7ac のまま（`git ls-remote` で確認）。テンプレート側の macOS 設定は macos-15 / Xcode 16.1 で、OBS 33 には追いついていない
   - OBS 33 向けの buildspec（33.0.3 / obs-deps 2026-10-23）は変えていない。SDK 要求を回避する設定も入れていない
2. **clang-format**: CI と同じ 19.1.1 を `ref/venv-clang-format`（PyPI の wheel）に入れ、テンプレートの `.clang-format` で `clang-format -i` を実行した。変わったのは折り返しだけ。`--dry-run -Werror` で `src/*.c src/*.h tests/*.c` の指摘が0件になった
3. **レビュー指摘の修正**: `mosaic_render` で、target の NULL 判定より先に幅と高さを取得していた順序を直した（NULL なら skip して return し、その後で幅と高さを取得する）。動作は変わらない

### 9-3. ローカルでの再検証（dev-01）

- load は 18.87 だったので、16を下回るまで待ってから実行した（15.93）
- `build-aux/local-linux-build.sh`: 成功。警告0件（-Werror）。`privacy-mosaic-spike.so` は 56,920 バイト、sha256 `a7a11df5cf5d9e0c9de4dac7b8d5179e4517154726a8aa02b37441c6df864a93`
- `tests/run-render-test.sh`: **RESULT: PASS（0 failures）**。`bnum_allocs` は 0、libobs のログは50行でエラー0行

### 9-4. push後の CI（run 50010307301、commit 914bb23）— 最終結果: 全ジョブ成功

| ジョブ | attempt | 結果 | 所要時間 |
|---|---|---|---|
| Check Formatting / clang-format | 1 | **success** | 1分0秒 |
| Check Formatting / gersemi | 1 | **success** | 4秒 |
| Check GitHub Event Data | 1 | **success** | 9秒 |
| Build for Windows | 1 | **success** | 1分45秒 |
| Build for macOS | 1 | cancelled（15分。runner が割り当てられなかった） | - |
| Build for macOS | 2 | cancelled（15分。同じ理由） | - |
| Build for macOS | 3 | **success**（Xcode 26.5 の clang でビルド、パッケージ、アップロードまで） | 2分44秒 |
| Create Release | - | skipped（タグpushではないため。リリースは作っていない） | - |

- macOS の attempt 1・2 の原因は、GitHub のアノテーション "The job was not acquired by Runner of type hosted even after multiple attempts" と "Due to capacity constraints, jobs targeting macOS arm64 runners may experience longer queue times." だった。ビルドの失敗ではなく、ジョブにステップは0件。githubstatus.com の Actions は operational で、障害は報告されていなかった。コードと設定は変えず、`gh run rerun --failed` で再実行した（同じ失敗の3回目で止める指示の範囲内で、3回目に成功した）。
- 成果物（`gh run download` で取得し、中身を確認した。保存先 `ref/ci-artifacts-50010307301/`）:
  - `privacy-mosaic-spike-0.1.0-macos-universal-914bb232b` → `privacy-mosaic-spike-0.1.0-macos-universal.pkg`（16,590 バイト）。Payload は `Library/Application Support/obs-studio/plugins/privacy-mosaic-spike.plugin/Contents/{MacOS/privacy-mosaic-spike (139,088 B), Resources/mosaic.effect, Resources/locale/*.ini, Info.plist, _CodeSignature}`。Distribution は `enable_currentUserHome="true"`。Developer ID での署名と公証は**まだしていない**（Secret なし。次フェーズ）
  - `privacy-mosaic-spike-0.1.0-windows-x64-914bb232b` → `privacy-mosaic-spike-0.1.0-windows-x64.zip`（101,891 バイト）。中身は `privacy-mosaic-spike/bin/64bit/privacy-mosaic-spike.dll`（18,432 B）、`.pdb`（520,192 B）、`data/mosaic.effect`、`data/locale/{en-US,ja-JP}.ini`。未署名
- 受け入れ基準2（GitHub Actions で macOS と Windows x64 のビルドが成功し、インストールできる成果物が出ること）: **達成**（run 50010307301）。
- 受け入れ基準4（macOS 実機の OBS 33 での検証）は未達のまま。次フェーズ。
- 残っている注意点: actions/checkout@v4 など、Node.js 20 を対象にしたアクションの非推奨警告（テンプレート由来。今は Node 24 で強制実行されている）。macOS arm64 ランナーは混雑していて、待ち時間が長くなることがある。
- この記録だけのコミットは `[skip ci]` 付きで push する（コードに変更がなく、混雑している macOS ランナーを無駄に使わないため）。

## 10. macOS 実機検証バッチ（2026-12-17 20:17〜20:25 JST）

指示: `MAC_VERIFY_INSTRUCTION.md`。受け入れ基準4（macOS 実機の OBS 33 で、認識・適用・プロパティ変更・解除・終了までクラッシュやリーク警告なしに通ること。実画面スクショ付き）。**結果: 達成。** 6章・7章の「基準4は未達」はこの章で置き換える。

### 10-1. 環境（実測）

| 項目 | 値 |
|---|---|
| 実機 | オフィスの Mac（Apple M5 Max、arm64）。dev-01 から ssh で操作 |
| macOS | 27.0（Build 26A428）。OBS ログの `OS Version` と obs-websocket の `platformDescription` が一致 |
| 検証用 OBS | **33.0.3**（ログ `OBS 33.0.3 (mac)`、websocket `GetVersion` の `obsVersion`）。Qt 6.11.1、OpenGL 4.1 Metal、obs-websocket 5.7.6 |
| 入手元 | obsproject.com のダウンロードページにあるリンク `https://cdn-fastly.obsproject.com/downloads/obs-studio-33.0.3-macos-apple.dmg`（209,590,030 B）。sha256 `92212873…d0c8` は GitHub リリース 33.0.3 の asset digest と一致した。`spctl` の判定は `accepted / Notarized Developer ID / Wizards of OBS LLC (2MMRE5MTB8)` |
| 配置先 | `~/Applications/OBS33.app`（**残してある**）。既存の `/Applications/OBS.app`（32.1.2）には触れていない |
| プラグイン | CI run 50010307301 の成果物 `privacy-mosaic-spike-0.1.0-macos-universal.pkg`（sha256 `7c4a577d…de0f`）。`installer -pkg … -target CurrentUserHomeDirectory` で、sudo なしで `~/Library/Application Support/obs-studio/plugins/privacy-mosaic-spike.plugin` に入った。`lipo -archs` は `x86_64 arm64`（Universal を確認）。署名は adhoc |
| Gatekeeper | scp で転送したので隔離属性（quarantine）は付かず、`xattr` の解除などの対処は**不要**だった。ブラウザでダウンロードすると隔離属性が付くので、利用者向けには別途確認が必要（署名・公証は次フェーズ） |

### 10-2. 原状復帰のための準備

- 検証前に `~/Library/Application Support/obs-studio` を `~/obs33-verify/obs-studio-config-backup-20261217-201807.tgz` に固めた（18ファイル、400KB）。
- obs-websocket は既存の設定では無効だった。検証の間だけ有効にし、一時パスワードを使った（パスワードはどこにも記録していない）。接続は ssh のポートフォワード経由。
- テスト素材は自前の合成テストカードだけを使った（`tests/mac-verify/make_testcard.py`。カラーバー、チェッカー、ストライプ、グラデーション、文字）。人物や顧客の素材は使っていない。テストカードは `/Users/Shared/privacy-mosaic-test/` に置いた（画面にホームディレクトリのパスが写らないようにするため）。

### 10-3. 自動操作（obs-websocket v5、`tests/mac-verify/obs_verify.py`）

GUI の自動操作と osascript は使っていない。ターミナルウィンドウも開いていない。配信、録画、仮想カメラ、画面共有も開始していない。

1. 新しいシーンコレクション `PrivacyMosaicVerify-<epoch>` を作り、シーン `MosaicTest` に `image_source`（テストカード）を置いた。
2. 実画面スクショ用に、別シーン `WindowCapScene` に macOS 画面キャプチャのソースを**ウィンドウモード（OBS 33 のメインウィンドウだけ）**で置いた。デスクトップ全体は撮っていない。このソースは表示中でないと取得できない（非表示のままだと真っ黒になることを確認した）。そこでスタジオモードを使い、プレビューに `MosaicTest`、プログラムに `WindowCapScene` を出した（ローカル表示だけ）。
3. フィルタの追加、プロパティの変更、無効化、削除を順に行い、各段階で `GetSourceScreenshot` を取った。シーンの描画結果（1920x1080）と、OBS ウィンドウの実画面（2560x1802）の両方を撮った。

### 10-4. 確認項目の結果

| 項目 | 結果 | 根拠 |
|---|---|---|
| (a) 起動とプラグインの認識 | **OK** | ログ `[privacy-mosaic-spike] plugin loaded (version 0.1.0, built against libobs 33.0.3)`、`Loaded Modules: privacy-mosaic-spike`。`GetSourceFilterKindList` に `privacy_mosaic_spike_filter` がある |
| (b) 適用で矩形モザイクが出る | **OK** | rect=(560,160 640x360)、cell=32。変化した範囲の bbox は `[560,160,1200,520]` で、矩形とぴったり一致。矩形の外側の差分は最大 0（素通しになっている） |
| (c) プロパティの変更がすぐ反映される | **OK** | rect=(200,560 800x240)、cell=12 に変更すると bbox は `[200,560,1000,800]` で外側の差分は 0、内側は 100% の画素が変化した。続けて cell=64 に変更しても反映された。設定してから描画が変わるまで、どの変更も **約0.1〜0.25秒**。これはスクショの往復時間を含んだ上限値 |
| (d) 解除で元に戻る | **OK** | 無効化と削除のあと、適用前との差分は閾値2で bbox なし（画素単位で一致） |
| (e) 終了までクラッシュなし、リーク警告とエラーなし | **OK** | SIGTERM で正常に終了した（2秒）。ログには `==== Shutting down`、`Freeing OBS context data`、`Number of memory leaks: 0` がある。`~/Library/Logs/DiagnosticReports` に OBS のクラッシュレポートはない |

ログの件数（OBS 33 の1回の起動、全386行。`2026-12-17 20-20-20.txt`）:
- `[privacy-mosaic-spike]` の行: 22件。内訳は、plugin loaded と unloaded が各1、filter created と destroyed が各4、settings が12。
  - created と destroyed が4回ずつなのは、同じ起動の中で検証スクリプトを4回流したため。1回目はウィンドウキャプチャの調査、2回目はウィンドウ名の照合の修正、3回目と4回目は本番で、4回目のテストカードは `/Users/Shared` に置いた。生成と破棄の数は一致している。
  - settings は1インスタンスあたり3回で、上限の8回に達していない。
- `error`（大文字小文字を区別しない）: **0件**。`warning` も **0件**。`leak` は `Number of memory leaks: 0` の1件だけ。
- `Failed` が5件あった。すべて OBS 同梱のハードウェア用モジュールで、AJA と DeckLink はデバイスがないため初期化されず、decklink-captions と decklink-output-ui は en-US 訳がないため。本プラグインとは関係ない。

### 10-5. スクリーンショット（`docs/evidence/`）

| ファイル | 内容 |
|---|---|
| `mac-01-before.png` / `mac-01w-before-window.png` | 適用前（描画結果 / OBS ウィンドウの実画面） |
| `mac-02-applied.png` / `mac-02w-applied-window.png` | 適用後（文字の中央部がモザイクになる） |
| `mac-03-props-changed.png` / `mac-03w-props-changed-window.png` | プロパティ変更後（位置・大きさ・粗さを変えた） |
| `mac-04-cell64.png` | 粗さを 64 に変更したあと |
| `mac-05-disabled.png` / `mac-06-removed.png` / `mac-06w-removed-window.png` | 無効化したあと / 削除したあと（適用前と一致） |
| `mac-obs33-verify-result.json` | 検証スクリプトの出力（数値の根拠） |

`*w-*-window.png` は、OBS 33 自身の画面キャプチャ（ScreenCaptureKit）で撮った OBS メインウィンドウの実際の表示。ssh からの `screencapture` は、画面収録の権限がないため失敗した（`could not create image from display`）。OBS には以前から画面収録の権限があったので（ログの `Permission for screen capture granted`）、この方法にした。ほかのアプリやデスクトップは写っていない。

### 10-6. 原状復帰（実施済み）

- テスト後の設定フォルダを退避してから、バックアップを展開して元の状態に戻した（18ファイル、`plugins/` なし、websocket は `server_enabled: false`）。テスト後の設定フォルダは一時パスワードを含むので削除した。
- プラグインは設定フォルダごと消え、pkg のレシートも `pkgutil --volume ~ --forget` で消した（`--pkgs` で0件）。`/Users/Shared/privacy-mosaic-test/` も削除した。
- 既存の OBS 32.1.2（`/Applications/OBS.app`）を起動して確認した。ログは `OBS 32.1.2 (mac)` で、本プラグインは読み込まれず、4455番ポートでの待ち受けもない。SIGTERM で終了し、`Number of memory leaks: 0`。この確認でログが1件増えている（`2026-12-17 20-24-06.txt`）。
- Mac に残してあるもの:
  - `~/Applications/OBS33.app`（OBS 33.0.3。再検証用）
  - `~/obs33-verify/`（dmg、設定のバックアップ、CI の pkg、テストカード、`logs-before.txt`）
  - 不要なら両方とも削除してよい。

### 10-7. 気づいた点（次フェーズへ）

- pkg のパッケージ識別子が `'com.example.privacy-mosaic-spike'` で、**シングルクォートが文字として含まれていた**。テンプレートの macOS パッケージ生成で、buildspec の値がそのまま埋め込まれているらしい。bundleId を決めるとき（判断待ち）に合わせて確認する。
- 利用者がブラウザでダウンロードすると隔離属性が付くので、未署名 pkg のときの挙動はこのバッチでは確かめていない。署名・公証のフェーズで扱う。

## 11. 署名・公証バッチ（2026-12-17 20:55〜 JST）

指示: `SIGNING_INSTRUCTION.md`。**結果: Developer ID 証明書を ASC API で発行できなかったため、指示どおり署名・公証の手前で止めた。** bundle ID の変更と、署名・公証スクリプトの準備までは済ませた。

### 11-1. 既存アクセスの棚卸し（実測、Mac 上）

- Xcode 27.2（27B52）、notarytool 1.1.4。
- `zen-signing.keychain-db` にある署名用 ID は2件: `Apple Development: Created via API (36Z2ZYJR7S)`、`Apple Distribution: SHOTA IMAI (H5BSFWFR7K)`。Developer ID はない。
- ASC API（key 36Z2ZYJR7S。issuer は既存スクリプトから読み込み、表示していない）で `GET /v1/certificates` を叩いた結果は6件。内訳は DEVELOPMENT 4件と DISTRIBUTION 2件（期限 2027-11-20〜27）で、Developer ID はない。
- Xcode にはサインイン中の Apple ID がない（`DVTDeveloperAccountManagerAppleIDLists` の中身は空）。
- notarytool の API キー認証は**通る**（`notarytool history` が `No submission history.` を返した。認証エラーではない）。

### 11-2. ASC API での証明書発行の試行（エラー原文）

CSR は Mac 上で作った鍵（`~/Library/Scripts/zen-signing/devid-app.key`、権限600）から作った。既存の `make-cert.sh` / `asc_create_cert.py` の経路を使った。

| certificateType | 結果 |
|---|---|
| `DEVELOPER_ID_APPLICATION_G2` | `HTTP 403 FORBIDDEN_ERROR "This request is forbidden for security reasons" / detail "This operation can only be performed by the Account Holder."` |
| `DEVELOPER_ID_APPLICATION` | `HTTP 403 FORBIDDEN_ERROR / "This operation can only be performed by the Account Holder."` |
| `DEVELOPER_ID_INSTALLER` | `HTTP 409 ENTITY_ERROR.ATTRIBUTE.TYPE "'DEVELOPER_ID_INSTALLER' is not a valid value for the attribute 'certificateType'."`。ASC API の列挙値に Developer ID Installer がない |
| `MAC_INSTALLER_DISTRIBUTION` | 発行**できてしまった**（id 5859Z77W6G）。これは App Store 用のインストーラ証明書で、Developer ID とは別物。試行の結果として作られたもので、不要なため**直後に revoke した**（HTTP 204。一覧は6件に戻った）。証明書ファイルは保存していない |

結論: API キーは Account Holder として扱われないので、Developer ID Application は API では発行できない。Developer ID Installer は API の対象外。どちらも本人（Account Holder）の手作業が必要。

### 11-3. 本人の手作業として必要な最小手順

準備済み: CSR 2つを Mac の `~/Desktop/DeveloperID-CSR/` に置いた（`devid-app.csr`、`devid-inst.csr`）。秘密鍵は Mac の `~/Library/Scripts/zen-signing/devid-{app,inst}.key` にあり、外へ出していない。

1. Account Holder の Apple ID で https://developer.apple.com/account/resources/certificates/add を開く。
2. **Developer ID Application** を選び、Profile Type は G2 Sub-CA を選ぶ。`devid-app.csr` をアップロードし、`developerID_application.cer` を Mac の `~/Downloads` に保存する。
3. もう一度 + から **Developer ID Installer** を選ぶ（G2 Sub-CA）。`devid-inst.csr` をアップロードし、`developerID_installer.cer` を `~/Downloads` に保存する。
4. 完了を伝えてもらえば、その後（キーチェーンへの取り込み、署名、公証、staple、検証、実機確認）はこちらで続ける。

### 11-4. bundle ID と pkg 識別子の修正

- `buildspec.json` の `platformConfig.macos.bundleId` を `jp.co.datavault.privacy-mosaic` にした。
- テンプレートの `cmake/macos/resources/create-package.cmake.in` は、`pkgbuild --identifier '@MACOS_BUNDLEID@'` のようにシングルクォートで囲んでいた。CMake の `execute_process` はシングルクォートを外さないので、識別子にクォートがそのまま入り、distribution の `pkg-ref id` とも一致していなかった（10-7 の指摘）。ダブルクォートに直した（`--version` も同じ）。
- 署名・公証のスクリプト `build-aux/macos-sign-notarize.sh` を用意した。流れは、CI の pkg を展開し、plugin に Developer ID Application で署名（hardened runtime、timestamp）、pkg を作り直して Developer ID Installer で署名、notarytool で公証、staple、検証。秘密情報は引数・環境変数・ファイルパスで受け取り、表示しない。

### 11-5. CI（run 50047629870、commit f7ac89f）— 全ジョブ成功

| ジョブ | 結果 | 所要時間 |
|---|---|---|
| clang-format | success | 19秒 |
| gersemi | success | 4秒 |
| Check GitHub Event Data | success | 4秒 |
| Build for Windows | success | 1分42秒 |
| Build for macOS | success（キュー待ち約5分、1回目で成功） | 3分31秒 |
| Create Release | skipped（タグなし） | - |

成果物（`ref/ci-artifacts-50047629870/`）:
- `privacy-mosaic-spike-0.1.0-macos-universal-f7ac89ff1`: `.pkg` 16,549 B
- `privacy-mosaic-spike-0.1.0-windows-x64-f7ac89ff1`: `.zip` 105,571 B

Mac での確認:
- pkg の `PackageInfo` が `identifier="jp.co.datavault.privacy-mosaic"` になり、distribution の `pkg-ref id` と一致した。クォートの混入も直った。
- plugin の `CFBundleIdentifier` は `jp.co.datavault.privacy-mosaic`。

### 11-6. 署名スクリプトの事前確認（DRY_RUN、Mac 上）

`DRY_RUN=1 PKG_ID=jp.co.datavault.privacy-mosaic build-aux/macos-sign-notarize.sh <CIのpkg> dryrun` を実行した。ad-hoc 署名、署名なしの pkg、公証なしで、展開と再構築までの流れを確かめた。
- 結果: plugin は `flags=0x10002(adhoc,runtime)`、`codesign --verify --deep --strict` は `valid on disk / satisfies its Designated Requirement`。
- 再構築した pkg（16,220 B）も identifier と pkg-ref が `jp.co.datavault.privacy-mosaic` で、`lipo` は `x86_64 arm64`。
- pkgbuild が `write: Permission denied` を4行出すが、pkg は正常に作られている。証明書が届いたら本番の実行時に原因を確認する。

### 11-7. 置き場所（Mac 側）

| 場所 | 内容 |
|---|---|
| `~/obs33-verify/signing/unsigned-f7ac89f/` | CI の未署名 pkg |
| `~/obs33-verify/signing/scripts/macos-sign-notarize.sh` | 署名・公証スクリプト（repo の `build-aux/` と同じもの） |
| `~/obs33-verify/signing/dryrun/` | DRY_RUN の出力。配布用ではない |
| `~/Desktop/DeveloperID-CSR/` | 本人がアップロードする CSR |

署名済みの成果物はまだない。repo には成果物を入れていない。

### 11-8. 状態

- 受け入れ基準のうち、Developer ID 署名・公証・staple は**未達**。本人の手作業（11-3）待ち。
- 証明書が届いたあとの残り作業:
  1. `finish-import.sh devid-app` / `devid-inst` 相当で zen-signing キーチェーンに取り込む。Installer 側は `.cer` のファイル名を合わせる。
  2. `macos-sign-notarize.sh` を本番モードで実行する。
  3. 検証する（`codesign --verify --deep --strict`、`spctl --assess`、`stapler validate`）。
  4. OBS 33.0.3 で読み込みを短く確認し、原状復帰する。
