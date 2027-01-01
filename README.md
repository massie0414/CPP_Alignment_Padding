# Alignment / Paddingのサンプル

![Alignment / Padding](docs/alignmentpadding-eyecatch.png)

メンバーを宣言する順番だけで、構造体の大きさが変わることを画面で確認できるC++のサンプルプログラムです。メンバーとパディングがメモリのどこに置かれるかを、1バイトずつ図で表示します。

解説記事: [ゲームプログラミングにおけるAlignment / Padding【C++17サンプル付き】](https://massie0414.com/index.php/game_production/game-programming/18015/)

![構造体の配置の画面](docs/screenshot-layout.png)

実行中の動画: [docs/alignmentpadding-sample-demo.mp4](docs/alignmentpadding-sample-demo.mp4)（50秒、音声なし）

## 必要な環境

- Windows 10 / 11 (x64)
- Visual Studio 2026（「C++ によるデスクトップ開発」ワークロード、ツールセット v145）

描画にはWindows標準のWin32 APIとDirect2Dを使っているため、外部ライブラリは不要です。

## 実行方法

1. `AlignmentPaddingSample.sln` をVisual Studio 2026で開く
2. F5キーで実行する

## 操作

| 操作 | 動作 |
|---|---|
| 1～4 | 画面を切り替える |
| Space | 図の一時停止と再開 |
| → | 図を1段階ずつ進める（「2 並べ替え」以外） |
| ← / → | メンバーを選ぶ（「2 並べ替え」） |
| Enter | 選んだメンバーを右隣と入れ替える（「2 並べ替え」） |
| R | 最初から |
| Esc | 終了 |

## 比べる構造体

```cpp
struct ParticleA        // 16バイト
{
    std::uint8_t active;
    float x;
    std::uint8_t kind;
    float y;
};

struct ParticleB        // 12バイト
{
    float x;
    float y;
    std::uint8_t active;
    std::uint8_t kind;
};
```

大きさは、Visual Studio 2026のx64ビルドでの値です。対象の環境やコンパイラの設定によって変わることがあります。

## 画面の見方

図の1マスが1バイトです。赤茶色の「空き」がパディングです。

### 1 構造体の配置

メンバーを宣言した順に置いていきます。次の位置がアラインメントの倍数でなければ、倍数になるまで空きを入れます。

- 図は `LayoutModel.h` の計算で描いています。`sizeof`、`alignof`、`offsetof` で調べたコンパイラの配置と同じなら「図と一致」と表示します。
- 右側の花火は、100,000個の `ParticleA` の配列と `ParticleB` の配列をそれぞれ更新して描いたものです。値は同じですが、配列の大きさは400,000バイト違います。

### 2 並べ替え

メンバーの順番を自由に入れ替えられます。24通りの並べ方のうち、12バイトになるのは12通りです。どれも、1バイトのメンバーが隣り合っています。

![並べ替えの画面](docs/screenshot-reorder.png)

### 3 配列

`ParticleB` のデータは10バイトですが、末尾に2バイトのパディングが入ります。左は実際の12バイト間隔、右は末尾のパディングがないと仮定した10バイト間隔の図です。10バイト間隔では、奇数番目の要素の `x` と `y` が4バイト境界からずれます。

![配列の画面](docs/screenshot-array.png)

### 4 alignas

`alignas(16)` を付けた `Vec4` と `ParticleB` を、64バイトのバッファから交互に払い出します。

| 払い出し方 | `Vec4` の先頭 | 結果 |
|---|---|---|
| `sizeof` だけを見て、詰めて渡す | 12、40 | 16バイト境界からずれる |
| `alignof` も見て、`std::align` で揃えてから渡す | 16、48 | 16バイト境界に揃う |

ずれた位置は図で示すだけで、実際に `Vec4` を置いて読み書きすることはありません。

![alignasの画面](docs/screenshot-alignas.png)

## ファイル構成

| ファイル | 内容 |
|---|---|
| `AlignmentPaddingSample.sln` | ソリューション |
| `AlignmentPaddingSample/Particles.h` | 比べる構造体と、花火の更新処理 |
| `AlignmentPaddingSample/LayoutModel.h` | メンバーの位置とパディングの計算 |
| `AlignmentPaddingSample/Allocators.h` | 2種類のメモリの払い出し |
| `AlignmentPaddingSample/Canvas.h` | Direct2Dを使う描画の補助 |
| `AlignmentPaddingSample/main.cpp` | ウィンドウ、操作、図の表示 |
| `docs/` | スクリーンショット、実行中の動画、アイキャッチ画像 |
