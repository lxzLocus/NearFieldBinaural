# NearField Binaural (VST3)

Premiere Pro などで使える、**HRTF畳み込み方式のバイノーラル空間化プラグイン**です。
KU100(Neumann ダミーヘッド)などの実測 HRTF(SOFA)を読み込めば、
「ダミーヘッド録音」に近い音像が得られます。距離を詰めると**耳元の近さ**を強調する
near-field モデル付き。方位・仰角・距離は**オートメーション可能**なので、時間で音を動かせます。

- 形式: **VST3**(Windows / Premiere Pro 対応)
- 依存: **JUCE のみ**(SOFA は Python で軽量 `.hrir` に変換して読む方式)
- SOFA 無しでも動く**合成HRTF(球体頭モデル)内蔵** → 入れてすぐ動作確認できます

---

## 1. 必要なツール(インストール先は自由に指定可)

| ツール | 用途 | 備考 |
|---|---|---|
| **Visual Studio 2022**(Community可)+ "Desktop development with C++" | C++ コンパイラ | インストーラで場所指定可 |
| **CMake ≥ 3.22** | ビルド構成 | VS同梱のものでも可 |
| **Git** | JUCE取得(自動DL時) | 既に有り |
| **Python 3 + numpy + netCDF4** | SOFA→.hrir 変換(任意) | `pip install numpy netCDF4` |

> JUCE は CMake が自動ダウンロードします(`build/` 内)。
> 置き場所を自分で決めたい場合は自分で clone して
> `-DNFB_JUCE_DIR=C:/your/path/JUCE` を付けてください。

---

## 2. ビルド

**このマシンで実際にビルド成功した手順(VS2026 + Ninja + ローカルJUCE)。**
`.bat` にまとめて `cmd /c` で実行するのが確実です(vcvars64 で MSVC 環境を読み込む):

```bat
@echo off
call "D:\Application\Visual Studio 2026\VC\Auxiliary\Build\vcvars64.bat"
set "CM=D:\Application\Visual Studio 2026\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set "NINJA=D:\Application\Visual Studio 2026\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
cd /d "D:\Files\VST\NearFieldBinaural"
"%CM%" -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DNFB_JUCE_DIR="D:/Application/JUCE" -DCMAKE_MAKE_PROGRAM="%NINJA%"
"%CM%" --build build
```

- 初回は JUCE のビルドで数分かかります(2回目以降は差分のみで高速)。
- `-DNFB_JUCE_DIR` を外すと JUCE を GitHub から自動DLします(要 git)。
- VS2022 側は C++ ワークロード未導入だったため、**VS2026 の MSVC / CMake / Ninja** を使用。

> メモ: このJUCE(`juce_audio_processors_headless` を含む新しめの版)は、アイコン/
> バージョン情報が無いと `juceaide rcfile` が空の .rc を生成せずRCコンパイルで失敗します。
> CMakeLists 側でプレースホルダ .rc を自動生成して回避済み(何もしなくてOK)。

出来上がる VST3:
```
build\NearFieldBinaural_artefacts\Release\VST3\NearField Binaural.vst3
```
`COPY_PLUGIN_AFTER_BUILD` が有効なので、通常は
`C:\Program Files\Common Files\VST3\` にも自動コピーされます
(書き込み権限が無ければ手動でコピー)。

Premiere を再起動 → **オーディオエフェクト**に "NearField Binaural" が出ます。

---

## 3. ダミーヘッド品質にする(SOFA を読み込む)

> **Python は不要になりました。** プラグインが `.sofa` を **libmysofa 経由でそのまま直読** します。
> UI の **[Load SOFA...]**(単体ファイル)/ **[SOFA folder...]**(距離別に分かれたフォルダを一括統合)
> から読み込むだけ。KU100 近距離セットは4ファイルに分かれているので **[SOFA folder...] でフォルダ指定**が楽です。
> libmysofa と zlib は CMake が自動取得ビルドするので、クローン→ビルドだけで誰の環境でも動きます。
> (旧来の `.hrir` + Python 変換も引き続き利用可能。以下は参考。)

**最推奨: TH Köln「KU100 Near-Field HRIR, Spherical - Lebedev 2702 Nodes (SOFA)」(約10MB)**
測定距離 0.50 / 0.75 / 1.00 / 1.50m の実測近距離データ。仰角あり・本物の「耳元」音像。
(miro/Matlab版は不可。SOFA版を落とすこと。Circular 360°版は水平面のみなので非推奨。)
他に SADIE II KU100 / HUTUBS / ARI なども可(こちらは通常1距離=遠距離)。

1. SOFA を入手(上記)。このデータセットは**距離ごとに別々の .sofa 4ファイル**に展開される
   (`HRIR_L2702_NF050/075/100/150.sofa`)。
2. **4ファイルをまとめて1つの `.hrir` に統合**(全距離を保持するのが近距離データの肝):
   ```powershell
   python tools\sofa2hrir.py `
     NFHRIR_L2702_SOFA\HRIR_L2702_NF050.sofa `
     NFHRIR_L2702_SOFA\HRIR_L2702_NF075.sofa `
     NFHRIR_L2702_SOFA\HRIR_L2702_NF100.sofa `
     NFHRIR_L2702_SOFA\HRIR_L2702_NF150.sofa `
     -o KU100_NF.hrir --length 256 --normalize
   ```
   `distances(m) = [0.500, 0.750, 1.000, 1.500]` と出れば統合成功(= 10808 測定)。
   （特定の1距離だけにしたい場合は各ファイルに `--distance 1.0` を付ける。）
3. プラグインUIの **[Load .hrir...]** で選択。ラベルにセット名が出れば成功。パスはプロジェクトに保存。

**距離対応の挙動**: 複数距離を含む near-field セットを読むと、**Distance を変える(=ヘッドで
中心に寄せる)と実測の近距離HRIRに切り替わり**、合成ではない本物の近接感になります。この時
Proximity は「追加の味付け」程度に弱く効きます。単一距離セットや合成時は、従来どおり距離ゲイン+
Proximity の合成near-fieldモデルが働きます。

> 内蔵の合成HRTFはパンに近い聞こえ方です。頭外定位・耳元の自然さは実測KU100が段違いです。

---

## 4. 操作(ヘッドUI + パラメータ)

- **上面ビュー(左パッド)**: 頭を真上から見た図。ドット(黄)をドラッグで**方位+距離**。
  上=正面、下=後方、左右=L/R。中心ほど近距離。
- **側面ビュー(右パッド)**: 頭を横から見た図。ドラッグで**仰角+距離**。右=正面、上=UP、下=down。
- **マウスホイールでズーム**: パッド上でスクロールすると縁の距離レンジが縮み(最小0.3m〜)、
  **0.1m 付近の微調整が中心付近で広く取れる**ようになります(縁の距離はパッド下に表示)。
- **Distance スライダー**: 0.1m など**正確な数値**をマウス/入力で指定可能。
- **ウィンドウはリサイズ可能**: 端をドラッグで拡大すると両パッドも大きくなり操作しやすくなります。
- 位置はホストのオートメーションで動かすと、両パッドのドットも連動します。

| パラメータ | 説明 |
|---|---|
| **Azimuth / Distance** | ヘッドパッドで設定(単体オートメーションも可)。 |
| **Elevation** | 仰角。 |
| **Proximity** | 近接強調量。距離を詰めた時のILD増強+近耳の低域を強める(「耳元」感)。 |
| **Wet** | 0=原音センター, 1=フルバイノーラル。 |
| **In Gain** | 入力ゲイン。 |
| **Auto Gain (anti-clip)** | ON(既定)で、距離を詰めても音量が暴れず割れないよう自動でゲインを抑える。ILD/近接の音色差は維持。最終段にソフトリミッターも常時動作。 |

「ダミーヘッドバイノーラルっぽさ・耳の近さ」を出すコツ:
**KU100 を読み込む → Distance を 0.3〜0.6m → Proximity を 0.5〜0.8** あたり。

> **合成HRTF(内蔵)は「左右パン+頭の影」程度**で、頭外定位の分光キューが乏しく
> パンに近く聞こえます。**頭の外・耳元にリアルに定位させる鍵は実測KU100の読み込み**です(§3)。

---

## 5. Premiere で「ガビガビ(音割れ・ノイズ)」を出さない設定

今回の新プラグインは軽い(FIR 256タップ程度)ですが、Premiere は
リアルタイム系プラグインでバッファ設定が悪いとノイズが出ます。既存の
Oculus Spatializer のガビガビにも同じ対策が効きます。

- **編集 → 環境設定 → オーディオハードウェア**
  - 出力を **WASAPI/ASIO** の適切なデバイスに。
  - **I/Oバッファサイズを大きめ**(例 512〜2048 サンプル)に。小さいとドロップアウトでガビガビ。
- **サンプルレートを一致させる**:シーケンス=48000Hz、デバイス=48000Hz、
  KU100 SOFA も 48kHz を使う(不一致は再生・書き出し両方でノイズ源)。
- **再生時だけ割れる場合**:CPU負荷。ハイクオリティ再生を切る/プレビュー解像度を下げる。
- **書き出し後も割れる場合**:サンプルレート不一致か、他プラグインとの多重処理。
  書き出しは 48kHz・16/24bit で。一度オーディオだけ書き出して切り分ける。
- どうしても不安定なら、**該当クリップにエフェクトを適用してオーディオを一旦レンダリング/
  書き出し → 差し替え**(オフライン適用)すると確実にノイズが消えます。

---

## 6. 実装メモ(仕組み)

- 入力をモノ化 → 現在方向の最近傍HRIR(L/R)で時間領域FIR畳み込み → ステレオ出力。
- 方向が変わると **旧FIR→新FIRを約6msでクロスフェード** してクリック(ガビガビ)を防止。
- near-field: `距離ゲイン(ref/d)` + `追加ILD(近い側を強調)` + `近耳の低域シェルフ`。
- HRIR はホストのサンプルレートへ線形リサンプルして使用。
- ソースは `Source/`、SOFA変換は `tools/sofa2hrir.py`。

> 注: JUCE のバージョン差で API 名が僅かに違う場合があります。ビルドエラーが出たら
> そのメッセージを教えてください、その版に合わせて直します。
