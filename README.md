# NativeDaw（仮称）

Ableton Live風セッションビューを持つネイティブDAW。
設計書: `../native-daw-design-2026-12-25.md`

## 現状（2026-12-25）

- `src/core/` — データモデル（プロジェクト/トラック/シーン/クリップ/デバイス枠）、
  トランスポート、クオンタイズ付きクリップ発火、内蔵サイン波シンセ、
  ミキサー（音量/パン/ミュート/ソロ）のオフライン描画エンジン。
  JUCE非依存。**Linux VMでビルド・テスト通過済み**（RMS 0.1102 で発音確認）。
- `src/core/Bridge.h/.cpp` + `src/core/Json.h/.cpp` — Museブリッジ。
  JSONコマンド処理（許可リスト方式、evalなし）。テスト通過済み
  （`tests/test_bridge.cpp`、ブリッジ経由で発火したクリップのRMS 0.0877）。
- `src/core/PluginHost.h` — 形式非依存のプラグインホスト抽象。
  VST3を第一対象とし、将来のVST4/CLAPを後付けできる形。
- `src/app/Main.cpp` — JUCEアプリ層。オーディオデバイス接続、VST3フォーマット登録、
  セッションビューUI（下記）、UDPブリッジサーバ。
  WindowsビルドはGitHub Actionsで確認する（このVMはLinuxでexeを作れない）。
- `tools/muse_daw.py` — ブリッジ用クライアントCLI（Python標準ライブラリのみ）。

## セッションビューUI

ダークテーマ（配色・意匠は自前）。トラックヘッダー（色帯・名前・VOL/PANスライダー・
M/Sトグル）、クリップスロット（空=「+」、クリップあり=色付き+名前+長さ、
再生中=明色+進行バー、発火待ち=白枠点滅）、シーン発火ボタン（右列）、
トラックごとの停止ボタン（最下行）、トランスポート（Play/Stop、テンポスライダー+
BPM表示、拍子・小節/拍位置、クオンタイズ選択）、+Track / +Sceneボタン。
クリップクリックで発火（停止中なら再生も開始）、空スロット/停止行クリックで停止、
右クリックでクリップ削除。ブリッジ経由の変更（トラック作成・名前・音量等）も
UIに自動反映される。

## Museブリッジ

アプリ起動中、**UDP 127.0.0.1:11412** でJSONコマンドを受ける
（Ableton用MuseBridgeの11411と衝突しないポート）。localhostのみ
（バインド先と送信元を両方チェック）。許可リスト方式で、未知コマンドはエラー。

リクエスト: `{"id": <任意>, "cmd": "<名前>", "args": {...}}`
返信: `{"id": <エコー>, "ok": true, "result": {...}}` /
`{"id": <エコー>, "ok": false, "error": "..."}`

| cmd | args | 備考 |
|---|---|---|
| `ping` | - | 疎通確認 |
| `get_state` | - | テンポ/再生状態/位置/シーン/トラック（音量・パン・M/S・色・再生中/発火待ちシーン・クリップとノート全部） |
| `play` / `stop` | - | stopは位置リセット |
| `set_tempo` | `bpm` | 20〜400にクランプ |
| `launch_clip` | `track`, `scene`, `quantise_beats`? | 既定クオンタイズ=1小節、0=即時 |
| `launch_scene` | `scene`, `quantise_beats`? | |
| `stop_clip` | `track`, `quantise_beats`? | |
| `stop_all_clips` | `quantise_beats`? | |
| `set_track` | `track`, `volume`? (0〜1.25), `pan`? (-1〜1), `mute`?, `solo`?, `armed`?, `name`?, `color`? (`#rrggbb`) | 指定した項目だけ変更 |
| `create_track` | `name`?, `is_midi`?, `color`?, `index`? | 返り値に新しいindex |
| `delete_track` | `track` | |
| `create_scene` | `name`?, `index`? | 全トラックに空スロットが増える |
| `delete_scene` | `scene` | |
| `create_clip` | `track`, `scene`, `name`?, `length_beats`?, `loop`?, `notes`? | スロットを置き換え |
| `add_notes` | `track`, `scene`, `notes`, `name`?/`length_beats`?/`loop`?, `replace`? | 空スロットならクリップ作成、あれば追記 |
| `delete_clip` | `track`, `scene` | |

ノート形式: `{"pitch": 60, "start": 0.0, "duration": 0.5, "velocity": 100}`
（start/durationは拍単位、velocityは0〜127でも0〜1でも可）。

使い方（DAWが動いているPC上で）:
```bat
python tools\muse_daw.py ping
python tools\muse_daw.py state
python tools\muse_daw.py notes 0 0 "36,0,0.5,110 36,1,0.5,100 43,2,0.5,100"
python tools\muse_daw.py launch-clip 0 0
python tools\muse_daw.py play
python tools\muse_daw.py tempo 128
python tools\muse_daw.py set-track 0 volume=0.7 pan=-0.2
```
注意: ブリッジはPCのlocalhostで待ち受ける。MuseのVMからは直接届かないので、
SSH等でPC上の `muse_daw.py` を叩く経路が別途必要。

## ビルド

### コアだけ（どこでも）
```sh
cmake -B build
cmake --build build
./build/test_core
./build/test_bridge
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
`.github/workflows/windows.yml` が windows-latest でビルドし、コアテストを回して
`NativeDaw.exe` をアーティファクトとして出す。PCにVSを入れなくても試せる。
リポジトリ: https://github.com/doublegdo11-jpg/native-daw

## 次のマイルストーン

1. Windows実機で起動し、デモクリップ発火とブリッジ（`muse_daw.py ping`）の確認
2. MIDI入力、ピアノロール簡易編集、プロジェクト保存/読込（JSON）
3. VST3スキャンとデバイスチェーンへの挿入（別プロセススキャン推奨）
4. アレンジメントビュー、オートメーション、オーディオクリップ再生/録音
