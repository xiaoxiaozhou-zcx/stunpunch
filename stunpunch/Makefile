# SPDX-License-Identifier: GPL-3.0-or-later
include $(TOPDIR)/rules.mk

PKG_NAME:=stunpunch
PKG_VERSION:=1.0.0
PKG_RELEASE:=1

PKG_LICENSE:=GPL-3.0-or-later
PKG_MAINTAINER:=stunpunch contributors

PKG_BUILD_DIR:=$(BUILD_DIR)/$(PKG_NAME)-$(PKG_VERSION)
PKG_BUILD_PARALLEL:=1

include $(INCLUDE_DIR)/package.mk

define Package/stunpunch
  SECTION:=net
  CATEGORY:=Network
  TITLE:=STUN NAT traversal daemon (hole punching)
  URL:=https://github.com/xiaoxiaozhou-zcx/stunpunch
endef

define Package/stunpunch/description
  Lightweight STUN-based NAT traversal daemon: keeps a NAT mapping alive
  via STUN, discovers the external ip:port, relays traffic to LAN targets
  and manages firewall holes automatically. Works with luci-app-stunpunch.
endef

define Build/Prepare
	mkdir -p $(PKG_BUILD_DIR)
	$(CP) ./src/* $(PKG_BUILD_DIR)/
endef

define Package/stunpunch/conffiles
/etc/config/stunpunch
endef

define Package/stunpunch/install
	$(INSTALL_DIR) $(1)/usr/sbin
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/stunpunchd $(1)/usr/sbin/
	$(INSTALL_DIR) $(1)/etc/config
	$(INSTALL_CONF) ./files/stunpunch.config $(1)/etc/config/stunpunch
endef

$(eval $(call BuildPackage,stunpunch))
