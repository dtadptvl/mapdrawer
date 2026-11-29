# Dota 2 Replay `MapLine` Investigation & Parser Evaluation

## 1. SteamTracking Protobuf Verification

Inspected live definitions in `SteamTracking/Protobufs/dota2/`:

- **`dota_commonmessages.proto`**:
  ```protobuf
  message CDOTAMsg_MapLine {
      optional int32 x = 1;
      optional int32 y = 2;
      optional bool initial = 3;
  }
  ```
- **`dota_clientmessages.proto`**:
  - `EDotaClientMessages.DOTA_CM_MapLine = 301`
  - `CDOTAClientMsg_MapLine { optional .CDOTAMsg_MapLine mapline = 1; }`
- **`dota_usermessages.proto`**:
  - `EDotaUserMessages.DOTA_UM_MapLine = 478`
  - `CDOTAUserMsg_MapLine { optional int32 player_id = 1 [default = -1]; optional .CDOTAMsg_MapLine mapline = 2; }`
- **`dota_broadcastmessages.proto`**: No `MapLine` message present.

## 2. Parser Evaluation

| Repository | Language | Status | Source 2 `DOTA_UM_MapLine (478)` Support | Selection Verdict |
|---|---|---|---|---|
| `skadistats/clarity` | Java | Active (commits Oct 2026) | Supported (`DotaS2UserMessages`) | **Supported** (Java 17 compatible) |
| `dotabuff/manta` | Go | Active (commits Oct 2026) | Supported (`case 478 // EDotaUserMessages_DOTA_UM_MapLine`) | **Supported** (reference wire framing) |
| `AliceStats/Alice` | C++ | Stale since 2015 | Source 1 only | **Rejected** (obsolete format) |
| `skadistats/smoke` | Python | Archived 2015 | Source 1 only | **Rejected** (archived Source 1 only) |

Because this workstation has Python 3 + Java 17 (without Gradle/Go on PATH), `extract_mapline.py` implements the exact `PBDEMS2\0` + Snappy + `readUBitVar` bitstream + Protobuf wire decoding verified against `manta`/`SteamTracking` with **zero third-party runtime dependencies**, while leaving Clarity Java integration trivial:

```java
// Minimal skadistats/clarity 3.x listener snippet for cross-verification:
@OnMessage(DOTAUserMessages.CDOTAUserMsg_MapLine.class)
public void onMapLine(Context ctx, DOTAUserMessages.CDOTAUserMsg_MapLine msg) {
    var ml = msg.getMapline();
    System.out.printf("%d,%d,%d,%d,%b%n",
        ctx.getTick(), msg.getPlayerId(), ml.getX(), ml.getY(), ml.getInitial());
}
```

## 3. Empirical Test Against Real Local Dota 2 Replays

Scanned all local `.dem` replays in `E:\SteamLibrary\steamapps\common\dota 2 beta\game\dota\replays`:

- **`9108447355.dem`** (`Valve Dota 2 Singapore Server`, `build 10982`, `playback_ticks = 107498`, `playback_time = 3583.27s` = `30.00 Hz`, outer packet frames = `53749` = `15.00 Hz` / 2 ticks per SourceTV packet):
  - **`CDOTAUserMsg_MapLine` (`478`) count = `89`!**
  - Messages observed across 4 distinct players (`player_id = 0, 4, 5, 9`), including both `initial=True` and `initial=False`.
  - Multiple `MapLine` messages frequently arrive within the **same SourceTV demo tick** (`dt_ticks = 0` bursts of 2–3 messages at e.g. tick `14870`, `14872`, `14878`, `74266`).
  - Minimal non-zero coordinate deltas differ per player (`~72.86` map units for `pid=5, 9`, `~54.5` for `pid=0`, `48.0` for `pid=4`), confirming coordinates quantize directly to **player screen minimap pixels**.
- **`auto-2026*.dem` (4 local/lobby demos)**: `DOTA_UM_MapLine` count was `0` (either no minimap drawing occurred or auto-recorded local demos did not emit MapLine packets).
- **Important Methodological Limitation**: SourceTV frames aggregate at `15 Hz` (`2 ticks = 66.67 ms`) and replays can contain same-tick bursts (`dt = 0`); therefore **replay tick spacing must NEVER be assumed equal to client sampling frequency**, and `visual_compare.py` remains essential whenever local lobby demos omit `MapLine`.
