# Credits and licences

## HackiOS (OOSEX GANG)

Much of the GPU, display, audio, Wi-Fi glue and sandbox work here started from **HackiOS**, which
boots XNU and the iOS 16.5 user space on the POCO X5 Pro (redwood):

- kernel: <https://github.com/oosexgang/hackios-xnu-kernel> — Apple Public Source License 2.0
- user space: <https://github.com/oosexgang/hackios-xnu-userland> — MIT License, Copyright (c) 2026 OOSEX GANG

Until HackiOS published its source (2026-10-22) these parts were kept in a private tree; they are
now here, with our changes for the Redmi Note 12 4G (topaz, SM6225 / Adreno 610) and, from patch 0960 on,
the Redmi Note 5 Pro (whyred, SDM636). The whyred patches reuse the audio, Wi-Fi glue, sandbox and
`kern.exec_inject` parts. The GPU parts are not in use on whyred yet.

### Kernel patches derived from HackiOS (APSL 2.0)

`xnu/patches/0900-*` and `0901-*` … `0947-*` contain, adapted and modified for topaz:
`RedwoodGPU.cpp` (msm-style GPU client), the `MiniIOMobileFramebuffer` presentation ideas
(SwapEnd handed to a presenter thread, vsync notification layout), `redwood_apple80211` /
`redwood_sta` / `redwood_net` (Apple80211 for wifid), the `/dev/redwood-audio` interface, the
minisandbox container path, and `kern.exec_inject`. Like XNU itself, these files are under the
APSL 2.0; every patch records what we changed in its commit message.

### User space derived from HackiOS (MIT)

`userland/gpu/eagl.c`, `userland/gpu/gl_osmesa.c`, `userland/gpu/inject.c`, `userland/gpu/mkeagl.py`, `userland/gpu/eagl_slots.txt`,
`userland/mesa/*` (freedreno Darwin patches, `redwood-drm`) and `userland/audio/*`
(the RedwoodAudio HAL plug-in) are based on HackiOS user space:

```
MIT License

Copyright (c) 2026 OOSEX GANG

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## ios-topaz (damjankakak3, MakrSas)

<https://github.com/MakrSas/ios-topaz>: the Redmi Note 12 4G port this tree forks. Its own work
(patches 0080-0152, `shim/`, its changes to `tools/`) carries no license file yet. It stays the
authors' and is not under this repository's MIT License until they add one.

## whyred (Mohammad Obeid)

`whyred/` and the whyred changes to `userland/`: MIT License, see [LICENSE](LICENSE). The whyred
kernel patches (0960 and later) are XNU patches and stay under the APSL 2.0. ios-sailfish
(joranv1, no license) gave ideas only, such as cached GPU buffers with written-page flushes. No code
was copied from it.

## Others

- **ios-sweet** (dipa-studio): the XNU port this tree is built on. MIT License, Copyright (c) 2026
  dipa-studio. Its XNU patches (0001-0079) are under the APSL 2.0 like XNU.
- **Mesa / freedreno**: the OpenGL ES driver for the Adreno.
- **blacktop/darwin-xnu-build**: the XNU build scripts.
