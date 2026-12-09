# Matched guest / Vulkan presentation pixel probe

This diagnostic is opt-in and captures one explicitly selected native frame. It does not change rendering, tone mapping, or color-space selection.

## Enable the capture

In the app's writable data directory, edit `args.txt` and add:

```text
--vulkan_presenter_probe_guest_output_pixels=true
--vulkan_presenter_probe_swapchain_pixels=true
```

Edit `env.txt` and add:

```text
REX_FRAME_PIXEL_PROBE_RUN=1
REX_FRAME_PIXEL_PROBE_SEQUENCE=1
REX_FRAME_PIXEL_PROBE_FRAME=next
REX_FRAME_PIXEL_PROBE_REGION=0.25,0.25,0.75,0.75
```

`FRAME=next` selects the next successfully submitted native frame exactly once. To select a known frame instead, replace `next` with its decimal submitted-frame number. The region is normalized guest-image coordinates in left,top,right,bottom order; values must be within 0..1 and define a non-empty rectangle. Use a new nonzero run and source-sequence value for each capture run.

Restart the game after changing either file. The Android activity exports the output paths before loading native code; `env.txt` may override them.

## Output

Files are written under the app's external-files directory:

- `diagnostics/guest-r<RUN>-f<FRAME>-s<SEQUENCE>.rgba` — full-resolution guest-output image, four bytes per pixel (R, G, B, X).
- The matching `.rgba.json` — dimensions, stride, byte count, image/version identity, and checksum.
- `diagnostics/frame_pixel_probe/swap-r<RUN>-f<FRAME>-s<SEQUENCE>-e<EPOCH>-p<SUBMISSION>.bin` — 16×16 swapchain sample for the same selected region.
- The matching swapchain `.json` — swapchain format, extent, sample rectangle, effect chain, submission identity, and checksum.

The guest and swapchain artifacts must have the same run, frame, and source-sequence values before comparing them. The swapchain file is a GPU-completed pre-presentation sample; it does not prove physical headset-panel scanout. If the logs report `identity-rejected`, `unavailable`, or a missing pair, do not compare unmatched captures.

## Access on Quest

The default Android application ID is `com.libertyrecomp`. The directory is normally:

```text
Android/data/com.libertyrecomp/files/diagnostics/
```

The exact absolute path is reported by the app's external-files location in its launch logs. No shared-storage permission is needed to write there.
