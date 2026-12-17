# macOS .pkg の署名・公証の手順（文書化のみ、まだ実行していない）

受け入れ基準5に対応する。**このバッチでは実際の署名、証明書の操作、CIへのシークレット投入はしていない。** 以下はMac実機またはmacOSのCIで実行するための手順。
Team ID などはプレースホルダ `<TEAM_ID>` で書いた（実際の値は社内の資料で管理する）。

## 0. 前提

| 項目 | 内容 |
|---|---|
| Apple Developer Program | 有料チームに加入していること（チームの Account Holder / Admin が証明書を発行する） |
| 証明書1 | **Developer ID Application**: `.plugin` バンドル（Mach-O）を codesign するのに使う |
| 証明書2 | **Developer ID Installer**: `.pkg` を productsign するのに使う |
| 公証の認証情報 | Apple ID とアプリ用パスワード、または App Store Connect API キー（.p8 / Key ID / Issuer ID）。後者を推奨（個人のApple IDに依存しないため） |
| ツール | Xcode 16 以降（`codesign`、`productsign`、`pkgbuild`/`productbuild`、`xcrun notarytool`、`xcrun stapler`） |

テンプレートは hardened runtime と `--timestamp` を非Debug構成で自動的に有効にする（`cmake/macos/xcode.cmake`）。公証にはこの2つが必須。

## 1. 証明書の準備（Mac実機で1回だけ）

1. developer.apple.com → Certificates で「Developer ID Application」と「Developer ID Installer」を作る（CSRはキーチェーンアクセスで作る）。
2. ログインキーチェーンに取り込み、取り込めたことを確認する:
   ```sh
   security find-identity -v -p codesigning   # "Developer ID Application: <NAME> (<TEAM_ID>)" が出ること
   security find-identity -v -p basic | grep "Developer ID Installer"
   ```
3. 公証の認証情報をキーチェーンに保存する（パスワードは対話で入力し、コマンド履歴には残さない）:
   ```sh
   # API キー方式（推奨）
   xcrun notarytool store-credentials privacy-mosaic-notary \
     --key /path/to/AuthKey_<KEYID>.p8 --key-id <KEYID> --issuer <ISSUER_UUID>
   # または Apple ID 方式
   xcrun notarytool store-credentials privacy-mosaic-notary \
     --apple-id <APPLE_ID> --team-id <TEAM_ID>      # アプリ用パスワードはプロンプトで入力
   ```

## 2. ビルドとバンドルへの署名（codesign）

```sh
export CODESIGN_IDENT="Developer ID Application: <NAME> (<TEAM_ID>)"
export CODESIGN_TEAM="<TEAM_ID>"
cmake --preset macos                      # CMakePresets.json が $penv{CODESIGN_IDENT} を読む
cmake --build --preset macos              # Xcode が hardened runtime + timestamp で署名する
cmake --install build_macos --config RelWithDebInfo --prefix release/RelWithDebInfo
```

署名を確認する:
```sh
codesign --verify --deep --strict --verbose=2 release/RelWithDebInfo/privacy-mosaic-spike.plugin
codesign -dvv release/RelWithDebInfo/privacy-mosaic-spike.plugin 2>&1 | grep -E "Authority|TeamIdentifier|flags|Timestamp"
#  → Authority=Developer ID Application、flags=0x10000(runtime)、Timestamp があること
```

Xcode以外で手動で署名し直す場合:
```sh
codesign --force --timestamp --options runtime \
  --sign "$CODESIGN_IDENT" release/RelWithDebInfo/privacy-mosaic-spike.plugin
```

## 3. .pkg の作成と署名（productsign）

`cmake --install` が `create-package.cmake`（pkgbuild → productbuild）を実行し、`release/RelWithDebInfo/privacy-mosaic-spike.pkg` を作る。
インストール先は `~/Library/Application Support/obs-studio/plugins`（`distribution` の `enable_currentUserHome=true`）。

```sh
productsign --timestamp \
  --sign "Developer ID Installer: <NAME> (<TEAM_ID>)" \
  release/RelWithDebInfo/privacy-mosaic-spike.pkg \
  release/privacy-mosaic-spike-0.1.0-macos-universal.pkg
pkgutil --check-signature release/privacy-mosaic-spike-0.1.0-macos-universal.pkg
```
（テンプレートの `.github/scripts/package-macos --codesign --notarize` も同じ順序でこれらを実行する。）

## 4. 公証（notarytool）と staple

```sh
xcrun notarytool submit release/privacy-mosaic-spike-0.1.0-macos-universal.pkg \
  --keychain-profile privacy-mosaic-notary --wait
# Invalid になったら原因を取得して記録する:
xcrun notarytool log <SUBMISSION_ID> --keychain-profile privacy-mosaic-notary notarization-log.json

xcrun stapler staple   release/privacy-mosaic-spike-0.1.0-macos-universal.pkg
xcrun stapler validate release/privacy-mosaic-spike-0.1.0-macos-universal.pkg
spctl --assess --type install -vv release/privacy-mosaic-spike-0.1.0-macos-universal.pkg
#  → "accepted / source=Notarized Developer ID" であること
```

## 5. CIへの移行（次フェーズ、翔太さんの確認後）

テンプレートの `build-project.yaml` は、次の GitHub Secrets があると署名と公証を行う。**今回はどれも投入していない。**

| Secret | 中身 |
|---|---|
| `MACOS_SIGNING_APPLICATION_IDENTITY` | `Developer ID Application: <NAME> (<TEAM_ID>)` |
| `MACOS_SIGNING_INSTALLER_IDENTITY` | `Developer ID Installer: <NAME> (<TEAM_ID>)` |
| `MACOS_SIGNING_CERT` | 両方の証明書と秘密鍵を入れた .p12 の base64 |
| `MACOS_SIGNING_CERT_PASSWORD` | .p12 のパスワード |
| `MACOS_KEYCHAIN_PASSWORD` | CIで一時的に作るキーチェーンのパスワード（省略すると乱数になる） |
| `MACOS_NOTARIZATION_USERNAME` / `MACOS_NOTARIZATION_PASSWORD` | Apple ID とアプリ用パスワード（テンプレートはこの方式。APIキー方式に変える場合はスクリプトの修正が必要） |

注意: テンプレートの既定では、公証（notarize）はタグpushのときだけ有効になる（`build-project.yaml` の check-event）。

## 6. Windows（参考）

本スパイクでは **Windows は未署名のクローズドβで配る前提**とする。成果物はZIPで、展開先は `C:\ProgramData\obs-studio\plugins\`。SmartScreen の警告が出ることを配布相手に事前に案内する。署名のルート（クラウド署名かOV証明書か、名義をどうするか）は判断待ち。
