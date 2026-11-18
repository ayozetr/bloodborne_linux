// SPDX-License-Identifier: GPL-2.0-or-later
// Private settings for the native networking bridge. Renderer settings stay separate.
#pragma once
#include <atomic>
#include <cstdlib>
#include <string>

class BbNetSettingsImpl {
public:
    static BbNetSettingsImpl* GetInstance() { static BbNetSettingsImpl s; return &s; }
    static bool Flag(const char* name, bool fallback) {
        const char* v = std::getenv(name);
        return v ? v[0] == '1' : fallback;
    }
    static std::string Text(const char* name) {
        const char* v = std::getenv(name);
        return v ? v : "";
    }
    bool IsConnectedToNetwork() const { return Flag("BB_ONLINE", false); }
    bool IsShadNetEnabled() const { return IsConnectedToNetwork() && !shadnet_session_disabled.load(); }
    void SetShadNetSessionDisabled(bool v) { shadnet_session_disabled.store(v); }
    std::string GetShadNetServer() const { return Text("BB_SHADNET_SERVER"); }
    std::string GetShadNetWebApiServer() const { return Text("BB_SHADNET_WEBAPI"); }
    /// The Seamless Hunt server link (shlink/server_link.h): BB_SHADNET_SERVER is its UDP port.
    bool IsShadNetLinkEnabled() const { return Flag("BB_SHADNET_LINK", false); }
    /// The server's public key, 64 hex digits (none: trusted on first use).
    std::string GetShadNetServerKey() const { return Text("BB_SHADNET_SERVER_KEY"); }
    /// What the link's hello says this game is (build_fingerprint.h): this port, never a
    /// Seamless Co-op release it is not, unless BB_SHADNET_LINK_BUILD says otherwise.
    std::string GetShadNetLinkBuild() const {
        const std::string build = Text("BB_SHADNET_LINK_BUILD");
        return build.empty() ? std::string{"bb-build 1;version=bbport-linux;protocol=0"} : build;
    }
    bool IsUPnPEnabled() const { return Flag("BB_UPNP", false); }
    /// shadPS4's disable_https: HTTPS requests the game makes go out as plain HTTP.
    bool IsForcedHttpsDisabled() const { return Flag("BB_DISABLE_HTTPS", false); }
    /// The UDP port P2P traffic uses: 3658, the PS4's, unless BB_P2P_PORT (0: any free port).
    int GetP2PPort() const {
        const char* v = std::getenv("BB_P2P_PORT");
        return v && *v ? std::atoi(v) : 3658;
    }
private:
    std::atomic<bool> shadnet_session_disabled{false};
};
#define EmulatorSettings (*BbNetSettingsImpl::GetInstance())
