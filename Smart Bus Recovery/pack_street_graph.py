"""Pack the generated street graph into the C bridge's Int32 layout."""

import gzip
import json
import math
import struct
import sys
from pathlib import Path


def pack_street_graph(source, output):
    with gzip.open(source, "rt", encoding="utf-8") as stream:
        graph = json.load(stream)
    nodes, edges = graph["nodes"], graph["edges"]
    buffer = bytearray(12 + len(nodes) * 8 + len(edges) * 20)
    struct.pack_into("<4sII", buffer, 0, b"BRG1", len(nodes), len(edges))
    offset = 12
    for latitude, longitude in nodes:
        struct.pack_into("<ii", buffer, offset,
                         math.floor(latitude * 1_000_000 + .5),
                         math.floor(longitude * 1_000_000 + .5))
        offset += 8
    for edge in edges:
        struct.pack_into("<5i", buffer, offset, *edge[:5])
        offset += 20
    output.write_bytes(gzip.compress(buffer, compresslevel=6, mtime=0))


if __name__ == "__main__":
    pack_street_graph(*(Path(argument) for argument in sys.argv[1:]))
