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
- `src/core/MemScan.h/.cpp` — メモリ走査シンセのDSPコア（下記MemScan）。
  JUCE非依存、テスト通過済み（free-run RMS 0.1277、停止時無音、
  MIDIトリガー、侵食→復元、決定性）。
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
| `scan_plugins` | - | VST3フォルダをスキャン（標準パス+exeと同じフォルダ）。時間がかかる場合あり |
| `list_plugins` | - | スキャン済みプラグイン一覧 |
| `load_plugin` | `track`, `name`（または`id`/`path`） | トラックのデバイスチェーン末尾に挿入。未スキャンなら自動スキャン |
| `remove_plugin` | `track`, `device` | デバイス削除 |
| `set_plugin_bypass` | `track`, `device`, `bypassed` | |
| `get_plugin_params` | `track`, `device` | パラメータ一覧（index/name/value 0..1/text） |
| `set_plugin_param` | `track`, `device`, `param`（indexか名前の一部）, `value`（0..1） | |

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
python tools\muse_daw.py scan-plugins
python tools\muse_daw.py load-plugin 0 MemScan
python tools\muse_daw.py set-param 0 0 erosion 0.8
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
./build/test_memscan
```

### Windows exe（ユーザーのPC）
前提: Visual Studio 2022（「C++によるデスクトップ開発」ワークロード）、CMake、Git。
```bat
cmake -B build -DDAW_BUILD_APP=ON -A x64
cmake --build build --config Release
build\NativeDawApp_artefacts\Release\NativeDaw.exe
build\MemScanPlugin_artefacts\Release\VST3\MemScan.vst3
```
初回はJUCEをFetchContentで取得するのでネット接続が必要。

### Windows exe（GitHub Actions）
このフォルダをGitHubリポジトリにpushすると
`.github/workflows/windows.yml` が windows-latest でビルドし、コアテストを回して
`NativeDaw.exe` と `MemScan.vst3` を並べたアーティファクトとして出す。
PCにVSを入れなくても試せる。
リポジトリ: https://github.com/doublegdo11-jpg/native-daw

## VST3ホスティング

トラックヘッダーの **FXボタン**から「Scan VST3 plugins」→プラグイン名で
チェーン末尾に挿入。挿入済みデバイスは同じメニューからエディタ表示/
バイパス/削除。ブリッジからも同じことができる（上表）。

- スキャン対象: VST3標準パス（`C:\Program Files\Common Files\VST3` 等）
  + exeと同じフォルダとその `VST3` サブフォルダ。アーティファクトの
  zipを解凍したフォルダに `MemScan.vst3` が並んでいればそのまま見つかる。
  スキャン結果は `%APPDATA%\NativeDaw\pluginlist.xml` に保存され次回も使える。
- 音の流れ: クリップのMIDIはチェーンへ送られる。楽器プラグインは
  内蔵シンセの音を置き換え、エフェクトは前段の音を処理する。
  トランスポート状態（再生/テンポ/位置）はplayheadでプラグインに渡る。
- 割り切り: 同一プロセス内ホスティング（プラグインが落ちるとDAWも落ちる。
  スキャンはJUCEのdead-man's-pedalで前回落ちたプラグインを避ける）、
  レイテンシ補正（PDC）なし、スキャン/ロード中は音が止まる、
  ステレオ前提。別プロセス化とPDCは後段。

## MemScan（AI製VST3プラグイン）

4096バイトの仮想メモリを走査して音を生成するシンセ。アドレスが
周波数を決め（音階割り当てなし）、バイト値がゲート/音量/パン/ポインタ
跳躍を決める。NativeDawでもAbleton Liveでも読み込める。

- パラメータ: Scan Rate（0.5〜32Hz）、Density、Erosion（メモリ侵食。
  0に戻すと復元）、Chirichiri（チリチリ質感）、Punch（アタック強調+
  サステイン短縮）、Gain、Free Run。
- Free Run ON: ホストのトランスポート再生中だけ走査が進む。
  MIDIノートはメモリを叩く（ノート音高のバースト+走査1ステップ、
  ポインタが音高分跳ぶ）。停止中でもノートで鳴る。
- エディタ: 64x64メモリ地図+走査ポインタ、スライダー7個。
- Abletonで試す場合: `MemScan.vst3` を
  `C:\Program Files\Common Files\VST3` にコピー（要管理者権限）するか、
  Liveの環境設定でVST3カスタムフォルダに解凍フォルダを指定し、
  再スキャンしてMIDIトラックに挿す。

## 次のマイルストーン

1. Windows実機でMemScan挿入・発音と、Abletonでの読み込み確認
2. MIDI入力、ピアノロール簡易編集、プロジェクト保存/読込（JSON、
   デバイス状態の保存含む）
3. 別プロセススキャン/ホスティング、PDC
4. アレンジメントビュー、オートメーション、オーディオクリップ再生/録音
