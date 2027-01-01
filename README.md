# Camera-data-transfer

A C++ project to simulate and visualize Time-of-Flight (ToF) image data, including mock SpaceWire packet handling and GUI visualization.

## Build Instructions

1. Install CMake (>=3.10) and a C++17 compiler (GCC, Clang, or MSVC).
2. Clone the repository and run:

```sh
mkdir build
cd build
cmake ..
cmake --build .
ctest --output-on-failure
```

3. Run the executable:

```sh
./ToFSimulator
```

With no flags, the simulator keeps the original demo: it generates a synthetic 64x64 ToF frame, writes `tof_image.ppm`, and attempts to load `fragment.ply`.

## SpaceWire Link Lab

`--link-sim` packetizes a ToF frame into SpaceWire-style packets, sends them across a seeded lossy link, and rebuilds the image on the receiver.

Each packet has a header (logical address, frame id, sequence number, total count, payload length) and a CRC-8 trailer using the SpaceWire RMAP polynomial. The link can inject bit errors, drop packets, and reorder arrivals. The receiver checks every CRC and, unless `--no-arq` is set, requests only missing or corrupt packets (selective ARQ).

Packets are queued through the mock STAR-API (`transmitPacket` / `receiveQueuedPacket`).

```sh
./ToFSimulator --link-sim
./ToFSimulator --link-sim --ber 1e-4 --drop 0.05 --reorder 0.2 --seed 7 --link-mbps 200
./ToFSimulator --link-sim --drop 0.3 --seed 3 --no-arq
```

| Flag | Meaning | Default in `--link-sim` |
| --- | --- | --- |
| `--ber X` | Bit error rate | `1e-5` |
| `--drop X` | Packet drop probability | `0.02` |
| `--reorder X` | Packet reorder probability | `0.10` |
| `--seed N` | RNG seed | `1` |
| `--link-mbps N` | Link rate used for the transfer-time estimate | `200` |
| `--no-arq` | Disable selective retransmission | ARQ on |

The mode writes `received_frame.ppm`. Pixels that were lost or never recovered are magenta. It also prints a stats table:

```
=== SpaceWire Link Lab stats ===
BER                     0.000010
Drop rate               0.020000
Reorder rate            0.100000
Seed                    1
Link rate (Mbit/s)      200.000
ARQ                     on
Max retries             8
--------------------------------
Packets sent            34
Packets corrupted       1
Packets dropped         1
Packets retransmitted   2
Packets received good   32
Bytes transmitted       9044
Payload delivered       8192
Lost pixels             0 / 4096
Goodput (Mbit/s)        181.159
Goodput ratio           0.906
Transfer time (ms)      0.362
Frame complete          yes
```

Goodput is recovered payload bits divided by the estimated transfer time. Transfer time is total transmitted bits divided by the configured link rate.

## Tests

CTest runs `test_spacewire_link`, which checks:

- the RMAP CRC-8 known vector (`01 02 03 04 05 06 07 08` → `0xB0`)
- packetize then reassemble with no errors returns the exact frame
- the same seed produces the same result
- ARQ with moderate BER recovers the frame exactly
- `--no-arq` with drops detects and counts loss

## Next Steps
- Build GUI for visualization
- Add 3D visualization capabilities
- Create an interactive viewer for both 2D and 3D data
