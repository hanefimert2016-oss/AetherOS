# Build 72: fragmented AVC foundation

Repairs the Build71 host URL test link failure and the freestanding codec build recipe (Python invokes the compiler with argv rather than Make/shell interpolation). No dependency on k_strcmp in the HTTP parser.

Falcon Media now accepts a restricted, unencrypted fragmented MP4 with a single Baseline AVC video track: initialization moov/mvex/trex, contiguous tfdt timestamps, moof-relative tfhd/trun sample metadata and actual NAL bounds inside adjacent mdat boxes. Existing isolated decoding is reused. Limits are 320x180, 1–24 fps, constant frame rate and 4096 samples. Rejects unsupported flags, nonzero CTS offsets, encryption metadata and invalid sample ranges. CI generates two real fMP4 fragments and decodes all sixteen frames, testing bad offsets and timestamps. This is complete-file playback, not incremental network buffering or MSE SourceBuffer, and audio is not synchronized yet.

References: https://www.w3.org/TR/mse-byte-stream-format-isobmff/ and https://developers.google.com/youtube/iframe_api_reference . Full YouTube player remains unsupported: native persistent JS context, DOM/events, HTTPS fetch and CORS, postMessage, HTMLMediaElement, MediaSource/SourceBuffer and A/V synchronization remain necessary. No special extraction of YouTube media URLs, no external proxy or Chromium. UI redesign deferred.
