# Example recipe for rfcli. This is a starting point, not a drop-in --
# adjust SRC_URI to wherever you host this (a git remote, or SRC_URI +=
# "file://..." with the sources copied into your layer), and confirm
# DEPENDS against whatever your own BSP/layer set actually calls its
# xrfclk/xrfdc/libmetal-providing recipes (check
# `bitbake-layers show-recipes '*rfclk*'` / `'*rfdc*'` / `'*metal*'`;
# names have moved around between PetaLinux releases, and these recipe
# names are placeholders).

SUMMARY = "rfcli - RF clock (xrfclk) control CLI for ZCU208/CLK104"
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"

SRC_URI = "git://your-git-remote/rfcli.git;protocol=https;branch=main"
SRCREV = "${AUTOREV}"

S = "${WORKDIR}/git"

DEPENDS = "xrfclk xrfdc libmetal"
# Note: argparse (third_party/argparse/argparse.hpp) is vendored in-tree,
# not an external dependency -- it comes along with the SRC_URI checkout
# above, no extra DEPENDS entry needed for it.

inherit cmake

EXTRA_OECMAKE = "-DRFCLI_USE_MOCK_BACKENDS=OFF"

FILES:${PN} = "${bindir}/rfcli"
