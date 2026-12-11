# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0
"""Writes the MCAP fixtures of the trace player tests with ASAM's own OSI trace writer, so that Vecosim's MCAP reader
is tested against files it did not write itself.

Needs the Python packages asam-osi-utilities (0.4.0) and OSI's Python classes, which can be generated from the OSI
submodule with protoc (the folder osi3 with the *_pb2.py files on the PYTHONPATH):

    pip install asam-osi-utilities==0.4.0
    python3 tests/data/mcap/generate_fixtures.py tests/data/mcap

Every file holds SensorView messages with the timestamps 10.0, 10.1, ..., 10.4 s whose host vehicle id is the
message number 1 to 5; sv_gt_zstd.mcap also has a GroundTruth channel with the timestamps 10.0 and 10.2 s.
"""

import sys
from pathlib import Path

from osi3.osi_groundtruth_pb2 import GroundTruth
from osi3.osi_sensorview_pb2 import SensorView
from osi_utilities.tracefile.writers.multi import MultiTraceWriter

SENSOR_VIEW_TOPIC = "Esmini.OSMPSensorViewOut"
GROUND_TRUTH_TOPIC = "Esmini.OSMPGroundTruth"
CHANNEL_METADATA = {
    "net.asam.osi.trace.channel.osi_version": "3.8.0",
    "net.asam.osi.trace.channel.protobuf_version": "3.21.12",
}


def set_header(message, tenths: int) -> None:
    message.version.version_major = 3
    message.version.version_minor = 8
    message.timestamp.seconds = 10 + tenths // 10
    message.timestamp.nanos = (tenths % 10) * 100_000_000


def sensor_view(number: int) -> SensorView:
    view = SensorView()
    set_header(view, number - 1)
    view.host_vehicle_id.value = number
    return view


def ground_truth(tenths: int) -> GroundTruth:
    truth = GroundTruth()
    set_header(truth, tenths)
    truth.host_vehicle_id.value = 100 + tenths
    return truth


def write(path: Path, compression: str, with_ground_truth: bool) -> None:
    writer = MultiTraceWriter()
    if not writer.open(path, compression=compression):
        raise RuntimeError(f"cannot open {path}")
    writer.add_channel(SENSOR_VIEW_TOPIC, SensorView, dict(CHANNEL_METADATA))
    if with_ground_truth:
        writer.add_channel(GROUND_TRUTH_TOPIC, GroundTruth, dict(CHANNEL_METADATA))
    for number in range(1, 6):
        writer.write_message(sensor_view(number), SENSOR_VIEW_TOPIC)
        if with_ground_truth and number in (1, 3):
            writer.write_message(ground_truth(number - 1), GROUND_TRUTH_TOPIC)
    writer.close()


def main() -> None:
    folder = Path(sys.argv[1])
    write(folder / "sv_gt_zstd.mcap", "zstd", True)
    write(folder / "sv_lz4.mcap", "lz4", False)
    write(folder / "sv_none.mcap", "none", False)


if __name__ == "__main__":
    main()
