# Linked BlocksDS notices

Copied without modification from BlocksDS 2.1.0
`libs/libnds/licenses/LICENSE` and `LICENSE.FatFs`. These retain the SDK's
libnds and filesystem notices alongside the linked ROM. The existing ARM7
and modified SD driver notices remain in `arm7/COPYING` and
`third_party/libnds/LICENSE`. Toolchain provenance is in
`docs/development/TOOLCHAIN.md`. These dependency terms are separate from
the original Gloam code's GPL-3.0-or-later license.

The SDK CRT license texts are copied unchanged from `sys/crts/`. Covered CRT
source is available from https://codeberg.org/blocksds/sdk/src/commit/072758412e1eda29300063d858d97a41d0e3c648/sys/crts
and is an external SDK build dependency. Picolibc and GCC runtime notices below
come from the primary sources linked by the SDK license guide. They are full
notice collections; they do not identify every object in the locally built C
runtime or replace individual upstream notices. Downloaded on 2026-11-08.

- `picolibc-COPYING`: https://codeberg.org/WonderfulToolchain/wf-picolibc/src/commit/770d868896622d726129fa99168d5d20160d0f55/COPYING.picolibc; SHA-256 `552f9ae0e5717d3a0c28ff24db792971d1047d771992e40ea4d19b3d0042d78b`. This is the exact source revision identified by installed Wonderful package `1.8.13.r26367.770d86889-1`; the previous archived GitHub-mirror notice was superseded during the distribution audit.
- `gcc-COPYING.RUNTIME`: https://raw.githubusercontent.com/gcc-mirror/gcc/master/COPYING.RUNTIME; SHA-256 `9d6b43ce4d8de0c878bf16b54d8e7a10d9bd42b75178153e3af6a815bdc90f74`.

The optional Slot-1 helper Makefiles also list Maxmod and DSWifi. Full notices
from installed BlocksDS 2.1.0 are retained as `maxmod-COPYING` (ISC),
`dswifi-COPYING` (MIT), `dswifi-COPYING.lwip` (BSD-3-Clause), and
`dswifi-COPYING.mbedtls` (Apache-2.0 OR GPL-2.0-or-later). Sources:
https://codeberg.org/blocksds/maxmod/src/commit/291330d413102d8f93a896038f3191f02256cb7e
and https://codeberg.org/blocksds/dswifi/src/commit/6fa25cba647588d51a2511c3772609d1b8546ae0.
All four retained notice files match those SDK-selected source revisions byte-for-byte.
Use the actual helper build's SDK/submodule revisions for corresponding-source
publication. A link-list entry alone does not establish that every library
object was linked. Gloam also links DSWifi for delayed release checks. Its ARM7
installs the Wi-Fi FIFO service, but ARM9 initializes the radio only when a check
is due.
Gloam links its own `common/source/wifi_lock.s` on ARM7 and ARM9 in place
of DSWifi's archive member. The SDK installation stays unchanged. The ABI
uses the zero-initialized shared word and status codes in the pinned
[DSWifi header](https://github.com/blocksds/dswifi/blob/6fa25cba647588d51a2511c3772609d1b8546ae0/source/common/spinlock_asm.h).
[OpenDSi's lock investigation](https://github.com/HorrorPills/OpenDSi/blob/370d3cfa1778f225a20779228fa478edb7c99b32/third_party/dswifi_ipv4/lock_race.patch)
prompted the review. Gloam uses an independent byte gate and validates the
owner on release. No OpenDSi code is included.

Maxmod remains a helper dependency, not Gloam's audio service.

BlocksDS SDK v2.1.0 resolves to commit
`072758412e1eda29300063d858d97a41d0e3c648` (verified against the public tag
during this audit). Its submodule selections, rather than current library
branches, identify the SDK dependency versions used by a pinned build.

The frontend's HTTPS client now builds Mbed TLS 3.6.8 separately; see
`third_party/mbedtls`. The retained `mbedtls-LICENSE` matches the older SDK package
and remains an SDK provenance record, not the frontend's current TLS version.
