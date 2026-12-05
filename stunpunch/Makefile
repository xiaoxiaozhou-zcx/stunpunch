# SPDX-License-Identifier: GPL-3.0-or-later
#
# stunpunch - STUN NAT traversal daemon (Lucky-style STUN 内网穿透)

include $(TOPDIR)/rules.mk

PKG_NAME:=stunpunch
PKG_VERSION:=1.2.0
PKG_RELEASE:=2

PKG_LICENSE:=GPL-3.0-or-later
PKG_MAINTAINER:=stunpunch contributors
PKG_BUILD_PARALLEL:=1

include $(INCLUDE_DIR)/package.mk

define Package/stunpunch
  SECTION:=net
  CATEGORY:=Network
  TITLE:=STUN NAT traversal daemon (STUN 内网穿透)
  URL:=https://github.com/xiaoxiaozhou-zcx/stunpunch
  DEPENDS:=+libc
endef

define Package/stunpunch/description
  Lightweight STUN-based NAT traversal daemon: keeps a NAT mapping alive
  via STUN binding requests, discovers the external ip:port, detects the
  NAT type and relays traffic to a LAN service.  LuCI support is provided
  by luci-app-stunpunch.
endef

define Package/stunpunch/conffiles
/etc/config/stunpunch
endef

define Build/Prepare
	mkdir -p $(PKG_BUILD_DIR)
	$(CP) ./src/*.c $(PKG_BUILD_DIR)/
endef

define Build/Compile
	$(TARGET_CC) $(TARGET_CFLAGS) -Wall -Wextra -std=gnu11 \
		-o $(PKG_BUILD_DIR)/stunpunchd \
		$(PKG_BUILD_DIR)/stunpunch.c $(TARGET_LDFLAGS)
endef

define Package/stunpunch/install
	$(INSTALL_DIR) $(1)/usr/sbin
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/stunpunchd $(1)/usr/sbin/
	$(TARGET_CROSS)strip $(1)/usr/sbin/stunpunchd
	$(INSTALL_DIR) $(1)/etc/init.d
	$(INSTALL_BIN) ./files/stunpunch.init $(1)/etc/init.d/stunpunch
	$(INSTALL_DIR) $(1)/etc/config
	$(INSTALL_CONF) ./files/stunpunch.config $(1)/etc/config/stunpunch
endef

$(eval $(call BuildPackage,stunpunch))
