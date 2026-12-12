# Frame and sequence format v1

## Canonical display representation

Rows run left to right, top to bottom. The native reference is320×240,
RGB565, big-endian bytes per pixel: red5, green6, blue5. Each frame has153,600
bytes. Host integer endianness never defines display byte order. The panel's
RGB/BGR setting is a separately identified driver configuration.

| Runtime format ID | Representation | Contract |
|---:|---|---|
|1|RGB565_BE|Canonical, ready for the selected LCD wire ordering|
|2|INDEX8|One exact palette index/pixel;256 big-endian RGB565 entries|
|3|RGB565_LE|Explicit conversion input; byte-swap before comparison/display|

The512-byte palette is an immutable identified asset. Exact indexing is admitted
only when every RGB565 reference colour is represented. The corpus contains
authentic exact INDEX8 frames and photographic frames with too many colours;
the latter are never silently quantized and called exact. RGB332, reduced
palettes, dithering and reduced resolution belong to independently labelled
lossy comparisons.

## Runtime metadata is not a packed wire structure

`runtime/graphics/include/gfx_contract.h` defines scene, palette and cancellation
generations; sequence frame index; dimensions; stride; decoded extent; intended
timestamp; reference CRC32; pixel format and codec. It validates arithmetic in
64 bits. The C structure must never be memcpy-serialized: padding/ABI differ.
Existing ESPL packets retain their explicit little-endian field encoders.

A frame's CRC is for its specified representation. Its final canonical display
SHA-256 is separately recorded in the corpus. INDEX8 equality requires the
palette identity as well as the index bytes. Width, height and stride are part
of the identity; equal byte counts alone are insufficient.

## Corpus manifest

`espluster.graphics.corpus.v1` JSON references content-addressed assets. Every
clip declares stable ID, generator/source pins, native dimensions, source class,
scene identity, palette identity, count, frame rate, duration and permitted
quality losses. Each frame records index, intended timestamp, display-byte
SHA-256, CRC32, extent, and camera pose where applicable. Authentic captures also
record native sample count, collision/body-clear check and host render timing.
Camera values are the actual values supplied to the pinned renderer.

Asset names are SHA-256 plus an explicit representation suffix. Generators check
existing content before reusing a path. Identical assets can be shared between
clips; they remain distinct sequence positions with their own timestamps.
Every authentic frame is independently rendered. There is no frame interpolation
or duplicate-based inflation of nominal FPS. Full rotations may legitimately
repeat a view; the manifest records equality rather than hiding it.

The report checkpoint `7573580ba0296506f0e0ddccf39cabaf5da3944b` supplies the
existing native sampling adapter around scalar renderer checkpoint
`1e579c617395fd44cb869ee819696d10527cc40b`. This selection is explicit because
the original scalar default reduces the sampling resolution in some scenes.

## Codec IDs and recovery

| ID | Byte codec | Decoder status |
|---:|---|---|
|0|Raw|Implemented C/Python|
|1|RLE8|Implemented; a run is a count and one byte|
|2|RLE16|Implemented; word/pixel-oriented runs|
|3|PackBits|Implemented literal/run encoding|
|4|LZ4 block|Implemented C decoder and host encoder; independent interop checked|
|5|XOR then PackBits|Implemented; requires the verified preceding same-generation frame|

Codecs preserve opaque bytes and do not choose the colour format. Encoded length,
exact decoded length and integrity values are carried by the containing
catalogue. No decoder reads beyond either advertised extent. Destination data
is unpublished on any error, including a valid prefix followed by trailing junk.
Aliasing between source, destination and previous-frame storage is rejected.

Temporal state carries scene/palette/cancellation generations, frame index,
decoded size and prior CRC. A gap, corruption, wrong base CRC, bad generation or
decode failure invalidates the dependency chain. Only an independently decoded
keyframe may recover it. A reused or DMA-borrowed previous frame must remain
owned until all consumers actually retire. Keyframe frequency is a recorded
experiment parameter, not an implicit decoder assumption.

## Packaged immutable storage

The flash appliance generator writes an opaque concatenated data bank plus
`espluster.graphics.flash-assets.v1` JSON catalogue. Each palette and compressed
frame has an explicit offset/extent; entries include codec, representation,
decoded CRC, display SHA-256 and intended timestamp. The entire bank has both
SHA-256 and CRC32. There is no new appliance RPC: the existing bounded FR_READ
and integrity operations access that resident bank.

The CYD embedding helper produces C assets and a companion identity record from
the same corpus. Its small on-device fixture is deliberately resource bounded;
cycling three distinct frames is not equivalent to a multi-second camera
sequence. The full native corpus remains independently regenerable on desktop.

## Resident publication and limits

The local frame store's `gr_frame_handle` explicitly carries the existing fabric
object ID/generation, bank ID/epoch and owner/client epoch. Bare fabric handles
remain scoped by the wire envelope and are not accepted as local frame handles.
Borrow tickets additionally retain their frame identity; sequence tickets retain
their first frame's identity. Reinitialising a store therefore cannot make an
old completion, read or free apply to a new frame with coincidentally reused
object/ticket counters. Uploads are append-only with exact duplicate-block acceptance.
Publication seals a complete object, checks its stored CRC in bounded960-byte
quanta and exposes it only after success. The encoded RG01 service independently
provides whole-object CRC publication as operation20.

For compressed or indexed storage, this publication proves the stored bytes'
integrity and immutability. The decoder/palette expansion must separately check
the normative RGB565 display reference before claiming exact displayed output.

The inherited bank has32 live objects. The initial local sequence wrapper has
four sequence slots and at most32 frame handles per sequence, eight display
loans and no dynamic metadata allocation. A five-second60 FPS clip cannot use
one object per frame in this wrapper. Packaged clip banks, explicit paging and
future sequence segmentation are the route to longer playback; they are not
already a transparent300-frame resident sequence service. The scheduler has a
separate512-job capacity and does not remove memory admission limits.
