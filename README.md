# NativeDaw（仮称）

Ableton Live風セッションビューを持つネイティブDAWの骨格。
設計書: `../native-daw-design-2026-12-25.md`

## 現状（2026-12-25）

- `src/core/` — データモデル（プロジェクト/トラック/シーン/クリップ/デバイス枠）、
  トランスポート、クオンタイズ付きクリップ発火、内蔵サイン波シンセ、
  ミキサー（音量/パン/ミュート/ソロ）のオフライン描画エンジン。
  JUCE非依存。**Linux VMでビルド・テスト通過済み**（RMS 0.1102 で発音確認）。
- `src/core/PluginHost.h` — 形式非依存のプラグインホスト抽象。
  VST3を第一対象とし、将来のVST4/CLAPを後付けできる形。
- `src/app/Main.cpp` — JUCEアプリ層の雛形（オーディオデバイス接続、
  セッショングリッドUI、VST3フォーマット登録）。
  **このVMでは未コンパイル**（JUCE取得とGUI依存が必要）。Windowsで要検証。
- Windows exeはこのVMでは作れない（Linux）。経路は下記。

## ビルド

### コアだけ（どこでも）
```sh
cmake -B build
cmake --build build
./build/test_core
```

### Windows exe（ユーザーのPC）
前提: Visual Studio 2022（「C++によるデスクトップ開発」ワークロード）、CMake、Git。
```bat
cmake -B build -DDAW_BUILD_APP=ON -A x64
cmake --build build --config Release
build\NativeDawApp_artefacts\Release\NativeDaw.exe
```
初回はJUCEをFetchContentで取得するのでネット接続が必要。

### Windows exe（GitHub Actions）
このフォルダをGitHubリポジトリにpushすると
`.github/workflows/windows.yml` が windows-latest でビルドし、
`NativeDaw.exe` をアーティファクトとして出す。PCにVSを入れなくても試せる。

## 次のマイルストーン

1. WindowsでJUCEアプリが起動し、デモプロジェクトのクリップが鳴ることの実機確認
2. MIDI入力、ピアノロール簡易編集、プロジェクト保存/読込（JSON）
3. VST3スキャンとデバイスチェーンへの挿入（別プロセススキャン推奨）
4. アレンジメントビュー、オートメーション、オーディオクリップ再生/録音
