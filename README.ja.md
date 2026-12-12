# SmoothBoot for LeviLamina

[English README (README.md)](README.md)

**Minecraft: Bedrock Edition**（**LeviLamina Client 26.60.x**）向けのクライアントMODです。起動時間がどこで使われているかを計測し、MODをたくさん入れているときの LeviLamina の「MODの有効化」を大幅に速くします。ほかのMODには一切手を入れません。

---

## 対応環境

- **Minecraft: Bedrock Edition**: `1.26.60.5`（Windows x64）
- **LeviLamina Client**: `26.60.x`（`26.60.14` のクライアントSDKでビルドし、`26.60.14` で動作確認）
- **ModMenuBE**: 同梱の `modmenu.json` で、日本語・英語の設定画面に対応しています。変更は次回の起動から反映されます。
- **マルチプレイ**: クライアント側だけで動作します。

---

## 実測結果

Intel Core i5-12400F、Windows 11、LeviLamina のMOD 35〜36個の環境で計測しました。

| 区間 | `fastThreadPauser` オフ | `fastThreadPauser` **オン** |
| --- | ---: | ---: |
| 全MODの有効化 | `11.28秒` | **`0.82秒`**（-93%） |
| 有効化中のスレッド停止（193回） | `11.49秒` | `0.67秒` |
| プロセス起動 → `_InitComplete` 終了 | `34.5秒` | `14.0秒` |

起動全体の時間にはゲーム本体の初期化も含まれ、ディスクのキャッシュ次第で大きくぶれます。効果は「MODの有効化」の時間で比べてください。

---

## MODが多いと有効化が遅くなる理由

LeviLamina は `MinecraftGame::_InitComplete` の中で全MODを有効化します。このとき、MODがフックを1つ入れるたびに、ゲームのほかのスレッドをすべて一時停止します。その対象を探すのに、**PC全体**のスレッドを列挙する方法（Toolhelp スナップショット）を使っています。スレッドが約7,000本あるPCでは1回あたり約45msかかり、MODが30個を超えると停止が数百回になって、合計で約10秒になります。

## SmoothBoot がすること

### 計測（既定でオン）

- `_InitComplete`、各MODの有効化、スレッド停止処理にフックを入れて、次の時間を記録します。
  - プロセス起動 → SmoothBoot の読み込み
  - ゲームの初期化
  - MODの有効化
  - MODごとの有効化時間と、そのMODが起こしたスレッド停止の回数・時間
- SmoothBoot の読み込み時に、Windows が記録しているDLLごとの読み込み時刻も読みます。MODが動く前に何が起きていたかがわかります。
- 結果はログに出し、前回の起動や、`fastThreadPauser` の設定が違う最後の回と比べます。
- `mods/SmoothBoot/data/` に保存するファイル：

| ファイル | 内容 |
| --- | --- |
| `boot_history.csv` | 起動ごとに1行 |
| `boot_last_mods.csv` | 前回の起動での、MODごとの有効化時間 |
| `boot_modules.csv` | MODの読み込みより前の、DLLごとの読み込み時刻 |
| `boot_threads.csv` | MODの読み込みより前の、スレッドの作成時刻とCPU時間 |

### `fastThreadPauser`（既定でオフ）

- 起動時のMOD有効化の間だけ、停止するスレッドを探す処理を差し替えます。PC全体を列挙する代わりに、自分のプロセスのスレッドだけを数えます（`NtGetNextThread`）。
- 止めるスレッドは元と同じで、再開は LeviLamina 自身の処理で行います。変わるのは探し方だけです。
- スレッドを止めている間は、ローダーのロックと、すべてのヒープのロックを先に取っておきます。こうすると、ロックを持ったまま止められるスレッドが出なくなります。そのようなスレッドがいると、続くフック処理が永久に待ち続けて固まります。
  - LeviLamina 本来の処理は、これらのロックを取りません。
  - `tests/PauserStress.cpp` の負荷テストでは、本来の処理は1回目で固まり、SmoothBoot の処理は 500,000回すべて成功しました。
- 効くのは最初の `_InitComplete` の中だけです。それより後に有効化されるMODは、LeviLamina の元の処理を使います。
- 構造を確認済みの LeviLamina `26.60.x` でだけ使います。ほかのバージョンの場合や、探す処理が始められなかった場合は、元の処理に戻して理由をログに出します。

オンにするには、`mods/SmoothBoot/config/config.json` の `"fastThreadPauser"` を `true` にするか、ModMenuBE の設定画面で切り替えて、ゲームを再起動してください。

---

## 設定（`mods/SmoothBoot/config/config.json`）

| キー | 既定値 | 内容 |
| --- | --- | --- |
| `fastThreadPauser` | `false` | 起動時のMOD有効化で行うスレッド停止を高速化する |
| `measure` | `true` | 時間を記録してCSVに書き出す |
| `historyLimit` | `200` | `boot_history.csv` に残す行数 |
| `logSlowestMods` | `5` | ログに出す、有効化が遅いMODの数 |

古い設定ファイルもそのまま読み込めます。足りない項目には既定値が入ります。

**元に戻すには:** `fastThreadPauser` を `false` にするか、`mods/SmoothBoot` を削除してください。

---

## できないこと

- LeviLamina が読み込まれる前に、ローダーがメインスレッドで数秒間CPUを使います。検証したPCでは約8.7秒でした。
  - この時点ではまだMODが動いていないので、SmoothBoot は計測しかできません。
  - この区間の内訳は `boot_modules.csv` と `boot_threads.csv` で確認できます。
- ゲーム本体の初期化（約4秒）は変えません。

---

## ビルド

```
xmake f -m release -y
xmake build SmoothBoot
xmake f -m release --with_mod=n -o build-tests -y && xmake build smoothboot_tests && xmake run smoothboot_tests
```

## ライセンス

MIT
