#include "new_wifi.h"

#include "config.h"

NewWifiAction NewWifiGuard::update(uint32_t nowMs, bool up, bool hasSaved, bool portalOpen, bool phoneJoined) {
  if (up) {
    attempting_ = inPortal_ = reopened_ = false;
    if (verified_) return NewWifiAction::None;
    verified_ = true;
    return NewWifiAction::Verified;
  }
  if (verified_) return NewWifiAction::None;   // a verified network that drops: WifiRecovery, never the portal

  if (portalOpen) {
    attempting_ = false;
    if (!hasSaved && !reopened_) {   // first setup, nothing saved yet: the portal waits to be used
      inPortal_ = false;
      return NewWifiAction::None;
    }
    if (!inPortal_) {
      inPortal_ = true;
      portalSince_ = idleSince_ = nowMs;
    }
    if (phoneJoined) idleSince_ = nowMs;
    if (nowMs - idleSince_ >= NEW_WIFI_PORTAL_IDLE_MS || nowMs - portalSince_ >= NEW_WIFI_PORTAL_MAX_MS) {
      inPortal_ = false;
      attempting_ = true;
      attemptSince_ = nowMs;
      return NewWifiAction::ClosePortal;
    }
    return NewWifiAction::None;
  }

  inPortal_ = false;
  if (!hasSaved) {   // nothing to try (net.cpp opens the first-setup portal)
    attempting_ = reopened_ = false;
    return NewWifiAction::None;
  }
  if (!attempting_) {
    attempting_ = true;
    attemptSince_ = nowMs;
  }
  if (nowMs - attemptSince_ >= NEW_WIFI_GIVEUP_MS) {
    attempting_ = false;
    reopened_ = true;
    reopens_++;
    return NewWifiAction::OpenPortal;
  }
  return NewWifiAction::None;
}
