.. SPDX-License-Identifier: GPL-2.0+

Samsung Galaxy S24 (Exynos 2400)
================================

The Galaxy S24 (SM-S921B, codename ``e1s``) is flashed with Odin and has no
fastboot or UART available to U-Boot. U-Boot is chainloaded by S-Boot as the
``boot.img`` kernel, and then boots a Linux Image that is appended to it.

S-Boot enters the image at EL2 with the MMU off and passes its own devicetree
(taken from ``vendor_boot``), which U-Boot uses instead of the embedded one.
Linux is started at EL1, as it is on the stock firmware.

Building
--------

.. code-block:: bash

    export CROSS_COMPILE=aarch64-linux-gnu-
    make exynos2400-e1s_defconfig
    make

Packing
-------

U-Boot is padded to 4 MiB and the Linux Image is appended. The size in the
arm64 Image header (offset 0x10) has to cover both, otherwise S-Boot only
loads U-Boot itself. Then create ``boot.img`` from the result with
``mkbootimg --header_version 4 --kernel <blob>``, and flash it together with a
``vendor_boot.img`` carrying the Linux devicetree.

Notes
-----

* There is no console: nothing is drawn on the display and no serial port is
  wired up, so U-Boot only needs to get to ``booti``.
* S-Boot leaves two watchdogs running. U-Boot disables them, as nothing feeds
  them once Linux runs.
* U-Boot relocates below 0x8a000000 because the carveouts in the rest of DRAM
  belong to TrustZone and other firmware.
