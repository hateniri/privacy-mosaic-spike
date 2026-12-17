# Privacy Mosaic Filter (spike)

指定した矩形の中だけをGPUシェーダでリアルタイムにモザイクする映像フィルタの最小スパイク。OBS Studio 33 系で使う。
OBS Project の公式プラグインでも提携先でもない、非公式のプラグイン。内部コードネームは obs-privacy-filter-spike（公開名には使わない）。

- ライセンス: GPL-2.0-or-later（`LICENSE`）。依存の一覧: `LICENSES.md`
- 進捗と実測: `PROGRESS.md`
- macOS の署名・公証の手順: `docs/macos-signing-notarization.md`

## 機能（スパイクの範囲）

- `OBS_SOURCE_TYPE_FILTER` の映像フィルタを1つ（id `privacy_mosaic_spike_filter`、表示名「Privacy Mosaic (spike)」）。
- プロパティ: 矩形 X / Y / 幅 / 高さ（ソースのピクセル座標）、モザイク粗さ（セルの一辺 2〜512 px）。
- `data/mosaic.effect` の gs_effect ピクセルシェーダで処理する。セル内の4×4点（バイリニア補間）を平均する。CPUへの書き戻し（stage/map）は行わない。
- 矩形の外側は手を加えずにそのまま通す。矩形はソースの範囲内に切り詰め、空になったときはフィルタ自体をスキップする。
- プロパティを変えると次の映像tick（次のフレーム）から反映される。
- ログはOBSの `blog` だけに出す。設定変更のログは1インスタンスあたり8行までで、それを超えたら「以降のログを抑止する」旨を1行出す。フレームごとのログは出さない。独自のファイルは作らない。

含めないもの: AI顔認識、外部通信、Qtドック、課金、自動更新。

## ビルド

公式の [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate)（commit 3e7d7ac）をベースにしており、`buildspec.json` を OBS 33.0.3 と obs-deps 2026-10-23 に更新してある。

| OS | 手順 | 成果物 |
|---|---|---|
| macOS | `cmake --preset macos` → `cmake --build --preset macos`（Xcode 16以降、CI: `.github/workflows/build-project.yaml`） | `.plugin`、`.pkg`（`~/Library/Application Support/obs-studio/plugins` へインストール） |
| Windows x64 | `cmake --preset windows-x64` → `cmake --build --preset windows-x64`（VS2022） | ZIP（`privacy-mosaic-spike/bin/64bit/*.dll` と `data/`。展開先は `C:\ProgramData\obs-studio\plugins\`） |
| Linux（検証用） | `build-aux/local-linux-build.sh`（libobs 33.0.3 を `ref/` にローカルビルドしてある前提） | `build_x86_64/privacy-mosaic-spike.so` |

ヘッドレスのレンダーテスト（Linux、Xvfb使用）: `tests/run-render-test.sh`

## 配布の前提

- macOS: Developer ID で署名し、公証した `.pkg` を配る（手順は `docs/macos-signing-notarization.md`。実際の署名は次フェーズ）。
- **Windows: 未署名のクローズドβで配る前提。** SmartScreen の警告が出ることを、配布相手に事前に案内する。コード署名のルートは判断待ち。
- OBS の公式フォーラムには投稿しない（AI作成リソースに関する規約のため）。
