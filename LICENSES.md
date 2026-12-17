# ライセンスと依存関係の一覧

本プラグイン（内部名 `privacy-mosaic-spike`）は **GPL-2.0-or-later** で提供する（全文は `LICENSE`）。
libobs にリンクするので GPLv2 の対象になる。バイナリを外部に配布するときは、同時にソースを入手できるようにしなければならない（2026-12-17 時点ではバイナリの外部配布なし）。

確認日: 2026-12-17（dev-01 上で `readelf -d`、各パッケージの `copyright` ファイル、テンプレートとOBSのLICENSEで確認した）。

## 1. 成果物にリンク・同梱されるもの

| コンポーネント | 版 | ライセンス | 使い方 | GPLv2との関係 |
|---|---|---|---|---|
| 本プラグインのソース（`src/`、`data/`） | 0.1.0 | GPL-2.0-or-later | 本体 | 本体 |
| obs-plugintemplate（`cmake/`、`.github/`、`build-aux/`、`src/plugin-support.*`、`CMakeLists.txt`、`CMakePresets.json`） | commit 3e7d7ac（2025-12-09） | GPL-2.0（テンプレートのLICENSE） | ビルド設定のベース | 同一ライセンス |
| libobs（OBS Studio） | 33.0.3 | GPL-2.0-or-later | 動的リンク（Linuxの実測で `NEEDED libobs.so.30` と libc だけ） | 互換 |
| libc（OS） | - | OS付属（システムライブラリ） | 動的リンク | GPLのシステムライブラリ例外の範囲 |

Linuxでビルドした `.so` の動的依存は **libobs.so.30 と libc.so.6 だけ**であることを実測した（`readelf -d`）。Qt、FFmpeg、その他のサードパーティライブラリはプラグインにリンクしていない。

## 2. ビルド時だけ使い、成果物には同梱しないもの

| コンポーネント | 版 | ライセンス | 使う場面 |
|---|---|---|---|
| obs-deps prebuilt（macOS/Windows） | 2026-10-23 | 複数（FFmpeg LGPL/GPL、x264 GPL ほか） | CIでlibobsをビルドするとき（テンプレートの仕組み）。プラグインにはリンクしない |
| obs-deps Qt6（macOS/Windows） | 2026-10-23 | LGPL-3.0 / GPL | テンプレートがダウンロードする。`ENABLE_QT=OFF` なので使わない |
| FFmpeg 開発ヘッダ（Ubuntu libav*-dev） | 8.0.1 | LGPL-2.1+ ほか（BSD/Expat混在） | dev-01でlibobsをローカルビルドするとき |
| jansson（libjansson-dev） | 2.14 | Expat（MIT） | 同上 |
| uthash（uthash-dev） | 2.3.0 | BSD-1-Clause（ヘッダ） | 同上 |
| SIMDe（libsimde-dev） | 0.8.2 | MIT / CC0-1.0 | 同上 |
| extra-cmake-modules | Ubuntu 26.04版 | BSD-2/3-Clause ほか | 同上（CMakeモジュール） |
| GitHub Actions（actions/checkout 等） | テンプレート指定 | MIT ほか | CI（次フェーズ。まだ実行していない） |

## 3. テストだけで使うもの（成果物には含まれない）

| コンポーネント | ライセンス | 用途 |
|---|---|---|
| `tests/render-test.c`（本リポジトリ） | GPL-2.0-or-later | ヘッドレスのレンダーテスト |
| libX11 | MIT/X11 | テストでX11ディスプレイを開く |
| Mesa（llvmpipe）、Xvfb | MIT ほか | テストでソフトウェアGLを動かす |
| `tests/ppm2png.py` | GPL-2.0-or-later | テスト画像の変換（Python標準ライブラリだけ使う） |

## 4. 非互換ライセンスの確認結果

- **Apache-2.0 のコード・ライブラリは入っていない。** `src/ data/ cmake/ .github/ tests/ CMakeLists.txt buildspec.json` を "Apache" で検索して0件。リンク先は libobs と libc だけ。
- **プロプライエタリのコード、秘匿ロジック、APIキー、モデルの重みは入っていない。** AIモデル（顔検出など）も入っていないので、モデルのライセンス（非商用条項など）は今回は対象外。次のバッチで顔検出を入れるときに改めて確認する。
- **外部通信のコードは入っていない**（ソケット、HTTP、更新確認のいずれもない）。

## 5. 名称・表記

- 表示名は「Privacy Mosaic (spike)」／「プライバシーモザイク（スパイク）」で、「OBS」を含まない。モジュール名は `privacy-mosaic-spike`。
- `obs-privacy-filter-spike` は作業フォルダの内部コードネームで、公開名には使わない。
- OBS Project の公式プラグインでも提携先でもない。「OBS Studio 33 で動かすためのプラグイン」という互換性の説明だけにとどめる。
