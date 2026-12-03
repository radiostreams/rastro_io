# Test data

`ska_low_visibility_subset.ms` is a small, self-contained MeasurementSet v2
used by `rastro_format_roundtrip_test` to validate that the MSv2, MSv4 and
UVH5 writers/readers preserve the visibility content of a real observation.

## Provenance

It is a rectangular sub-grid extracted from the SKA-Low processing set
`/data/ska/ska-sdp/pb-low68s_notec_mild_rescaled_small-20000101-00000/visibility.scan-400.ms`:

| property        | value                                              |
|-----------------|----------------------------------------------------|
| integrations    | 3 (`TIME` of the first 3 integrations)             |
| baselines       | 50 (`ANTENNA1 == 0`, `1 <= ANTENNA2 <= 50`)        |
| antennas        | 68                                                 |
| channels        | 416                                                |
| correlations    | 4 (`XX`, `XY`, `YX`, `YY`)                         |
| rows            | 150                                                |
| size on disk    | ~4.5 MiB                                           |

The rows were selected with `casacore` (python-casacore) and the resulting
table was rewritten with the project's own writer to compact the casacore
tiling:

```bash
rastro convert --to-format=msv2 selection.ms test_data/ska_low_visibility_subset.ms
```

The extraction is deterministic: the first three integrations and the first
fifty baselines of the observation.
