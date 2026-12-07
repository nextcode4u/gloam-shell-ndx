# stb_image provenance

Based on stb_image.h from nothings/stb at 1da9ade1e66195252114f5da497f244704a6c58d (stb_image 2.34). Full MIT/public-domain notices are retained in the header. This build enables JPEG and fixed-output zlib decoding, disables stdio/HDR/linear conversion, and bounds image dimensions. The authored wrapper in arm9/source/image_decode.c
limits ordinary images to 512 pixels and samples embedded baseline JPEGs up to
768 pixels directly from the decoded component planes. Splash frames use the fixed-output zlib API with an exact size limit and an additional Adler checksum check; this requires no changes to the upstream decoder.

Local changes (8 November 2026): optional STBI_JPEG_PROGRESS and
STBI_JPEG_CANCELLED callbacks in baseline/progressive entropy block decoding,
plus progress checkpoints during progressive finishing and output rows. The
macros default to no-ops/false. They do not change pixels or format limits;
cancellation uses the decoder's existing failure cleanup. The callbacks are
provided by arm9/source/image_job.c and enabled only while its context runs.
The header is therefore no longer an unmodified upstream copy.

The standalone LICENSE reproduces the complete dual-license block from the
header unchanged, so binary-package notices include its MIT/Unlicense terms.

The 2.32 refresh retains the cooperative JPEG hooks on the new decoder. Other
image formats remain disabled; newer APIs do not expand the supported formats.
