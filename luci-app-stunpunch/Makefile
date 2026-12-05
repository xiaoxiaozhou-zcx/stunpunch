# SPDX-License-Identifier: GPL-3.0-or-later
include $(TOPDIR)/rules.mk

PKG_NAME:=luci-app-stunpunch
PKG_VERSION:=1.2.0
PKG_RELEASE:=7

PKG_LICENSE:=GPL-3.0-or-later
PKG_MAINTAINER:=stunpunch contributors

LUCI_TITLE:=LuCI support for STUN Punch
LUCI_DESCRIPTION:=Web UI for the stunpunch STUN NAT traversal daemon
LUCI_DEPENDS:=+stunpunch +luci-base
LUCI_PKGARCH:=all

# Works both inside the luci feed tree (../../luci.mk) and as a standalone
# feed next to the luci feed ($(TOPDIR)/feeds/luci/luci.mk).
LUCI_MK:=$(wildcard ../../luci.mk $(TOPDIR)/feeds/luci/luci.mk)
include $(firstword $(LUCI_MK))

# call BuildPackage - OpenWrt buildroot signature
