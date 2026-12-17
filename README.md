# EDF6HealCap

日本語 | [English](README.en.md)

**地球防衛軍6（PC / Steam 版）**向けの、フィールド上回復ボックス上限管理プラグインです。  
`EDFModLoader` の `Mods\Plugins` フォルダに配置するだけで利用できます。

## 主な特徴

- フィールド上に同時存在できる**回復ボックス（小・大の合算）**に上限を設けます（デフォルト **120 個**。バニラの上限 128 に対して武器・アーマー用に 8 枠の余裕を確保）。
- 上限到達時の挙動を `EDF6HealCap.ini` で選択できます。
  - **モード 1 (`BlockSpawn`)**: 上限以上の回復ボックスをスポーンさせません（武器・アーマーは通常どおりスポーンします）。
  - **モード 2 (`AutoCollect`)**: 上限を超えた回復ボックスを古いものから自動で回収し、常に上限数以下に保ちます。
- [EDF6AutoLoot](https://github.com/Shunta-Yachi/edf6-autoloot) や `Patcher.dll`（`ChangePickupLimits.txt`）とはフック箇所・パターン領域が完全に分離されているため、読み込み順を問わず競合せず併用できます。

## 動作環境

- 地球防衛軍6（PC / Steam 版）
- `EDFModLoader`（`winmm.dll` / `ModLoader.ini`）導入済み環境

## 導入方法

1. [Releases](https://github.com/Shunta-Yachi/edf6-healcap/releases) ページから最新版の ZIP ファイルをダウンロードします（ソースからビルドすることも可能です）。
2. ZIP を解凍し、中の `Mods` フォルダを地球防衛軍6のインストールフォルダ直下へ上書き配置します。  
   手動で配置する場合は、以下のファイルを `<EDF6インストールフォルダ>\Mods\Plugins\` にコピーしてください。
   - `EDF6HealCap.dll`（必須）
   - `EDF6HealCap.ini`（任意・省略時は `MaxHealOnField=120`、`OverflowMode=1` で動作）

> `EDF6HealCap.ini` は `Mods\Plugins\` に見つからない場合、インストールフォルダ直下もフォールバックとして参照します。

## 動作確認

ゲームを起動すると、地球防衛軍6のインストールフォルダ直下に **`EDF6HealCap.log`** が生成されます。  
ログ内に `hook installed successfully!` および `Initialization succeeded.` が出力されていれば、正常に読み込まれています。

## 設定（`EDF6HealCap.ini`）

```ini
[HealCap]
Enabled=1
MaxHealOnField=120
OverflowMode=1
```

| キー | デフォルト | 説明 |
| :--- | :---: | :--- |
| `Enabled` | `1` | プラグイン全体の有効化（`1`: 有効 / `0`: 無効） |
| `MaxHealOnField` | `120` | フィールド上に同時存在できる回復ボックス（小＋大合算）の上限数 |
| `OverflowMode` | `1` | 上限到達時の挙動（数値・文字列のどちらでも指定可能）<br>- `0` / `Disabled`: 無効（何もしない）<br>- `1` / `BlockSpawn`: 上限到達時は回復ボックスをスポーンさせない<br>- `2` / `AutoCollect`: 上限超過分を古い回復ボックスから自動回収する |

## ソースからのビルド

### 必要環境

- Windows (x64)
- Visual Studio（C++ デスクトップ開発 / MSVC C++17）
- PowerShell

### ビルド手順

```powershell
.\build.ps1
```

ビルドが成功すると `dist\Mods\Plugins\` に `EDF6HealCap.dll` と `EDF6HealCap.ini` が出力され、ユニットテスト（`build\test_codecave.exe`）と DLL エクスポート検証（`EML6_Load`）が自動実行されます。

## アンインストール

`Mods\Plugins\EDF6HealCap.dll` と `Mods\Plugins\EDF6HealCap.ini` を削除してください。

## 注意事項

- オンラインプレイで利用する場合は、ホストおよび参加者全員が同じ MOD 構成を共有するプライベート部屋での使用を推奨します。
- 武器・アーマーの自動回収もあわせて行いたい場合は、姉妹プラグインの [EDF6AutoLoot](https://github.com/Shunta-Yachi/edf6-autoloot) と併用できます。
- 本プラグインの使用は自己責任でお願いします。

## ライセンス

[MIT License](LICENSE)
