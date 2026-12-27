# Backup Helper

[English](README.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Русский](README.ru.md) · **日本語** · [简体中文](README.zh-CN.md)

> OBSのバックアップが取りにくいことに、ずっと不満を感じていませんでしたか？OBSを完璧に設定した、まさにその時にPCを初期化することになったら？
> あるいは、同じOBS環境を別のPCでも使いたいと思ったら？そんなあなたにぴったりのプラグインです！

[OBS Studio](https://obsproject.com) 33以降をまるごと1つのZIPファイルに保存し、復元します。Windows、Linux、macOS対応。

<img src="docs/ja-JP.png" width="420" alt="プラグインの画面">

## インストール

- リリースからパッケージをダウンロードして展開し、OBSを終了
- **Windows:** `install.cmd` を実行
- **Windows（ポータブル版OBS）:** `obs-full-backup` フォルダーを `<OBS>/plugins/` にコピー
- **Linux（x86_64、Flatpak対応）:** `bash install.sh`
- **macOS 12以降:** ターミナルで `bash install.sh`（Appleの署名なし。スクリプトがダウンロード制限を解除）
- OBSのメニュー: **ツール → バックアップと復元**

## 保存される内容

- シーン、ソース、プロファイル、設定、テーマ
- サードパーティ製プラグインとその設定（Linuxはユーザーフォルダーのみ）
- 使用中のすべてのメディア（HTMLオーバーレイとスクリプトを含む）
- 対象外: 録画、ログ、ブラウザのキャッシュ、フォント
- **注意:** ZIPにはストリームキーとログイン情報が暗号化されずに含まれます

## 復元

- OBSは自動的に再起動し、すべてのパスを調整
- メディアは1つのフォルダーに保存（場所は変更可能）
- 既存のファイルは上書きしない
- 以前の状態は `obs-studio.before-restore-<日時>` として保持
- Windows、Linux、macOS間の移行に対応（プラグインは対象外。カメラ、音声、画面キャプチャは再設定が必要）

## 注意事項

- コード、翻訳、文章の大部分はAI（Claude Code）で作成し、Windows、Linux、macOSで自動テスト済み
- 独立したプロジェクトであり、OBS Projectとは関係ありません

## ライセンス

GPL-2.0-or-later、miniz（MIT）を含む
