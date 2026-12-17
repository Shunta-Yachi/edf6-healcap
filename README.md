# EDF6HealCap

日本語 | [English](README.en.md)

地球防衛軍6（PC / Steam版）用の **フィールド上回復ボックス上限管理プラグイン** です。  
`EDFModLoader` の `Mods\Plugins` フォルダに配置するだけで動作します。

## 機能

- フィールド上の **回復ボックス（小・大の合算）** の同時存在数に上限（デフォルト **120個**、バニラの上限128に対して武器・アーマー用に8枠の余裕を確保）を設けます。
- 上限に達した際の挙動を `EDF6HealCap.ini` で選択できます。
  - **モード1 (`BlockSpawn`)**: 上限以上の回復ボックスをスポーンさせません（武器・アーマーは通常どおりスポーン）。
  - **モード2 (`AutoCollect`)**: 上限を超えた回復ボックスを古いものから自動で回収し、常に上限数以下に保ちます。
- **`EDF6AutoLoot.dll` や `Patcher.dll`（`ChangePickupLimits.txt`）とはフック箇所およびパターン領域が完全に分離**されているため、読み込み順を問わず競合せず併用できます。

## 前提環境

- 地球防衛軍6（PC / Steam版）
- `EDFModLoader`（`winmm.dll` / `ModLoader.ini`）導入済み環境

## 導入方法

1. **Releases** ページから最新版の ZIP をダウンロードし、解凍します（またはソースからビルドします）。
2. 以下の2ファイルを EDF 6 の `Mods\Plugins` フォルダへコピーします。
   - `EDF6HealCap.dll`（必須）
   - `EDF6HealCap.ini`（任意・省略時は `MaxHealOnField=120`, `OverflowMode=1`）
   - コピー先: `<EDF6インストールフォルダ>\Mods\Plugins\`

> `EDF6HealCap.ini` は `Mods\Plugins\` に見つからない場合、EDF 6 インストールフォルダ直下もフォールバックとして参照します。

## 動作確認

ゲーム起動後、EDF 6 インストールフォルダ直下に **`EDF6HealCap.log`** が生成されます。  
ログ内に `hook installed successfully!` および `Initialization succeeded.` と記録されていれば正常に適用されています。

## 設定のカスタマイズ (`EDF6HealCap.ini`)

```ini
[HealCap]
Enabled=1
MaxHealOnField=120
OverflowMode=1
```

| キー | デフォルト | 説明 |
| :--- | :---: | :--- |
| `Enabled` | `1` | MOD全体の有効 (`1`) / 無効 (`0`) |
| `MaxHealOnField` | `120` | フィールド上に同時存在できる回復ボックス（小＋大合算）の上限数 |
| `OverflowMode` | `1` | 上限到達時の挙動（数値・文字列どちらでも指定可能）<br>- `0` / `Disabled`: 無効（何もしない）<br>- `1` / `BlockSpawn`: 上限到達時は回復ボックスをスポーンさせない<br>- `2` / `AutoCollect`: 上限超過分を古い回復ボックスから自動回収する |

## ソースからのビルド

### 必要環境
- Windows (x64)
- Visual Studio（C++ デスクトップ開発 / MSVC C++17）
- PowerShell

### ビルド手順

```powershell
.\build.ps1
```

ビルドが成功すると `dist\Mods\Plugins\EDF6HealCap.dll`（および `EDF6HealCap.ini`）が出力され、ユニットテスト（`build\test_codecave.exe`）および DLL エクスポート検証（`EML6_Load`）が自動実行されます。

## 削除（アンインストール）

`Mods\Plugins\EDF6HealCap.dll`（と `EDF6HealCap.ini`）を削除するだけで元に戻ります。

## 注意事項

- オンラインプレイで使用する場合は、ホスト・参加者全員が同じMOD構成のプライベート部屋での利用を推奨します。
- 武器・アーマーの自動回収も行いたい場合は、姉妹MODの `EDF6AutoLoot` との併用が可能です。

## ライセンス

[MIT License](LICENSE)
