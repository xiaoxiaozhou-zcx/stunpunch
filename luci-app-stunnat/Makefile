# SPDX-License-Identifier: GPL-2.0-only
#
# luci-app-stunnat - LuCI support for stunnat

include $(TOPDIR)/rules.mk

PKG_NAME:=luci-app-stunnat
PKG_VERSION:=1.0.0
PKG_RELEASE:=1

PKG_LICENSE:=GPL-2.0-only
PKG_LICENSE_FILES:=LICENSE
PKG_MAINTAINER:=stunnat contributors

LUCI_TITLE:=LuCI support for stunnat (STUN 内网穿透)
LUCI_DESCRIPTION:=Web interface for the stunnat STUN NAT traversal helper:\
	rule management, NAT type detection, mapping status and logs.
LUCI_DEPENDS:=+luci-base +stunnat
LUCI_PKGARCH:=all

include $(TOPDIR)/feeds/luci/luci.mk

# call BuildPackage - OpenWrt buildroot signature
