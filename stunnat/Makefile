# SPDX-License-Identifier: GPL-2.0-only
#
# stunnat - STUN NAT traversal helper (STUN 内网穿透)

include $(TOPDIR)/rules.mk

PKG_NAME:=stunnat
PKG_VERSION:=1.0.0
PKG_RELEASE:=1

PKG_LICENSE:=GPL-2.0-only
PKG_LICENSE_FILES:=LICENSE
PKG_MAINTAINER:=stunnat contributors

include $(INCLUDE_DIR)/package.mk

define Package/stunnat
  SECTION:=net
  CATEGORY:=Network
  TITLE:=STUN NAT traversal helper (lucky-style STUN 穿透)
  DEPENDS:=+libc
endef

define Package/stunnat/description
  Lightweight STUN based NAT traversal daemon for OpenWrt/ImmortalWrt:
  NAT type detection (full cone / restricted / symmetric), UDP and TCP
  port mapping keep alive via STUN binding requests and a built-in
  traffic relay to local services. LuCI support is provided by the
  luci-app-stunnat package.
endef

define Package/stunnat/conffiles
/etc/config/stunnat
endef

define Build/Prepare
	mkdir -p $(PKG_BUILD_DIR)
	$(CP) ./src/* $(PKG_BUILD_DIR)/
endef

define Build/Compile
	$(TARGET_CC) $(TARGET_CFLAGS) -Wall -std=gnu11 -o $(PKG_BUILD_DIR)/stunnat \
		$(PKG_BUILD_DIR)/stunnat.c $(TARGET_LDFLAGS)
endef

define Package/stunnat/install
	$(INSTALL_DIR) $(1)/usr/bin
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/stunnat $(1)/usr/bin/
	$(INSTALL_DIR) $(1)/etc/init.d
	$(INSTALL_BIN) ./files/stunnat.init $(1)/etc/init.d/stunnat
	$(INSTALL_DIR) $(1)/etc/config
	$(INSTALL_CONF) ./files/stunnat.config $(1)/etc/config/stunnat
endef

$(eval $(call BuildPackage,stunnat))
