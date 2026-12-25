#!/usr/bin/env python3
"""Muse -> NativeDaw client for the Muse bridge (UDP/JSON, 127.0.0.1:11412).

Usage:
  python muse_daw.py ping
  python muse_daw.py state
  python muse_daw.py play | stop | stop-all
  python muse_daw.py tempo 128
  python muse_daw.py launch-clip TRACK SCENE [QUANTISE_BEATS]
  python muse_daw.py launch-scene SCENE [QUANTISE_BEATS]
  python muse_daw.py stop-clip TRACK
  python muse_daw.py set-track TRACK volume=0.8 pan=-0.2 mute=0 solo=1 name=Bass color=#3fa7d6
  python muse_daw.py create-track [NAME]
  python muse_daw.py delete-track TRACK
  python muse_daw.py create-scene [NAME]
  python muse_daw.py delete-scene SCENE
  python muse_daw.py create-clip TRACK SCENE [LENGTH_BEATS] [NAME]
  python muse_daw.py notes TRACK SCENE "60,0,0.5,100 64,0.5,0.5,90"
      note format: pitch,start_beats[,duration_beats[,velocity 0-127 or 0-1]]
      creates the clip if the slot is empty; appends otherwise
  python muse_daw.py delete-clip TRACK SCENE
  python muse_daw.py scan-plugins          (scan VST3 folders; may take a while)
  python muse_daw.py plugins               (list scanned plugins)
  python muse_daw.py load-plugin TRACK NAME   (e.g. load-plugin 0 MemScan)
  python muse_daw.py remove-plugin TRACK DEVICE
  python muse_daw.py bypass-plugin TRACK DEVICE 0|1
  python muse_daw.py plugin-params TRACK DEVICE
  python muse_daw.py set-param TRACK DEVICE PARAM VALUE_0_TO_1
      PARAM is an index or a name fragment, e.g. set-param 0 0 erosion 0.8
  python muse_daw.py raw '{"cmd":"get_state","args":{}}'

Standard library only. Port override: MUSE_DAW_PORT env var.
Note: the DAW listens on its own PC's localhost. From another machine
(e.g. the Muse VM) run this on the PC itself, e.g. over SSH.
"""
import json
import os
import socket
import sys

HOST = "127.0.0.1"
PORT = int(os.environ.get("MUSE_DAW_PORT", "11412"))


def call(cmd, args=None, timeout=3.0):
    req = {"id": 1, "cmd": cmd, "args": args or {}}
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.settimeout(timeout)
    try:
        sock.sendto(json.dumps(req).encode("utf-8"), (HOST, PORT))
        data, _ = sock.recvfrom(65535)
    except socket.timeout:
        raise SystemExit(
            "No reply from NativeDaw. Is the app running? "
            "It listens on UDP 127.0.0.1:%d." % PORT)
    except OSError as e:
        raise SystemExit("UDP send failed (%s). Run this on the PC "
                         "where NativeDaw is running." % e)
    finally:
        sock.close()
    resp = json.loads(data.decode("utf-8"))
    if not resp.get("ok"):
        raise SystemExit("NativeDaw error: %s" % resp.get("error"))
    return resp["result"]


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    cmd, rest = argv[0], argv[1:]
    if cmd == "ping":
        out = call("ping")
    elif cmd == "state":
        out = call("get_state")
    elif cmd in ("play", "stop"):
        out = call(cmd)
    elif cmd == "stop-all":
        out = call("stop_all_clips")
    elif cmd == "tempo":
        out = call("set_tempo", {"bpm": float(rest[0])})
    elif cmd == "launch-clip":
        args = {"track": int(rest[0]), "scene": int(rest[1])}
        if len(rest) > 2:
            args["quantise_beats"] = float(rest[2])
        out = call("launch_clip", args)
    elif cmd == "launch-scene":
        args = {"scene": int(rest[0])}
        if len(rest) > 1:
            args["quantise_beats"] = float(rest[1])
        out = call("launch_scene", args)
    elif cmd == "stop-clip":
        out = call("stop_clip", {"track": int(rest[0])})
    elif cmd == "set-track":
        args = {"track": int(rest[0])}
        for pair in rest[1:]:
            key, _, val = pair.partition("=")
            if key in ("volume", "pan"):
                args[key] = float(val)
            elif key in ("name", "color"):
                args[key] = val
            else:
                args[key] = bool(int(val))
        out = call("set_track", args)
    elif cmd == "create-track":
        out = call("create_track", {"name": rest[0]} if rest else {})
    elif cmd == "delete-track":
        out = call("delete_track", {"track": int(rest[0])})
    elif cmd == "create-scene":
        out = call("create_scene", {"name": rest[0]} if rest else {})
    elif cmd == "delete-scene":
        out = call("delete_scene", {"scene": int(rest[0])})
    elif cmd == "create-clip":
        args = {"track": int(rest[0]), "scene": int(rest[1])}
        if len(rest) > 2:
            args["length_beats"] = float(rest[2])
        if len(rest) > 3:
            args["name"] = rest[3]
        out = call("create_clip", args)
    elif cmd == "notes":
        notes = []
        for token in rest[2].split():
            parts = [float(p) for p in token.split(",")]
            note = {"pitch": int(parts[0]), "start": parts[1]}
            if len(parts) > 2:
                note["duration"] = parts[2]
            if len(parts) > 3:
                note["velocity"] = parts[3]
            notes.append(note)
        out = call("add_notes", {"track": int(rest[0]),
                                 "scene": int(rest[1]), "notes": notes})
    elif cmd == "delete-clip":
        out = call("delete_clip", {"track": int(rest[0]), "scene": int(rest[1])})
    elif cmd == "scan-plugins":
        out = call("scan_plugins", timeout=180.0)
    elif cmd == "plugins":
        out = call("list_plugins")
    elif cmd == "load-plugin":
        out = call("load_plugin", {"track": int(rest[0]),
                                   "name": " ".join(rest[1:])},
                   timeout=60.0)
    elif cmd == "remove-plugin":
        out = call("remove_plugin", {"track": int(rest[0]),
                                     "device": int(rest[1])})
    elif cmd == "bypass-plugin":
        out = call("set_plugin_bypass", {"track": int(rest[0]),
                                         "device": int(rest[1]),
                                         "bypassed": bool(int(rest[2]))})
    elif cmd == "plugin-params":
        out = call("get_plugin_params", {"track": int(rest[0]),
                                         "device": int(rest[1])})
    elif cmd == "set-param":
        param = int(rest[2]) if rest[2].isdigit() else rest[2]
        out = call("set_plugin_param", {"track": int(rest[0]),
                                        "device": int(rest[1]),
                                        "param": param,
                                        "value": float(rest[3])})
    elif cmd == "raw":
        req = json.loads(rest[0])
        out = call(req["cmd"], req.get("args"))
    else:
        print(__doc__)
        return 2
    print(json.dumps(out, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
